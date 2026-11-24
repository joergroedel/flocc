// SPDX-License-Identifier: GPL-2.0+
#ifndef FLOCC_COUNT_POOL_H
#define FLOCC_COUNT_POOL_H

#include "counting.h"
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

using count_batch = std::vector<count_work>;

class count_pool {
    std::mutex mutex;
    std::condition_variable pending_ready, completed_ready;
    std::deque<count_batch> pending, completed;
    std::vector<std::thread> workers;
    std::function<count_work(count_work)> execute;
    size_t outstanding = 0;
    size_t limit;
    bool stopping = false;

    void run();
    void stop();
public:
    explicit count_pool(size_t jobs,
        std::function<count_work(count_work)> executor = execute_count);
    ~count_pool();
    static constexpr size_t batch_limit = 16;
    // A full pool leaves work untouched. The caller must collect a result.
    bool submit(count_batch &work);
    bool take(count_batch &work, bool wait);
};
#endif
