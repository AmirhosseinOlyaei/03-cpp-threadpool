#pragma once

#include <atomic>
#include <memory>
#include <optional>
#include <vector>

namespace tp {

/**
 * Chase-Lev work-stealing double-ended queue.
 * - Owner thread pushes/pops from the BOTTOM (LIFO).
 * - Thief threads steal from the TOP (FIFO).
 * Lock-free; uses relaxed/acquire/release/seq_cst atomics.
 */
template <typename T>
class WorkStealingDeque {
public:
    explicit WorkStealingDeque(std::size_t initial_capacity = 256)
        : top_(0), bottom_(0)
    {
        std::size_t cap = 1;
        while (cap < initial_capacity) cap <<= 1;
        array_.store(new CircularArray(cap), std::memory_order_relaxed);
    }

    ~WorkStealingDeque() {
        delete array_.load(std::memory_order_relaxed);
    }

    WorkStealingDeque(const WorkStealingDeque&)            = delete;
    WorkStealingDeque& operator=(const WorkStealingDeque&) = delete;

    void push(T item) {
        auto  b   = bottom_.load(std::memory_order_relaxed);
        auto  t   = top_.load(std::memory_order_acquire);
        auto* arr = array_.load(std::memory_order_relaxed);

        if (static_cast<std::ptrdiff_t>(b - t) >= static_cast<std::ptrdiff_t>(arr->capacity() - 1)) {
            arr = grow(arr, b, t);
            array_.store(arr, std::memory_order_relaxed);
            old_arrays_.push_back(arr);
        }

        arr->store(b, std::move(item));
        std::atomic_thread_fence(std::memory_order_release);
        bottom_.store(b + 1, std::memory_order_relaxed);
    }

    std::optional<T> pop() {
        auto b = bottom_.load(std::memory_order_relaxed) - 1;
        auto* arr = array_.load(std::memory_order_relaxed);
        bottom_.store(b, std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_seq_cst);
        auto t = top_.load(std::memory_order_relaxed);

        if (static_cast<std::ptrdiff_t>(t) <= static_cast<std::ptrdiff_t>(b)) {
            if (t == b) {
                std::size_t expected = t;
                if (!top_.compare_exchange_strong(expected, t + 1,
                        std::memory_order_seq_cst, std::memory_order_relaxed)) {
                    bottom_.store(b + 1, std::memory_order_relaxed);
                    return std::nullopt;
                }
                bottom_.store(b + 1, std::memory_order_relaxed);
            }
            return arr->load(b);
        }

        bottom_.store(b + 1, std::memory_order_relaxed);
        return std::nullopt;
    }

    std::optional<T> steal() {
        auto t = top_.load(std::memory_order_acquire);
        std::atomic_thread_fence(std::memory_order_seq_cst);
        auto b = bottom_.load(std::memory_order_acquire);

        if (static_cast<std::ptrdiff_t>(t) >= static_cast<std::ptrdiff_t>(b))
            return std::nullopt;

        auto* arr = array_.load(std::memory_order_consume);
        T item = arr->load(t);

        if (!top_.compare_exchange_strong(t, t + 1,
                std::memory_order_seq_cst, std::memory_order_relaxed))
            return std::nullopt;

        return item;
    }

    [[nodiscard]] std::size_t size() const noexcept {
        auto b = bottom_.load(std::memory_order_relaxed);
        auto t = top_.load(std::memory_order_relaxed);
        return b >= t ? static_cast<std::size_t>(b - t) : 0;
    }

    [[nodiscard]] bool empty() const noexcept { return size() == 0; }

private:
    struct CircularArray {
        explicit CircularArray(std::size_t cap)
            : mask_(cap - 1), data_(std::make_unique<T[]>(cap)) {}

        [[nodiscard]] std::size_t capacity() const noexcept { return mask_ + 1; }

        void store(std::size_t idx, T val) noexcept {
            data_[idx & mask_] = std::move(val);
        }
        T load(std::size_t idx) const noexcept {
            return data_[idx & mask_];
        }

        std::size_t           mask_;
        std::unique_ptr<T[]>  data_;
    };

    CircularArray* grow(CircularArray* old, std::size_t b, std::size_t t) {
        auto* next = new CircularArray(old->capacity() * 2);
        for (std::size_t i = t; i < b; ++i)
            next->store(i, old->load(i));
        return next;
    }

    std::atomic<std::size_t>    top_;
    std::atomic<std::size_t>    bottom_;
    std::atomic<CircularArray*> array_;
    std::vector<CircularArray*> old_arrays_;
};

} // namespace tp
