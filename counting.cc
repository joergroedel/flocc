// SPDX-License-Identifier: GPL-2.0+
#include "counting.h"
#include "md4.h"
#include <functional>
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

static std::string hash_buffer(const char *buffer, size_t size)
{
	char str[33];
	struct hash h;

	md4_init(&h);
	md4_process(&h, buffer, size);
	md4_finish(&h);
	md4_to_string(&h, str);

	return std::string(str);
}

count_work execute_count(count_work work)
{
    if (work.from_file) {
        work.buffer.resize(work.size);
        if (!read_file_to_buffer(work.path.c_str(), work.buffer.data(),
                                 work.size, work.error))
            return work;
        work.hash = hash_buffer(work.buffer.data(), work.size);
        work.hashed = true;
    }
    get_file_handler(work.result.type)(work.result, work.buffer.data(),
                                       work.size);
    // Completed items must not retain input buffers.
    std::vector<char>().swap(work.buffer);
    return work;
}
