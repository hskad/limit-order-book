#include "orderbook/order_book.hpp"

#include <algorithm>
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

OrderResult OrderBook::add_limit(OrderId id, Side side, Price price, Quantity quantity,
                                 std::vector<Trade>& trades) {
    if (quantity == 0) {
        return {Status::ZeroQuantity};
    }
    if (index_.contains(id)) {
        return {Status::DuplicateOrderId};
    }

    Quantity remaining = 0;
    if (side == Side::Buy) {
        const auto crosses = [price](Price best_ask) { return best_ask <= price; };
        remaining = match(asks_, crosses, id, quantity, trades);
    } else {
        const auto crosses = [price](Price best_bid) { return best_bid >= price; };
        remaining = match(bids_, crosses, id, quantity, trades);
    }

    if (remaining > 0) {
        rest(id, side, price, remaining);
    }
    return {Status::Accepted, quantity - remaining, remaining};
}

template <typename Levels, typename Crosses>
Quantity OrderBook::match(Levels& levels, Crosses crosses, OrderId incoming_id, Quantity quantity,
                          std::vector<Trade>& trades) {
    while (quantity > 0 && !levels.empty()) {
        const auto best = levels.begin();
        const Price price = best->first;
        PriceLevel& level = best->second;
        if (!crosses(price)) {
            break;
        }

        while (quantity > 0 && !level.orders.empty()) {
            Order& resting = level.orders.front();
            const Quantity traded = std::min(quantity, resting.quantity);
            trades.push_back({resting.id, incoming_id, price, traded});

            quantity -= traded;
            resting.quantity -= traded;
            level.total_quantity -= traded;

            // A partially filled order stays at the front, so it keeps its time priority.
            if (resting.quantity == 0) {
                index_.erase(resting.id);  // must come first: pop_front destroys `resting`
                level.orders.pop_front();
            }
        }

        if (level.orders.empty()) {
            levels.erase(best);
        }
    }
    return quantity;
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
