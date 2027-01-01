# Contract
The idea is that every implementation of the order book adheres to one standard contract. This helps keep the code modular for writing benchmarks and tests. The contract is conceptually similar to an abstract class that lists virtual functions that must be implemented. This would mean that an implementation would inherit this base class. However, we make the choice to use templates to remove runtime overhead, at the cost of compile time overhead.  

The remainder of this file is a description of the contract. 

## Types
- `Price` & `Qty` are `int64_t`. This is to ensure consistency across platforms. 
- `Side` is `Bid` or `Ask` (defined as enum class using `std::uint8_t`)
- `Level` is a price-quantity pair

## Constructor
- `BookConfig` has constructor settings shared by all implementations
    - `min_price` : lowest price the book will ever see
    - `max_price` : highest price the book will ever see
    - `tick` : price step, in the same integer units as Price
    - `expected_levels` : per-side size hint, useful for reserving memory
- Implementation chooses to use what it needs and ignores rest

## Behavior Rules
- `apply(side, price, qty)`
    - `qty > 0` : set the quantity at `price` (insert if absent, overwrite if present)
    - `qty == 0` : remove level if present; do nothing if absent
    - `qty < 0` : precondition violation
- `best(side)`
    - Bid: level with highest price
    - Ask: level with lowest price
    - `std::nullopt` : if side is empty
- `size(side)` : number of levels on that side (distinct prices with non-zero quantity)
- `qty_at(side, price)` : quantity at that price, or zero if there is no such level
- `top_n(side, out)`
    - Writes up to `out.size()` levels into `out`, best first (bids: descending price, asks: ascending price)
    - Returns how many were written `min(out.size(), size(side))`
    - Does not allocate (caller provides buffer or data structure to write into)
- `load_snapshot(bids, asks)`
    - Discards ALL existing levels on both sides, then loads the given ones
    - Precondition per side: best first (bids descending, asks ascending), strictly monotonic (no duplicate prices), every qty > 0. This complies with Binance snapshot delivery. 
- General 
    - The two sides are independent 
    - All prices lie in `[config.min_price, config.max_price]` and are aligned to `config.tick` at least for the tests and benchmarks


## Decision log
- We use one `apply` for insert, modify and delete. So, benchmarking has to be done through the prices we feed in, not through separate functions. 
- `top_n` writes into a caller supplied span to avoid heap allocation on every call. 
- `load_snapshot` requires best-first sorted input. This is how Binance delivers it. So, tests must respect this order. Also, if an implementation wants to sort defensively has to do it itself (not guaranteed by contract)
- No crossed-book check. The book just does what it is told. 
- Implementations that use `min_price` and `max_price` as hints, such as a flat-array, that preallocate a certain amount of memory will be dealt with if time permits. For now we focus on other implementations. The issue is we need some way of moving the array around if the price has changed beyond the limits described and we have to do this smartly. 
- We focus on a single-threaded system. 
- Binance event carries a list of changed levels per side, but contract's `apply` takes one level at a time. A batch operation would take the whole list in one call so an implementation could process it together. This can be good for certain implementations such as a sorted vector. However, we will look into this later since the baseline is a `std::map` implementation for which this is not relevant. 
