# AI Usage

This was my first project of this size, and I used AI throughout as a step-by-step guide. It helped me scope the project, understand the Binance documentation, compare order-book designs, and draft and review C++ code. I also used it for CMake setup, TLX compatibility, correctness tests, benchmark workloads, the counting allocator, and parts of the README. For the bonus, AI helped draft the Python live adapter, the C++ worker, and the sequence tests and offline gap-recovery scenario.

I first noticed that BTreeBook's tracked memory peaked much higher during `load_snapshot()` than it did immediately after loading. I suspected that the swap was copying the tree and brought that question to AI. Together we traced the TLX v0.6.1 swap path and isolated it with the counting allocator. I applied the fix, tested `bulk_load` as a separate optimization, and reran the benchmarks. I also ran the live Binance demo myself and checked that quotes resumed after a forced disconnect and a fresh synchronization.

One mistake I caught was an AI answer that treated 5,000 levels as the Binance Spot snapshot limit. I checked the documentation, found that it specified 7,500, and corrected my notes. The demo deliberately requests 5,000 levels per side.
