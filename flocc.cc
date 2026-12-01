// SPDX-License-Identifier: GPL-2.0+
/*
 * Fast Lines of Code Counter
 *
 * Copyright (C) 2021 SUSE
 *
 * Author: Jörg Rödel <joro@8bytes.org>
 */
#include <experimental/filesystem>
#include <functional>
#include <iostream>
#include <iomanip>
#include <cstdint>
#include <cerrno>
#include <list>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>
#include <fstream>
#include <limits>
#include <locale>

#include <sys/types.h>
#include <sys/time.h>
#include <sys/stat.h>
#include <unistd.h>
#include <getopt.h>
#include <fcntl.h>
#include <ctype.h>
#include <git2.h>

#include "classifier.h"
#include "counters.h"
#include "filetree.h"
#include "counting.h"
#include "count_pool.h"
#include "terminal_style.h"

#include "version.h"

namespace fs = std::experimental::filesystem;

class summary_numpunct : public std::numpunct<char> {
protected:
	char do_thousands_sep() const override { return ','; }
	std::string do_grouping() const override { return "\3"; }
};

struct type_result {
	uint32_t code = 0;
	uint32_t comment = 0;
	uint32_t whitespace = 0;
	uint32_t files = 0;
};

struct timing {
	uint64_t start;
	uint64_t stop;
};

using file_list = std::vector<file_result>;

static uint64_t timeval(void)
{
	struct timeval tv;
	uint64_t val;

	gettimeofday(&tv, NULL);

	val  = tv.tv_sec * 1000;
	val += tv.tv_usec / 1000;

	return val;
}

static void record_start(struct timing &t)
{
	t.start = timeval();
}

static void record_stop(struct timing &t)
{
	t.stop = timeval();
}

// Only this main-thread collector owns results and duplicate state.
class count_pipeline {
    count_pool &pool;
    file_list &results;
    count_batch staged;
    size_t staged_bytes = 0;
    std::unordered_map<content_digest, size_t, digest_hash<16>> seen;

    void account(count_work work)
    {
        if (work.failure)
            std::rethrow_exception(work.failure);
        if (!work.error.empty())
            std::cerr << work.error << std::endl;
        if (work.hashed) {
            auto pos = seen.find(work.hash);
            if (pos == seen.end()) {
                seen.emplace(work.hash, work.sequence);
            } else if (work.sequence < pos->second) {
                results[pos->second].duplicate = true;
                pos->second = work.sequence;
            } else {
                work.result.duplicate = true;
            }
        }
        results[work.sequence] = std::move(work.result);
    }
    void collect(count_batch batch)
    {
        for (auto &work : batch)
            account(std::move(work));
    }

    void flush()
    {
        if (staged.empty())
            return;
        count_batch done;
        while (pool.take(done, false))
            collect(std::move(done));
        while (!pool.submit(staged)) {
            pool.take(done, true);
            collect(std::move(done));
        }
        staged.clear();
        staged_bytes = 0;
    }
public:
    count_pipeline(file_list &fl, count_pool &workers)
        : pool(workers), results(fl) {}

    ~count_pipeline()
    {
        // Failed inputs may still have queued tasks. Drain before reusing
        // the pool so no completion can leak into the next argument.
        count_batch discarded;
        while (pool.take(discarded, true)) {}
    }

    void submit(count_work work)
    {
        // Large files travel alone so a small batch cannot hold them up.
        if (work.size >= 65536)
            flush();
        work.sequence = results.size();
        results.emplace_back("");
        staged_bytes += work.size;
        staged.emplace_back(std::move(work));
        if (staged.size() == count_pool::batch_limit || staged_bytes >= 65536)
            flush();
    }

    void finish()
    {
        flush();
        count_batch done;
        while (pool.take(done, true))
            collect(std::move(done));
    }

};

static void fs_count_one(count_pipeline &pipeline, const fs::directory_entry &p,
                         std::string name, bool detailed)
{
    auto type = classifile(p.path());
    if (type == file_type::ignore || (!detailed && type == file_type::unknown))
        return;
    count_work work(std::move(name));
    work.result.type = type;
    work.from_file = true;
    work.path = p.path();
    work.size = fs::file_size(p.path());
    pipeline.submit(std::move(work));
}

static bool ignore_entry(const fs::directory_entry &e)
{
	const auto name = e.path().filename().string();
	return !name.empty() && name[0] == '.' && name != "." && name != "..";
}

static void fs_counter(file_list &fl, const char *path, count_pool &pool, bool detailed)
{
	count_pipeline pipeline(fl, pool);
	fs::path input = path;

	if (fs::is_regular_file(input)) {
		fs::directory_entry entry(input);
		fs_count_one(pipeline, entry, input.string(), detailed);
	} else if (fs::is_directory(input)) {
		std::string::size_type base_len;
		std::string base_path = path;

		if (*base_path.rbegin() != '/')
			base_path += '/';

		base_len = base_path.length();

		fs::recursive_directory_iterator end;
		for (fs::recursive_directory_iterator it(path); it != end; ++it) {
			const auto &p = *it;
			if (ignore_entry(p)) {
				it.disable_recursion_pending();
				continue;
			}
			if (fs::is_regular_file(p))
				fs_count_one(pipeline, p, p.path().string().substr(base_len), detailed);
		}
	} else {
		throw fs::filesystem_error("File type not supported", input, std::error_code());
	}
    pipeline.finish();
}

struct git_walk_cb_data {
    git_repository *repo;
    bool detailed;
    count_pipeline *pipeline;
    std::unordered_set<std::array<unsigned char, GIT_OID_RAWSZ>,
                       digest_hash<GIT_OID_RAWSZ>> seen;
    std::exception_ptr failure;
};

static void git_check(int error)
{
    if (error < 0) {
        const git_error *e = giterr_last();
        throw std::runtime_error(e ? e->message : "Git operation failed");
    }
}

static int git_tree_walker(const char *root, const git_tree_entry *entry, void *payload)
{
    auto &data = *static_cast<git_walk_cb_data *>(payload);
    try {
        if (git_tree_entry_type(entry) != GIT_OBJ_BLOB)
            return 0;
        std::string name = git_tree_entry_name(entry);
        auto type = classifile(name);
        if (type == file_type::ignore || (!data.detailed && type == file_type::unknown))
            return 0;
        const git_oid *oid = git_tree_entry_id(entry);
        std::array<unsigned char, GIT_OID_RAWSZ> hash;
        std::copy(oid->id, oid->id + hash.size(), hash.begin());
        count_work work(std::string(root) + name);
        work.result.type = type;
        work.result.duplicate = data.seen.count(hash) != 0;
        data.seen.insert(hash);
        git_blob *raw = nullptr;
        git_check(git_blob_lookup(&raw, data.repo, oid));
        std::unique_ptr<git_blob, decltype(&git_blob_free)> blob(raw, git_blob_free);
        work.size = git_blob_rawsize(blob.get());
        const char *buffer = static_cast<const char *>(git_blob_rawcontent(blob.get()));
        if (work.size)
            work.buffer.assign(buffer, buffer + work.size);
        blob.reset();
        data.pipeline->submit(std::move(work));
        return 0;
    } catch (...) {
        data.failure = std::current_exception();
        return -1;
    }
}

static void git_counter(file_list &fl, const char *repo_path, const char *rev, count_pool &pool, bool detailed)
{
    git_check(git_libgit2_init());
    struct git_shutdown {
        ~git_shutdown() { git_libgit2_shutdown(); }
    } shutdown;
    git_repository *raw_repo = nullptr;
    git_check(git_repository_open(&raw_repo, repo_path));
    std::unique_ptr<git_repository, decltype(&git_repository_free)>
        repo(raw_repo, git_repository_free);
    git_object *raw_head = nullptr;
    git_check(git_revparse_single(&raw_head, repo.get(), rev));
    std::unique_ptr<git_object, decltype(&git_object_free)>
        head(raw_head, git_object_free);
    git_object *raw_commit = nullptr;
    git_check(git_object_peel(&raw_commit, head.get(), GIT_OBJ_COMMIT));
    std::unique_ptr<git_object, decltype(&git_object_free)>
        commit(raw_commit, git_object_free);
    git_tree *raw_tree = nullptr;
    git_check(git_commit_tree(&raw_tree, reinterpret_cast<git_commit *>(commit.get())));
    std::unique_ptr<git_tree, decltype(&git_tree_free)> tree(raw_tree, git_tree_free);
	count_pipeline pipeline(fl, pool);
    git_walk_cb_data data;
    data.repo = repo.get();
    data.detailed = detailed;
    data.pipeline = &pipeline;
    int error = git_tree_walk(tree.get(), GIT_TREEWALK_PRE, git_tree_walker, &data);
    if (data.failure)
        std::rethrow_exception(data.failure);
    git_check(error);
    pipeline.finish();
}

static void print_timing(std::ostream &os, uint64_t t,
			 uint32_t files, uint32_t lines)
{
	uint64_t files_per_msec;
	uint64_t lines_per_msec;

	files_per_msec = ((uint64_t)files * 10000) / t;
//	files_per_msec = files_per_msec / 1000;

	lines_per_msec = ((uint64_t)lines * 10000) / t;
//	lines_per_msec = lines_per_msec / 1000;

	os << "  T=";
	os << t / 1000 << '.';
	os << std::setw(3) << std::setfill('0') << t % 1000 << 's';
	os << std::setw(0) << std::setfill(' ');

	os << " (" << files_per_msec / 10 << '.';
	os << files_per_msec % 10 << " files/s";

	os << ",  " << lines_per_msec / 10 << '.';
	os << lines_per_msec % 10 << " lines/s";

	os << ')' << std::endl;
}

static void print_results_default(std::string arg, file_list &fl, struct timing timing,
				  const terminal_style &style)
{
	uint32_t code = 0, comment = 0, whitespace = 0, files = 0, unique_files = 0;
	std::map<std::string, type_result> results;
	uint64_t t = timing.stop - timing.start;

	for (auto &fr : fl) {
		if (fr.type == file_type::unknown)
			continue;

		files += 1;

		if (fr.duplicate)
			continue;

		unique_files += 1;

		auto &i = results[get_file_type_cstr(fr.type)];

		i.code       += fr.code;
		i.comment    += fr.comment;
		i.whitespace += fr.whitespace;
		i.files      += 1;

		code       += fr.code;
		comment    += fr.comment;
		whitespace += fr.whitespace;
	}

	if (files == 0) {
		std::cout << "Nothing found." << std::endl;
		return;
	}

	// Allow room for grouping separators and a space between numeric columns.
	auto largest = std::max({files, code, comment, whitespace});
	int digits = std::to_string(largest).size();
	const int label_width = 20;
	const int count_width = std::max(12, digits + (digits - 1) / 3 + 1);
	const int table_width = label_width + 4 * count_width;
	auto print_rule = [table_width]() {
		for (int i = 0; i < table_width; ++i)
			std::cout << u8"\u2501";
		std::cout << std::endl;
	};

	std::cout << "Results for " << arg << ":" << std::endl;
	std::cout << "  Scanned " << unique_files << " unique files (" << files << " total)" << std::endl;

	if (t)
		print_timing(std::cout, t, unique_files, code + comment + whitespace);

	print_rule();
	std::cout << std::left;
	std::cout << std::setw(label_width) << " ";
	style.header();
	std::cout << std::setw(count_width) << "Files";
	std::cout << std::setw(count_width) << "Code";
	std::cout << std::setw(count_width) << "Comment";
	std::cout << std::setw(count_width) << "Blank";
	style.reset();
	std::cout << std::endl;

	print_rule();

	for (auto &ft : results) {
		const auto &type_str = ft.first;
		const auto &fr = ft.second;

		std::cout << "  ";
		style.label();
		std::cout << std::setw(label_width - 2) << type_str;
		style.reset();
		std::cout << std::setw(count_width) << fr.files;
		std::cout << std::setw(count_width) << fr.code;
		std::cout << std::setw(count_width) << fr.comment;
		std::cout << std::setw(count_width) << fr.whitespace << std::endl;
	}

	print_rule();

	style.label();
	std::cout << std::setw(label_width) << "  Total";
	style.reset();
	style.total();
	std::cout << std::setw(count_width) << files;
	std::cout << std::setw(count_width) << code;
	std::cout << std::setw(count_width) << comment;
	std::cout << std::setw(count_width) << whitespace;
	style.reset();
	std::cout << std::endl;
	print_rule();
}

static void print_results_json(std::string arg, file_list &fl, std::ofstream &os)
{
	file_entry root;

	// Build File-Tree
	for (auto &fr : fl)
		insert_file_result(&root, fr);

	// Write Json Data
	root.jsonize(os, arg);
}

static void usage(void)
{
	std::cout << "flocc [options] [arguments...]" << std::endl;
	std::cout << "Options:" << std::endl;
	std::cout << "  --jobs, -j <N>     Counting threads (default: hardware concurrency)" << std::endl;
	std::cout << "  --help, -h         Print this help message" << std::endl;
	std::cout << "  --version          Print version information and exit" << std::endl;
	std::cout << "  --repo, -r <repo>  Path to git-repository to use, implies --git" << std::endl;
	std::cout << "  --git, -g          Run in git-mode, arguments are interpreted as" << std::endl;
	std::cout << "                     git-revisions instead of filesystem paths" << std::endl;
	std::cout << "  --json <file>      Write detailed statistics to <file> in JSON format" << std::endl;
	std::cout << "  --dump-unknown     Dump counts of unknown file extensions" << std::endl;
}

static void version(void)
{
	std::cout << "Fast Lines Of Code Counter (flocc) version " << FLOCC_VERSION << std::endl;
	std::cout << "Licensed under the GNU General Public License, version 2 or later" << std::endl;
	std::cout << "Copyright (c) 2021-2024 SUSE LLC" << std::endl;
	std::cout << "Copyright (c) 2026 Joerg Roedel <joro@8bytes.org>" << std::endl;
}

enum {
	OPTION_HELP,
	OPTION_VERSION,
	OPTION_REPO,
	OPTION_GIT,
	OPTION_JSON,
	OPTION_DUMP_UNKNOWN,
	OPTION_JOBS,
};

static struct option options[] = {
	{ "jobs", required_argument, 0, OPTION_JOBS },
	{ "help",		no_argument,		0, OPTION_HELP           },
	{ "version",		no_argument,		0, OPTION_VERSION        },
	{ "repo",		required_argument,	0, OPTION_REPO           },
	{ "git",		no_argument,		0, OPTION_GIT            },
	{ "json",		required_argument,	0, OPTION_JSON           },
	{ "dump-unknown",	no_argument,		0, OPTION_DUMP_UNKNOWN   },
	{ nullptr, 0, nullptr, 0 },
};

static bool parse_jobs(const char *arg, size_t &jobs)
{
	size_t value = 0;
	const size_t limit = std::numeric_limits<size_t>::max() / 2;
	if (!*arg)
		return false;
	for (; *arg; ++arg) {
		if (*arg < '0' || *arg > '9')
			return false;
		unsigned digit = *arg - '0';
		if (value > (limit - digit) / 10)
			return false;
		value = value * 10 + digit;
	}
	if (!value)
		return false;
	jobs = value;
	return true;
}

int main(int argc, char **argv)
{
	const char *json_file = nullptr;
	std::vector<std::string> args;
	bool dump_unknown = false;
	const char *repo = ".";
	bool use_git = false;
	std::ofstream json;
	bool first = true;
	bool failed = false;
	size_t jobs = std::thread::hardware_concurrency();
	if (!jobs)
		jobs = 1;

	while (true) {
		int c, optidx;

		c = getopt_long(argc, argv, "hgr:j:", options, &optidx);
		if (c == -1)
			break;

		switch (c) {
		case OPTION_JOBS:
		case 'j':
			if (!parse_jobs(optarg, jobs)) {
				std::cerr << "Invalid worker count: " << optarg << std::endl;
				return 1;
			}
			break;
		case OPTION_HELP:
		case 'h':
			usage();
			return 0;
		case OPTION_VERSION:
			version();
			return 0;
		case OPTION_REPO:
			repo = optarg;
			/* Fall-through */
		case OPTION_GIT:
		case 'g':
			use_git = true;
			break;
		case OPTION_JSON:
			json_file = optarg;
			break;
		case OPTION_DUMP_UNKNOWN:
			dump_unknown = true;
			break;
		default:
			std::cerr << "Unknown option" << std::endl;
			usage();
			return 1;
		}
	}

	while (optind < argc)
		args.emplace_back(std::string(argv[optind++]));

	if (args.size() == 0) {
		if (use_git)
			args.emplace_back(std::string("HEAD"));
		else
			args.emplace_back(std::string("."));
	}

	if (json_file != nullptr) {
		json.open(json_file);
		if (!json.is_open()) {
			std::cerr << "Can't open json file for writing " << json_file << std::endl;
			return 1;
		}
	}

	if (json_file != nullptr)
		json << "[";

	// Only human-readable stdout gets grouping; JSON keeps its own locale.
	std::cout.imbue(std::locale(std::cout.getloc(), new summary_numpunct));
	terminal_style style;
	std::unique_ptr<count_pool> pool;
	for (auto &a : args) {
		struct timing timing;
		file_list fl;

		try {
			record_start(timing);
            if (!pool)
                pool.reset(new count_pool(jobs));
			if (use_git)
				git_counter(fl, repo, a.c_str(), *pool, json_file != nullptr);
			else
				fs_counter(fl, a.c_str(), *pool, json_file != nullptr);
			record_stop(timing);
		} catch (const fs::filesystem_error& f) {
			std::cerr << "Can not access path " << f.path1() << std::endl;
			failed = true;
			continue;
		} catch (const std::exception& e) {
			std::cerr << "Error: " << e.what() << std::endl;
			failed = true;
			continue;
		}

		if (json_file == nullptr) {
			print_results_default(a, fl, timing, style);
		} else {
			if (!first)
				json << ",";
			first = false;
			print_results_json(a, fl, json);
		}
	}

	if (json_file != nullptr)
		json << "]";

	if (dump_unknown)
		dump_unknown_exts();

	return failed ? 1 : 0;
}
