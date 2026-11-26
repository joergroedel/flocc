// SPDX-License-Identifier: GPL-2.0+
/*
 * Fast Lines of Code Counter
 *
 * Copyright (C) 2021 SUSE
 *
 * Author: Jörg Rödel <joro@8bytes.org>
 */
#include <experimental/filesystem>
#include <iostream>
#include <iomanip>

#include "classifier.h"
#include "filetree.h"

namespace fs = std::experimental::filesystem;

loc_result::loc_result()
	: code(0), comment(0), whitespace(0), files(0)
{
}

loc_result &loc_result::operator+=(const loc_result &r)
{
	code       += r.code;
	comment    += r.comment;
	whitespace += r.whitespace;
	files      += r.files;

	return *this;
}

file_entry::file_entry()
	: m_type(file_type::directory)
{
}

file_entry *file_entry::get_entry(std::string name, file_type type)
{
	auto p = m_entries.find(name);

	if (m_type != file_type::directory)
		throw std::invalid_argument("get_entry() called on regular file");

	if (p == m_entries.end()) {
		file_entry entry;

		entry.m_type = type;
		auto i = m_entries.emplace(std::make_pair(name, entry));
		p = i.first;

	}

	return &p->second;
}

void file_entry::add_results(file_type type, const loc_result& r)
{
	m_results[type] += r;
}

static void json_string(std::ostream& os, const std::string& value)
{
	static const char hex[] = "0123456789abcdef";

	os << '"';
	for (unsigned char c : value) {
		if (c == '"' || c == '\\') {
			os << '\\' << static_cast<char>(c);
		} else if (c < 0x20) {
			os << "\\u00" << hex[c >> 4] << hex[c & 0xf];
		} else {
			os << static_cast<char>(c);
		}
	}
	os << '"';
}

void file_entry::jsonize(std::ostream& os, std::string arg)
{
	bool first = true;

	// Open Object
	os << "{";

	// Print Argument, if given
	if (arg.length() > 0) {
		os << "\"Source\":";
		json_string(os, arg);
		os << ",";
	}

	// Print type
	os << "\"Type\":";
	json_string(os, get_file_type_cstr(m_type));

	os << ",\"Results\":[";
	for (auto &pr : m_results) {
		if (!first)
			os << ",";
		first = false;
		os << "{";
		os << "\"Type\":";
		json_string(os, get_file_type_cstr(pr.first));
		os << ",";
		os << "\"Files\":" << pr.second.files << ",";
		os << "\"Code\":" << pr.second.code << ",";
		os << "\"Comment\":" << pr.second.comment << ",";
		os << "\"Blank\":" << pr.second.whitespace;
		os << "}";
	}
	os << "]";

	if (m_type == file_type::directory) {
		os << ",\"Entries\":{";
		first = true;
		for (auto &pe : m_entries) {
			if (!first)
				os << ",";
			first = false;
			json_string(os, pe.first);
			os << ":";
			pe.second.jsonize(os, std::string());
		}
		os << "}";
	}

	// Close Object
	os << "}";
}

void insert_file_result(file_entry *root, const struct file_result &r)
{
	fs::path fpath           = r.name;
	fs::path ppath           = fpath.parent_path();
	std::string filename     = fpath.filename();
	struct file_entry *entry = root;
	loc_result result;

	result.code       = r.code;
	result.comment    = r.comment;
	result.whitespace = r.whitespace;
	result.files      = 1;
	if (!r.duplicate)
		root->add_results(r.type, result);

	for (auto &de : ppath) {
		entry = entry->get_entry(de, file_type::directory);
		if (!r.duplicate)
			entry->add_results(r.type, result);
	}

	entry = entry->get_entry(filename, r.type);
	entry->add_results(r.type, result);
}

