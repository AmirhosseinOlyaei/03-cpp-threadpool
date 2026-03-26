# C++ Work-Stealing Thread Pool

**Feature:** Production-grade, header-only work-stealing thread pool with futures, exception propagation, `wait_all()`, and a throughput benchmark.

## Stack

- C++20 (`std::concepts`, `std::invocable`, `std::invoke_result_t`, `std::atomic`, structured bindings)
- CMake 3.25+, `-O3 -march=native` in Release; `-fsanitize=thread,address` in Debug
- Zero external dependencies — stdlib only

## Architecture

```
include/
  WorkStealingDeque.hpp   ← Chase-Lev lock-free double-ended queue
                             • Owner: push()/pop() from bottom (LIFO)
                             • Thieves: steal() from top (FIFO)
                             • Dynamic resizing via doubling CircularArray
                             • Correct memory ordering: acquire/release/seq_cst

  ThreadPool.hpp          ← N-worker thread pool
                             • submit<F>(f, args...) → std::future<R>
                             • Each worker has its own WorkStealingDeque
                             • Round-robin task dispatch → local queue
                             • Thieves scan all other queues when idle
                             • wait_all() blocks until active_tasks_ == 0
                             • Cooperative shutdown via stop_ flag + cv

src/
  main.cpp                ← 5 demos: parallel map, reduction, CPU-bound speedup,
                             exception propagation, fire-and-forget batch
  benchmark.cpp           ← Scalability table: 1/2/4/N/HW threads × 2048 tasks
```

## Build

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j

./build/threadpool_demo
./build/benchmark
```

## Debug build (with ThreadSanitizer + AddressSanitizer)

```bash
cmake -B build-dbg -DCMAKE_BUILD_TYPE=Debug
cmake --build build-dbg -j
./build-dbg/threadpool_demo
```

## Key design decisions

- **Chase-Lev deque** — O(1) amortised push/pop/steal; work-stealing avoids centralised lock contention
- **Per-thread queues** — eliminates false sharing between workers
- **`std::concepts`** — `submit()` constrained on `std::invocable<F, Args...>` for readable errors
- **Exception safety** — exceptions are captured via `std::promise::set_exception` and re-thrown on `future::get()`
- **`wait_all()`** — uses a `condition_variable` on `active_tasks_` counter, never spins
