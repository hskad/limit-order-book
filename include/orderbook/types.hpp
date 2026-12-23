#pragma once

#include <cstdint>

namespace ob {

using OrderId = std::uint64_t;

// A price is a whole number of ticks, never a floating point value: 0.1 + 0.2 != 0.3 in binary
// floating point, and prices are compared for equality and used as map keys. It is signed because
// real prices can be negative (spreads, power, WTI crude in April 2020).
using Price = std::int64_t;

// One order's size is 32-bit. Sums over a whole price level are 64-bit, so a level would need
// 2^32 maximum-size orders before its total could overflow.
using Quantity = std::uint32_t;
using TotalQuantity = std::uint64_t;

enum class Side : std::uint8_t { Buy, Sell };

enum class Status : std::uint8_t {
    Accepted,
    ZeroQuantity,
    DuplicateOrderId,
    UnknownOrderId,
};

// One fill. The price is always the resting order's price, so any price improvement goes to the
// incoming order.
struct Trade {
    OrderId resting_id = 0;
    OrderId incoming_id = 0;
    Price price = 0;
    Quantity quantity = 0;

    friend bool operator==(const Trade&, const Trade&) = default;
};

// What happened to one incoming order. When accepted, filled + remaining == the submitted quantity.
struct OrderResult {
    Status status = Status::Accepted;
    Quantity filled = 0;
    Quantity remaining = 0;

    friend bool operator==(const OrderResult&, const OrderResult&) = default;
};

// One price level as seen from outside: the price and the total quantity resting there.
struct LevelInfo {
    Price price = 0;
    TotalQuantity quantity = 0;

    friend bool operator==(const LevelInfo&, const LevelInfo&) = default;
};

}  // namespace ob
