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
        assert(pool.submit(work));
    }
    count_work extra("extra");
    assert(!pool.submit(extra));
    auto result = pool.take(true);
    assert(result && result->sequence != 0);
    release.set_value();
    bool failure = bool(result->failure);
    for (int i = 0; i < 3; ++i) {
        result = pool.take(true);
        assert(result);
        failure |= bool(result->failure);
    }
    assert(failure && !pool.take(true));
    assert(pool.submit(extra)); // Destructor drains pending work.
    count_pool empty(1);
    try {
        count_pool invalid(0);
        assert(false);
    } catch (const std::invalid_argument &) {
    }
}
