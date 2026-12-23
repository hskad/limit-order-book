// Reads commands from standard input, applies them to an order book and prints what happened.

#include <iostream>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "command.hpp"
#include "orderbook/order_book.hpp"

namespace {

const char* describe(ob::Status status) {
    switch (status) {
        case ob::Status::Accepted: return "accepted";
        case ob::Status::ZeroQuantity: return "rejected: zero quantity";
        case ob::Status::DuplicateOrderId: return "rejected: duplicate order ID";
        case ob::Status::UnknownOrderId: return "rejected: unknown order ID";
    }
    return "unknown status";
}

// std::visit calls the overload that matches the command type held by the variant.
class Runner {
public:
    void operator()(const ob::LimitCommand& command) {
        trades_.clear();
        const ob::OrderResult result =
            book_.add_limit(command.id, command.side, command.price, command.quantity, trades_);
        report(command.id, result, "resting");
    }

    void operator()(const ob::MarketCommand& command) {
        trades_.clear();
        const ob::OrderResult result =
            book_.add_market(command.id, command.side, command.quantity, trades_);
        report(command.id, result, "cancelled");
    }

    void operator()(const ob::CancelCommand& command) {
        std::cout << "cancel " << command.id << ' ' << describe(book_.cancel(command.id)) << '\n';
    }

    void operator()(const ob::PrintCommand&) {
        constexpr std::size_t levels = 10;
        const std::vector<ob::LevelInfo> asks = book_.depth(ob::Side::Sell, levels);
        std::cout << "--- book ---\n";
        // Worst ask first, so that the two best prices meet in the middle.
        for (auto level = asks.rbegin(); level != asks.rend(); ++level) {
            std::cout << "  ask " << level->price << " x " << level->quantity << '\n';
        }
        for (const ob::LevelInfo& level : book_.depth(ob::Side::Buy, levels)) {
            std::cout << "  bid " << level.price << " x " << level.quantity << '\n';
        }
        std::cout << "------------\n";
    }

private:
    void report(ob::OrderId id, const ob::OrderResult& result, const char* remainder) {
        std::cout << "order " << id << ' ' << describe(result.status);
        if (result.status == ob::Status::Accepted) {
            std::cout << ", filled " << result.filled << ", " << remainder << ' '
                      << result.remaining;
        }
        std::cout << '\n';
        for (const ob::Trade& trade : trades_) {
            std::cout << "  trade " << trade.quantity << " @ " << trade.price << " against order "
                      << trade.resting_id << '\n';
        }
    }

    ob::OrderBook book_;
    std::vector<ob::Trade> trades_;
};

}  // namespace

int main() {
    Runner runner;
    std::string line;
    for (int line_number = 1; std::getline(std::cin, line); ++line_number) {
        if (line.find_first_not_of(" \t\r") == std::string::npos || line[0] == '#') {
            continue;
        }
        if (const std::optional<ob::Command> command = ob::parse_command(line)) {
            std::visit(runner, *command);
        } else {
            std::cout << "line " << line_number << ": cannot parse \"" << line << "\"\n";
        }
    }
}
