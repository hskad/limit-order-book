// Feeds identical random operations to OrderBook and BruteForceBook and requires identical results
// after every single one.

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <ostream>
#include <random>
#include <vector>

#include "brute_force_book.hpp"
#include "orderbook/order_book.hpp"

namespace ob {
namespace {

struct Scenario {
    std::uint64_t seed;
    Price price_range;       // fewer distinct prices means longer queues and more crossing
    Quantity max_quantity;   // large sizes relative to the book mean more multi-level sweeps
    unsigned cancel_percent;

    // GoogleTest uses this to print the parameters of a failing scenario.
    friend void PrintTo(const Scenario& s, std::ostream* out) {
        *out << "seed " << s.seed << ", price range " << s.price_range << ", max quantity "
             << s.max_quantity << ", cancels " << s.cancel_percent << '%';
    }
};

class RandomisedTest : public ::testing::TestWithParam<Scenario> {};

TEST_P(RandomisedTest, AgreesWithBruteForceBook) {
    constexpr int operations = 20'000;
    constexpr std::size_t all_levels = std::numeric_limits<std::size_t>::max();
    const Scenario scenario = GetParam();

    std::mt19937_64 rng(scenario.seed);
    const auto random_below = [&rng](std::uint64_t n) { return rng() % n; };

    OrderBook book;
    BruteForceBook reference;
    std::vector<Trade> trades;
    std::vector<Trade> expected_trades;
    OrderId next_id = 1;
    std::size_t total_trades = 0;

    for (int i = 0; i < operations; ++i) {
        SCOPED_TRACE(::testing::Message() << "operation " << i);
        trades.clear();
        expected_trades.clear();

        const std::size_t live = reference.order_count();
        if (random_below(100) < scenario.cancel_percent) {
            // Usually cancel a live order. Sometimes pick any past or future ID, most of which are
            // unknown.
            const OrderId id = live > 0 && random_below(10) != 0
                                   ? reference.id_at(random_below(live))
                                   : 1 + random_below(next_id + 10);
            ASSERT_EQ(book.cancel(id), reference.cancel(id));
        } else {
            // About 2% of orders reuse a live ID and about 2% have zero quantity.
            const bool duplicate = live > 0 && random_below(50) == 0;
            const OrderId id = duplicate ? reference.id_at(random_below(live)) : next_id++;
            const Side side = random_below(2) == 0 ? Side::Buy : Side::Sell;
            const auto quantity =
                random_below(50) == 0
                    ? Quantity{0}
                    : static_cast<Quantity>(1 + random_below(scenario.max_quantity));

            if (random_below(100) < 15) {
                ASSERT_EQ(book.add_market(id, side, quantity, trades),
                          reference.add_market(id, side, quantity, expected_trades));
            } else {
                // Centred on zero, so negative prices are covered too.
                const Price price =
                    static_cast<Price>(
                        random_below(static_cast<std::uint64_t>(scenario.price_range))) -
                    scenario.price_range / 2;
                ASSERT_EQ(book.add_limit(id, side, price, quantity, trades),
                          reference.add_limit(id, side, price, quantity, expected_trades));
            }
        }

        ASSERT_EQ(trades, expected_trades);
        total_trades += trades.size();

        const std::vector<LevelInfo> bids = book.depth(Side::Buy, all_levels);
        const std::vector<LevelInfo> asks = book.depth(Side::Sell, all_levels);
        ASSERT_EQ(bids, reference.depth(Side::Buy, all_levels));
        ASSERT_EQ(asks, reference.depth(Side::Sell, all_levels));
        ASSERT_EQ(book.order_count(), reference.order_count());

        // best_bid() and best_ask() must agree with depth(), and the book must never be crossed.
        ASSERT_EQ(book.best_bid().has_value(), !bids.empty());
        ASSERT_EQ(book.best_ask().has_value(), !asks.empty());
        if (!bids.empty()) {
            ASSERT_EQ(*book.best_bid(), bids.front());
        }
        if (!asks.empty()) {
            ASSERT_EQ(*book.best_ask(), asks.front());
        }
        if (!bids.empty() && !asks.empty()) {
            ASSERT_LT(bids.front().price, asks.front().price);
        }
    }

    // Guards against a generator change that quietly stops exercising the matching code.
    EXPECT_GT(total_trades, 1'000u);

    // Depth hides the order of each queue. Sweeping both sides reveals it, order by order.
    trades.clear();
    expected_trades.clear();
    constexpr Quantity everything = std::numeric_limits<Quantity>::max();
    for (const Side side : {Side::Buy, Side::Sell}) {
        const OrderId id = next_id++;
        ASSERT_EQ(book.add_market(id, side, everything, trades),
                  reference.add_market(id, side, everything, expected_trades));
    }
    EXPECT_EQ(trades, expected_trades);
    EXPECT_EQ(book.order_count(), 0u);
}

INSTANTIATE_TEST_SUITE_P(Scenarios, RandomisedTest,
                         ::testing::Values(Scenario{1, 10, 50, 30},     // few prices, long queues
                                           Scenario{2, 10, 50, 45},     // same, but a thin book
                                           Scenario{3, 200, 100, 30},   // many levels
                                           Scenario{4, 200, 100, 45},   //
                                           Scenario{5, 50, 5, 40},      // small sizes
                                           Scenario{6, 50, 5'000, 40},  // large size differences
                                           Scenario{7, 1, 20, 35},      // a single price
                                           Scenario{8, 100'000, 100, 30}));  // sparse prices

}  // namespace
}  // namespace ob
