# BTreeBook implementation plan

`BTreeBook` implements the shared [order book contract](contracts.md) using one `tlx::btree_map<Price, Qty>` per side. It uses C++20 and the same absolute-quantity updates, snapshots, and queries as `MapBook` and `FlatBook`. TLX supplies the B+ tree. The order book wrapper supplies the side ordering and contract behavior.

## Why try a B+ tree?

`MapBook` stores each level in a separate tree node. A search can follow several pointers to reach one level. `FlatBook` packs levels into contiguous vectors, with the best prices at the back. That layout makes near-best inserts and deletes cheap when capacity is available. Updates farther from the best can shift much of a side.

In the initial Release run at 10,000 levels per side, `FlatBook` took 34.3 ns per update on near-top churn (W3), compared with 51.4 ns for `MapBook`. Under uniform churn (W4), it took 4,647 ns, compared with 99.7 ns for `MapBook`. These measurements motivate a third layout that packs multiple entries together and can handle structural changes without shifting a whole side.

A B+ tree groups multiple keys in each node. Internal nodes route lookups, and linked leaves store the price–quantity pairs in order. A wider branching factor can reduce the number of pointer hops compared with a binary tree. Inserts and deletes move entries within nodes and can split or rebalance nodes up the tree. The comparison will show how much of the near-top advantage the tree can retain and how it handles updates spread across the book. [TLX B+ tree documentation](https://tlx.github.io/group__tlx__container__btree.html)

## Storage and invariants

- Store bids in descending price order with `std::greater<Price>` and asks in ascending order with `std::less<Price>`. Each tree begins at its best price, so both sides support the same forward traversal.
- Store unique prices and positive quantities. Update each side independently. The wrapper follows the shared contract for valid prices and treats negative quantities as a precondition violation.
- Accept `BookConfig` and start each side empty. The first version uses the default TLX node traits and allocator, and ignores the capacity hint. Treat cache-line-sized nodes as a possible tuning experiment. A slot count alone does not determine the size or alignment of a node.

## Implement the contract

| Operation | Implementation |
|---|---|
| `apply(side, price, qty)` | For zero quantity, erase by price. An absent price is a no-op. For positive quantity, use `find`. Overwrite a hit by assigning to `it->second`. Insert a miss with `insert2(price, qty)`. |
| `qty_at(side, price)` | Find the price and return its stored quantity, or zero when absent. |
| `best(side)` | Return the first entry as a `Level`, or `std::nullopt` if the side is empty. The comparator puts the best price at `begin()`. |
| `size(side)` | Return the selected tree's size. |
| `top_n(side, out)` | Walk forward from `begin()`, copying at most `out.size()` levels. Return the number written. Use the caller's span and leave unused slots untouched. |
| `load_snapshot(bids, asks)` | Build two fresh trees using the corresponding comparators and insert the snapshot levels. Swap both trees into the book after they are ready, including empty sides. The snapshot is already sorted in each tree's comparator order, so TLX's sorted `bulk_load` is a possible follow-up if snapshot loading becomes a measured workload. |

Use the same public signatures as `MapBook`. A private function template can share operations between bid and ask trees, whose comparator types differ. [TLX map API](https://tlx.github.io/btree__map_8hpp_source.html)

## Build integration

In `CMakeLists.txt`, insert the TLX block immediately after the existing `include(FetchContent)`, outside the test and benchmark options. TLX is a dependency of the `orderbook` library. Its headers are needed by any caller that includes `btree_book.hpp`, because that header stores the two maps by value.

```cmake
set(TLX_BUILD_TESTS OFF CACHE BOOL "Build TLX tests")
FetchContent_Declare(
    tlx
    GIT_REPOSITORY https://github.com/tlx/tlx.git
    GIT_TAG v0.6.1
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(tlx)
target_link_libraries(orderbook PUBLIC tlx)
```

CMake fetches the pinned tag during configuration and builds the library with the selected toolchain. The `PUBLIC` link passes TLX's include path and link dependency to consumers of `orderbook`. After adding the implementation, list `src/btree_book.cpp` in the existing `orderbook` target. [TLX upstream](https://github.com/tlx/tlx) · [CMake FetchContent](https://cmake.org/cmake/help/v3.20/module/FetchContent.html)

## Validation and comparison

1. Build with MinGW in C++20 mode and add `static_assert(ob::OrderBook<ob::BTreeBook>)` in the source file. Run the existing typed tests for all three books. The snapshot-depth and randomized cases exercise trees spanning multiple leaves.
2. Run W1, W3, W4, and W5 at 1,000 and 10,000 levels per side using the same snapshots and traces for each implementation. Compare W3 with W4 to see how sensitive each book is to where structural changes occur. A difference combines search and mutation costs.
3. In a separate instrumented run, measure bytes per live level after snapshot load and after W3 churn and restore. Verify the counting allocator can observe internal and leaf allocations through allocator rebinding. Include spare node capacity in requested bytes. Keep instrumented results separate from Release timing. [Benchmark plan](benchmarks.md)

