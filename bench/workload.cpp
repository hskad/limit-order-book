#include "workload.hpp"

#include <algorithm>
#include <random>

#include "orderbook/order_book.hpp"

namespace ob::bench {

namespace {

class Generator {
public:
    explicit Generator(std::uint64_t seed) : rng_(seed) {}

    // Setup orders are passive: they rest without trading.
    Operation passive_limit() { return limit(1 + distance()); }

    // One in ten limit orders is priced through the middle and usually trades.
    Operation mixed_limit() {
        return limit(random_below(10) == 0 ? -static_cast<Price>(random_below(5)) : 1 + distance());
    }

    Operation market() {
        Operation operation;
        operation.type = OperationType::Market;
        operation.side = random_side();
        operation.quantity = random_quantity();
        operation.id = next_id_++;
        shadow_.add_market(operation.id, operation.side, operation.quantity, trades_);
        trades_.clear();
        return operation;
    }

    // Cancels an order chosen uniformly from those still resting. `candidates_` also contains
    // orders that have since filled; the shadow book does not know those, so they are dropped and
    // another candidate is drawn.
    Operation cancel() {
        while (!candidates_.empty()) {
            const std::size_t index = random_below(candidates_.size());
            const OrderId id = candidates_[index];
            candidates_[index] = candidates_.back();
            candidates_.pop_back();
            if (shadow_.cancel(id) == Status::Accepted) {
                Operation operation;
                operation.type = OperationType::Cancel;
                operation.id = id;
                return operation;
            }
        }
        return passive_limit();  // nothing left to cancel
    }

    // The middle price takes a one-tick step in either direction every 100 operations on average.
    void move_middle() {
        const std::uint64_t draw = random_below(200);
        if (draw == 0) {
            ++middle_;
        } else if (draw == 1) {
            --middle_;
        }
    }

    std::uint64_t random_below(std::uint64_t n) {
        // std::uniform_int_distribution may give different sequences on different standard
        // libraries. The modulo bias is negligible for such small n.
        return rng_() % n;
    }

private:
    // Ticks away from the middle. The minimum of three uniform draws makes prices near the middle
    // the most common, as in a real book.
    Price distance() {
        return static_cast<Price>(
            std::min({random_below(500), random_below(500), random_below(500)}));
    }

    Operation limit(Price ticks_from_middle) {
        Operation operation;
        operation.type = OperationType::Limit;
        operation.side = random_side();
        operation.quantity = random_quantity();
        operation.id = next_id_++;
        operation.price = operation.side == Side::Buy ? middle_ - ticks_from_middle
                                                      : middle_ + ticks_from_middle;
        shadow_.add_limit(operation.id, operation.side, operation.price, operation.quantity,
                          trades_);
        trades_.clear();
        candidates_.push_back(operation.id);
        return operation;
    }

    Side random_side() { return random_below(2) == 0 ? Side::Buy : Side::Sell; }
    Quantity random_quantity() { return static_cast<Quantity>(1 + random_below(100)); }

    std::mt19937_64 rng_;
    OrderBook shadow_;  // tells us which orders are still resting
    std::vector<Trade> trades_;
    std::vector<OrderId> candidates_;
    OrderId next_id_ = 1;
    Price middle_ = 100'000;
};

}  // namespace

Workload make_workload(const WorkloadConfig& config) {
    Generator generator(config.seed);
    Workload workload;

    workload.setup.reserve(config.initial_orders);
    for (std::size_t i = 0; i < config.initial_orders; ++i) {
        workload.setup.push_back(generator.passive_limit());
    }

    workload.measured.reserve(config.operations);
    for (std::size_t i = 0; i < config.operations; ++i) {
        generator.move_middle();
        const std::uint64_t draw = generator.random_below(100);
        if (draw < config.limit_percent) {
            workload.measured.push_back(generator.mixed_limit());
        } else if (draw < config.limit_percent + config.market_percent) {
            workload.measured.push_back(generator.market());
        } else {
            workload.measured.push_back(generator.cancel());
        }
    }
    return workload;
}

}  // namespace ob::bench
