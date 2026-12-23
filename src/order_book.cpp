#include "orderbook/order_book.hpp"

#include <iterator>

namespace ob {

namespace {

template <typename Levels>
std::optional<LevelInfo> best_level(const Levels& levels) {
    if (levels.empty()) {
        return std::nullopt;
    }
    const auto& [price, level] = *levels.begin();
    return LevelInfo{price, level.total_quantity};
}

}  // namespace

OrderResult OrderBook::add_limit(OrderId id, Side side, Price price, Quantity quantity) {
    if (quantity == 0) {
        return {Status::ZeroQuantity};
    }
    if (index_.contains(id)) {
        return {Status::DuplicateOrderId};
    }
    rest(id, side, price, quantity);
    return {Status::Accepted, 0, quantity};
}

void OrderBook::rest(OrderId id, Side side, Price price, Quantity quantity) {
    // operator[] creates the level if this is the first order at the price.
    PriceLevel& level = side == Side::Buy ? bids_[price] : asks_[price];
    level.orders.push_back({id, quantity});
    level.total_quantity += quantity;
    index_.emplace(id, OrderLocation{side, price, std::prev(level.orders.end())});
}

std::optional<LevelInfo> OrderBook::best_bid() const { return best_level(bids_); }

std::optional<LevelInfo> OrderBook::best_ask() const { return best_level(asks_); }

}  // namespace ob
