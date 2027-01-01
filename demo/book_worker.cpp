#include "orderbook/btree_book.hpp"

#include <exception>
#include <iostream>
#include <limits>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

struct Update {
    ob::Side side;
    ob::Level level;
};

template <class... Fields>
void read_fields(std::istream& line, Fields&... fields) {
    if (!(line >> ... >> fields)) {
        throw std::runtime_error("Missing or invalid field");
    }

    char extra;
    if (line >> extra) {
        throw std::runtime_error("Unexpected extra field");
    }
}

std::string read_row() {
    std::string row;
    if (!std::getline(std::cin, row)) {
        throw std::runtime_error("Incomplete command");
    }

    return row;
}

std::vector<ob::Level> read_snapshot_side(int count, ob::Side side) {
    std::vector<ob::Level> levels;

    for (int i = 0; i < count; ++i) {
        std::istringstream row{read_row()};
        ob::Level level{}; 
        read_fields(row, level.price, level.qty); 

        if (level.price <= 0 || level.qty <= 0) {
            throw std::runtime_error("Snapshot requires positive prices and quantities");
        } 

        if (!levels.empty()) {
            const auto previous = levels.back().price;
            const bool ordered = side == ob::Side::Bid ? previous > level.price : previous < level.price;
            if (!ordered) {
                throw std::runtime_error("Snapshot prices must be unique and best first");
            }
        }

        levels.push_back(level);
    }

    return levels;
}

std::vector<Update> read_updates(int count) {
    std::vector<Update> updates;

    for (int i = 0; i < count; ++i) {
        std::istringstream row{read_row()};
        std::string side;
        ob::Level level{};
        read_fields(row, side, level.price, level.qty);

        if ((side != "BID" && side != "ASK") || level.price <= 0 || level.qty < 0) {
            throw std::runtime_error("Invalid update side, price or quantity");
        }

        updates.push_back({side == "BID" ? ob::Side::Bid : ob::Side::Ask, level});
    }

    return updates;
}

void write_best(const std::optional<ob::Level>& best) {
    if (best) {
        std::cout << " " << best -> price << " " << best -> qty;
    } else {
        std::cout << " - -";
    }
}

} // namespace

int main() {
    try {
        std::cin.tie(nullptr);

        ob::BTreeBook book{ob::BookConfig{.min_price = 1, .max_price = std::numeric_limits<ob::Price>::max()}};
        bool has_snapshot = false;

        for (std::string line; std::getline(std::cin, line);) {
            std::istringstream header{line}; 
            std::string command;
            header >> command; 

            if (command == "SNAPSHOT") {
                int bid_count;
                int ask_count;
                read_fields(header, bid_count, ask_count); 
                if (bid_count < 0 || ask_count < 0) {
                    throw std::runtime_error("Negative snapshot count");
                }

                const auto bids = read_snapshot_side(bid_count, ob::Side::Bid); 
                const auto asks = read_snapshot_side(ask_count, ob::Side::Ask);
                book.load_snapshot(bids, asks);
                has_snapshot = true;
            } else if (command == "UPDATE") {
                int count;
                read_fields(header, count);
                if (count < 0 || !has_snapshot) {
                    throw std::runtime_error("Updaten needs a valid count and a snapshot");
                }

                for (const auto& update : read_updates(count)) {
                    book.apply(update.side, update.level.price, update.level.qty);
                }
            } else {
                throw std::runtime_error("Unknown command");
            }

            std::cout << "OK";
            write_best(book.best(ob::Side::Bid));
            write_best(book.best(ob::Side::Ask));
            std::cout << std::endl;
            if (!std::cout) {
                throw std::runtime_error("Could not write reply");
            }
        }

        if (std::cin.bad() || !std::cin.eof()) {
            throw std::runtime_error("Could not read command");
        }
    } catch (const std::exception& error) {
        std::cerr << "book_worker: " << error.what() << "\n";
        return 1;
    }

    return 0;
}
