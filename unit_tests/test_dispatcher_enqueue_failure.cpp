#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>

#include <mmutilspp/thrd/dispatcher.hpp>

namespace {

// Item type used only by the enqueue-failure tests below.
struct mock_item
{
    int value = 0;
};

} // namespace

//-----------------------------------------------------------------------------
// Test double for the queue owned by dispatcher<mock_item>.
//
// dispatcher holds "moodycamel::ConcurrentQueue<_Ty> queue_;" (default traits),
// so a full specialization of that class template for the test-only item type
// replaces the dependency in this translation unit.  enqueue() can then be made
// to return false deterministically - the failure mode the real queue allows
// when an allocation fails - without touching production code or relying on a
// real out-of-memory condition.
//-----------------------------------------------------------------------------
namespace moodycamel {

template <>
class ConcurrentQueue<mock_item, ConcurrentQueueDefaultTraits>
{
public:
    // Make the next _count enqueue() calls return false (fail without storing).
    static void inject_enqueue_failures(int _count)
    {
        pending_failures().store(_count, std::memory_order_release);
    }

    bool enqueue(const mock_item& _item)
    {
        if (consume_failure())
            return false;
        std::lock_guard<std::mutex> lock(mutex_);
        items_.push_back(_item);
        return true;
    }

    bool enqueue(mock_item&& _item)
    {
        if (consume_failure())
            return false;
        std::lock_guard<std::mutex> lock(mutex_);
        items_.push_back(_item);
        return true;
    }

    bool try_dequeue(mock_item& _item)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (items_.empty())
            return false;
        _item = items_.front();
        items_.pop_front();
        return true;
    }

private:
    static std::atomic<int>& pending_failures()
    {
        static std::atomic<int> count{ 0 };
        return count;
    }

    static bool consume_failure()
    {
        std::atomic<int>& failures = pending_failures();
        int remaining = failures.load(std::memory_order_acquire);
        while (remaining > 0)
        {
            if (failures.compare_exchange_weak(remaining, remaining - 1,
                                               std::memory_order_acq_rel,
                                               std::memory_order_acquire))
                return true;
        }
        return false;
    }

    std::mutex mutex_;
    std::deque<mock_item> items_;
};

} // namespace moodycamel

namespace {

using mmupp::thrd::dispatcher;
using mock_queue_t = moodycamel::ConcurrentQueue<mock_item>;

// Calls wait_for_tasks() on a helper thread and reports whether it returned
// within the timeout.  On timeout the helper thread is detached and the caller
// must leak the dispatcher, because ~dispatcher() calls wait_for_tasks() too
// and would block forever as well.
class wait_for_tasks_probe
{
public:
    explicit wait_for_tasks_probe(dispatcher<mock_item>& _dispatcher)
        : returned_(std::make_shared<std::atomic<bool>>(false))
        , waiter_([this, &_dispatcher] {
            _dispatcher.wait_for_tasks();
            returned_->store(true, std::memory_order_release);
        })
    {
    }

    bool wait_until(std::chrono::milliseconds _timeout)
    {
        const auto deadline = std::chrono::steady_clock::now() + _timeout;
        while (!returned_->load(std::memory_order_acquire)
               && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        return returned_->load(std::memory_order_acquire);
    }

    ~wait_for_tasks_probe()
    {
        if (returned_->load(std::memory_order_acquire))
            waiter_.join();
        else
            waiter_.detach();
    }

private:
    std::shared_ptr<std::atomic<bool>> returned_;
    std::thread waiter_;
};

} // namespace

//-----------------------------------------------------------------------------
// Tests: a failed enqueue() must not be accounted as a pending task.
//
// dispatcher::submit() ignores the bool returned by queue_.enqueue() and still
// increments pending_tasks_.  That leaves wait_for_tasks() blocked forever (and
// a worker spinning on the non-empty pending count), so these tests are the
// regression spec for that failure path.
//-----------------------------------------------------------------------------

TEST_CASE("dispatcher rvalue submit with failed enqueue leaves no pending task", "[dispatcher][enqueue_failure]")
{
    std::atomic<int> executed{ 0 };
    // Heap-allocated on purpose: if the bug reproduces, destroying the
    // dispatcher would hang inside wait_for_tasks(), so the failing path leaks
    // it instead of hanging the whole test run.
    auto* d = new dispatcher<mock_item>(1, [&](mock_item&&) {
        executed.fetch_add(1, std::memory_order_relaxed);
    });

    mock_queue_t::inject_enqueue_failures(1);
    d->submit(mock_item{ 42 });          // enqueue() returns false, task never queued

    wait_for_tasks_probe probe(*d);
    const bool returned = probe.wait_until(std::chrono::milliseconds(1000));

    CHECK(executed.load(std::memory_order_relaxed) == 0);
    CHECK(returned);

    if (returned)
    {
        // A later, successful submit must still be processed after the failure.
        d->submit(mock_item{ 43 });
        d->wait_for_tasks();
        CHECK(executed.load(std::memory_order_relaxed) == 1);
        delete d;
    }
    // else: deliberately leak d - destroying it now would block forever.
}

TEST_CASE("dispatcher const& submit with failed enqueue leaves no pending task", "[dispatcher][enqueue_failure]")
{
    std::atomic<int> executed{ 0 };
    auto* d = new dispatcher<mock_item>(1, [&](mock_item&&) {
        executed.fetch_add(1, std::memory_order_relaxed);
    });

    mock_queue_t::inject_enqueue_failures(1);
    const mock_item item{ 42 };
    d->submit(item);                     // const& overload; enqueue() returns false

    wait_for_tasks_probe probe(*d);
    const bool returned = probe.wait_until(std::chrono::milliseconds(1000));

    CHECK(executed.load(std::memory_order_relaxed) == 0);
    CHECK(returned);

    if (returned)
    {
        d->submit(mock_item{ 43 });
        d->wait_for_tasks();
        CHECK(executed.load(std::memory_order_relaxed) == 1);
        delete d;
    }
    // else: deliberately leak d - destroying it now would block forever.
}

TEST_CASE("dispatcher try_submit reports enqueue failure without counting the task", "[dispatcher][enqueue_failure][try_submit]")
{
    std::atomic<int> executed{ 0 };
    auto* d = new dispatcher<mock_item>(1, [&](mock_item&&) {
        executed.fetch_add(1, std::memory_order_relaxed);
    });

    mock_queue_t::inject_enqueue_failures(1);
    CHECK(d->try_submit(mock_item{ 42 }) == false);
    CHECK(executed.load(std::memory_order_relaxed) == 0);

    wait_for_tasks_probe probe(*d);
    const bool returned = probe.wait_until(std::chrono::milliseconds(1000));
    CHECK(returned);

    if (returned)
    {
        CHECK(d->try_submit(mock_item{ 43 }) == true);

        const mock_item lvalue_item{ 44 };
        mock_queue_t::inject_enqueue_failures(1);
        CHECK(d->try_submit(lvalue_item) == false);
        CHECK(d->try_submit(lvalue_item) == true);

        d->wait_for_tasks();
        CHECK(executed.load(std::memory_order_relaxed) == 2);
        delete d;
    }
    // else: deliberately leak d - destroying it now would block forever.
}
