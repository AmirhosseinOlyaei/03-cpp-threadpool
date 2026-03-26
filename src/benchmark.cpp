#include "ThreadPool.hpp"

#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <vector>

struct Result {
    std::size_t threads;
    double      tasks_per_sec;
    double      wall_ms;
    double      speedup;
};

static void do_work(int n) {
    volatile double x = 0;
    for (int i = 0; i < n; ++i)
        x += std::sqrt(static_cast<double>(i));
    (void)x;
}

static Result bench(std::size_t num_threads, int num_tasks, int work_units) {
    tp::ThreadPool pool(num_threads);

    auto t0 = std::chrono::steady_clock::now();
    std::vector<std::future<void>> futures;
    futures.reserve(num_tasks);
    for (int i = 0; i < num_tasks; ++i)
        futures.push_back(pool.submit(do_work, work_units));
    for (auto& f : futures) f.get();
    auto t1 = std::chrono::steady_clock::now();

    double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    return { num_threads, num_tasks / (ms / 1000.0), ms, 0.0 };
}

int main() {
    constexpr int TASKS      = 2048;
    constexpr int WORK_UNITS = 50'000;

    std::cout << "Work-stealing ThreadPool benchmark\n"
              << "Tasks: " << TASKS << "  Work units/task: " << WORK_UNITS << "\n"
              << std::string(58, '-') << "\n"
              << std::setw(10) << "Threads"
              << std::setw(16) << "Wall time (ms)"
              << std::setw(20) << "Tasks/sec"
              << std::setw(10) << "Speedup"
              << "\n" << std::string(58, '-') << "\n";

    std::vector<Result> results;
    std::size_t hw = std::thread::hardware_concurrency();
    std::vector<std::size_t> thread_counts{ 1, 2, 4 };
    if (hw > 4)  thread_counts.push_back(hw / 2);
    if (hw >= 1) thread_counts.push_back(hw);

    for (auto n : thread_counts) {
        auto r = bench(n, TASKS, WORK_UNITS);
        results.push_back(r);
    }

    double base_ms = results[0].wall_ms;
    for (auto& r : results) {
        r.speedup = base_ms / r.wall_ms;
        std::cout << std::setw(10) << r.threads
                  << std::setw(16) << std::fixed << std::setprecision(1) << r.wall_ms
                  << std::setw(20) << std::fixed << std::setprecision(0) << r.tasks_per_sec
                  << std::setw(10) << std::fixed << std::setprecision(2) << r.speedup << "x"
                  << "\n";
    }
    std::cout << std::string(58, '-') << "\n";
    return 0;
}
