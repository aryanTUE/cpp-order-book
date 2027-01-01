# High-Performance C++ Order Book

A single-threaded C++20 price-level order book with three interchangeable implementations: `std::map`, a sorted vector, and a TLX B+ tree. All three share the same interface and are verified by 33 contract tests.

At 10,000 levels per side, the sorted vector handled mixed updates near the best bid and ask in **33.5 ns/op**. When the same mix was spread across the full book, the vector took **4.58 µs/op** and both trees stayed near **100 ns/op**. These figures are medians of ten repetition averages from synthetic, in-memory benchmarks.

The [live Binance Spot demo](demo/README.md) shows snapshot synchronization and recovery from missed updates or disconnects.

## Introduction

An order book shows the quantities available to buy and sell at each price. This project implements a single-threaded, price-level book for Binance depth data. Each bid or ask level stores the total quantity at one price. Bids are ordered from highest to lowest price, and asks from lowest to highest.

The three implementations follow the same [C++20 contract](planning/contracts.md) and run through the same tests and benchmarks. The contract supports:

- **Load a snapshot** to replace both sides with the supplied levels.
- **Apply an update** to set the absolute quantity at one price. A positive quantity inserts or replaces a level, and zero removes it.
- **Query a side** for its best price and quantity, its level count, the quantity at a given price, or its top N levels in a caller-provided buffer.

The core benchmarks start with decoded snapshots and updates.

- **`MapBook`** uses `std::map` as a straightforward ordered baseline.
- **`FlatBook`** uses a sorted vector per side to test whether contiguous storage and placing the best levels at the end make near-top updates cheaper.
- **`BTreeBook`** uses TLX’s B+ tree map to test whether grouping entries into nodes limits the cost of inserts and deletes across the book.

The comparison primarily asks three questions:

1. Which implementation handles near-top updates most efficiently?
2. How does performance change when updates span the full depth of the book?
3. How much memory does each implementation use per live price level?

## Repository guide

| Path | Contents |
|---|---|
| [Public headers](include/orderbook/) and [implementations](src/) | Shared interface and the three order books |
| [Tests](tests/) and [benchmarks](benchmarks/) | Shared contract tests, timing workloads, and memory runner |
| [Contract](planning/contracts.md) and [test plan](planning/tests.md) | API semantics and correctness cases |
| [FlatBook plan](planning/flat_book_plan.md) and [BTreeBook plan](planning/btree_book_plan.md) | Design and implementation ideas |
| [Benchmark plan](planning/benchmarks.md) and [measurement plan](planning/measurement_plan.md) | Workload definitions and final measurement method |
| [Binance notes](planning/binance_notes.md) | Feed context and project assumptions |
| [CMake configuration](CMakeLists.txt) | Build targets and pinned dependencies |
| [Benchmark run](results/run_20261205_1020/) | Raw timing and memory data, run notes, and the plot |
| [AI usage](AI_USAGE.md) | Record of AI assistance |

CMake creates `build-bench/` locally, and the benchmark commands below write `timing.json` and the memory CSVs into that directory.

## Build, test, and reproduce

The verified setup is **Windows with MinGW-w64 UCRT64**, using **GCC 15.2.0**, **CMake 4.2.3**, and the **MinGW Makefiles** generator. The project requires C++20. Linux and macOS builds are unverified.

### 1. Check the tools

Install CMake (with CTest), Git, and the MinGW-w64 UCRT64 toolchain (with `gcc`, `g++`, and `mingw32-make`). The first configure needs network access to fetch the pinned versions of TLX, GoogleTest, and Google Benchmark.

Open PowerShell in the repository root, where `CMakeLists.txt` is located. Make sure the tools are on `PATH`. For an MSYS2 installation at the default location, the first line below makes UCRT64 available in the current terminal. Adjust the path if you installed MSYS2 elsewhere.

```powershell
$env:Path = "C:\msys64\ucrt64\bin;$env:Path"
Get-Command cmake, ctest, git, gcc, g++, mingw32-make
```

### 2. Configure a Release build

```powershell
cmake -S . -B build-bench -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++
```

CMake creates `build-bench/` and fetches the dependencies. Tests and benchmarks are enabled by default. If you already configured `build-bench/` with a different compiler or generator, use a fresh build directory and substitute its name in the remaining commands.

### 3. Build the project

```powershell
cmake --build build-bench --parallel
```

This builds the order book library, the contract tests, and both benchmark executables.

### 4. Run the contract tests

```powershell
ctest --test-dir build-bench --output-on-failure
```

CTest should report **33 passing tests** across the three implementations.

### 5. Run the timing benchmarks

For a quick check, run the timing executable with its defaults.

```powershell
.\build-bench\bench_ops.exe
```

To repeat the timing protocol used for the reported results, run the command below. It runs ten interleaved repetitions per case with a 0.5-second minimum-time setting and writes the output to `build-bench/timing.json`.

```powershell
.\build-bench\bench_ops.exe --benchmark_repetitions=10 --benchmark_min_time=0.5s --benchmark_enable_random_interleaving=true --benchmark_out=build-bench/timing.json --benchmark_out_format=json
```

The JSON contains 300 individual repetition results across 30 cases, plus aggregate rows. Absolute timings depend on the machine and toolchain.

### 6. Run the memory benchmark

```powershell
.\build-bench\bench_memory.exe | Set-Content -Encoding ascii build-bench/memory.csv
```

The CSV has six data rows, one per implementation and starting depth. The reported experiment repeated this executable in three fresh processes as a repeatability check. To repeat that check, run the following and compare the hashes. All three should match on the same build.

```powershell
1..3 | ForEach-Object {
    .\build-bench\bench_memory.exe | Set-Content -Encoding ascii "build-bench/memory-$_.csv"
    if ($LASTEXITCODE -ne 0) { throw "Memory run $_ failed" }
}
Get-FileHash build-bench/memory-*.csv
```

Every output goes into the directory CMake created in step 2. Rerunning a command replaces the file it writes at that path. See the [measurement plan](planning/measurement_plan.md) for workload definitions.

## Data structures and optimization decisions

All three implementations satisfy the same [order book contract](planning/contracts.md) and run through the same tests and benchmark inputs. Each implementation can read the best price from an endpoint of its ordered storage. The contract also lets each implementation write `top_n` results into a caller-provided buffer, avoiding an allocation for the result on each query.

### MapBook: ordered baseline

`MapBook` uses one `std::map` per side. For a side with `N` live levels, lookup, insertion, and deletion by price take `O(log N)` time. An insertion or deletion updates the tree structure without shifting the levels that follow it. The cost is a separately allocated node per price level and pointer traversal during lookup. Snapshot loading inserts the levels one at a time into two replacement maps, taking `O(N log N)` time per side.

### FlatBook: optimize for near-top churn

`FlatBook` is motivated by the assumption that updates near the best prices are more frequent than updates deeper in the book. Each side is stored in a sorted vector, with the **best prices at the back**. Binary search finds an existing price or the position where a new level belongs in `O(log N)` time. An overwrite then changes a single quantity.

With spare capacity, an insertion or deletion shifts only the `K` entries after the affected position, for a total cost of `O(log N + K)`. Putting the best prices at the back keeps that suffix short for near-top edits. Deeper structural edits can shift much of a side, taking `O(N)` time in the worst case. W3 and W4 use the same mix of overwrites, inserts, and deletes. W3 concentrates updates near the best prices, while W4 selects ranks uniformly across the side. The comparison shows how sensitive FlatBook is to where updates land.

The vectors reserve space to avoid reallocating while capacity remains. In the benchmark’s `libstdc++` build, inserting one level into a full vector doubled its capacity. Both sides grew during W3 and retained that capacity after the updates were undone. At 10,000 levels per side, tracked heap storage went from 320,000 bytes after loading to 640,000 bytes after restore, even though the original level count was restored. Snapshot loading takes `O(N)` time per side by reverse-copying the already sorted input into replacement vectors.

### BTreeBook: pack levels into nodes

`BTreeBook` uses TLX’s B+ tree map. Internal nodes route lookups, and leaf nodes hold multiple price levels together. Packing several levels into a node is intended to improve locality compared with a node per level. Lookup, insertion, and deletion take `O(log N)` time for a fixed node capacity. Structural edits can move entries within a node or trigger splits or rebalancing along the tree path. In the final run, BTreeBook stayed close to MapBook on uniform churn and had the lowest tracked memory per live level after restore.

The memory benchmark exposed an unexpectedly high startup peak. At 10,000 levels per side, BTreeBook briefly used about 1.17 MB of tracked storage, compared with about 0.78 MB immediately after loading. With AI assistance, I traced the extra allocation to TLX’s swap path and confirmed it by measuring the swaps in isolation. That led to two changes:

1. **Remove the deep copy at handoff.** TLX v0.6.1’s map wrapper called `std::swap` on the underlying trees, causing deep copies. The patch calls the tree’s own member `swap`, which exchanges node ownership and metadata in `O(1)` time.
2. **Build directly from sorted input.** Inserting `N` levels individually required `N` tree traversals, for `O(N log N)` construction per side. `bulk_load` fills the leaves in order and builds their parents from the bottom up in `O(N)` time. A C++20 transform view supplies each price–quantity pair on demand, avoiding a separate conversion buffer. Both replacement trees are built before either is installed.

Bulk loading packs the initial tree more tightly. This reduced tracked storage and left less room for inserts before a leaf had to split. At 10,000 levels per side, W3 allocation calls rose from 12 to 45. Despite the additional allocations, the controlled comparison showed no material slowdown in the measured update workloads.

These trade-offs suggest a hybrid design. Could a fixed-size, tick-indexed window handle near-top updates by direct indexing, while a B+ tree holds sparse levels farther from the best price? The [Extensions](#extensions) section explores how that could work.

## Methodology and results

### Correctness

The [test plan](planning/tests.md) documents the ideas behind the testing suite. GoogleTest runs the same 11 cases against all three implementations, for 33 tests in total. The cases cover quantity overwrites, best-price changes after inserts and deletes, snapshot replacement, and writes into the caller-provided `top_n` buffer. A randomized update test also checks the implementations against a simpler reference book.

The timing harness runs each update trace once before measurement. It checks the resulting book and verifies that undoing the trace restores the original levels.

### Timing methodology

Google Benchmark measures single-threaded wall-clock time at 1,000 and 10,000 levels per side. All three implementations receive the same input snapshots and seeded update traces.

| Workload | What it measures |
|---|---|
| W1 · Near-top overwrite | Updating quantities at existing levels near the best prices |
| W3 · Near-top churn | A mix of overwrites, inserts, and deletes concentrated near the best prices |
| W4 · Uniform churn | The same operation mix as W3, with update locations spread across the depth of the book |
| W5 · Update + both best-price reads | A W3-style update followed by a read of the best bid and best ask |
| W9 · Snapshot load | Loading a fresh two-sided book from sorted, in-memory levels |

Timing excludes input generation, validation, and undo. W9 times `load_snapshot()` with book construction and destruction outside the timed interval. Each case runs for ten randomly interleaved repetitions with a 0.5-second minimum-time setting. Each repetition produces an average wall-clock time per operation or snapshot. The tables report the median and minimum–maximum range of those ten averages.

See the [benchmark plan](planning/benchmarks.md) for the broader workload list and the [measurement plan](planning/measurement_plan.md) for the final protocol.

### Update timing

Wall-clock time in **ns per operation**, reported as **median [min–max]**.

| Workload | Levels per side | MapBook | FlatBook | BTreeBook |
|---|---:|---:|---:|---:|
| W1 · Near-top overwrite | 1,000 | 21.3 [20.7–21.9] | 23.7 [22.9–24.7] | 21.3 [21.0–21.8] |
| W1 · Near-top overwrite | 10,000 | 24.2 [23.9–25.0] | 27.0 [26.3–28.1] | 23.7 [23.2–24.3] |
| W3 · Near-top churn | 1,000 | 48.6 [47.3–49.5] | 32.5 [31.8–33.5] | 40.5 [39.5–41.7] |
| W3 · Near-top churn | 10,000 | 52.0 [50.9–54.0] | 33.5 [33.0–34.4] | 42.8 [41.9–44.8] |
| W4 · Uniform churn | 1,000 | 67.9 [66.2–73.4] | 381.5 [369.6–396.5] | 70.7 [68.8–73.0] |
| W4 · Uniform churn | 10,000 | 98.3 [94.7–109.5] | 4,576.6 [4,463.1–4,704.4] | 102.2 [99.8–109.3] |
| W5 · Update + both best-price reads | 1,000 | 51.9 [50.7–53.9] | 33.0 [32.0–34.0] | 41.9 [41.1–43.9] |
| W5 · Update + both best-price reads | 10,000 | 55.7 [53.5–58.6] | 36.1 [35.2–36.7] | 44.6 [43.5–46.3] |

FlatBook has the lowest median for W3 and W5 at both depths. At 10,000 levels per side, its median rises from **33.5 ns/op** in near-top churn to **4,576.6 ns/op** in uniform churn, where both trees are near **100 ns/op**. The overwrite-only W1 results are much closer, with both trees recording lower medians than FlatBook.

![Near-top versus uniform churn at 10,000 levels per side](results/run_20261205_1020/w3_vs_w4_plot.png)

*Markers show the median of ten repetition-average wall-clock times. Whiskers span the minimum and maximum of those ten averages.*

### Snapshot loading (W9)

Wall-clock time in **µs per two-sided snapshot**, reported as **median [min–max]**.

| Levels per side | MapBook | FlatBook | BTreeBook |
|---|---:|---:|---:|
| 1,000 | 77.6 [75.1–81.1] | 0.839 [0.814–0.908] | 5.9 [5.6–6.4] |
| 10,000 | 858.3 [834.6–896.1] | 6.706 [6.605–9.315] | 53.7 [52.5–55.6] |

FlatBook has the lowest snapshot load time at both depths. For BTreeBook at 10,000 levels per side, the median fell from **598.6 µs** with the swap fix and individual inserts to **53.7 µs** with bulk loading in the respective full runs.

### Memory methodology

The memory benchmark runs in a separate executable so the timing executable uses the regular allocator. Its `BookAllocator<T>` wrapper delegates raw storage requests and releases to `std::allocator<T>`. After a successful `allocate(count)`, it adds `count × sizeof(T)` to the live-byte total, updates the peak, and counts one allocation call. On deallocation it subtracts the corresponding bytes. The counter is shared across types, so it captures requests for both vector buffers and internal tree nodes. One allocation call can request storage for many objects. See the [allocator implementation](include/orderbook/detail/book_allocator.hpp).

The benchmark records the peak during construction and snapshot loading, the bytes per live level immediately after loading, the peak and allocation rate during one forward W3 trace, and the bytes per live level after undoing that trace. It also checks that tracked heap bytes return to zero when the book is destroyed. Byte figures include `sizeof(Book)` and heap requests through the book allocator. Benchmark buffers, allocator overhead, fragmentation, and TLX’s temporary bulk-load scratch array fall outside those figures. See the [memory benchmark](benchmarks/bench_memory.cpp).

### Memory results

| Book | Levels per side | B/level after load | B/level after restore | Tracked startup peak (B) | Tracked W3 churn peak (B) | Allocations/update |
|---|---:|---:|---:|---:|---:|---:|
| MapBook | 1,000 | 48.05 | 48.05 | 96,096 | 96,144 | 0.250000 |
| FlatBook | 1,000 | 16.03 | 32.03 | 64,056 | 80,056 | 0.000488 |
| BTreeBook | 1,000 | 19.06 | 21.57 | 38,112 | 39,504 | 0.007324 |
| MapBook | 10,000 | 48.00 | 48.00 | 960,096 | 960,144 | 0.250000 |
| FlatBook | 10,000 | 16.00 | 32.00 | 640,056 | 800,056 | 0.000488 |
| BTreeBook | 10,000 | 18.62 | 18.90 | 372,416 | 374,080 | 0.010986 |

FlatBook uses the fewest bytes per level immediately after loading, then retains the capacity it acquired during churn. At 10,000 levels per side, BTreeBook retains **18.90 B per live level** after restore versus **32.00 B** for FlatBook, even though BTreeBook made **45 allocation calls** during W3 and FlatBook made **two**. The allocation rate captures how frequently storage was requested, while bytes per level captures how much storage remained at the checkpoint.

## Conclusion

**Near-top updates.** FlatBook had the lowest median time for near-top churn (W3) and for updates followed by best-price reads (W5) at both tested depths. Both trees had lower medians for near-top overwrites (W1). FlatBook’s advantage was strongest when the workload included inserts and deletes close to the best prices.

**Updates across the book.** At 10,000 levels per side, FlatBook’s median rose from 33.5 ns/op in near-top churn to 4,576.6 ns/op in uniform churn. MapBook and BTreeBook both stayed close to 100 ns/op in uniform churn, with overlapping ranges across repetitions.

**Memory and snapshot loading.** At the larger depth, FlatBook used the fewest tracked bytes per live level immediately after loading. After churn and undo, BTreeBook retained the least at 18.90 bytes per live level, compared with 32.00 for FlatBook and 48.00 for MapBook. FlatBook also loaded snapshots fastest, while bulk loading brought BTreeBook’s median snapshot load time down from 598.6 µs to 53.7 µs at that depth.

### Choosing an implementation for a feed

- **FlatBook** is the first design I would test for a bounded-depth book where most inserts and deletes occur near the best prices. For a latency-sensitive consumer, I would check whether occasional deep edits fit the per-update latency budget.
- **BTreeBook** is a candidate for deeper books with structural edits across a broad price range, especially when one process maintains many books and retained memory matters. Its suitability also depends on how the application handles allocation failure during snapshot loading, as discussed in [Limitations](#limitations).
- **MapBook** is a sensible starting point when implementation simplicity matters. It has been helpful for understanding the concept of an orderbook but there are better solutions possible with engineering choices. 

Before choosing a design for a live feed, I would replay representative updates and measure both where inserts and deletes occur and how long individual updates take. That would show whether the patterns in these synthetic workloads hold for the target feed.

## Limitations

- **Allocation failure during bulk loading.** TLX v0.6.1 can leak nodes from a partially built tree if `bulk_load` throws `std::bad_alloc`. The order book propagates the exception. The deployment assumption is that the host treats this failure as fatal and an external supervisor restarts the process. The book must then be rebuilt from a fresh snapshot before publishing data again.
- **Per-update tail latency.** Some update workloads averaged only a few tens of nanoseconds per operation. At that scale, reading the clock before and after each update can materially affect the measurement, and OS scheduling interruptions can inflate the slowest samples. The benchmarks time batches to spread timestamp overhead across many operations. The reported ranges describe variation between repetition averages. Estimating per-update percentiles such as p99 would require individual samples from a timing setup with calibrated overhead.
- **Synthetic traces and limited depths.** The benchmarks use fixed-seed traces at 1,000 and 10,000 levels per side. The near-top and uniform workloads show how the implementations respond to different update locations. A representative feed replay would be needed to establish how often those patterns occur for a given instrument.
- **Single-machine, in-memory measurements.** The timings come from one Windows/MinGW setup and cover single-threaded book operations on prepared inputs. End-to-end feed costs such as network I/O, decoding, and dispatch are outside the timed workloads. W9 measures loading a snapshot into a fresh book, which is one step in resynchronization.
- **Scope of memory tracking.** The memory figures include the book object and storage requested through its counting allocator. Process memory also includes allocator bookkeeping, fragmentation, benchmark buffers, and TLX’s temporary bulk-load scratch array. These peaks quantify tracked book storage.

## Extensions

### Hybrid tick-indexed window and B+ tree

Provided more time a possible fourth implementation I would like to test would use a fixed-size, tick-indexed array around the best price on each side and a B+ tree for levels outside that window. Within the window, a price maps directly to a slot through its tick offset. Each slot stores only a 64-bit quantity because its index determines the price. Lookup, insertion, and deletion at a known in-window price take `O(1)` time while the window stays in place. The tree keeps storage for out-of-window prices proportional to the number of live levels there.

For an illustrative storage budget, 50,000 slots per side would use 800,000 bytes for quantities and about 12,500 bytes for occupancy bitmaps. At a one-cent tick, each window spans roughly €500, or about €250 in either direction when centered on the best price. At the same tick size, that span covers a greater percentage of the price of a lower-priced instrument. How many updates the array actually captures depends on how tightly they cluster around the best prices and how quickly those prices move.

**Ordered queries.** Each side would use a bitmap with one bit per slot to mark live levels. When the best level is deleted, the bitmap can skip entire groups of empty ticks to find the next occupied slot. A best-price query compares the best available level from the array and the tree. A `top_k` query merges the two in price order. Its cost depends on how many empty bitmap words it needs to skip as well as how many levels it returns.

**Moving the window.** Treating the array as circular lets it follow the market without shifting all the levels it still covers. When the window moves by one tick, both the minimum price and the logical start of the array advance by one. Prices in the overlap keep their physical slots. Any live level that leaves the window moves to the tree, and any level that enters moves from the tree into the newly available slot. Recentering only when the best price approaches an edge gives the window room to absorb small price movements. A single thread would own both structures, keeping updates, queries, and migrations in sequence.

**Evaluation.** Can a bounded tick window serve enough updates directly to improve median and tail latency over FlatBook and BTreeBook within the same memory budget? I would replay the same representative feeds through all three designs while varying the window size. The comparison would measure the fraction of updates served by the array, the latency of tree fallbacks and window shifts, and the memory spent on empty ticks. This would show which combinations of tick size, update locality, and price drift favor the hybrid and if the hybrid approach truly provides an edge over the other architectures. 

## Live Binance Spot demo

See the [demo setup and recovery instructions](demo/README.md) to run the live feed or reproduce a sequence gap offline.

## Contact

Aryan Shinde · [aryan.jasbir1@gmail.com](mailto:aryan.jasbir1@gmail.com)
