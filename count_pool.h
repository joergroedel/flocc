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

class count_pool {
    std::mutex mutex;
    std::condition_variable pending_ready, completed_ready;
    std::deque<count_work> pending, completed;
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
    // A full pool leaves work untouched. The caller must collect a result.
    bool submit(count_work &work);
    std::unique_ptr<count_work> take(bool wait);
};
#endif
