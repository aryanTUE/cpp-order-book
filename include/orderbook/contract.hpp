// contract.hpp - the contract every order book implementation must satisfy.
//
// Two parts:
//   1. Plain types shared by all implementations (Price, Qty, Side, Level, BookConfig).
//   2. The `OrderBook` concept: the list of member functions an implementation must
//      provide. The *behaviour* rules below are what the typed tests will check.
//
// Requires C++20 (std::span, concepts).

#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace ob {

// Types
// Prices and quantities are plain integers. The book never sees decimals:
// the decoder (JSON or SBE) converts "100000.00" -> 10000000 before calling us.
// The decimal scale is the decoder's business; the book does not know it.
using Price = std::int64_t;
using Qty = std::int64_t; 

enum class Side : std::uint8_t { Bid, Ask }; 

// One price level: a price and total quantity resting at it. 16 bytes. 
struct Level {
    Price price;
    Qty qty; 

    friend bool operator==(const Level&, const Level&) = default; 
};

// Constructor settings shared by all implementations. An implementation uses
// what it needs and ignores the rest (e.g. a std::map book ignores everything).
struct BookConfig {
    Price min_price = 0; // lowest price the book will ever see
    Price max_price = 0; // highest price the book will ever see 
    Price tick = 1; // price step, in the same integer units as Price
    std::size_t expected_levels = 0; // per side size hint, for reserving memory
};


// The contract as a C++20 concept

template <class B>
concept OrderBook = 
    std::constructible_from<B, const BookConfig&> &&
    requires(B book, const B cbook, Side side, Price price, Qty qty,
            std::span<const Level> in, std::span<Level> out) {
        { book.load_snapshot(in, in) } -> std::same_as<void>;
        { book.apply(side, price, qty) } -> std::same_as<void>; 
        { cbook.best(side) } -> std::same_as<std::optional<Level>>; 
        { cbook.size(side) } -> std::same_as<std::size_t>;
        { cbook.qty_at(side, price) } -> std::same_as<Qty>;
        { cbook.top_n(side, out) } -> std::same_as<std::size_t>;
    };

} // namespace ob
