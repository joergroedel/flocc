// SPDX-License-Identifier: GPL-2.0+
#include "count_pool.h"
#include <cassert>
#include <future>
#include <stdexcept>

int main()
{
    std::promise<void> release;
    auto gate = release.get_future().share();
    count_pool pool(2, [&](count_work work) {
        if (work.sequence == 0)
            gate.wait();
        if (work.sequence == 3)
            throw std::runtime_error("test failure");
        return work;
    });
    for (size_t i = 0; i < 4; ++i) {
        count_work work("test");
        work.sequence = i;
        count_batch batch;
        batch.emplace_back(std::move(work));
        assert(pool.submit(batch));
    }
    count_batch extra;
    extra.emplace_back("extra");
    assert(!pool.submit(extra));
    count_batch result;
    assert(pool.take(result, true));
    assert(result.size() == 1 && result[0].sequence != 0);
    release.set_value();
    bool failure = bool(result[0].failure);
    for (int i = 0; i < 3; ++i) {
        assert(pool.take(result, true));
        failure |= bool(result[0].failure);
    }
    assert(failure && !pool.take(result, true));
    assert(pool.submit(extra)); // Destructor drains pending work.
    count_pool empty(1);
    try {
        count_pool invalid(0);
        assert(false);
    } catch (const std::invalid_argument &) {
    }
}
