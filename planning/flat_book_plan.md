# FlatBook implementation plan

`FlatBook` implements the shared [order book contract](contracts.md). It uses the same public operations and absolute-quantity semantics as `MapBook`. Keep the initial implementation in C++20 with one `std::vector<Level>` per side.

## Why try a flat book?

`MapBook` gives us a straightforward baseline. Its `std::map` keeps prices ordered and supports logarithmic search, insertion, and deletion. The tree stores levels in separate nodes, so a lookup can follow several pointers between allocations. A vector puts complete levels next to each other in memory and stores them in a shared backing buffer. We want to see whether that layout improves cache locality and reduces memory per level for our workloads.

The trade-off is that structural updates can move existing entries. Putting the best level at the back is the design choice we want to test. An overwrite changes one quantity after a binary search, and a near-best insert or delete usually has a short suffix to shift. Deep inserts and deletes can have a much longer suffix. W1 measures near-top overwrites, W5 adds mixed updates and best-price reads, and W3 versus W4 will show how sensitive structural updates are to where they land. These are hypotheses to check against `MapBook`.

## Storage and invariants

- Bids are sorted by ascending price and asks by descending price. On both sides, the best level is at the back.
- Prices are unique within each side. Stored quantities are positive. Updating one side leaves the other side alone.
- `expected_levels` is a per-side capacity hint. Store it and reserve it at construction. When loading a snapshot, reserve at least the larger of the hint and the incoming side's size in each replacement vector. Keep this policy visible in memory measurements because unused capacity still occupies storage.

## Implement the contract

| Operation | Implementation |
|---|---|
| `apply(side, price, qty)` | Use a shared binary-search helper to find the insertion position. For a bid, find the first price greater than or equal to the target. For an ask, find the first price less than or equal to the target. Check for an exact match. A positive quantity replaces the existing quantity or inserts a new level. Zero erases a matching level and leaves an absent price alone. Negative quantities violate the contract. |
| `qty_at(side, price)` | Reuse the search helper. Return the stored quantity on an exact match and zero otherwise. |
| `best(side)` | Return the back element, or `std::nullopt` for an empty side. |
| `size(side)` | Return the selected vector's size. |
| `top_n(side, out)` | Copy up to the smaller of the side depth and output length by walking backwards. Return the count. Leave unused output entries untouched. The caller provides all output storage. |
| `load_snapshot(bids, asks)` | The contract supplies best-first input for each side. Reverse-copy it into two replacement vectors in linear time. Swap both into the book after they are ready, including when a side is empty. |

## Performance hypothesis

An overwrite costs a binary search and a quantity write. With spare capacity, inserts and deletes shift only the entries after the affected position. Keeping the best levels at the back limits those shifts for near-best changes. Deeper structural changes can still move much of the side. Reservation prevents reallocations while capacity is sufficient.

Keep updates individual for the initial comparison. Small incremental batches are a workload assumption.

## Integration and validation

1. Add `include/orderbook/flat_book.hpp` and `src/flat_book.cpp`, register the source with the `orderbook` CMake target, and check `OrderBook<FlatBook>` at compile time.
2. Add `FlatBook` to the shared typed suite. Run the existing nine cases, including R3. Add B4 (new best) and Z1 (snapshot sizes) as planned. See [tests.md](tests.md).
3. Register `FlatBook` for W1 and W5 at 1,000 and 10,000 levels per side. Compare both books in the same Release build with the same snapshots and update traces. Once W3 and W4 are available, compare near-top and uniform churn to test the shifting hypothesis. Record bytes per level after snapshot load and after churn. See [benchmarks.md](benchmarks.md).
