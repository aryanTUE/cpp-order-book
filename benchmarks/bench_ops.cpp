#include "orderbook/map_book.hpp"
#include "orderbook/flat_book.hpp"
#include "orderbook/btree_book.hpp"
#include "workloads.hpp"

#include <benchmark/benchmark.h>

#include <array>
#include <cstddef>


namespace {

using ob::Side; 
using ob::MapBook;
using ob::FlatBook;
using ob::BTreeBook;

using ob::bench::RankSelection;
using ob::bench::make_snapshot;
using ob::bench::make_trace;
using ob::bench::matches_snapshot;
using ob::bench::updates_per_pass;


template <ob::OrderBook Book, bool read_best>
void run_trace(benchmark::State& state, bool churn, RankSelection ranks) {
    const auto depth = static_cast<std::size_t>(state.range(0));
    const auto snapshot = make_snapshot(depth);
    const auto trace = make_trace(snapshot, churn, ranks);
    Book book{ob::BookConfig{.min_price = 1, .max_price = 200000, .expected_levels = depth}};
    book.load_snapshot(snapshot[0], snapshot[1]); 

    const auto restore = [&] {
        for (const auto& update : trace.undo) {
            book.apply(update.side, update.price, update.qty);
        }
    }; 

    // An untimed pass checks correctness and warms up the book
    for (std::size_t i = 0; i < trace.updates.size(); ++i) {
        const auto& update = trace.updates[i]; 
        book.apply(update.side, update.price, update.qty); 
        if (book.qty_at(update.side, update.price) != update.qty) {
            state.SkipWithError("Wrong quantity during trace validation");
            return; 
        }
        if constexpr (read_best) {
            const auto& best = trace.expected_best[i]; 
            if (book.best(Side::Bid) != best[0] || book.best(Side::Ask) != best[1]) {
                state.SkipWithError("Wrong best level during trace validation");
                return; 
            }
        }
    }

    if (!matches_snapshot(book, trace.final_book)) {
        state.SkipWithError("Book differs from the reference after replay");
        return; 
    }

    restore();
    if(!matches_snapshot(book, snapshot)) {
        state.SkipWithError("Restored book differs from the initial snapshot");
        return; 
    }

    while (state.KeepRunningBatch(updates_per_pass)) {
        for (const auto& update : trace.updates) {
            book.apply(update.side, update.price, update.qty);
            
            if constexpr (read_best) {
                auto bid = book.best(Side::Bid);
                auto ask = book.best(Side::Ask); 
                benchmark::DoNotOptimize(bid);
                benchmark::DoNotOptimize(ask); 
            }
        }

        state.PauseTiming();
        restore();
        state.ResumeTiming();
    }

    state.SetItemsProcessed(state.iterations()); 
}

template <ob::OrderBook Book>
void BM_W1_ModifyNearTop(benchmark::State& state) {
    run_trace<Book, false>(state, false, RankSelection::NearTop);
}

template <ob::OrderBook Book>
void BM_W3_ChurnNearTop(benchmark::State& state) {
    run_trace<Book, false>(state, true, RankSelection::NearTop);
}

template <ob::OrderBook Book>
void BM_W4_ChurnUniform(benchmark::State& state) {
    run_trace<Book, false>(state, true, RankSelection::Uniform);
}

template <ob::OrderBook Book>
void BM_W5_FeedMix(benchmark::State& state) {
    run_trace<Book, true>(state, true, RankSelection::NearTop);
}

template <ob::OrderBook Book>
void BM_W9_LoadSnapshot(benchmark::State& state) {
    const auto depth = static_cast<std::size_t>(state.range(0));
    const auto snapshot = make_snapshot(depth);
    const ob::BookConfig config{
        .min_price = 1,
        .max_price = 200000,
        .expected_levels = depth,
    };

    {
        Book book{config};
        book.load_snapshot(snapshot[0], snapshot[1]);
        if (!matches_snapshot(book, snapshot)) {
            state.SkipWithError("Loaded book differs from the snapshot");
            return; 
        }
    }

    for ([[maybe_unused]] auto iteration : state) {
        state.PauseTiming();
        {
            Book book{config};
            state.ResumeTiming();
            book.load_snapshot(snapshot[0], snapshot[1]);
            state.PauseTiming(); 
        } // The book is destroyed while timing is paused

        state.ResumeTiming();
    }

    state.SetItemsProcessed(state.iterations());
}

// MapBook benchmarks
BENCHMARK_TEMPLATE(BM_W1_ModifyNearTop, MapBook) 
    -> Arg(1000) -> Arg(10000) -> UseRealTime() -> Unit(benchmark::kNanosecond);

BENCHMARK_TEMPLATE(BM_W3_ChurnNearTop, MapBook)
    -> Arg(1000) -> Arg(10000) -> UseRealTime() -> Unit(benchmark::kNanosecond);

BENCHMARK_TEMPLATE(BM_W4_ChurnUniform, MapBook)
    -> Arg(1000) -> Arg(10000) -> UseRealTime() -> Unit(benchmark::kNanosecond);

BENCHMARK_TEMPLATE(BM_W5_FeedMix, MapBook)
    -> Arg(1000) -> Arg(10000) -> UseRealTime() -> Unit(benchmark::kNanosecond);

BENCHMARK_TEMPLATE(BM_W9_LoadSnapshot, MapBook)
    ->Arg(1000)->Arg(10000)->UseRealTime()->Unit(benchmark::kMicrosecond);

// FlatBook benchmarks
BENCHMARK_TEMPLATE(BM_W1_ModifyNearTop, FlatBook)
    -> Arg(1000) -> Arg(10000) -> UseRealTime() -> Unit(benchmark::kNanosecond);

BENCHMARK_TEMPLATE(BM_W3_ChurnNearTop, FlatBook)
    -> Arg(1000) -> Arg(10000) -> UseRealTime() -> Unit(benchmark::kNanosecond);

BENCHMARK_TEMPLATE(BM_W4_ChurnUniform, FlatBook)
    -> Arg(1000) -> Arg(10000) -> UseRealTime() -> Unit(benchmark::kNanosecond);

BENCHMARK_TEMPLATE(BM_W5_FeedMix, FlatBook)
    -> Arg(1000) -> Arg(10000) -> UseRealTime() -> Unit(benchmark::kNanosecond);

BENCHMARK_TEMPLATE(BM_W9_LoadSnapshot, FlatBook)
    ->Arg(1000)->Arg(10000)->UseRealTime()->Unit(benchmark::kMicrosecond);

// BTreeBook benchmarks
BENCHMARK_TEMPLATE(BM_W1_ModifyNearTop, BTreeBook)
    -> Arg(1000) -> Arg(10000) -> UseRealTime() -> Unit(benchmark::kNanosecond);

BENCHMARK_TEMPLATE(BM_W3_ChurnNearTop, BTreeBook)
    -> Arg(1000) -> Arg(10000) -> UseRealTime() -> Unit(benchmark::kNanosecond);

BENCHMARK_TEMPLATE(BM_W4_ChurnUniform, BTreeBook)
    -> Arg(1000) -> Arg(10000) -> UseRealTime() -> Unit(benchmark::kNanosecond);

BENCHMARK_TEMPLATE(BM_W5_FeedMix, BTreeBook)
    -> Arg(1000) -> Arg(10000) -> UseRealTime() -> Unit(benchmark::kNanosecond);

BENCHMARK_TEMPLATE(BM_W9_LoadSnapshot, BTreeBook)
    ->Arg(1000)->Arg(10000)->UseRealTime()->Unit(benchmark::kMicrosecond);

} // namespace
