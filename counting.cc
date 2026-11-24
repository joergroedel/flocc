// SPDX-License-Identifier: GPL-2.0+
#include "counting.h"
#include "md4.h"
#include <functional>
#include <memory>
#include <cstring>
#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>

using file_handler = std::function<void(file_result &, const char *, size_t)>;

static bool read_file_to_buffer(const char *path, char *buffer, size_t size,
                                std::string &error)
{
	size_t fill = 0;
	int fd;

	fd = open(path, O_RDONLY);
	if (fd < 0) {
		error = std::string("Can't open ") + path + " for reading";
		return false;
	}

	while (size) {
		auto r = read(fd, buffer + fill, size);
		if (r < 0 && errno == EINTR)
            continue;
        if (r < 0) {
			error = std::string("Error reading file ") + path;
			break;
		} else if (r == 0) {
			error = std::string("Unexpected end of file ") + path;
			break;
		} else {
			fill += r;
			size -= r;
		}
	}

	close(fd);

	return size == 0;
}

static file_handler get_file_handler(file_type type)
{
	file_handler fh_default = [](struct file_result &r, const char *buffer, size_t size) {};

	file_handler unknown;
	switch (type) {
	case file_type::c:
	case file_type::c_cpp_header:
	case file_type::cpp:
	case file_type::java:
	case file_type::yacc:
	case file_type::dts:
	case file_type::cocci:
	case file_type::go:
	case file_type::javascript:
	case file_type::lex:
	case file_type::typescript:
		return count_c;
	case file_type::assembly:
		return count_asm;
	case file_type::python:
		return count_python;
	case file_type::perl:
		return count_perl;
	case file_type::xml:
	case file_type::html:
	case file_type::svg:
	case file_type::xslt:
		return count_xml;
	case file_type::makefile:
	case file_type::kconfig:
	case file_type::shell:
	case file_type::yaml:
	case file_type::sed:
	case file_type::awk:
		return count_shell;
	case file_type::latex:
		return count_latex;
	case file_type::text:
	case file_type::json:
		return count_text;
	case file_type::asn1:
		return count_asn1;
	case file_type::rust:
		return count_rust;
	case file_type::css:
		return count_css;
	case file_type::ruby:
		return count_ruby;
	default:
		return fh_default;
	}
}

static content_digest hash_buffer(const char *buffer, size_t size)
{
	content_digest digest;
	struct hash h;

	md4_init(&h);
    // The hash primitive accepts a 32-bit length; bound each update.
    while (size) {
        size_t chunk = std::min(size, size_t(1) << 30);
        md4_process(&h, buffer, chunk);
        buffer += chunk;
        size -= chunk;
    }
	md4_finish(&h);
	std::memcpy(digest.data(), h.h, digest.size());
	return digest;
}

// Each pool worker reuses uninitialized storage between filesystem tasks.
// Git work owns its buffer because lookup remains on the main thread.
struct read_buffer {
    std::unique_ptr<char[]> bytes;
    size_t capacity = 0;

    char *get(size_t size)
    {
        if (size > capacity) {
            std::unique_ptr<char[]> replacement(new char[size]);
            bytes = std::move(replacement);
            capacity = size;
        }
        return bytes.get();
    }
};

count_work execute_count(count_work work)
{
    const char *buffer = work.buffer.data();
    if (work.from_file) {
        static thread_local read_buffer scratch;
        char *bytes = scratch.get(work.size);
        if (!read_file_to_buffer(work.path.c_str(), bytes,
                                 work.size, work.error))
            return work;
        buffer = bytes;
        work.hash = hash_buffer(buffer, work.size);
        work.hashed = true;
    }
    get_file_handler(work.result.type)(work.result, buffer, work.size);
    std::vector<char>().swap(work.buffer);
    return work;
}
