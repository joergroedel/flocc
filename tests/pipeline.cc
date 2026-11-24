// SPDX-License-Identifier: GPL-2.0+
#define main flocc_main
#include "flocc.cc"
#undef main
#include <cassert>
#include <future>

int main()
{
    std::promise<void> release;
    auto gate = release.get_future().share();
    file_list results;
    count_pool workers(2, [&](count_work work) {
        if (work.sequence == 0)
            gate.wait();
        if (work.sequence == 2)
            release.set_value(); // Sequence 1 is already in the completion queue.
        return work;
    });
    count_pipeline pipeline(results, workers);
    for (size_t i = 0; i < 3; ++i) {
        count_work work("test");
        work.size = 65536; // Submit individually to force out-of-order completion.
        work.hashed = true;
        work.hash.fill(i == 2 ? 1 : 0);
        work.result.type = i == 0 ? file_type::c : file_type::c_cpp_header;
        work.result.code = i + 1;
        pipeline.submit(std::move(work));
    }
    pipeline.finish();
    auto it = results.begin();
    assert(!it->duplicate && it->code == 1 && it->type == file_type::c);
    ++it;
    assert(it->duplicate && it->code == 2);
    ++it;
    assert(!it->duplicate && it->code == 3);

    file_list many;
    count_pool small_workers(1, [](count_work work) {
        work.result.code = work.sequence + 1;
        return work;
    });
    count_pipeline batched(many, small_workers);
    for (size_t i = 0; i < 1000; ++i)
        batched.submit(count_work("small"));
    batched.finish();
    assert(many.size() == 1000);
    for (size_t i = 0; i < many.size(); ++i)
        assert(many[i].code == i + 1);

    count_pool reused(2, [](count_work work) {
        if (work.result.name == "fail")
            throw std::runtime_error("injected failure");
        work.result.code = 42;
        return work;
    });
    file_list discarded;
    try {
        count_pipeline failed(discarded, reused);
        failed.submit(count_work("fail"));
        for (size_t i = 0; i < 100; ++i)
            failed.submit(count_work("pending"));
        failed.finish();
        assert(false);
    } catch (const std::runtime_error &) {}
    file_list next;
    count_pipeline recovered(next, reused);
    recovered.submit(count_work("success"));
    recovered.finish();
    assert(next.size() == 1 && next[0].name == "success" && next[0].code == 42);

    // Exercise growing, shrinking, and empty reads on the same worker.
    for (size_t size : {size_t(1), size_t(65536), size_t(0), size_t(10)}) {
        count_work input("zeros");
        input.from_file = true;
        input.path = "/dev/zero";
        input.size = size;
        auto done = execute_count(std::move(input));
        assert(done.error.empty() && done.hashed && done.buffer.empty());
    }
    count_work missing("missing");
    missing.from_file = true;
    missing.path = "/nonexistent-flocc-test-input/file";
    missing.size = 1;
    auto failed = execute_count(std::move(missing));
    assert(!failed.error.empty() && !failed.hashed && failed.result.code == 0);
    count_work short_read("short");
    short_read.from_file = true;
    short_read.path = "/dev/null";
    short_read.size = 1;
    failed = execute_count(std::move(short_read));
    assert(!failed.error.empty() && !failed.hashed);
}
