# Final order book measurement plan

Compare `MapBook` (`std::map`), `FlatBook` (sorted vectors), and `BTreeBook` (TLX B+ tree) on the same contract, inputs, and toolchain. The comparison asks which implementation handles each order book workload efficiently and what memory it needs. This file defines the final run. See [benchmarks.md](benchmarks.md) for the broader workload design and [readme_plan.md](readme_plan.md) for the write-up.

## Experimental design

- **Vary** the implementation, workload, and starting depth. Use **1,000 and 10,000 levels per side**, so each full snapshot contains 2,000 or 20,000 levels. The timing matrix has **30 cases** across five workloads, three implementations, and two depths. The memory matrix has **six cases**.
- **Hold fixed** the machine, Windows/MinGW-w64 UCRT64 toolchain, Release configuration, and input for each comparison. Use the same sorted snapshot and book configuration at each depth, including `expected_levels = depth`. Use the shared trace generator with **seed 42** and **4,096 updates per pass**. W3 and W5 share the exact same forward trace.
- **Measure** wall-clock time in `bench_ops` and allocation counts and requested storage in `bench_memory`. Allocation instrumentation is enabled only for the memory executable.

## Timing workloads

| Workload | One measured operation | Why measure it? |
|---|---|---|
| W1 · Modify near top | Overwrite the quantity of one existing level near the best price | Measures the cost of a quantity change with no insertion or deletion |
| W3 · Churn near top | One update from a mix of 50% overwrites, 25% inserts, and 25% deletes near the best price | Measures maintenance of price levels in the region immediately relevant to the best quotes |
| W4 · Uniform churn | One update from the same mix with targets spread across the side | Tests sensitivity to update location, including broader lookups and deeper structural edits |
| W5 · Feed mix | One W3 update followed by reads of the best bid and best ask | Measures the cost of applying an update and publishing the resulting top of book |
| W9 · Load snapshot | One call to `load_snapshot()` with the full sorted bid and ask snapshot | Measures initial in-memory book population from an already decoded snapshot |

For W1, W3, W4, and W5, generate inputs, build the initial book, and validate a replay before timing. Time the forward trace only. Undo each pass outside timing so the next pass starts with the same logical levels. W5 includes both best-price reads in the timed interval.

For W9, construct a fresh, empty book with the same configuration for each iteration. Validate a representative load before timing. Time the `load_snapshot()` call, including allocations and copying inside it. Generate the snapshot beforehand and pause timing during construction and destruction. Any capacity reserved in the constructor is part of the starting state. This measures loading into a configured book. It excludes decoding, I/O, and replacement of a populated book.

### Repetitions and elapsed time

Use **10 repetitions per timing case**, randomly interleaved across cases. In each repetition, Google Benchmark averages many operations. Use a **0.5-second minimum-time setting** to calibrate the iteration count for each case. Subsequent repetitions reuse that count, so their exact duration can vary. This gives each measurement substantial work to average while keeping the full run practical. Interleaving spreads the cases across different points in the run and reduces the effect of changes in machine load or temperature.

The **300 individual timing measurements** quantify timing variation on the same seeded workload. Run additional seeds only as a separate follow-up when investigating sensitivity to input. Use each additional seed for all three implementations in the relevant comparison.

## Memory workloads

In a fresh process, run each book and depth through construction, snapshot load, one forward W3 trace, undo, and destruction. Verify that loading and undo recover the expected state and that tracked heap bytes return to zero at destruction. Run the entire six-case matrix **three times in separate processes**. Compare the raw counts for exact agreement and investigate any discrepancy before reporting.

| Metric | What counts | Why measure it? |
|---|---|---|
| Bytes per live level after load | Book object size plus live requested heap bytes, divided by total live bids and asks | Baseline footprint of a newly loaded book |
| Bytes per live level after restore | Same calculation after one W3 pass and undo, at the same logical depth as the initial measurement | Shows storage retained after churn, such as spare vector capacity |
| Startup peak bytes | Book object size plus the maximum tracked live heap bytes from book construction through initial snapshot load | Shows the storage needed to initialise the book |
| Forward-churn peak bytes | Book object size plus the maximum tracked live heap bytes during the forward W3 pass, starting from the loaded footprint | Captures transient growth during updates, including overlap between old and new storage |
| Allocation calls per update | Allocation calls during the forward W3 trace divided by 4,096 | Shows how often maintenance of price levels requests memory. Loading and undo are outside this count |

The counting allocator records book-owned storage requests. The figures exclude allocator bookkeeping, fragmentation, and snapshot, trace, and validation buffers. Keep the raw object and heap byte counts in the CSV.

## Final run

Freeze the measured commit and use a clean Release build. Record the CPU, Windows version, compiler and CMake versions, generator, build flags, dependency revisions, trace seed, and exact commands with the results. Run on the same machine, plugged in, with heavy background applications closed. From the repository root in PowerShell, with Git, CMake, and MinGW UCRT64 on the path, use a fresh build directory. The CMake configure and build steps can also be done through VS Code with the same settings.

```powershell
cmake -S . -B build-measure -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=g++ -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build build-measure --parallel
ctest --test-dir build-measure --output-on-failure
```

Check that all 33 contract tests pass and smoke-test both executables before recording the final run. Save outputs together in a fresh directory.

```powershell
$run = "results/run-$(Get-Date -Format 'yyyyMMdd-HHmmss')"
New-Item -ItemType Directory -Path $run | Out-Null

.\build-measure\bench_ops.exe --benchmark_repetitions=10 --benchmark_min_time=0.5s --benchmark_enable_random_interleaving=true "--benchmark_out=$run/timing.json" --benchmark_out_format=json
if ($LASTEXITCODE -ne 0) { throw "Timing run failed" }

1..3 | ForEach-Object {
    .\build-measure\bench_memory.exe | Set-Content -Encoding ascii "$run/memory-$_.csv"
    if ($LASTEXITCODE -ne 0) { throw "Memory run $_ failed" }
}
```

Check for 30 named timing cases with 10 individual results each, in addition to aggregate rows. Check for six data rows in each memory CSV and compare the files.

## Analysis and presentation

- Report the **median of the ten repetition-average wall-clock times** for each case. Keep the minimum and maximum of those averages to show spread. Treat small leads comparable to the spread as close results. If quoting a precise speedup for the shortest W9 case, first check whether per-iteration timer control is material using an empty measurement with the same timing boundaries. Record that check separately.
- Use one table for W1, W3, W4, and W5 in **ns per operation**, and another for W9 in **µs per two-sided snapshot**. Lead the memory table with **bytes per live level after load and after restore**. Include phase peaks and allocation rates as supporting figures.
- If adding a chart, show **W3 vs. W4 at 10,000 levels per side** for all three books. Use a labelled logarithmic time axis and show the variation across repetitions. Keep the exact medians in the table.
- Tie conclusions to the tested implementations, depths, traces, and platform. This run characterises in-memory order book maintenance and snapshot loading. Per-operation tail latency and end-to-end feed performance are outside the final matrix.

