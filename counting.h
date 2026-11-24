// SPDX-License-Identifier: GPL-2.0+
#ifndef FLOCC_COUNTING_H
#define FLOCC_COUNTING_H

#include <vector>
#include <array>
#include <exception>
#include "counters.h"

template<size_t N>
struct digest_hash {
    size_t operator()(const std::array<unsigned char, N> &digest) const
    {
        size_t value = 2166136261u;
        for (auto byte : digest)
            value = (value ^ byte) * 16777619u;
        return value;
    }
};

using content_digest = std::array<unsigned char, 16>;

struct count_work {
    file_result result;
    size_t sequence = 0;
    bool from_file = false;
    std::string path;
    size_t size = 0;
    std::vector<char> buffer;
    content_digest hash = {};
    std::string error;
    bool hashed = false;
    std::exception_ptr failure;

    explicit count_work(std::string name) : result(std::move(name)) {}
};

count_work execute_count(count_work work);
#endif
