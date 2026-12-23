#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <mmutilspp/thrd/future_watcher.hpp>
#include <future>
#include <thread>
#include <atomic>

using mmupp::thrd::shared_status;
using mmupp::thrd::shared_future_watcher;

// ---------------------------------------------------------------------------
// shared_status
// ---------------------------------------------------------------------------

TEST_CASE("shared_status initial state: not cancelled, progress 0", "[future_watcher]") {
    shared_status s;
    CHECK_FALSE(s.should_cancel());
    CHECK_THAT(s.progress_percent(), Catch::Matchers::WithinAbs(0.0, 1e-9));
}

TEST_CASE("shared_status set_cancel marks cancellation", "[future_watcher]") {
    shared_status s;
    s.set_cancel();
    CHECK(s.should_cancel());
}

TEST_CASE("shared_status set_cancel is idempotent", "[future_watcher]") {
    shared_status s;
    s.set_cancel();
    s.set_cancel();
    CHECK(s.should_cancel());
}

TEST_CASE("shared_status progress_percent returns normalized [0,1] value", "[future_watcher]") {
    shared_status s;
    s.set_progress_range(0, 100);
    s.set_progress(50);
    // (50 - 0) / 100 = 0.5
    CHECK_THAT(s.progress_percent(), Catch::Matchers::WithinAbs(0.5, 1e-9));
}

TEST_CASE("shared_status set_progress overwrites current progress", "[future_watcher]") {
    shared_status s;
    s.set_progress_range(0, 100);
    s.set_progress(30);
    s.set_progress(70);
    // (70 - 0) / 100 = 0.7
    CHECK_THAT(s.progress_percent(), Catch::Matchers::WithinAbs(0.7, 1e-9));
}

TEST_CASE("shared_status increment_progress accumulates correctly", "[future_watcher]") {
    shared_status s;
    s.set_progress_range(0, 100);
    s.set_progress(10);
    s.increment_progress(5);
    s.increment_progress(5);
    // current = 20. (20 - 0) / 100 = 0.2
    CHECK_THAT(s.progress_percent(), Catch::Matchers::WithinAbs(0.2, 1e-9));
}

TEST_CASE("shared_status increment_progress uses default step of 1", "[future_watcher]") {
    shared_status s;
    s.set_progress_range(0, 100);
    s.set_progress(0);
    s.increment_progress();
    s.increment_progress();
    // current = 2. (2 - 0) / 100 = 0.02
    CHECK_THAT(s.progress_percent(), Catch::Matchers::WithinAbs(0.02, 1e-9));
}

TEST_CASE("shared_status inverted progress range is auto-swapped", "[future_watcher]") {
    shared_status s;
    s.set_progress_range(100, 0);  // inverted, should be swapped to min=0, max=100
    s.set_progress(50);
    // After swap: min=0, max=100. (50 - 0) / 100 = 0.5
    CHECK_THAT(s.progress_percent(), Catch::Matchers::WithinAbs(0.5, 1e-9));
}

TEST_CASE("shared_status zero-range reports 0.0", "[future_watcher]") {
    // Range of 0 triggers the early-return 0.0 path
    shared_status s;
    s.set_progress_range(5, 5);
    s.set_progress(5);
    CHECK_THAT(s.progress_percent(), Catch::Matchers::WithinAbs(0.0, 1e-9));
}

// ---------------------------------------------------------------------------
// shared_future_watcher<int>
// ---------------------------------------------------------------------------

TEST_CASE("shared_future_watcher is_ready returns false before fulfillment", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    std::promise<int> p;
    watcher.set_future(p.get_future().share());
    CHECK_FALSE(watcher.is_ready());
}

TEST_CASE("shared_future_watcher is_ready returns true after fulfillment", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    std::promise<int> p;
    watcher.set_future(p.get_future().share());
    p.set_value(42);
    CHECK(watcher.is_ready());
}

TEST_CASE("shared_future_watcher get_result returns the promised value", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    std::promise<int> p;
    watcher.set_future(p.get_future().share());
    p.set_value(1234);
    CHECK(watcher.get_result() == 1234);
}

TEST_CASE("shared_future_watcher cancel flag initially false", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    CHECK_FALSE(watcher.is_cancelled());
}

TEST_CASE("shared_future_watcher set_cancel marks as cancelled", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    watcher.set_cancel();
    CHECK(watcher.is_cancelled());
}

TEST_CASE("shared_future_watcher get_status returns non-null shared_status", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    CHECK(watcher.get_status() != nullptr);
}

TEST_CASE("shared_future_watcher cancel propagates through get_status", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    auto status = watcher.get_status();
    status->set_cancel();
    CHECK(watcher.is_cancelled());
}

// ---------------------------------------------------------------------------
// shared_future_watcher::wait_for — conditional overload
// ---------------------------------------------------------------------------

TEST_CASE("wait_for condition returns true interrupts immediately", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    std::promise<int> p;
    watcher.set_future(p.get_future().share());  // never fulfilled

    auto status = watcher.wait_for(std::chrono::milliseconds(500),
                                   []() { return true; });
    // condition broke the loop; final zero-wait_for reports timeout
    CHECK(status == std::future_status::timeout);
}

TEST_CASE("wait_for future fulfilled during condition poll returns ready", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    std::promise<int> p;
    watcher.set_future(p.get_future().share());

    std::thread t([&p]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        p.set_value(7);
    });

    auto status = watcher.wait_for(std::chrono::seconds(5),
                                   []() { return false; });
    t.join();
    CHECK(status == std::future_status::ready);
    CHECK(watcher.get_result() == 7);
}

TEST_CASE("wait_for condition flips true mid-wait interrupts early", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    std::promise<int> p;
    watcher.set_future(p.get_future().share());  // never fulfilled

    std::atomic<bool> flag{false};
    std::thread t([&]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        flag = true;
    });

    auto t0 = std::chrono::steady_clock::now();
    auto status = watcher.wait_for(std::chrono::seconds(10),
                                   [&]() { return flag.load(); });
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0).count();
    t.join();

    CHECK(status == std::future_status::timeout);
    CHECK(elapsed >= 80);
    CHECK(elapsed < 2000);
}

TEST_CASE("wait_for full timeout without condition returns timeout", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    std::promise<int> p;
    watcher.set_future(p.get_future().share());  // never fulfilled

    auto t0 = std::chrono::steady_clock::now();
    auto status = watcher.wait_for(std::chrono::milliseconds(100),
                                   []() { return false; });
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0).count();

    CHECK(status == std::future_status::timeout);
    CHECK(elapsed >= 80);
    CHECK(elapsed < 500);
}

TEST_CASE("wait_for no future returns ready immediately", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    auto status = watcher.wait_for(std::chrono::seconds(10),
                                   []() { return false; });
    CHECK(status == std::future_status::ready);
}

TEST_CASE("wait_for condition uses shared_status::should_cancel", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    std::promise<int> p;
    watcher.set_future(p.get_future().share());  // never fulfilled

    std::thread t([&watcher]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        watcher.set_cancel();
    });

    auto status = watcher.wait_for(std::chrono::seconds(10),
                                   [&]() { return watcher.should_cancel(); });
    t.join();

    CHECK(watcher.is_cancelled());
    CHECK(status == std::future_status::timeout);
}

// ---------------------------------------------------------------------------
// shared_future_watcher::wait_until — conditional overload
// ---------------------------------------------------------------------------

TEST_CASE("wait_until condition returns true interrupts immediately", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    std::promise<int> p;
    watcher.set_future(p.get_future().share());

    auto status = watcher.wait_until(
        std::chrono::steady_clock::now() + std::chrono::seconds(2),
        []() { return true; });
    CHECK(status == std::future_status::timeout);
}

TEST_CASE("wait_until future fulfilled during condition poll returns ready", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    std::promise<int> p;
    watcher.set_future(p.get_future().share());

    std::thread t([&p]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        p.set_value(42);
    });

    auto status = watcher.wait_until(
        std::chrono::steady_clock::now() + std::chrono::seconds(5),
        []() { return false; });
    t.join();
    CHECK(status == std::future_status::ready);
    CHECK(watcher.get_result() == 42);
}

TEST_CASE("wait_until condition flips true mid-wait interrupts early", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    std::promise<int> p;
    watcher.set_future(p.get_future().share());

    std::atomic<bool> flag{false};
    std::thread t([&]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        flag = true;
    });

    auto t0 = std::chrono::steady_clock::now();
    auto status = watcher.wait_until(
        std::chrono::steady_clock::now() + std::chrono::seconds(10),
        [&]() { return flag.load(); });
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0).count();
    t.join();

    CHECK(status == std::future_status::timeout);
    CHECK(elapsed >= 80);
    CHECK(elapsed < 2000);
}

TEST_CASE("wait_until timeout_time reached returns timeout", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    std::promise<int> p;
    watcher.set_future(p.get_future().share());

    auto t0 = std::chrono::steady_clock::now();
    auto status = watcher.wait_until(
        std::chrono::steady_clock::now() + std::chrono::milliseconds(100),
        []() { return false; });
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0).count();

    CHECK(status == std::future_status::timeout);
    CHECK(elapsed >= 80);
    CHECK(elapsed < 500);
}

TEST_CASE("wait_until no future returns ready immediately", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    auto status = watcher.wait_until(
        std::chrono::steady_clock::now() + std::chrono::seconds(10),
        []() { return false; });
    CHECK(status == std::future_status::ready);
}

TEST_CASE("wait_until works with system_clock time point", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    std::promise<int> p;
    watcher.set_future(p.get_future().share());

    auto status = watcher.wait_until(
        std::chrono::system_clock::now() + std::chrono::milliseconds(50),
        []() { return false; });
    CHECK(status == std::future_status::timeout);
}

TEST_CASE("wait_until condition uses shared_status::should_cancel", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    std::promise<int> p;
    watcher.set_future(p.get_future().share());

    std::thread t([&watcher]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        watcher.set_cancel();
    });

    auto status = watcher.wait_until(
        std::chrono::steady_clock::now() + std::chrono::seconds(10),
        [&]() { return watcher.should_cancel(); });
    t.join();

    CHECK(watcher.is_cancelled());
    CHECK(status == std::future_status::timeout);
}

// ---------------------------------------------------------------------------
// Free functions: conditional wait for std::future
// ---------------------------------------------------------------------------

TEST_CASE("free future_wait_for condition true interrupts immediately", "[future_watcher]") {
    std::promise<int> p;
    auto fut = p.get_future();

    auto s = mmupp::thrd::future_wait_for(fut, std::chrono::seconds(5),
                                   []() { return true; });
    CHECK(s == std::future_status::timeout);
}

TEST_CASE("free future_wait_for fulfilled returns ready", "[future_watcher]") {
    std::promise<int> p;
    auto fut = p.get_future();
    std::thread t([&p]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        p.set_value(1);
    });

    auto s = mmupp::thrd::future_wait_for(fut, std::chrono::seconds(5),
                                   []() { return false; });
    t.join();
    CHECK(s == std::future_status::ready);
    CHECK(fut.get() == 1);
}

TEST_CASE("free future_wait_for condition flips true mid-wait", "[future_watcher]") {
    std::promise<int> p;
    auto fut = p.get_future();
    std::atomic<bool> flag{false};
    std::thread t([&]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        flag = true;
    });

    auto t0 = std::chrono::steady_clock::now();
    auto s = mmupp::thrd::future_wait_for(fut, std::chrono::seconds(10),
                                   [&]() { return flag.load(); });
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0).count();
    t.join();

    CHECK(s == std::future_status::timeout);
    CHECK(elapsed >= 80);
    CHECK(elapsed < 2000);
}

TEST_CASE("free future_wait_for timeout returns timeout", "[future_watcher]") {
    std::promise<int> p;
    auto fut = p.get_future();

    auto t0 = std::chrono::steady_clock::now();
    auto s = mmupp::thrd::future_wait_for(fut, std::chrono::milliseconds(100),
                                   []() { return false; });
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0).count();

    CHECK(s == std::future_status::timeout);
    CHECK(elapsed >= 80);
    CHECK(elapsed < 500);
}

TEST_CASE("free future_wait_for invalid returns ready", "[future_watcher]") {
    std::future<int> fut;
    auto s = mmupp::thrd::future_wait_for(fut, std::chrono::seconds(10),
                                   []() { return false; });
    CHECK(s == std::future_status::ready);
}

TEST_CASE("free future_wait_until condition true interrupts immediately", "[future_watcher]") {
    std::promise<int> p;
    auto fut = p.get_future();

    auto s = mmupp::thrd::future_wait_until(
        fut, std::chrono::steady_clock::now() + std::chrono::seconds(5),
        []() { return true; });
    CHECK(s == std::future_status::timeout);
}

TEST_CASE("free future_wait_until fulfilled returns ready", "[future_watcher]") {
    std::promise<int> p;
    auto fut = p.get_future();
    std::thread t([&p]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        p.set_value(2);
    });

    auto s = mmupp::thrd::future_wait_until(
        fut, std::chrono::steady_clock::now() + std::chrono::seconds(5),
        []() { return false; });
    t.join();
    CHECK(s == std::future_status::ready);
    CHECK(fut.get() == 2);
}

TEST_CASE("free future_wait_until timeout_time returns timeout", "[future_watcher]") {
    std::promise<int> p;
    auto fut = p.get_future();

    auto t0 = std::chrono::steady_clock::now();
    auto s = mmupp::thrd::future_wait_until(
        fut, std::chrono::steady_clock::now() + std::chrono::milliseconds(100),
        []() { return false; });
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0).count();

    CHECK(s == std::future_status::timeout);
    CHECK(elapsed >= 80);
    CHECK(elapsed < 500);
}

TEST_CASE("free future_wait_until invalid returns ready", "[future_watcher]") {
    std::future<int> fut;
    auto s = mmupp::thrd::future_wait_until(
        fut, std::chrono::steady_clock::now() + std::chrono::seconds(10),
        []() { return false; });
    CHECK(s == std::future_status::ready);
}

// ---------------------------------------------------------------------------
// Free functions: conditional wait for std::shared_future
// ---------------------------------------------------------------------------

TEST_CASE("free shared_future_wait_for condition true interrupts immediately", "[future_watcher]") {
    std::promise<int> p;
    auto fut = p.get_future().share();

    auto s = mmupp::thrd::shared_future_wait_for(fut, std::chrono::seconds(5),
                                   []() { return true; });
    CHECK(s == std::future_status::timeout);
}

TEST_CASE("free shared_future_wait_for fulfilled returns ready", "[future_watcher]") {
    std::promise<int> p;
    auto fut = p.get_future().share();
    std::thread t([&p]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        p.set_value(3);
    });

    auto s = mmupp::thrd::shared_future_wait_for(fut, std::chrono::seconds(5),
                                   []() { return false; });
    t.join();
    CHECK(s == std::future_status::ready);
    CHECK(fut.get() == 3);
}

TEST_CASE("free shared_future_wait_for condition flips true mid-wait", "[future_watcher]") {
    std::promise<int> p;
    auto fut = p.get_future().share();
    std::atomic<bool> flag{false};
    std::thread t([&]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        flag = true;
    });

    auto t0 = std::chrono::steady_clock::now();
    auto s = mmupp::thrd::shared_future_wait_for(fut, std::chrono::seconds(10),
                                   [&]() { return flag.load(); });
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0).count();
    t.join();

    CHECK(s == std::future_status::timeout);
    CHECK(elapsed >= 80);
    CHECK(elapsed < 2000);
}

TEST_CASE("free shared_future_wait_for timeout returns timeout", "[future_watcher]") {
    std::promise<int> p;
    auto fut = p.get_future().share();

    auto t0 = std::chrono::steady_clock::now();
    auto s = mmupp::thrd::shared_future_wait_for(fut, std::chrono::milliseconds(100),
                                   []() { return false; });
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0).count();

    CHECK(s == std::future_status::timeout);
    CHECK(elapsed >= 80);
    CHECK(elapsed < 500);
}

TEST_CASE("free shared_future_wait_for invalid returns ready", "[future_watcher]") {
    std::shared_future<int> fut;
    auto s = mmupp::thrd::shared_future_wait_for(fut, std::chrono::seconds(10),
                                   []() { return false; });
    CHECK(s == std::future_status::ready);
}

TEST_CASE("free shared_future_wait_until condition true interrupts immediately", "[future_watcher]") {
    std::promise<int> p;
    auto fut = p.get_future().share();

    auto s = mmupp::thrd::shared_future_wait_until(
        fut, std::chrono::steady_clock::now() + std::chrono::seconds(5),
        []() { return true; });
    CHECK(s == std::future_status::timeout);
}

TEST_CASE("free shared_future_wait_until fulfilled returns ready", "[future_watcher]") {
    std::promise<int> p;
    auto fut = p.get_future().share();
    std::thread t([&p]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        p.set_value(4);
    });

    auto s = mmupp::thrd::shared_future_wait_until(
        fut, std::chrono::steady_clock::now() + std::chrono::seconds(5),
        []() { return false; });
    t.join();
    CHECK(s == std::future_status::ready);
    CHECK(fut.get() == 4);
}

TEST_CASE("free shared_future_wait_until timeout_time returns timeout", "[future_watcher]") {
    std::promise<int> p;
    auto fut = p.get_future().share();

    auto t0 = std::chrono::steady_clock::now();
    auto s = mmupp::thrd::shared_future_wait_until(
        fut, std::chrono::steady_clock::now() + std::chrono::milliseconds(100),
        []() { return false; });
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0).count();

    CHECK(s == std::future_status::timeout);
    CHECK(elapsed >= 80);
    CHECK(elapsed < 500);
}

TEST_CASE("free shared_future_wait_until invalid returns ready", "[future_watcher]") {
    std::shared_future<int> fut;
    auto s = mmupp::thrd::shared_future_wait_until(
        fut, std::chrono::steady_clock::now() + std::chrono::seconds(10),
        []() { return false; });
    CHECK(s == std::future_status::ready);
}

TEST_CASE("free shared_future_wait_until system_clock works", "[future_watcher]") {
    std::promise<int> p;
    auto fut = p.get_future().share();

    auto s = mmupp::thrd::shared_future_wait_until(
        fut, std::chrono::system_clock::now() + std::chrono::milliseconds(50),
        []() { return false; });
    CHECK(s == std::future_status::timeout);
}

// ---------------------------------------------------------------------------
// cancel_source / cancel_token
// ---------------------------------------------------------------------------

TEST_CASE("default cancel_token is invalid and never cancelled", "[future_watcher]") {
    mmupp::thrd::cancel_token tok;
    CHECK_FALSE(tok.valid());
    CHECK_FALSE(static_cast<bool>(tok));
    CHECK_FALSE(tok.is_cancelled());
}

TEST_CASE("default cancel_token progress calls are no-ops", "[future_watcher]") {
    mmupp::thrd::cancel_token tok;
    tok.set_progress(50);
    tok.increment_progress(10);
    // must not crash; nothing to assert beyond survival
    CHECK_FALSE(tok.valid());
}

TEST_CASE("cancel_source request_cancel returns true once, false after", "[future_watcher]") {
    auto status = std::make_shared<shared_status>();
    mmupp::thrd::cancel_source src(status);

    CHECK(src.request_cancel());
    CHECK_FALSE(src.request_cancel());
    CHECK(src.is_cancelled());
}

TEST_CASE("cancel_source token propagates cancellation", "[future_watcher]") {
    auto status = std::make_shared<shared_status>();
    mmupp::thrd::cancel_source src(status);
    auto tok = src.token();

    CHECK(tok.valid());
    CHECK_FALSE(tok.is_cancelled());
    src.request_cancel();
    CHECK(tok.is_cancelled());
}

TEST_CASE("cancel_token set_progress and increment_progress reach shared_status", "[future_watcher]") {
    auto status = std::make_shared<shared_status>();
    status->set_progress_range(0, 100);
    mmupp::thrd::cancel_source src(status);
    auto tok = src.token();

    tok.set_progress(40);
    CHECK_THAT(status->progress_percent(), Catch::Matchers::WithinAbs(0.4, 1e-9));
    tok.increment_progress(10);
    CHECK_THAT(status->progress_percent(), Catch::Matchers::WithinAbs(0.5, 1e-9));
}

TEST_CASE("watcher get_cancel_source and get_cancel_token share state", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    auto src = watcher.get_cancel_source();
    auto tok = watcher.get_cancel_token();

    CHECK_FALSE(watcher.should_cancel());
    CHECK(src.request_cancel());
    CHECK(tok.is_cancelled());
    CHECK(watcher.should_cancel());
    CHECK(watcher.is_cancelled());
}

TEST_CASE("should_cancel mirrors is_cancelled", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    watcher.set_cancel();
    CHECK(watcher.should_cancel());
    CHECK(watcher.is_cancelled());
}

// ---------------------------------------------------------------------------
// set_value / get_promise / valid / wait
// ---------------------------------------------------------------------------

TEST_CASE("set_value(int) fulfills the future", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    watcher.set_value(77);
    CHECK(watcher.valid());
    CHECK(watcher.is_ready());
    CHECK(watcher.get_result() == 77);
}

TEST_CASE("set_value() for void watcher fulfills the future", "[future_watcher]") {
    shared_future_watcher<void> watcher;
    watcher.set_value();
    CHECK(watcher.valid());
    CHECK(watcher.is_ready());
}

TEST_CASE("get_promise returns a promise that fulfills the watcher", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    auto p = watcher.get_promise();
    CHECK(watcher.valid());
    CHECK_FALSE(watcher.is_ready());
    p.set_value(5);
    CHECK(watcher.is_ready());
    CHECK(watcher.get_result() == 5);
}

TEST_CASE("valid is false before any future is set", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    CHECK_FALSE(watcher.valid());
}

TEST_CASE("wait returns immediately when future already ready", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    std::promise<int> p;
    watcher.set_future(p.get_future().share());
    p.set_value(1);
    watcher.wait();  // must not block
    CHECK(watcher.is_ready());
}

TEST_CASE("wait on invalid future is a safe no-op", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    watcher.wait();
    CHECK_FALSE(watcher.valid());
}

TEST_CASE("wait unblocks when promise is set from another thread", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    std::promise<int> p;
    watcher.set_future(p.get_future().share());

    std::thread t([&p]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        p.set_value(9);
    });
    watcher.wait();
    t.join();
    CHECK(watcher.get_result() == 9);
}

// ---------------------------------------------------------------------------
// unconditional wait_for / wait_until overloads
// ---------------------------------------------------------------------------

TEST_CASE("wait_for unconditional returns ready when fulfilled", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    std::promise<int> p;
    watcher.set_future(p.get_future().share());
    p.set_value(3);
    auto s = watcher.wait_for(std::chrono::milliseconds(10));
    CHECK(s == std::future_status::ready);
}

TEST_CASE("wait_for unconditional returns timeout when pending", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    std::promise<int> p;
    watcher.set_future(p.get_future().share());
    auto s = watcher.wait_for(std::chrono::milliseconds(50));
    CHECK(s == std::future_status::timeout);
}

TEST_CASE("wait_for unconditional on invalid future returns ready", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    auto s = watcher.wait_for(std::chrono::seconds(1));
    CHECK(s == std::future_status::ready);
}

TEST_CASE("wait_until unconditional returns ready when fulfilled", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    std::promise<int> p;
    watcher.set_future(p.get_future().share());
    p.set_value(3);
    auto s = watcher.wait_until(std::chrono::steady_clock::now() + std::chrono::seconds(1));
    CHECK(s == std::future_status::ready);
}

TEST_CASE("wait_until unconditional returns timeout when pending", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    std::promise<int> p;
    watcher.set_future(p.get_future().share());
    auto s = watcher.wait_until(std::chrono::steady_clock::now() + std::chrono::milliseconds(50));
    CHECK(s == std::future_status::timeout);
}

TEST_CASE("wait_until unconditional on invalid future returns ready", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    auto s = watcher.wait_until(std::chrono::steady_clock::now() + std::chrono::seconds(1));
    CHECK(s == std::future_status::ready);
}

// ---------------------------------------------------------------------------
// get_result exception path
// ---------------------------------------------------------------------------

TEST_CASE("get_result throws future_error when no future set", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    CHECK_THROWS_AS(watcher.get_result(), std::future_error);
}

// ---------------------------------------------------------------------------
// progress delegation through watcher
// ---------------------------------------------------------------------------

TEST_CASE("watcher progress delegation reaches shared_status", "[future_watcher]") {
    shared_future_watcher<int> watcher;
    watcher.set_progress_range(0, 200);
    watcher.set_progress(50);
    CHECK_THAT(watcher.progress_percent(), Catch::Matchers::WithinAbs(0.25, 1e-9));
    watcher.increment_progress(50);
    CHECK_THAT(watcher.progress_percent(), Catch::Matchers::WithinAbs(0.5, 1e-9));
}

// ---------------------------------------------------------------------------
// Sub-millisecond timeout precision
// ---------------------------------------------------------------------------

namespace {

struct wait_observation
{
    std::future_status status;
    long long elapsed_us;
    int condition_calls;
};

template <typename Fn>
wait_observation measure_wait(Fn&& fn)
{
    std::atomic<int> calls{ 0 };
    auto condition = [&calls]() {
        calls.fetch_add(1, std::memory_order_relaxed);
        return false;
    };
    const auto t0 = std::chrono::steady_clock::now();
    const auto status = fn(condition);
    const auto elapsed_us = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - t0).count();
    return wait_observation{ status, elapsed_us, calls.load(std::memory_order_relaxed) };
}

// 900 us must not be truncated to 0 ms: the call has to wait for the timeout,
// return timeout, and consult the condition at least once (without busy-spinning).
template <typename Fn>
void check_submillisecond_timeout(Fn&& fn)
{
    const auto o = measure_wait(fn);
    CHECK(o.status == std::future_status::timeout);
    // OS timer granularity may stretch the wait (notably on Windows), so only
    // the lower bound is tight; returning early is the bug being guarded.
    CHECK(o.elapsed_us >= 500);
    CHECK(o.elapsed_us < 500000);
    CHECK(o.condition_calls >= 1);
    CHECK(o.condition_calls <= 100);
}

// 1900 us keeps its fractional millisecond: truncating to 1 ms would come back
// after about 1000 us.
template <typename Fn>
void check_fractional_millisecond_timeout(Fn&& fn)
{
    const auto o = measure_wait(fn);
    CHECK(o.status == std::future_status::timeout);
    CHECK(o.elapsed_us >= 1500);
    CHECK(o.elapsed_us < 500000);
    CHECK(o.condition_calls >= 1);
    CHECK(o.condition_calls <= 100);
}

// Fulfils its promise _delay after start(), handshaking first so the worker
// thread's startup latency is not charged to the delay. Uses a busy loop
// because sleep_for() is limited by the OS timer granularity.
class delayed_fulfiller
{
public:
    explicit delayed_fulfiller(std::chrono::microseconds _delay)
    {
        thread_ = std::thread([this, _delay] {
            ready_.store(true, std::memory_order_release);
            while (!go_.load(std::memory_order_acquire)) {}
            const auto start = std::chrono::steady_clock::time_point(
                std::chrono::steady_clock::duration(
                    start_ticks_.load(std::memory_order_acquire)));
            while (std::chrono::steady_clock::now() - start < _delay) {}
            promise_.set_value(1);
        });
        while (!ready_.load(std::memory_order_acquire)) {}
    }

    void start()
    {
        start_ticks_.store(std::chrono::steady_clock::now().time_since_epoch().count(),
                           std::memory_order_release);
        go_.store(true, std::memory_order_release);
    }

    std::future<int> future() { return promise_.get_future(); }

    ~delayed_fulfiller()
    {
        go_.store(true, std::memory_order_release);
        if (thread_.joinable())
            thread_.join();
    }

private:
    std::promise<int> promise_;
    std::atomic<bool> ready_{ false };
    std::atomic<bool> go_{ false };
    std::atomic<std::chrono::steady_clock::duration::rep> start_ticks_{ 0 };
    std::thread thread_;
};

template <typename Fn>
void check_ready_before_deadline(delayed_fulfiller& _fulfiller, Fn&& fn)
{
    _fulfiller.start();
    const auto t0 = std::chrono::steady_clock::now();
    std::atomic<int> calls{ 0 };
    auto condition = [&calls]() {
        calls.fetch_add(1, std::memory_order_relaxed);
        return false;
    };
    const auto status = fn(condition);
    const auto elapsed_us = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - t0).count();
    CHECK(status == std::future_status::ready);
    CHECK(elapsed_us < 500000);
}

} // namespace

TEST_CASE("sub-millisecond conditional waits are not truncated to zero", "[future_watcher][precision]")
{
    SECTION("future_wait_for") {
        std::promise<int> p;
        auto fut = p.get_future();
        check_submillisecond_timeout([&](auto& condition) {
            return mmupp::thrd::future_wait_for(fut, std::chrono::microseconds(900), condition);
        });
    }

    SECTION("future_wait_until") {
        std::promise<int> p;
        auto fut = p.get_future();
        check_submillisecond_timeout([&](auto& condition) {
            return mmupp::thrd::future_wait_until(
                fut, std::chrono::steady_clock::now() + std::chrono::microseconds(900), condition);
        });
    }

    SECTION("shared_future_wait_for") {
        std::promise<int> p;
        auto fut = p.get_future().share();
        check_submillisecond_timeout([&](auto& condition) {
            return mmupp::thrd::shared_future_wait_for(fut, std::chrono::microseconds(900), condition);
        });
    }

    SECTION("shared_future_wait_until") {
        std::promise<int> p;
        auto fut = p.get_future().share();
        check_submillisecond_timeout([&](auto& condition) {
            return mmupp::thrd::shared_future_wait_until(
                fut, std::chrono::steady_clock::now() + std::chrono::microseconds(900), condition);
        });
    }

    SECTION("shared_future_watcher::wait_until") {
        std::promise<int> p;
        shared_future_watcher<int> watcher;
        watcher.set_future(p.get_future().share());
        check_submillisecond_timeout([&](auto& condition) {
            return watcher.wait_until(
                std::chrono::steady_clock::now() + std::chrono::microseconds(900), condition);
        });
    }

    SECTION("shared_future_watcher::wait_for") {
        std::promise<int> p;
        shared_future_watcher<int> watcher;
        watcher.set_future(p.get_future().share());
        check_submillisecond_timeout([&](auto& condition) {
            return watcher.wait_for(std::chrono::microseconds(900), condition);
        });
    }
}

TEST_CASE("fractional-millisecond conditional waits keep the millisecond fraction", "[future_watcher][precision]")
{
    SECTION("future_wait_for") {
        std::promise<int> p;
        auto fut = p.get_future();
        check_fractional_millisecond_timeout([&](auto& condition) {
            return mmupp::thrd::future_wait_for(fut, std::chrono::microseconds(1900), condition);
        });
    }

    SECTION("future_wait_until") {
        std::promise<int> p;
        auto fut = p.get_future();
        check_fractional_millisecond_timeout([&](auto& condition) {
            return mmupp::thrd::future_wait_until(
                fut, std::chrono::steady_clock::now() + std::chrono::microseconds(1900), condition);
        });
    }

    SECTION("shared_future_wait_for") {
        std::promise<int> p;
        auto fut = p.get_future().share();
        check_fractional_millisecond_timeout([&](auto& condition) {
            return mmupp::thrd::shared_future_wait_for(fut, std::chrono::microseconds(1900), condition);
        });
    }

    SECTION("shared_future_wait_until") {
        std::promise<int> p;
        auto fut = p.get_future().share();
        check_fractional_millisecond_timeout([&](auto& condition) {
            return mmupp::thrd::shared_future_wait_until(
                fut, std::chrono::steady_clock::now() + std::chrono::microseconds(1900), condition);
        });
    }

    SECTION("shared_future_watcher::wait_until") {
        std::promise<int> p;
        shared_future_watcher<int> watcher;
        watcher.set_future(p.get_future().share());
        check_fractional_millisecond_timeout([&](auto& condition) {
            return watcher.wait_until(
                std::chrono::steady_clock::now() + std::chrono::microseconds(1900), condition);
        });
    }

    SECTION("shared_future_watcher::wait_for") {
        std::promise<int> p;
        shared_future_watcher<int> watcher;
        watcher.set_future(p.get_future().share());
        check_fractional_millisecond_timeout([&](auto& condition) {
            return watcher.wait_for(std::chrono::microseconds(1900), condition);
        });
    }
}

TEST_CASE("conditional wait is ready when the future completes just before a sub-millisecond deadline", "[future_watcher][precision]")
{
    SECTION("future_wait_for") {
        delayed_fulfiller fulfiller(std::chrono::microseconds(600));
        auto fut = fulfiller.future();
        check_ready_before_deadline(fulfiller, [&](auto& condition) {
            return mmupp::thrd::future_wait_for(fut, std::chrono::microseconds(900), condition);
        });
    }

    SECTION("future_wait_until") {
        delayed_fulfiller fulfiller(std::chrono::microseconds(600));
        auto fut = fulfiller.future();
        check_ready_before_deadline(fulfiller, [&](auto& condition) {
            return mmupp::thrd::future_wait_until(
                fut, std::chrono::steady_clock::now() + std::chrono::microseconds(900), condition);
        });
    }

    SECTION("shared_future_wait_for") {
        delayed_fulfiller fulfiller(std::chrono::microseconds(600));
        auto fut = fulfiller.future().share();
        check_ready_before_deadline(fulfiller, [&](auto& condition) {
            return mmupp::thrd::shared_future_wait_for(fut, std::chrono::microseconds(900), condition);
        });
    }

    SECTION("shared_future_wait_until") {
        delayed_fulfiller fulfiller(std::chrono::microseconds(600));
        auto fut = fulfiller.future().share();
        check_ready_before_deadline(fulfiller, [&](auto& condition) {
            return mmupp::thrd::shared_future_wait_until(
                fut, std::chrono::steady_clock::now() + std::chrono::microseconds(900), condition);
        });
    }

    SECTION("shared_future_watcher::wait_until") {
        delayed_fulfiller fulfiller(std::chrono::microseconds(600));
        shared_future_watcher<int> watcher;
        watcher.set_future(fulfiller.future().share());
        check_ready_before_deadline(fulfiller, [&](auto& condition) {
            return watcher.wait_until(
                std::chrono::steady_clock::now() + std::chrono::microseconds(900), condition);
        });
    }

    SECTION("shared_future_watcher::wait_for") {
        delayed_fulfiller fulfiller(std::chrono::microseconds(600));
        shared_future_watcher<int> watcher;
        watcher.set_future(fulfiller.future().share());
        check_ready_before_deadline(fulfiller, [&](auto& condition) {
            return watcher.wait_for(std::chrono::microseconds(900), condition);
        });
    }
}

// ---------------------------------------------------------------------------
// Deferred futures: standard status semantics (deferred / ready / timeout)
// ---------------------------------------------------------------------------

namespace {

struct status_observation
{
    std::future_status status;
    long long elapsed_us;
    int condition_calls;
};

template <typename Fn>
status_observation measure_status(Fn&& fn)
{
    std::atomic<int> calls{ 0 };
    auto condition = [&calls]() {
        calls.fetch_add(1, std::memory_order_relaxed);
        return false;
    };
    const auto t0 = std::chrono::steady_clock::now();
    const auto status = fn(condition);
    const auto elapsed_us = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - t0).count();
    return status_observation{ status, elapsed_us, calls.load(std::memory_order_relaxed) };
}

// A deferred future must be reported as deferred immediately: no busy loop and
// no condition polling for the whole timeout (100 ms in these tests).
template <typename Fn>
void check_deferred_status_immediate(Fn&& fn)
{
    const auto o = measure_status(fn);
    CHECK(o.status == std::future_status::deferred);
    CHECK(o.elapsed_us < 50000);
    CHECK(o.condition_calls == 0);
}

} // namespace

TEST_CASE("deferred future status is returned immediately without polling", "[future_watcher][deferred]")
{
    SECTION("future_wait_for") {
        std::atomic<bool> executed{ false };
        auto fut = std::async(std::launch::deferred, [&executed] {
            executed.store(true, std::memory_order_relaxed);
            return 42;
        });
        check_deferred_status_immediate([&](auto& condition) {
            return mmupp::thrd::future_wait_for(fut, std::chrono::milliseconds(100), condition);
        });
        // Waiting must not start the deferred task; get() does, per the standard.
        CHECK_FALSE(executed.load(std::memory_order_relaxed));
        CHECK(fut.get() == 42);
        CHECK(executed.load(std::memory_order_relaxed));
    }

    SECTION("future_wait_until") {
        auto fut = std::async(std::launch::deferred, [] { return 42; });
        check_deferred_status_immediate([&](auto& condition) {
            return mmupp::thrd::future_wait_until(
                fut, std::chrono::steady_clock::now() + std::chrono::milliseconds(100), condition);
        });
        CHECK(fut.get() == 42);
    }

    SECTION("shared_future_wait_for") {
        auto fut = std::async(std::launch::deferred, [] { return 42; }).share();
        check_deferred_status_immediate([&](auto& condition) {
            return mmupp::thrd::shared_future_wait_for(fut, std::chrono::milliseconds(100), condition);
        });
        CHECK(fut.get() == 42);
    }

    SECTION("shared_future_wait_until") {
        auto fut = std::async(std::launch::deferred, [] { return 42; }).share();
        check_deferred_status_immediate([&](auto& condition) {
            return mmupp::thrd::shared_future_wait_until(
                fut, std::chrono::steady_clock::now() + std::chrono::milliseconds(100), condition);
        });
        CHECK(fut.get() == 42);
    }

    SECTION("shared_future_watcher::wait_for") {
        auto fut = std::async(std::launch::deferred, [] { return 42; }).share();
        shared_future_watcher<int> watcher;
        watcher.set_future(fut);
        check_deferred_status_immediate([&](auto& condition) {
            return watcher.wait_for(std::chrono::milliseconds(100), condition);
        });
        CHECK(fut.get() == 42);
    }

    SECTION("shared_future_watcher::wait_until") {
        auto fut = std::async(std::launch::deferred, [] { return 42; }).share();
        shared_future_watcher<int> watcher;
        watcher.set_future(fut);
        check_deferred_status_immediate([&](auto& condition) {
            return watcher.wait_until(
                std::chrono::steady_clock::now() + std::chrono::milliseconds(100), condition);
        });
        CHECK(fut.get() == 42);
    }
}

TEST_CASE("conditional wait keeps ready and timeout statuses", "[future_watcher][deferred]")
{
    SECTION("future_wait_for ready") {
        std::promise<int> p;
        auto fut = p.get_future();
        p.set_value(5);
        const auto o = measure_status([&](auto& condition) {
            return mmupp::thrd::future_wait_for(fut, std::chrono::milliseconds(500), condition);
        });
        CHECK(o.status == std::future_status::ready);
        CHECK(o.condition_calls == 0);
        CHECK(o.elapsed_us < 50000);
    }

    SECTION("future_wait_for timeout") {
        std::promise<int> p;
        auto fut = p.get_future();
        const auto o = measure_status([&](auto& condition) {
            return mmupp::thrd::future_wait_for(fut, std::chrono::milliseconds(50), condition);
        });
        CHECK(o.status == std::future_status::timeout);
        CHECK(o.condition_calls >= 1);
        CHECK(o.condition_calls <= 100);
        CHECK(o.elapsed_us >= 25000);
        CHECK(o.elapsed_us < 500000);
    }

    SECTION("shared_future_wait_until ready") {
        std::promise<int> p;
        auto fut = p.get_future().share();
        p.set_value(5);
        const auto o = measure_status([&](auto& condition) {
            return mmupp::thrd::shared_future_wait_until(
                fut, std::chrono::steady_clock::now() + std::chrono::milliseconds(500), condition);
        });
        CHECK(o.status == std::future_status::ready);
        CHECK(o.condition_calls == 0);
        CHECK(o.elapsed_us < 50000);
    }

    SECTION("shared_future_wait_until timeout") {
        std::promise<int> p;
        auto fut = p.get_future().share();
        const auto o = measure_status([&](auto& condition) {
            return mmupp::thrd::shared_future_wait_until(
                fut, std::chrono::steady_clock::now() + std::chrono::milliseconds(50), condition);
        });
        CHECK(o.status == std::future_status::timeout);
        CHECK(o.condition_calls >= 1);
        CHECK(o.condition_calls <= 100);
        CHECK(o.elapsed_us >= 25000);
        CHECK(o.elapsed_us < 500000);
    }

    SECTION("shared_future_watcher::wait_for ready") {
        std::promise<int> p;
        auto fut = p.get_future().share();
        p.set_value(5);
        shared_future_watcher<int> watcher;
        watcher.set_future(fut);
        const auto o = measure_status([&](auto& condition) {
            return watcher.wait_for(std::chrono::milliseconds(500), condition);
        });
        CHECK(o.status == std::future_status::ready);
        CHECK(o.condition_calls == 0);
        CHECK(o.elapsed_us < 50000);
    }

    SECTION("shared_future_watcher::wait_for timeout") {
        std::promise<int> p;
        auto fut = p.get_future().share();
        shared_future_watcher<int> watcher;
        watcher.set_future(fut);
        const auto o = measure_status([&](auto& condition) {
            return watcher.wait_for(std::chrono::milliseconds(50), condition);
        });
        CHECK(o.status == std::future_status::timeout);
        CHECK(o.condition_calls >= 1);
        CHECK(o.condition_calls <= 100);
        CHECK(o.elapsed_us >= 25000);
        CHECK(o.elapsed_us < 500000);
    }
}
