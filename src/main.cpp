#include "ThreadPool.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <numeric>
#include <vector>

static double cpu_bound(int n) {
    double result = 0.0;
    for (int i = 1; i <= n; ++i)
        result += std::sqrt(static_cast<double>(i)) * std::sin(static_cast<double>(i));
    return result;
}

int main() {
    const std::size_t hw = std::thread::hardware_concurrency();
    std::cout << "Hardware concurrency: " << hw << " threads\n\n";

    tp::ThreadPool pool(hw);
    std::cout << "ThreadPool created with " << pool.thread_count() << " workers.\n\n";

    // -------------------------------------------------------------------
    // Demo 1: Parallel map — square each element
    // -------------------------------------------------------------------
    {
        constexpr int N = 20;
        std::vector<std::future<long long>> futures;
        futures.reserve(N);

        for (int i = 1; i <= N; ++i)
            futures.push_back(pool.submit([i] { return static_cast<long long>(i) * i; }));

        std::cout << "=== Demo 1: Parallel map (x²) ===\n";
        for (int i = 0; i < N; ++i)
            std::cout << "  " << (i + 1) << "² = " << futures[i].get() << "\n";
        std::cout << "\n";
    }

    // -------------------------------------------------------------------
    // Demo 2: Divide-and-conquer prefix sum (parallel reduction)
    // -------------------------------------------------------------------
    {
        constexpr int N = 1'000'000;
        std::vector<int> data(N);
        std::iota(data.begin(), data.end(), 1);

        const std::size_t chunk = N / hw;
        std::vector<std::future<long long>> chunk_futures;

        for (std::size_t t = 0; t < hw; ++t) {
            std::size_t lo = t * chunk;
            std::size_t hi = (t + 1 == hw) ? N : lo + chunk;
            chunk_futures.push_back(pool.submit([lo, hi, &data]() -> long long {
                return std::accumulate(data.begin() + lo, data.begin() + hi, 0LL);
            }));
        }

        long long total = 0;
        for (auto& f : chunk_futures) total += f.get();

        long long expected = static_cast<long long>(N) * (N + 1) / 2;
        std::cout << "=== Demo 2: Parallel reduction (sum 1.." << N << ") ===\n"
                  << "  Result:   " << total   << "\n"
                  << "  Expected: " << expected << "\n"
                  << "  Correct:  " << (total == expected ? "YES" : "NO") << "\n\n";
    }

    // -------------------------------------------------------------------
    // Demo 3: CPU-bound tasks + wall-clock comparison
    // -------------------------------------------------------------------
    {
        constexpr int TASKS = 64;
        constexpr int WORK  = 200'000;

        auto run = [&](bool parallel) -> double {
            auto t0 = std::chrono::steady_clock::now();
            if (parallel) {
                std::vector<std::future<double>> futs;
                futs.reserve(TASKS);
                for (int i = 0; i < TASKS; ++i)
                    futs.push_back(pool.submit(cpu_bound, WORK));
                double sum = 0;
                for (auto& f : futs) sum += f.get();
                (void)sum;
            } else {
                double sum = 0;
                for (int i = 0; i < TASKS; ++i) sum += cpu_bound(WORK);
                (void)sum;
            }
            auto t1 = std::chrono::steady_clock::now();
            return std::chrono::duration<double, std::milli>(t1 - t0).count();
        };

        double seq_ms  = run(false);
        double par_ms  = run(true);
        double speedup = seq_ms / par_ms;

        std::cout << "=== Demo 3: CPU-bound throughput (" << TASKS << " tasks) ===\n"
                  << "  Sequential: " << seq_ms  << " ms\n"
                  << "  Parallel:   " << par_ms  << " ms\n"
                  << "  Speedup:    " << speedup << "x\n\n";
    }

    // -------------------------------------------------------------------
    // Demo 4: Exception propagation through futures
    // -------------------------------------------------------------------
    {
        auto bad_future = pool.submit([]() -> int {
            throw std::runtime_error("intentional error in worker thread");
            return 0;
        });

        std::cout << "=== Demo 4: Exception propagation ===\n";
        try {
            bad_future.get();
        } catch (const std::exception& e) {
            std::cout << "  Caught exception: \"" << e.what() << "\"\n\n";
        }
    }

    // -------------------------------------------------------------------
    // Demo 5: wait_all() — fire-and-forget batch then synchronise
    // -------------------------------------------------------------------
    {
        std::atomic<int> counter{ 0 };
        for (int i = 0; i < 1000; ++i)
            pool.submit([&counter] { counter.fetch_add(1, std::memory_order_relaxed); });

        pool.wait_all();
        std::cout << "=== Demo 5: wait_all() ===\n"
                  << "  1000 fire-and-forget tasks completed, counter = " << counter.load() << "\n\n";
    }

    std::cout << "All demos complete.\n";
    return 0;
}
