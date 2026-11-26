// SPDX-License-Identifier: GPL-2.0+
#ifndef FLOCC_TERMINAL_STYLE_H
#define FLOCC_TERMINAL_STYLE_H

#include <string>

struct term;

// Styles for the human-readable summary, using stdout's terminfo capabilities.
class terminal_style {
	term *terminal = nullptr;
	std::string blue, magenta, bold, normal;
	static void emit(const std::string &capability);

public:
	terminal_style();
	~terminal_style();
	terminal_style(const terminal_style &) = delete;
	terminal_style &operator=(const terminal_style &) = delete;

	void header() const;
	void label() const;
	void total() const;
	void reset() const;
};

#endif
