// SPDX-License-Identifier: GPL-2.0+
/*
 * Fast Lines of Code Counter
 *
 * Copyright (C) 2021 SUSE
 *
 * Author: Jörg Rödel <joro@8bytes.org>
 */
#include "classifier.h"
#include "counters.h"

#include <cstring>

struct delimiter {
    const char *text;
    size_t length;
    constexpr delimiter() : text(nullptr), length(0) {}
    template<size_t N>
    constexpr delimiter(const char (&value)[N]) : text(value), length(N - 1) {}
};

struct src_spec {
    delimiter start, end, single;
};

constexpr src_spec c_spec = { "/*", "*/", "//" };
constexpr src_spec asm_spec = { "/*", "*/", "#" };
constexpr src_spec python_spec = { "\"\"\"", "\"\"\"", "#" };
constexpr src_spec shell_spec = { {}, {}, "#" };
constexpr src_spec xml_spec = { "<!--", "-->", {} };
constexpr src_spec latex_spec = { {}, {}, "%" };
constexpr src_spec text_spec = { {}, {}, {} };
constexpr src_spec asn1_spec = { {}, {}, "--" };
constexpr src_spec rust_spec = { {}, {}, "//" };
constexpr src_spec css_spec = { "/*", "*/", {} };
constexpr src_spec ruby_spec = { "=begin", "=end", "#" };

enum state {
	BEGIN,
	STRING,
	SLCOMMENT,
	MLCOMMENT,
};

file_result::file_result(std::string n)
	: code(0), comment(0), whitespace(0), duplicate(false),
	  type(file_type::unknown), name(n)
{
}

static bool str_eq(const char *a, const char *b, size_t size)
{
    return std::memcmp(a, b, size) == 0;
}

static bool match(delimiter token, const char *buffer, size_t remaining, size_t &length)
{
    if (!token.length || buffer[0] != token.text[0] || remaining < token.length)
        return false;
    length = token.length;
    return str_eq(token.text, buffer, length);
}

// Search bounded buffers without requiring a trailing null byte.
static size_t next_special(const char *buffer, size_t size, char first, char second)
{
    // Bound both searches so repeated newlines or delimiter candidates
    // cannot cause repeated scans of the entire remaining buffer.
    size_t offset = 0;
    while (offset < size) {
        size_t chunk = size - offset < 256 ? size - offset : 256;
        const char *start = buffer + offset;
        const char *a = static_cast<const char *>(std::memchr(start, first, chunk));
        size_t limit = a ? size_t(a - start) : chunk;
        const char *b = static_cast<const char *>(std::memchr(start, second, limit));
        if (b)
            return offset + size_t(b - start);
        if (a)
            return offset + limit;
        offset += chunk;
    }
    return size;
}

static void finish_line(struct file_result &r, bool &code, bool &comment, size_t &counter)
{
	if (code)
		r.code += 1;
	else if (comment)
		r.comment += 1;
	else
		r.whitespace += 1;

	counter = 0;
}

template<const src_spec &spec>
static void generic_count_source(				 struct file_result &r,
				 const char *buffer,
				 size_t size)
{
	bool code = false, comment = false;
	enum state state = BEGIN;
	size_t counter = 0, len;
	char c = 0;

	if (size == 0)
		return;

	for (size_t index = 0; index < size; ++index, ++counter) {
        size_t skip = 0;
        if (state == SLCOMMENT) {
            const char *newline = static_cast<const char *>(
                std::memchr(buffer + index, '\n', size - index));
            skip = newline ? size_t(newline - buffer - index) : size - index;
        } else if (state == STRING) {
            skip = next_special(buffer + index, size - index, '"', '\n');
        } else if (state == MLCOMMENT) {
            skip = next_special(buffer + index, size - index, spec.end.text[0], '\n');
        }
        if (skip) {
            counter += skip;
            index += skip;
            c = buffer[index - 1];
            if (index == size)
                break;
        }
		c  = buffer[index];

		if (state == BEGIN) {
			if (match(spec.start, buffer + index, size - index, len)) {
				comment = true;
				state   = MLCOMMENT;
				index += len - 1;
			} else if (match(spec.single, buffer + index, size - index, len)) {
				comment = true;
				state   = SLCOMMENT;
				index += len - 1;
			} else if (c == '"') {
				code = true;
				state = STRING;
			} else if (c == '\n') {
				finish_line(r, code, comment, counter);
				code = comment = false;
			} else if (!isspace(static_cast<unsigned char>(c))) {
				code = true;
			}
		} else if (state == STRING) {
			if (c == '"') {
				size_t backslashes = 0;
				for (size_t pos = index; pos > 0 && buffer[pos - 1] == '\\'; --pos)
					++backslashes;
				if (backslashes % 2 == 0)
					state = BEGIN;
			} else if (c == '\n') {
				finish_line(r, code, comment, counter);
				comment = false;
				code    = true;
			}
		} else if (state == SLCOMMENT) {
			if (c == '\n') {
				finish_line(r, code, comment, counter);
				code = comment = false;
				state = BEGIN;
			}
		} else if (state == MLCOMMENT) {
			if (match(spec.end, buffer + index, size - index, len)) {
				state = BEGIN;
				index += len - 1;
			} else if (c == '\n') {
				finish_line(r, code, comment, counter);
				code    = false;
				comment = true;
			}
		}
	}

	// Finish the last line
	if (c != '\n')
		finish_line(r, code, comment, counter);
}
static size_t perl_strip__END__(const char *buffer, size_t size)
{
	const size_t pattern_len = 7;
	for (size_t line = 0; line < size;) {
		const size_t remaining = size - line;
		if (remaining >= pattern_len &&
		    str_eq(buffer + line, "__END__", pattern_len) &&
		    (remaining == pattern_len || buffer[line + pattern_len] == '\n' ||
		     (buffer[line + pattern_len] == '\r' &&
		      (remaining == pattern_len + 1 ||
		       buffer[line + pattern_len + 1] == '\n'))))
			return line;
		const char *newline = static_cast<const char *>(
			std::memchr(buffer + line, '\n', remaining));
		if (!newline)
			break;
		line = size_t(newline - buffer) + 1;
	}

	return size;
}

void count_c(struct file_result &r, const char *buffer, size_t size)
{
	generic_count_source<c_spec>(r, buffer, size);
}

void count_asm(struct file_result &r, const char *buffer, size_t size)
{
	generic_count_source<asm_spec>(r, buffer, size);
}

void count_python(struct file_result &r, const char *buffer, size_t size)
{
	generic_count_source<python_spec>(r, buffer, size);
}

void count_perl(struct file_result &r, const char *buffer, size_t size)
{
	// Perl needs some pre-processing
	size = perl_strip__END__(buffer, size);
	generic_count_source<shell_spec>(r, buffer, size);
}

void count_xml(struct file_result &r, const char *buffer, size_t size)
{
	generic_count_source<xml_spec>(r, buffer, size);
}

void count_shell(struct file_result &r, const char *buffer, size_t size)
{
	generic_count_source<shell_spec>(r, buffer, size);
}

void count_latex(struct file_result &r, const char *buffer, size_t size)
{
	generic_count_source<latex_spec>(r, buffer, size);
}

void count_text(struct file_result &r, const char *buffer, size_t size)
{
	generic_count_source<text_spec>(r, buffer, size);
}

void count_asn1(struct file_result &r, const char *buffer, size_t size)
{
	generic_count_source<asn1_spec>(r, buffer, size);
}

void count_rust(struct file_result &r, const char *buffer, size_t size)
{
	generic_count_source<rust_spec>(r, buffer, size);
}

void count_css(struct file_result &r, const char *buffer, size_t size)
{
	generic_count_source<css_spec>(r, buffer, size);
}

void count_ruby(struct file_result &r, const char *buffer, size_t size)
{
	generic_count_source<ruby_spec>(r, buffer, size);
}
