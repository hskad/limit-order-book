#include "orderbook/order_book.hpp"

#include <algorithm>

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

template <typename Levels>
std::vector<LevelInfo> top_levels(const Levels& levels, std::size_t max_levels) {
    std::vector<LevelInfo> result;
    for (const auto& [price, level] : levels) {
        if (result.size() == max_levels) {
            break;
        }
        result.push_back({price, level.total_quantity});
    }
    return result;
}

}  // namespace

void OrderBook::PriceLevel::push_back(Order& order) {
    order.previous = back;
    order.next = nullptr;
    if (back != nullptr) {
        back->next = &order;
    } else {
        front = &order;
    }
    back = &order;
}

void OrderBook::PriceLevel::unlink(Order& order) {
    if (order.previous != nullptr) {
        order.previous->next = order.next;
    } else {
        front = order.next;
    }
    if (order.next != nullptr) {
        order.next->previous = order.previous;
    } else {
        back = order.previous;
    }
}

Status OrderBook::validate(OrderId id, Quantity quantity) const {
    if (quantity == 0) {
        return Status::ZeroQuantity;
    }
    if (orders_.contains(id)) {
        return Status::DuplicateOrderId;
    }
    return Status::Accepted;
}

OrderResult OrderBook::add_limit(OrderId id, Side side, Price price, Quantity quantity,
                                 std::vector<Trade>& trades) {
    if (const Status status = validate(id, quantity); status != Status::Accepted) {
        return {status};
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

OrderResult OrderBook::add_market(OrderId id, Side side, Quantity quantity,
                                  std::vector<Trade>& trades) {
    if (const Status status = validate(id, quantity); status != Status::Accepted) {
        return {status};
    }

    const auto any_price = [](Price) { return true; };
    const Quantity remaining = side == Side::Buy ? match(asks_, any_price, id, quantity, trades)
                                                 : match(bids_, any_price, id, quantity, trades);
    return {Status::Accepted, quantity - remaining, remaining};
}

Status OrderBook::cancel(OrderId id) {
    const auto found = orders_.find(id);
    if (found == orders_.end()) {
        return Status::UnknownOrderId;
    }

    Order& order = found->second;
    PriceLevel& level = *order.level;
    const Side side = order.side;
    level.total_quantity -= order.quantity;
    level.unlink(order);
    orders_.erase(found);  // destroys `order`

    // Empty levels are never kept, so begin() is always a price with real quantity. This is the only
    // case in which a cancel has to search the map.
    if (level.empty()) {
        // Copied because erase(level.price) would pass a reference into the level it destroys.
        const Price price = level.price;
        if (side == Side::Buy) {
            bids_.erase(price);
        } else {
            asks_.erase(price);
        }
    }
    return Status::Accepted;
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

        while (quantity > 0 && !level.empty()) {
            Order& resting = *level.front;
            const Quantity traded = std::min(quantity, resting.quantity);
            trades.push_back({resting.id, incoming_id, price, traded});

            quantity -= traded;
            resting.quantity -= traded;
            level.total_quantity -= traded;

            // A partially filled order stays at the front, so it keeps its time priority.
            if (resting.quantity == 0) {
                level.unlink(resting);
                // Copied because erase(resting.id) would pass a reference into the order it destroys.
                const OrderId id = resting.id;
                orders_.erase(id);
            }
        }

        if (level.empty()) {
            levels.erase(best);
        }
    }
    return quantity;
}

void OrderBook::rest(OrderId id, Side side, Price price, Quantity quantity) {
    // operator[] creates the level if this is the first order at the price.
    PriceLevel& level = side == Side::Buy ? bids_[price] : asks_[price];
    level.price = price;
    level.total_quantity += quantity;

    const auto [position, inserted] =
        orders_.try_emplace(id, Order{id, &level, nullptr, nullptr, quantity, side});
    level.push_back(position->second);
}

std::optional<LevelInfo> OrderBook::best_bid() const { return best_level(bids_); }

std::optional<LevelInfo> OrderBook::best_ask() const { return best_level(asks_); }

std::vector<LevelInfo> OrderBook::depth(Side side, std::size_t max_levels) const {
    return side == Side::Buy ? top_levels(bids_, max_levels) : top_levels(asks_, max_levels);
}

}  // namespace ob
