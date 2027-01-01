#include "orderbook/map_book.hpp"
#include "orderbook/flat_book.hpp"
#include "orderbook/btree_book.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <random>
#include <vector>

namespace {

using ob::BookConfig;
using ob::Level;
using ob::MapBook;
using ob::FlatBook;
using ob::BTreeBook; 
using ob::Price;
using ob::Qty;
using ob::Side;

template <class Book>
class OrderBookTest : public ::testing::Test {
protected: 
    Book book{BookConfig{.min_price = 1, .max_price = 200000}}; 
};

using Implementations = ::testing::Types<MapBook, FlatBook, BTreeBook>; 
TYPED_TEST_SUITE(OrderBookTest, Implementations);

template <ob::OrderBook Book>
void expect_side(const Book& book, Side side, const std::vector<Level>& expected) {
    EXPECT_EQ(book.size(side), expected.size());

    const std::optional<Level> expected_best = 
        expected.empty() ? std::nullopt : std::optional{expected.front()}; 
    EXPECT_EQ(book.best(side), expected_best);

    std::vector<Level> actual(expected.size());
    ASSERT_EQ(book.top_n(side, actual), expected.size());
    EXPECT_EQ(actual, expected);
}

// A3
TYPED_TEST(OrderBookTest, OverwriteReplacesQuantity) {
    auto& book = this -> book; 
    book.apply(Side::Bid, 100, 5);
    book.apply(Side::Bid, 100, 3); 

    EXPECT_EQ(book.qty_at(Side::Bid, 100), 3);
    EXPECT_EQ(book.size(Side::Bid), 1u); 
}

// B4
TYPED_TEST(OrderBookTest, InsertBetterPriceBecomesBest) {
    auto& book = this->book;
    book.apply(Side::Bid, 100, 5);
    book.apply(Side::Ask, 110, 8);

    book.apply(Side::Bid, 101, 6);
    EXPECT_EQ(book.best(Side::Ask), (Level{110, 8}));

    book.apply(Side::Ask, 109, 9);
    EXPECT_EQ(book.best(Side::Bid), (Level{101, 6}));
    EXPECT_EQ(book.best(Side::Ask), (Level{109, 9}));
}

// B6
TYPED_TEST(OrderBookTest, DeleteBestPromotesNext) {
    auto& book = this->book;
    book.apply(Side::Bid, 99, 7);
    book.apply(Side::Bid, 100, 5);
    book.apply(Side::Ask, 102, 9);
    book.apply(Side::Ask, 101, 8);

    book.apply(Side::Bid, 100, 0);
    book.apply(Side::Ask, 101, 0);

    expect_side(book, Side::Bid, {{99, 7}});
    expect_side(book, Side::Ask, {{102, 9}});
}

// B8
TYPED_TEST(OrderBookTest, DeleteLastLevelGivesNullopt) {
    auto& book = this->book;
    book.apply(Side::Bid, 100, 5);

    book.apply(Side::Bid, 100, 0);

    EXPECT_FALSE(book.best(Side::Bid).has_value());
    EXPECT_EQ(book.size(Side::Bid), 0u);
}

// T3
TYPED_TEST(OrderBookTest, TopNReturnsTheBestLevelsThatFit) {
    auto& book = this->book;
    book.apply(Side::Bid, 99, 4);
    book.apply(Side::Bid, 101, 6);
    book.apply(Side::Bid, 100, 5);

    std::array<Level, 2> out{};
    const std::array<Level, 2> expected{Level{101, 6}, Level{100, 5}};

    ASSERT_EQ(book.top_n(Side::Bid, out), expected.size());
    EXPECT_EQ(out, expected);
}

// T5
TYPED_TEST(OrderBookTest, TopNLeavesUnusedSlotsUntouched) {
    auto& book = this->book;
    book.apply(Side::Ask, 102, 9);
    book.apply(Side::Ask, 101, 8);

    constexpr Level sentinel{-1, -1};
    std::array<Level, 4> out;
    out.fill(sentinel);
    const std::array<Level, 4> expected{
        Level{101, 8}, Level{102, 9}, sentinel, sentinel};

    ASSERT_EQ(book.top_n(Side::Ask, out), 2u);
    EXPECT_EQ(out, expected);
}

// T7
TYPED_TEST(OrderBookTest, TopNReturnsZeroForAnEmptyBuffer) {
    auto& book = this->book;
    book.apply(Side::Bid, 100, 5);
    book.apply(Side::Ask, 101, 8);

    std::array<Level, 0> out{};

    EXPECT_EQ(book.top_n(Side::Bid, out), 0u);
    EXPECT_EQ(book.top_n(Side::Ask, out), 0u);
}

// L1
TYPED_TEST(OrderBookTest, BriefSampleSnapshotThenUpdate) {
    auto& book = this -> book;
    const std::array<Level, 2> bids{Level{100000, 314}, Level{99990, 100}};
    const std::array<Level, 2> asks{Level{100010, 500}, Level{100020, 1500}};
    book.load_snapshot(bids, asks); 

    book.apply(Side::Bid, 100000, 520);
    book.apply(Side::Ask, 100010, 0);

    expect_side(book, Side::Bid, {{100000, 520}, {99990, 100}});
    expect_side(book, Side::Ask, {{100020, 1500}});
}

// L3
TYPED_TEST(OrderBookTest, SnapshotReplacesExistingState) {
    auto& book = this->book;
    book.apply(Side::Bid, 100, 5);
    book.apply(Side::Ask, 101, 8);

    const std::array bids{Level{99, 3}};
    const std::array asks{Level{102, 4}};
    book.load_snapshot(bids, asks);

    expect_side(book, Side::Bid, {{99, 3}});
    expect_side(book, Side::Ask, {{102, 4}});
    EXPECT_EQ(book.qty_at(Side::Bid, 100), 0);
    EXPECT_EQ(book.qty_at(Side::Ask, 101), 0);
}

// Z1
TYPED_TEST(OrderBookTest, LoadSizeN) {
    auto& book = this -> book;
    constexpr std::array depths{
        std::array{1, 1},
        std::array{1000, 1000},
        std::array{10000, 10000},
        std::array{0, 1000},
        std::array{1000, 0},
        std::array{0, 0},
    }; 

    for (const auto& [bid_depth, ask_depth] : depths) {
        SCOPED_TRACE(::testing::Message() << "bid depth=" << bid_depth << ", ask depth=" << ask_depth);

        std::vector<Level> bids;
        std::vector<Level> asks;
        for (int i = 0; i < bid_depth; ++i) {
            bids.push_back({100000 - i, i + 1});
        }
        for (int i = 0; i < ask_depth; ++i) {
            asks.push_back({100010 + i, i + 2}); 
        }

        book.load_snapshot(bids, asks);
        expect_side(book, Side::Bid, bids);
        expect_side(book, Side::Ask, asks); 

        for (const auto& level : bids) {
            EXPECT_EQ(book.qty_at(Side::Bid, level.price), level.qty) << "bid price=" << level.price;
        }
        for (const auto& level : asks) {
            EXPECT_EQ(book.qty_at(Side::Ask, level.price), level.qty) << "ask price=" << level.price;
        }
    }
}

class ReferenceBook {
public: 
    void apply(Side side, Price price, Qty qty) {
        auto& levels = side == Side::Bid ? bids_ : asks_;
        const auto it = std::find_if(levels.begin(), levels.end(), [price](const Level& level) {
            return level.price == price;
        }); 

        if (qty == 0) {
            if (it != levels.end()) {
                levels.erase(it);
            }
        } else if (it == levels.end()) {
            levels.push_back(Level{price, qty});
        } else {
            it -> qty = qty;
        }
    }

    std::vector<Level> best_first(Side side) const {
        auto levels = side == Side::Bid ? bids_ : asks_;
        std::sort(levels.begin(), levels.end(), [side](const Level& lhs, const Level& rhs) {
            return side == Side::Bid ? (lhs.price > rhs.price) : (lhs.price < rhs.price); 
        });

        return levels; 
    }

private: 
    std::vector<Level> bids_;
    std::vector<Level> asks_; 
};

// R3
TYPED_TEST(OrderBookTest, RandomUpdatesInTinyPriceRange) {
    constexpr std::array seeds{42u, 137u, 2026u};

    for (const auto seed : seeds) {
        SCOPED_TRACE(::testing::Message() << "seed=" << seed);
        TypeParam book{BookConfig{.min_price = 1, .max_price = 200000}};
        ReferenceBook reference;
        std::mt19937 rng(seed);
        std::bernoulli_distribution choose_bid(0.5);
        std::bernoulli_distribution delete_level(1.0 / 3.0);
        std::uniform_int_distribution<int> offset(0, 4);
        std::uniform_int_distribution<int> positive_qty(1, 20);

        for (int step = 0; step < 500; ++step) {
            const Side side = choose_bid(rng) ? Side::Bid : Side::Ask;
            const Price base = side == Side::Bid ? 95 : 101;
            const Price price = base + offset(rng);
            const Qty qty = delete_level(rng) ? 0 : positive_qty(rng);

            SCOPED_TRACE(::testing::Message()
                         << "step=" << step
                         << ", side=" << (side == Side::Bid ? "bid" : "ask")
                         << ", price=" << price << ", qty=" << qty);

            book.apply(side, price, qty);
            reference.apply(side, price, qty);

            EXPECT_EQ(book.qty_at(side, price), qty);
            expect_side(book, Side::Bid, reference.best_first(Side::Bid));
            expect_side(book, Side::Ask, reference.best_first(Side::Ask));

            if (this->HasFailure()) {
                return;
            }
        }
    }
}

} // namespace
