#pragma once

#include <algorithm>
#include <cstddef>
#include <map>
#include <optional>
#include <vector>

#include "orderbook/types.hpp"

namespace ob {

// The simplest order book that could be correct: every resting order sits in one vector, in arrival
// order, and every operation scans all of it. It is O(n) per step on purpose. Because it shares no
// data structures or matching code with OrderBook, a bug is unlikely to appear in both.
class BruteForceBook {
public:
    OrderResult add_limit(OrderId id, Side side, Price price, Quantity quantity,
                          std::vector<Trade>& trades) {
        return add(id, side, price, quantity, trades);
    }

    OrderResult add_market(OrderId id, Side side, Quantity quantity, std::vector<Trade>& trades) {
        return add(id, side, std::nullopt, quantity, trades);
    }

    Status cancel(OrderId id) {
        for (std::size_t i = 0; i < orders_.size(); ++i) {
            if (orders_[i].id == id) {
                erase(i);
                return Status::Accepted;
            }
        }
        return Status::UnknownOrderId;
    }

    std::vector<LevelInfo> depth(Side side, std::size_t max_levels) const {
        std::map<Price, TotalQuantity> totals;
        for (const Order& order : orders_) {
            if (order.side == side) {
                totals[order.price] += order.quantity;
            }
        }
        std::vector<LevelInfo> levels;
        for (const auto& [price, quantity] : totals) {
            levels.push_back({price, quantity});
        }
        if (side == Side::Buy) {
            std::reverse(levels.begin(), levels.end());
        }
        levels.resize(std::min(levels.size(), max_levels));
        return levels;
    }

    std::size_t order_count() const { return orders_.size(); }

    // The caller must check order_count() > index first.
    OrderId id_at(std::size_t index) const { return orders_[index].id; }

private:
    struct Order {
        OrderId id;
        Side side;
        Price price;
        Quantity quantity;
    };

    // A market order is one with no limit price.
    OrderResult add(OrderId id, Side side, std::optional<Price> limit, Quantity quantity,
                    std::vector<Trade>& trades) {
        if (quantity == 0) {
            return {Status::ZeroQuantity};
        }
        for (const Order& order : orders_) {
            if (order.id == id) {
                return {Status::DuplicateOrderId};
            }
        }

        Quantity remaining = quantity;
        while (remaining > 0) {
            const std::optional<std::size_t> best = best_match(side, limit);
            if (!best) {
                break;
            }
            Order& resting = orders_[*best];
            const Quantity traded = std::min(remaining, resting.quantity);
            trades.push_back({resting.id, id, resting.price, traded});
            remaining -= traded;
            resting.quantity -= traded;
            if (resting.quantity == 0) {
                erase(*best);
            }
        }

        if (remaining > 0 && limit) {
            orders_.push_back({id, side, *limit, remaining});
        }
        return {Status::Accepted, quantity - remaining, remaining};
    }

    // The order that an incoming order on `side` should trade with next. Only a strictly better
    // price replaces the current choice, so among equal prices the earliest order wins.
    std::optional<std::size_t> best_match(Side side, std::optional<Price> limit) const {
        std::optional<std::size_t> best;
        for (std::size_t i = 0; i < orders_.size(); ++i) {
            const Order& order = orders_[i];
            if (order.side == side) {
                continue;
            }
            if (limit && (side == Side::Buy ? order.price > *limit : order.price < *limit)) {
                continue;
            }
            if (!best || (side == Side::Buy ? order.price < orders_[*best].price
                                            : order.price > orders_[*best].price)) {
                best = i;
            }
        }
        return best;
    }

    void erase(std::size_t index) {
        orders_.erase(orders_.begin() + static_cast<std::ptrdiff_t>(index));
    }

    std::vector<Order> orders_;
};

}  // namespace ob
