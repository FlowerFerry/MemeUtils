
#ifndef MMUTILSPP_THRD_DISPATCHER_HPP_INCLUDED
#define MMUTILSPP_THRD_DISPATCHER_HPP_INCLUDED

#include <thread>
#include <functional>
#include <type_traits>
#include <condition_variable>
#include <cstddef>
#include <memory>

#include <concurrentqueue.h>

namespace mmupp {
namespace thrd  {

template <typename _Ty>
struct dispatcher
{
public:
    using callback_t    = std::function<void(_Ty&&)>;
    using concurrency_t = size_t;

    dispatcher(concurrency_t _thrd_count, const callback_t& _callback)
        : workers_running_(false)
        , waiters_(0)
        , paused_(false)
        , threads_count_(determine_thread_count(_thrd_count))
        , tasks_running_(0)
        , pending_tasks_(0)
        , callback_(_callback)
    {
        threads_ = std::make_unique<std::thread[]>(threads_count_);
        create_threads();
    }

    ~dispatcher()
    {
        wait_for_tasks ();
        destroy_threads();
    }

    // Enqueue a task and report whether the queue accepted it.  Returns false
    // when queue_.enqueue() fails (e.g. allocation failure inside
    // ConcurrentQueue); a failed attempt is not counted as pending, so
    // wait_for_tasks() and the destructor are not blocked by it.
    inline bool try_submit(const _Ty& item)
    {
        bool queued = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            queued = queue_.enqueue(item);
            if (queued)
                ++pending_tasks_;
        }
        if (queued)
            task_avail_cv_.notify_one();
        return queued;
    }

    inline bool try_submit(_Ty&& item)
    {
        bool queued = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            queued = queue_.enqueue(std::forward<_Ty>(item));
            if (queued)
                ++pending_tasks_;
        }
        if (queued)
            task_avail_cv_.notify_one();
        return queued;
    }

    // Legacy interface kept for convenience: if the queue rejects the task, it
    // is dropped silently (no exception, no pending task recorded).  Callers
    // that need to detect the failure must use try_submit().
    inline void submit(const _Ty& item)
    {
        (void)try_submit(item);
    }

    inline void submit(_Ty&& item)
    {
        (void)try_submit(std::forward<_Ty>(item));
    }

    inline void reset(concurrency_t _thread_count = 0)
    {
        std::unique_lock locker(mutex_);
        bool was_paused = paused_;
        paused_ = true;
        locker.unlock();
        wait_for_tasks();
        destroy_threads();
        threads_count_ = determine_thread_count(_thread_count);
        threads_ = std::make_unique<std::thread[]>(threads_count_);
        
        {
            std::lock_guard<std::mutex> lock(mutex_);
            paused_ = was_paused;
        }
        create_threads();
    }

    inline void wait_for_tasks()
    {
        std::unique_lock locker(mutex_);
        ++waiters_;
        task_done_cv_.wait(locker, [this] { return task_done_locked(); });
        --waiters_;
    }

    inline static concurrency_t determine_thread_count(concurrency_t _thread_count)
    {        
        if (_thread_count > 0)
            return _thread_count;
        else
        {
            if (std::thread::hardware_concurrency() > 0)
                return std::thread::hardware_concurrency();
            else
                return 1;
        }
    }
private:

    inline void create_threads()
    {
        std::unique_lock locker(mutex_);
        workers_running_ = true;
        locker.unlock();
        for (size_t i = 0; i < threads_count_; ++i) {
            threads_[i] = std::thread([this] { worker(); });
        }
    }

    inline void destroy_threads()
    {
        std::unique_lock locker(mutex_);
        workers_running_ = false;
        locker.unlock();
        task_avail_cv_.notify_all();
        for (size_t i = 0; i < threads_count_; ++i) {
            threads_[i].join();
        }
    }

    inline void worker()
    {
        _Ty item;
        while (true) {
            std::unique_lock locker(mutex_);
            task_avail_cv_.wait(locker, [this] {
                return !workers_running_ || (!paused_ && pending_tasks_ > tasks_running_);
            });
            if (!workers_running_) {
                break;
            }
            if (paused_) {
                continue;
            }
            if (!queue_.try_dequeue(item)) {
                // Unreachable while pending_tasks_ - tasks_running_ tracks the
                // queue exactly; keep the worker alive if it ever happens.
                continue;
            }
            ++tasks_running_;
            locker.unlock();

            try {
                callback_(std::move(item));
            }
            catch (...) {
            }

            locker.lock();
            --tasks_running_;
            --pending_tasks_;
            if (waiters_ > 0 && task_done_locked())
                task_done_cv_.notify_all();
        }
    }

    // Caller must hold mutex_.  While paused (reset in progress) only tasks
    // already executing are waited for; otherwise wait until every submitted
    // task has completed.
    inline bool task_done_locked() const
    {
        return paused_ ? tasks_running_ == 0 : pending_tasks_ == 0;
    }

    std::condition_variable task_avail_cv_;
    std::condition_variable task_done_cv_;

    std::mutex mutex_;
    bool workers_running_;
    size_t waiters_;
    bool paused_;
    concurrency_t threads_count_;
    std::unique_ptr<std::thread[]> threads_;

    size_t tasks_running_;
    size_t pending_tasks_;
    callback_t callback_;
    moodycamel::ConcurrentQueue<_Ty> queue_;
};

}
}

#endif // !MMUTILSPP_THRD_DISPATCHER_HPP_INCLUDED
