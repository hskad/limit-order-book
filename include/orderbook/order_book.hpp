#pragma once

#include <cstddef>
#include <functional>
#include <list>
#include <map>
#include <optional>
#include <unordered_map>
#include <vector>

#include "orderbook/types.hpp"

namespace ob {

// A single-instrument, single-threaded limit order book with price-time priority matching.
//
// Trades are appended to a vector supplied by the caller. The caller can clear and reuse one vector
// for every call, so reporting trades does not allocate memory once that vector has grown.
class OrderBook {
public:
    OrderBook() = default;

    // The index points into the book's own levels, so a member-by-member copy would point into the
    // original book. Nothing here needs copies, so they are disabled (and moves with them).
    OrderBook(const OrderBook&) = delete;
    OrderBook& operator=(const OrderBook&) = delete;

    // Matches against the other side at `price` or better, then rests whatever is left.
    OrderResult add_limit(OrderId id, Side side, Price price, Quantity quantity,
                          std::vector<Trade>& trades);

    // Matches against the other side at any price. Whatever is left is cancelled, never rested, and
    // is reported as OrderResult::remaining.
    OrderResult add_market(OrderId id, Side side, Quantity quantity, std::vector<Trade>& trades);

    // Removes a resting order. An order that has already filled is unknown.
    Status cancel(OrderId id);

    // Highest bid and lowest ask, or nullopt if that side is empty.
    std::optional<LevelInfo> best_bid() const;
    std::optional<LevelInfo> best_ask() const;

    // The best `max_levels` price levels on one side, best first.
    std::vector<LevelInfo> depth(Side side, std::size_t max_levels) const;

    // Number of resting orders.
    std::size_t order_count() const { return index_.size(); }

private:
    struct Order {
        OrderId id;
        Quantity quantity;  // what is still unfilled
    };

    struct PriceLevel {
        std::list<Order> orders;           // front = oldest = first to trade
        TotalQuantity total_quantity = 0;  // cached sum of orders' quantities
    };

    // Where a resting order lives. std::list iterators stay valid while other elements are
    // inserted or erased, which is what makes it safe to store one here.
    struct OrderLocation {
        Side side;
        Price price;
        std::list<Order>::iterator position;
    };

    // Both maps are ordered best price first, so begin() is always the top of the book.
    using Bids = std::map<Price, PriceLevel, std::greater<Price>>;
    using Asks = std::map<Price, PriceLevel, std::less<Price>>;

    // The input checks shared by limit and market orders. An ID is a duplicate if an order with that
    // ID is resting now; IDs of finished orders are forgotten and may be used again.
    Status validate(OrderId id, Quantity quantity) const;

    // Fills `quantity` against `levels`, best price first and oldest order first, for as long as
    // `crosses(best price)` holds. Returns the quantity left unfilled.
    template <typename Levels, typename Crosses>
    Quantity match(Levels& levels, Crosses crosses, OrderId incoming_id, Quantity quantity,
                   std::vector<Trade>& trades);

    void rest(OrderId id, Side side, Price price, Quantity quantity);

    template <typename Levels>
    static void remove(Levels& levels, const OrderLocation& location);

    Bids bids_;
    Asks asks_;
    std::unordered_map<OrderId, OrderLocation> index_;
};

}  // namespace ob
