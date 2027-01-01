# Benchmarks

Compare implementations through the [order book contract](contracts.md) on identical inputs. Raven asks for throughput and memory measurements that explain the choice of optimisations and data structures. Prioritise speed when there is a trade-off with memory.

An **op** is one unit of work. For most workloads it is one contract call. For W5 it is one level update followed by both best-price reads. For W9 it is one entire two-sided snapshot. Report the unit next to each result.

| Executable | Measures |
|---|---|
| `bench_ops` (Google Benchmark) | Average time per op and throughput across the workload matrix |
| `bench_memory` | Book memory after loading and after churn, peak memory, and allocations per op |
| `bench_latency` | Individual-operation wall-clock latency for W3 and W5, after the throughput and memory measurements are working |

## Methodology

1. **Build in Release mode** with optimisations enabled for the book and Google Benchmark.
2. **Record the environment once per run.** Google Benchmark writes timing, iteration counts and machine context, including reported CPU count, clock and detected caches. Keep that JSON as generated. Add CPU model, Windows version, compiler version, build configuration and optimisation flags in one run note. The harnesses share that note. See the [Google Benchmark user guide](https://github.com/google/benchmark/blob/main/docs/user_guide.md).
3. **Prepare the inputs before timing.** Generate traces and snapshot inputs, preallocate harness buffers, and build the initial book for W1–W5 and W8. W9 times snapshot loading itself.
4. **Replay the same inputs.** Fix the seed, price range, tick and size hint for each case. Reuse the same pre-generated trace for every implementation. For mixed workloads, generate against a model so overwrites and deletes hit existing levels and inserts hit vacant prices. Keep depth close to the target on both sides. Use a repeatable stream that restores the initial book contents at the end of each pass. Apply any restore operations outside timing and exclude them from the op count. W5 uses exactly the W3 update sequence.
5. **Validate and warm up before timing.** Run each case against the same reference model used by the tests. Compare each `best` or `qty_at` result as it occurs, and compare the final ordered book on both sides. For cyclic traces, also verify that the restore steps recover the starting contents. Warm up each case with an untimed pass. For timed reads, consume results with `benchmark::DoNotOptimize` or a comparable harness barrier. If the harness needs a checksum, use it only in the untimed validation pass. A checksum folds all read results into a single number, for example by hashing each best bid and ask in sequence. Direct comparisons identify the exact read that disagreed and are straightforward when both books can be replayed side by side.
6. **Repeat on native Windows.** Run single-threaded, plugged in, with other heavy applications closed and default thread affinity. Use 10 repetitions for the full Google Benchmark run. Enable random interleaving to spread changes in machine load or temperature across candidates. Rerun close or unstable comparisons.
7. **Summarise the same timing basis across cases.** Use Google Benchmark's real-time mode. A repetition yields total elapsed time divided by measured ops. Report the median of those per-run averages and throughput in ops/s on the same elapsed-time basis. For each comparison, keep the raw output, benchmark command and seed. Inspect the coefficient of variation (CV), the standard deviation of the repeated averages divided by their mean. A mean of 100 ns/op and standard deviation of 3 ns/op gives a CV of 3%. Treat high CV as a reason to inspect the raw runs.

## Workloads

Use N = 10, 100, 1,000, 10,000 and 100,000 levels **per side** for the throughput sweep. Treat 10,000 as a rounded upper comparison size and 100,000 as a synthetic stress size. Start with dense bids and asks on opposite sides of a mid-price and allow vacant ticks for insertions. For near-top workloads, sample distances from the best using a geometric distribution with a target mean of about five levels. This is a synthetic workload assumption.

| ID | Name | Measured operation | Question |
|---|---|---|---|
| W1 | ModifyNearTop | Overwrite the quantity of one existing level near the best | How fast are concentrated quantity updates? |
| W2 | ModifyUniform | Overwrite one existing level selected uniformly on its side | How does update speed change with depth under broad access? |
| W3 | ChurnNearTop | One update from a mix of 50% overwrite, 25% insert and 25% delete near the best | How expensive are structural changes near the top? |
| W4 | ChurnUniform | Same update mix, with targets spread across the side | How sensitive is update speed to where structural changes occur? |
| W5 | FeedMix | Apply one W3 update, then read the best bid and ask | What does an update cost when the consumer also needs both best prices? |
| W8 | QtyAt | Query the quantity at one existing price | How does point lookup scale? |
| W9 | LoadSnapshot | Load one pre-generated, best-first two-sided snapshot into an empty book | How long does initial snapshot loading take? |

For W9, compare `load_snapshot` with populating an identically configured empty book through `2N` calls to `apply`. Prepare a fresh empty book for each measured load and exclude construction and teardown from timing. Group loads into bounded batches if needed to keep setup controls out of the measured interval. Both variants count one completed snapshot as one op.

## Individual-operation latency

Google Benchmark's median here summarises repeated run averages. A per-op percentile needs one elapsed-time observation for each measured operation.

1. Preallocate a sample buffer and replay the warmed trace. For each measured op, take a timestamp with `std::chrono::steady_clock::now()`, execute the op, take another timestamp, and store the elapsed duration. Select the input before the first timestamp. Do restoration, log output and sample conversion outside the timed interval. Keep the two `best` calls inside W5's measured interval and ensure their results are observable to the compiler.
2. Measure an empty interval with the same timestamp boundaries to see how much the timer and harness contribute. Convert the recorded durations to nanoseconds after the run. Report the raw timings and empty-interval baseline. If the elapsed times are close to that baseline or are quantised into a few distinct timing values, use the batch timing for the speed comparison and mark the individual percentiles as inconclusive.
3. Sort the samples. For fraction `p` and `M` samples, use rank `ceil(p * M)`, counting from one. With one million operations, p99 is the 990,000th sample and p99.9 is the 999,000th. These are elapsed-time thresholds for 99% and 99.9% of the observed operations. Aim for one million observations per case when reporting p99.9, giving roughly 1,000 observations in the last 0.1%.
4. Repeat each case at least three times and report the median of its per-run p50 and p99. Include p99.9 where the measurements are interpretable and record the per-run values. A scheduler pause or an interrupt can fall between two timestamps and appear as a slow op. One such event can move the maximum substantially, and enough interruptions can affect the percentiles too. Treat max as diagnostic if retained in raw results. Repeated tails can also reflect workload effects such as allocation or cache misses, so a slow observation alone gives no attribution.

Run this for W3 and W5 at 1,000 and 10,000 levels per side. W3 measures how structural updates affect the tail. W5 uses the same updates and adds the two best-price reads, so it captures work that may be deferred until a read. Comparing the two at both sizes shows whether the differences grow with depth. The throughput sweep provides broader coverage at lower measurement cost.

## Memory and allocation measurements

Use a separate, instrumented run across the same sizes as the throughput sweep. Count the bytes the book requests and still owns at each point. Count construction-time reservations as well as allocations during snapshot load and updates. Scope counters to book-owned allocations and allocate harness data beforehand. If using a counting `operator new`/`delete`, confirm that it covers the actual allocation paths used by every candidate, including aligned allocation where applicable. Keep this instrumentation out of the speed runs.

| Metric | Measurement |
|---|---|
| Bytes per level after load | Divide the book's object size plus its live requested heap bytes after `load_snapshot` by the actual bid-plus-ask level count. This puts memory costs on a common scale. |
| Steady-state bytes after churn | Measure the same live footprint after a full W3 pass, including the untimed restore steps. The restored book has the same logical contents as after load, so a difference can expose retained capacity. Report this as the observed post-churn footprint. |
| Peak live bytes | Record the highest simultaneous book footprint from construction through snapshot loading and the churn pass. Old and new buffers may both be live during growth, so peak can exceed both endpoint measurements. Report the peak in bytes. |
| Allocations per op | Count allocation calls during the measured workload and divide by its op count. Start with W3 and W5 and exclude load, warm-up, and restore steps from this rate. |

For example, consider 1,000 bids and 1,000 asks. If the book uses 80,000 bytes after loading, that's 40 bytes per level. If it holds 100,000 bytes after churn with the same levels restored, that's 50 bytes per level after churn. It may have briefly held 140,000 bytes during growth. That is its peak. If it made 250 allocation calls in 1,000 measured updates, that's 0.25 allocations per update, regardless of how many blocks it later freed.

Requested bytes exclude allocator metadata, fragmentation and memory retained by the allocator after the book frees it. Report the object size and requested heap bytes so readers can see both parts of the estimate.

## Correctness coverage

| Workload | Related cases in [the test plan](tests.md) |
|---|---|
| W1, W2 | A3, S4, R1, R3 |
| W3, W4 | A1, A3, A4, A6, R1, R3, R4 |
| W5 | W3 coverage plus B4, B6, B9, B10 |
| W8 | Q1–Q4 |
| W9 | L1–L7, Z1 |

## Scope

The benchmark isolates a single book on one Windows machine using synthetic input. Network I/O, parsing and sequence handling are outside the measured workload.
