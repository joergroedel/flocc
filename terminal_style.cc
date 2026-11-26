// SPDX-License-Identifier: GPL-2.0+
#include "terminal_style.h"

#include <cstdlib>
#include <iostream>
#include <unistd.h>
#include <term.h>

static std::string capability(const char *name)
{
	const char *value = tigetstr(name);
	return value && value != reinterpret_cast<char *>(-1) ? value : "";
}

terminal_style::terminal_style()
{
	const char *no_color = std::getenv("NO_COLOR");
	const char *terminal_name = std::getenv("TERM");
	if (!isatty(STDOUT_FILENO) || (no_color && *no_color) ||
	    !terminal_name || !*terminal_name)
		return;

	// Passing an error pointer prevents setupterm from exiting or printing
	// diagnostics when TERM is unknown or the database is unavailable.
	int error;
	if (setupterm(terminal_name, STDOUT_FILENO, &error) != 0 || error != 1)
		return;
	terminal = cur_term;
	if (tigetnum("colors") < 8 || tigetnum("xmc") > 0)
		return;

	auto foreground = capability("setaf");
	auto reset_sequence = capability("sgr0");
	if (foreground.empty() || reset_sequence.empty())
		return;

	blue = tparm(foreground.c_str(), 4L);
	magenta = tparm(foreground.c_str(), 5L);
	normal = reset_sequence;
	// Some terminals cannot combine bold with color (ncv bit 5).
	int ncv = tigetnum("ncv");
	if (ncv < 0 || !(ncv & 32))
		bold = capability("bold");
}

terminal_style::~terminal_style()
{
	if (terminal)
		del_curterm(terminal);
}

void terminal_style::emit(const std::string &sequence)
{
	if (!sequence.empty())
		tputs(sequence.c_str(), 1, [](int c) {
			std::cout.put(static_cast<char>(c));
			return std::cout ? c : EOF;
		});
}

void terminal_style::header() const
{
	emit(blue);
	emit(bold);
}

void terminal_style::label() const
{
	emit(magenta);
	emit(bold);
}

void terminal_style::total() const
{
	emit(blue);
}

void terminal_style::reset() const
{
	emit(normal);
}
