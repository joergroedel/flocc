// SPDX-License-Identifier: GPL-2.0+
#include "count_pool.h"
#include <limits>
#include <stdexcept>

count_pool::count_pool(size_t jobs,
    std::function<count_work(count_work)> executor)
    : execute(std::move(executor)), limit(jobs * 2)
{
    if (!jobs || jobs > std::numeric_limits<size_t>::max() / 2)
        throw std::invalid_argument("Invalid worker count");
    try {
        for (size_t i = 0; i < jobs; ++i)
            workers.emplace_back(&count_pool::run, this);
    } catch (...) {
        stop();
        throw;
    }
}

void count_pool::stop()
{
    {
        std::lock_guard<std::mutex> lock(mutex);
        stopping = true;
    }
    pending_ready.notify_all();
    for (auto &worker : workers)
        worker.join();
}

count_pool::~count_pool()
{
    stop();
}

bool count_pool::submit(count_work &work)
{
    std::lock_guard<std::mutex> lock(mutex);
    if (outstanding == limit)
        return false;
    pending.emplace_back(std::move(work));
    ++outstanding;
    pending_ready.notify_one();
    return true;
}

std::unique_ptr<count_work> count_pool::take(bool wait)
{
    std::unique_lock<std::mutex> lock(mutex);
    if (wait)
        completed_ready.wait(lock, [&] {
            return !completed.empty() || outstanding == 0;
        });
    if (completed.empty())
        return nullptr;
    std::unique_ptr<count_work> result(new count_work(std::move(completed.front())));
    completed.pop_front();
    --outstanding;
    return result;
}

void count_pool::run()
{
    for (;;) {
        std::unique_lock<std::mutex> lock(mutex);
        pending_ready.wait(lock, [&] { return stopping || !pending.empty(); });
        if (pending.empty())
            return;
        count_work work(std::move(pending.front()));
        pending.pop_front();
        lock.unlock();
        size_t sequence = work.sequence;
        try {
            work = execute(std::move(work));
        } catch (...) {
            work = count_work("");
            work.sequence = sequence;
            work.failure = std::current_exception();
        }
        lock.lock();
        completed.emplace_back(std::move(work));
        completed_ready.notify_one();
    }
}
