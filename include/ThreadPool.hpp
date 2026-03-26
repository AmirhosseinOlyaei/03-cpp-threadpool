#pragma once

#include "WorkStealingDeque.hpp"

#include <atomic>
#include <concepts>
#include <condition_variable>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <span>
#include <thread>
#include <vector>

namespace tp {

class ThreadPool {
public:
    using Task = std::function<void()>;

    explicit ThreadPool(std::size_t num_threads = std::thread::hardware_concurrency())
        : stop_(false), active_tasks_(0)
    {
        const std::size_t n = num_threads == 0 ? 1 : num_threads;
        queues_.resize(n);
        for (std::size_t i = 0; i < n; ++i)
            queues_[i] = std::make_unique<WorkStealingDeque<Task>>();

        workers_.reserve(n);
        for (std::size_t i = 0; i < n; ++i)
            workers_.emplace_back([this, i] { worker_loop(i); });
    }

    ~ThreadPool() {
        {
            std::unique_lock lock(mutex_);
            stop_.store(true, std::memory_order_release);
        }
        cv_.notify_all();
        for (auto& w : workers_) w.join();
    }

    ThreadPool(const ThreadPool&)            = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    template <typename F, typename... Args>
        requires std::invocable<F, Args...>
    auto submit(F&& f, Args&&... args)
        -> std::future<std::invoke_result_t<F, Args...>>
    {
        using R = std::invoke_result_t<F, Args...>;

        auto promise = std::make_shared<std::promise<R>>();
        auto future  = promise->get_future();

        auto task = [p = promise, fn = std::forward<F>(f),
                     ...a = std::forward<Args>(args)]() mutable {
            try {
                if constexpr (std::is_void_v<R>) {
                    std::invoke(fn, a...);
                    p->set_value();
                } else {
                    p->set_value(std::invoke(fn, a...));
                }
            } catch (...) {
                p->set_exception(std::current_exception());
            }
        };

        active_tasks_.fetch_add(1, std::memory_order_relaxed);

        const std::size_t idx = next_queue_.fetch_add(1, std::memory_order_relaxed)
                                % queues_.size();
        {
            std::unique_lock lock(mutex_);
            queues_[idx]->push(std::move(task));
        }
        cv_.notify_one();
        return future;
    }

    void wait_all() {
        std::unique_lock lock(wait_mutex_);
        wait_cv_.wait(lock, [this] {
            return active_tasks_.load(std::memory_order_acquire) == 0;
        });
    }

    [[nodiscard]] std::size_t thread_count()  const noexcept { return workers_.size(); }
    [[nodiscard]] std::size_t pending_tasks() const noexcept {
        std::size_t total = 0;
        for (auto& q : queues_) total += q->size();
        return total;
    }

private:
    void worker_loop(std::size_t id) {
        thread_local std::mt19937 rng{ std::random_device{}() };

        while (true) {
            if (auto task = try_pop_or_steal(id); task) {
                (*task)();
                if (active_tasks_.fetch_sub(1, std::memory_order_acq_rel) == 1)
                    wait_cv_.notify_all();
                continue;
            }

            std::unique_lock lock(mutex_);
            cv_.wait(lock, [this, id] {
                return stop_.load(std::memory_order_acquire) || !queues_[id]->empty() || has_stealable_work(id);
            });

            if (stop_.load(std::memory_order_acquire) && all_queues_empty())
                return;
        }
    }

    std::optional<Task> try_pop_or_steal(std::size_t id) {
        if (auto t = queues_[id]->pop(); t)
            return t;

        for (std::size_t attempt = 0; attempt < queues_.size() * 2; ++attempt) {
            const std::size_t victim = attempt % queues_.size();
            if (victim == id) continue;
            if (auto t = queues_[victim]->steal(); t)
                return t;
        }
        return std::nullopt;
    }

    bool has_stealable_work(std::size_t id) const noexcept {
        for (std::size_t i = 0; i < queues_.size(); ++i)
            if (i != id && !queues_[i]->empty()) return true;
        return false;
    }

    bool all_queues_empty() const noexcept {
        for (auto& q : queues_) if (!q->empty()) return false;
        return true;
    }

    std::atomic<bool>                                   stop_;
    std::atomic<std::size_t>                            active_tasks_{ 0 };
    std::atomic<std::size_t>                            next_queue_{ 0 };

    std::vector<std::unique_ptr<WorkStealingDeque<Task>>> queues_;
    std::vector<std::thread>                              workers_;

    std::mutex              mutex_;
    std::condition_variable cv_;
    std::mutex              wait_mutex_;
    std::condition_variable wait_cv_;
};

} // namespace tp
