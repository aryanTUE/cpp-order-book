#include "orderbook/btree_book.hpp"
#include "orderbook/flat_book.hpp"
#include "orderbook/map_book.hpp"
#include "orderbook/detail/book_allocator.hpp"
#include "workloads.hpp"

#include <array>
#include <cstddef>
#include <exception>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {

using ob::bench::RankSelection;
using ob::bench::make_snapshot;
using ob::bench::make_trace;
using ob::bench::matches_snapshot;
using ob::detail::book_allocations;

template <ob::OrderBook Book>
void measure_book(std::string_view name, std::size_t depth) {
    const auto snapshot = make_snapshot(depth); 
    const auto trace = make_trace(snapshot, true, RankSelection::NearTop); 

    std::size_t loaded_heap_bytes;
    std::size_t restored_heap_bytes;
    std::size_t startup_peak_heap_bytes;
    std::size_t churn_peak_heap_bytes;
    std::size_t churn_allocations;
    std::size_t live_levels;

    book_allocations.start_phase();
    {
        Book book{ob::BookConfig{.min_price = 1, .max_price = 200000, .expected_levels = depth}};
        book.load_snapshot(snapshot[0], snapshot[1]);
        loaded_heap_bytes = book_allocations.live_bytes; 
        startup_peak_heap_bytes = book_allocations.peak_bytes;
        
        if (loaded_heap_bytes == 0 || !matches_snapshot(book, snapshot)) {
            throw std::runtime_error("Snapshot load or allocation tracking failed");
        }
        live_levels = book.size(ob::Side::Bid) + book.size(ob::Side::Ask); 

        book_allocations.start_phase(); 
        for (const auto& update : trace.updates) {
            book.apply(update.side, update.price, update.qty); 
        }
        churn_peak_heap_bytes = book_allocations.peak_bytes; 
        churn_allocations = book_allocations.allocation_calls;

        if (!matches_snapshot(book, trace.final_book)) {
            throw std::runtime_error("Book differs from the reference after replay");
        }

        for (const auto& update : trace.undo) {
            book.apply(update.side, update.price, update.qty); 
        }
        restored_heap_bytes = book_allocations.live_bytes;
        if (!matches_snapshot(book, snapshot)) {
            throw std::runtime_error("Restored book differs from the initial snapshot"); 
        }
    }

    if (book_allocations.live_bytes != 0) {
        throw std::runtime_error("Tracked heap bytes did not return to zero");
    }

    constexpr auto object_bytes = sizeof(Book);
    const auto level_count = static_cast<double>(live_levels);
    std::cout << name << ',' << depth << ',' << live_levels << ',' 
        << object_bytes << ',' << loaded_heap_bytes << ',' << restored_heap_bytes << ','
        << (object_bytes + loaded_heap_bytes) / level_count << ','
        << (object_bytes + restored_heap_bytes) / level_count << ','            
        << object_bytes + startup_peak_heap_bytes << ','
        << object_bytes + churn_peak_heap_bytes << ','
        << churn_allocations << ',' << trace.updates.size() << ','            
        << static_cast<double>(churn_allocations) / trace.updates.size() << '\n';
}

} // namespace

int main() {
    try {
        std::cout << std::fixed << std::setprecision(6)
            << "book,levels_per_side,live_levels,object_bytes,heap_bytes_after_load,"
                "heap_bytes_after_restore,bytes_per_level_after_load,"
                "bytes_per_level_after_restore,startup_peak_bytes,churn_peak_bytes,"
                "churn_allocations,churn_updates,allocations_per_update\n";

        for (const auto depth : std::array<std::size_t, 2>{1000, 10000}) {
            measure_book<ob::MapBook>("MapBook", depth);
            measure_book<ob::FlatBook>("FlatBook", depth);
            measure_book<ob::BTreeBook>("BTreeBook", depth);
        }
    } catch (const std::exception& error) {
        std::cerr << "bench_memory: " << error.what() << "\n";
        return 1;
    }
}
