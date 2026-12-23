#pragma once

#include <cstddef>
#include <functional>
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

    // Orders and levels point at each other, so a member-by-member copy would point into the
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
    std::size_t order_count() const { return orders_.size(); }

private:
    struct PriceLevel;

    // A resting order is also a node in its level's queue: it holds the queue's links itself.
    // Pointing at the level means a cancel does not have to search the map for it.
    struct Order {
        OrderId id;
        PriceLevel* level;
        Order* previous;    // next older order at this price, nullptr at the front
        Order* next;        // next newer order at this price, nullptr at the back
        Quantity quantity;  // what is still unfilled
        Side side;
    };

    // All orders at one price, as a doubly linked list in arrival order. The level links orders
    // together but does not own them: `orders_` does.
    struct PriceLevel {
        Price price = 0;
        TotalQuantity total_quantity = 0;  // cached sum of the orders' quantities
        Order* front = nullptr;            // oldest = first to trade
        Order* back = nullptr;

        bool empty() const { return front == nullptr; }
        void push_back(Order& order);
        void unlink(Order& order);  // works anywhere in the queue, in constant time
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


    Bids bids_;
    Asks asks_;

    // Owns every resting order. The links and level pointers above rely on both std::map and
    // std::unordered_map never moving an element once it is inserted, not even when rehashing.
    std::unordered_map<OrderId, Order> orders_;
};

}  // namespace ob
