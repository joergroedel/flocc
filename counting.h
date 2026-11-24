// SPDX-License-Identifier: GPL-2.0+
#ifndef FLOCC_COUNTING_H
#define FLOCC_COUNTING_H

#include <vector>
#include <exception>
#include "counters.h"

struct count_work {
    file_result result;
    size_t sequence = 0;
    bool from_file = false;
    std::string path;
    size_t size = 0;
    std::vector<char> buffer;
    std::string hash;
    std::string error;
    bool hashed = false;
    std::exception_ptr failure;

    explicit count_work(std::string name) : result(std::move(name)) {}
};

count_work execute_count(count_work work);
#endif
