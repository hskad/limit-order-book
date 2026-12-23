#pragma once

#include <optional>
#include <string_view>
#include <variant>

#include "orderbook/types.hpp"

namespace ob {

struct LimitCommand {
    OrderId id = 0;
    Side side = Side::Buy;
    Price price = 0;
    Quantity quantity = 0;

    friend bool operator==(const LimitCommand&, const LimitCommand&) = default;
};

struct MarketCommand {
    OrderId id = 0;
    Side side = Side::Buy;
    Quantity quantity = 0;

    friend bool operator==(const MarketCommand&, const MarketCommand&) = default;
};

struct CancelCommand {
    OrderId id = 0;

    friend bool operator==(const CancelCommand&, const CancelCommand&) = default;
};

struct PrintCommand {
    friend bool operator==(const PrintCommand&, const PrintCommand&) = default;
};

using Command = std::variant<LimitCommand, MarketCommand, CancelCommand, PrintCommand>;

// Parses one line of input:
//   LIMIT  <id> <BUY|SELL> <price in ticks> <quantity>
//   MARKET <id> <BUY|SELL> <quantity>
//   CANCEL <id>
//   PRINT
// Returns nullopt if the line is malformed. This checks syntax only: a zero quantity or an unknown
// ID parses fine and is rejected by the book.
std::optional<Command> parse_command(std::string_view line);

}  // namespace ob
