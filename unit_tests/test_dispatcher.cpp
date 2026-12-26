#include <catch2/catch_test_macros.hpp>
#include <mmutilspp/thrd/dispatcher.hpp>
#include <algorithm>
#include <atomic>
#include <mutex>
#include <set>
#include <thread>
#include <chrono>
#include <future>
#include <memory>
#include <numeric>
#include <stdexcept>
#include <vector>

using mmupp::thrd::dispatcher;

TEST_CASE("dispatcher try_submit transfers move-only tasks from concurrent producers exactly once", "[dispatcher]") {
    constexpr int producers = 4;
    constexpr int batch = 32;
    std::mutex mutex;
    std::vector<int> received;
    dispatcher<std::unique_ptr<int>> d(3, [&](std::unique_ptr<int>&& item) {
        std::lock_guard<std::mutex> lock(mutex);
        received.push_back(item ? *item : -1);
    });

    std::vector<std::future<bool>> results;
    for (int p = 0; p < producers; ++p) {
        results.emplace_back(std::async(std::launch::async, [&, p] {
            for (int i = 0; i < batch; ++i) {
                auto item = std::make_unique<int>(batch * p + i);
                if (!d.try_submit(std::move(item)) || item)
                    return false;
            }
            return true;
        }));
    }
    for (auto& result : results)
        REQUIRE(result.get());
    d.wait_for_tasks();

    std::vector<int> expected(producers * batch);
    std::iota(expected.begin(), expected.end(), 0);
    std::lock_guard<std::mutex> lock(mutex);
    std::sort(received.begin(), received.end());
    CHECK(received == expected);
}

TEST_CASE("dispatcher single thread processes all submitted items", "[dispatcher]") {
    std::atomic<int> count{0};
    {
        dispatcher<int> d(1, [&](int&&) { count.fetch_add(1, std::memory_order_relaxed); });
        for (int i = 0; i < 100; ++i)
            d.submit(i);
        d.wait_for_tasks();
    }
    CHECK(count.load() == 100);
}

TEST_CASE("dispatcher multi-thread processes all submitted items", "[dispatcher]") {
    std::atomic<int> count{0};
    {
        dispatcher<int> d(4, [&](int&&) { count.fetch_add(1, std::memory_order_relaxed); });
        for (int i = 0; i < 1000; ++i)
            d.submit(i);
        d.wait_for_tasks();
    }
    CHECK(count.load() == 1000);
}

TEST_CASE("dispatcher callback receives each submitted value exactly once", "[dispatcher]") {
    std::mutex mtx;
    std::set<int> received;
    {
        dispatcher<int> d(2, [&](int&& val) {
            std::lock_guard<std::mutex> lock(mtx);
            received.insert(val);
        });
        for (int i = 0; i < 50; ++i)
            d.submit(i);
        d.wait_for_tasks();
    }
    REQUIRE(static_cast<int>(received.size()) == 50);
    for (int i = 0; i < 50; ++i)
        CHECK(received.count(i) == 1);
}

TEST_CASE("dispatcher rvalue overload moves submitted item into callback", "[dispatcher]") {
    std::atomic<int> sum{0};
    {
        dispatcher<int> d(1, [&](int&& val) {
            sum.fetch_add(val, std::memory_order_relaxed);
        });
        d.submit(10);
        d.submit(20);
        d.submit(30);
        d.wait_for_tasks();
    }
    CHECK(sum.load() == 60);
}

TEST_CASE("dispatcher determine_thread_count with 0 uses hardware concurrency or 1", "[dispatcher]") {
    auto count = dispatcher<int>::determine_thread_count(0);
    auto hw = std::thread::hardware_concurrency();
    if (hw > 0)
        CHECK(count == hw);
    else
        CHECK(count == 1);
}

TEST_CASE("dispatcher determine_thread_count respects explicit positive value", "[dispatcher]") {
    CHECK(dispatcher<int>::determine_thread_count(1) == 1);
    CHECK(dispatcher<int>::determine_thread_count(4) == 4);
    CHECK(dispatcher<int>::determine_thread_count(8) == 8);
}

TEST_CASE("dispatcher reset with new thread count continues processing", "[dispatcher]") {
    std::atomic<int> count{0};
    dispatcher<int> d(2, [&](int&&) { count.fetch_add(1, std::memory_order_relaxed); });

    for (int i = 0; i < 50; ++i)
        d.submit(i);
    d.wait_for_tasks();
    CHECK(count.load() == 50);

    d.reset(3);
    for (int i = 0; i < 30; ++i)
        d.submit(i);
    d.wait_for_tasks();
    CHECK(count.load() == 80);
}

TEST_CASE("dispatcher destructor waits for all in-flight tasks", "[dispatcher]") {
    std::atomic<int> count{0};
    {
        dispatcher<int> d(2, [&](int&&) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            count.fetch_add(1, std::memory_order_relaxed);
        });
        for (int i = 0; i < 10; ++i)
            d.submit(i);
        // destructor is called here, which calls wait_for_tasks internally
    }
    CHECK(count.load() == 10);
}

TEST_CASE("dispatcher submit lvalue overload copies item into queue", "[dispatcher]") {
    std::atomic<int> sum{0};
    {
        dispatcher<int> d(1, [&](int&& val) {
            sum.fetch_add(val, std::memory_order_relaxed);
        });
        int a = 7, b = 35;
        d.submit(a);   // const& overload
        d.submit(b);   // const& overload
        d.wait_for_tasks();
    }
    CHECK(sum.load() == 42);
}

TEST_CASE("dispatcher reset with default argument keeps hardware thread count", "[dispatcher]") {
    std::atomic<int> count{0};
    {
        dispatcher<int> d(2, [&](int&&) { count.fetch_add(1, std::memory_order_relaxed); });
        d.reset();  // 0 -> hardware concurrency (or 1)
        for (int i = 0; i < 20; ++i)
            d.submit(i);
        d.wait_for_tasks();
    }
    CHECK(count.load() == 20);
}

TEST_CASE("dispatcher callback exception is swallowed and queue keeps draining", "[dispatcher]") {
    std::atomic<int> seen{0};
    std::atomic<int> thrown{0};
    {
        dispatcher<int> d(1, [&](int&& val) {
            seen.fetch_add(1, std::memory_order_relaxed);
            if (val % 2 == 0) {
                thrown.fetch_add(1, std::memory_order_relaxed);
                throw std::runtime_error("boom");
            }
        });
        for (int i = 0; i < 10; ++i)
            d.submit(i);
        d.wait_for_tasks();
        // must not hang or terminate: all 10 items were dequeued
    }
    CHECK(seen.load() == 10);
    CHECK(thrown.load() == 5);
}

TEST_CASE("dispatcher wait_for_tasks returns immediately on empty queue", "[dispatcher]") {
    dispatcher<int> d(2, [](int&&) {});
    auto t0 = std::chrono::steady_clock::now();
    d.wait_for_tasks();
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0).count();
    CHECK(elapsed < 500);
}

TEST_CASE("dispatcher wait_for_tasks blocks until the last callback completes", "[dispatcher]") {
    std::promise<void> started;
    std::promise<void> release;
    auto release_future = release.get_future().share();
    std::atomic<int> completed{0};

    dispatcher<int> d(1, [&](int&&) {
        started.set_value();
        release_future.wait();
        completed.fetch_add(1, std::memory_order_relaxed);
    });

    d.submit(1);
    started.get_future().wait();

    std::atomic<bool> wait_returned{false};
    std::thread waiter([&] {
        d.wait_for_tasks();
        wait_returned.store(true, std::memory_order_release);
    });

    // The callback is blocked: wait_for_tasks() must not return yet.
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK_FALSE(wait_returned.load(std::memory_order_acquire));
    CHECK(completed.load() == 0);

    release.set_value();
    waiter.join();
    CHECK(wait_returned.load());
    CHECK(completed.load() == 1);
}

TEST_CASE("dispatcher wait_for_tasks wakes all concurrent waiters after the last task", "[dispatcher]") {
    std::promise<void> started;
    std::promise<void> release;
    auto release_future = release.get_future().share();
    std::atomic<int> completed{0};

    dispatcher<int> d(1, [&](int&&) {
        started.set_value();
        release_future.wait();
        completed.fetch_add(1, std::memory_order_relaxed);
    });

    d.submit(1);
    started.get_future().wait();

    std::atomic<int> returned{0};
    std::vector<std::thread> waiters;
    for (int i = 0; i < 3; ++i) {
        waiters.emplace_back([&] {
            d.wait_for_tasks();
            returned.fetch_add(1, std::memory_order_release);
        });
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(returned.load(std::memory_order_acquire) == 0);
    CHECK(completed.load() == 0);

    release.set_value();
    for (auto& t : waiters)
        t.join();
    CHECK(returned.load() == 3);
    CHECK(completed.load() == 1);
}

TEST_CASE("dispatcher reset waits for in-flight tasks and keeps queued tasks", "[dispatcher]") {
    std::promise<void> started;
    std::promise<void> release;
    auto release_future = release.get_future().share();
    std::atomic<bool> first_task{true};
    std::atomic<int> processed{0};

    dispatcher<int> d(1, [&](int&&) {
        if (first_task.exchange(false, std::memory_order_acq_rel)) {
            started.set_value();
            release_future.wait();
        }
        processed.fetch_add(1, std::memory_order_relaxed);
    });

    d.submit(0);                       // blocks inside the callback
    started.get_future().wait();
    for (int i = 1; i <= 5; ++i)       // queued behind the blocked task
        d.submit(i);

    std::atomic<bool> reset_done{false};
    std::thread resetter([&] {
        d.reset(2);
        reset_done.store(true, std::memory_order_release);
    });

    // reset() waits for the in-flight callback only; queued tasks must stay.
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK_FALSE(reset_done.load(std::memory_order_acquire));
    CHECK(processed.load() == 0);

    release.set_value();
    resetter.join();
    CHECK(reset_done.load());

    d.wait_for_tasks();
    CHECK(processed.load() == 6);
}

TEST_CASE("dispatcher destructor waits until an in-flight callback finishes", "[dispatcher]") {
    std::promise<void> started;
    std::promise<void> release;
    auto release_future = release.get_future().share();
    std::atomic<int> completed{0};
    std::atomic<bool> destroyed{false};

    auto d = std::make_unique<dispatcher<int>>(1, [&](int&&) {
        started.set_value();
        release_future.wait();
        completed.fetch_add(1, std::memory_order_relaxed);
    });

    d->submit(1);
    started.get_future().wait();

    std::thread destroyer([&] {
        d.reset();
        destroyed.store(true, std::memory_order_release);
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK_FALSE(destroyed.load(std::memory_order_acquire));
    CHECK(completed.load() == 0);

    release.set_value();
    destroyer.join();
    CHECK(destroyed.load());
    CHECK(completed.load() == 1);
}
