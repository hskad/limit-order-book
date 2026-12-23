#include "orderbook/order_book.hpp"

#include <gtest/gtest.h>

#include <limits>
#include <optional>
#include <type_traits>
#include <vector>

namespace ob {
namespace {

// A copied book would hold pointers into the original.
static_assert(!std::is_copy_constructible_v<OrderBook>);
static_assert(!std::is_copy_assignable_v<OrderBook>);

using Trades = std::vector<Trade>;
using Levels = std::vector<LevelInfo>;

class OrderBookTest : public ::testing::Test {
protected:
    // Each helper leaves only its own trades in `trades`.
    OrderResult limit(OrderId id, Side side, Price price, Quantity quantity) {
        trades.clear();
        return book.add_limit(id, side, price, quantity, trades);
    }

    OrderResult market(OrderId id, Side side, Quantity quantity) {
        trades.clear();
        return book.add_market(id, side, quantity, trades);
    }

    Levels bids() const { return book.depth(Side::Buy, 100); }
    Levels asks() const { return book.depth(Side::Sell, 100); }

    OrderBook book;
    Trades trades;
};

// --- Resting orders and best bid/ask ---

TEST_F(OrderBookTest, EmptyBookHasNoBestPrices) {
    EXPECT_EQ(book.best_bid(), std::nullopt);
    EXPECT_EQ(book.best_ask(), std::nullopt);
    EXPECT_EQ(book.order_count(), 0u);
}

TEST_F(OrderBookTest, BestBidIsHighestAndBestAskIsLowest) {
    limit(1, Side::Buy, 98, 10);
    limit(2, Side::Buy, 99, 20);
    limit(3, Side::Buy, 97, 30);
    limit(4, Side::Sell, 103, 10);
    limit(5, Side::Sell, 101, 20);
    limit(6, Side::Sell, 102, 30);

    EXPECT_EQ(book.best_bid(), (LevelInfo{99, 20}));
    EXPECT_EQ(book.best_ask(), (LevelInfo{101, 20}));
    EXPECT_EQ(bids(), (Levels{{99, 20}, {98, 10}, {97, 30}}));
    EXPECT_EQ(asks(), (Levels{{101, 20}, {102, 30}, {103, 10}}));
}

TEST_F(OrderBookTest, NonCrossingOrderRestsInFull) {
    limit(1, Side::Sell, 101, 10);

    EXPECT_EQ(limit(2, Side::Buy, 100, 7), (OrderResult{Status::Accepted, 0, 7}));
    EXPECT_TRUE(trades.empty());
    EXPECT_EQ(book.order_count(), 2u);
}

TEST_F(OrderBookTest, OrdersAtOnePriceAreAggregated) {
    limit(1, Side::Buy, 100, 10);
    limit(2, Side::Buy, 100, 15);

    EXPECT_EQ(bids(), (Levels{{100, 25}}));
    EXPECT_EQ(book.order_count(), 2u);
}

TEST_F(OrderBookTest, DepthReturnsAtMostTheRequestedLevels) {
    limit(1, Side::Buy, 100, 1);
    limit(2, Side::Buy, 99, 1);
    limit(3, Side::Buy, 98, 1);

    EXPECT_EQ(book.depth(Side::Buy, 2), (Levels{{100, 1}, {99, 1}}));
    EXPECT_TRUE(book.depth(Side::Buy, 0).empty());
}

// --- Matching ---

TEST_F(OrderBookTest, EqualPricesTradeAndEmptyTheBook) {
    limit(1, Side::Sell, 100, 10);

    EXPECT_EQ(limit(2, Side::Buy, 100, 10), (OrderResult{Status::Accepted, 10, 0}));
    EXPECT_EQ(trades, (Trades{{1, 2, 100, 10}}));
    EXPECT_EQ(book.order_count(), 0u);
    EXPECT_EQ(book.best_bid(), std::nullopt);
    EXPECT_EQ(book.best_ask(), std::nullopt);
}

TEST_F(OrderBookTest, IncomingBuyTradesAtTheRestingPrice) {
    limit(1, Side::Sell, 100, 10);
    limit(2, Side::Buy, 105, 10);
    EXPECT_EQ(trades, (Trades{{1, 2, 100, 10}}));
}

TEST_F(OrderBookTest, IncomingSellTradesAtTheRestingPrice) {
    limit(1, Side::Buy, 100, 10);
    limit(2, Side::Sell, 95, 10);
    EXPECT_EQ(trades, (Trades{{1, 2, 100, 10}}));
}

TEST_F(OrderBookTest, UnfilledPartOfIncomingOrderRestsAtItsLimit) {
    limit(1, Side::Sell, 100, 4);

    EXPECT_EQ(limit(2, Side::Buy, 101, 10), (OrderResult{Status::Accepted, 4, 6}));
    EXPECT_EQ(book.best_bid(), (LevelInfo{101, 6}));
    EXPECT_EQ(book.best_ask(), std::nullopt);
}

TEST_F(OrderBookTest, PartiallyFilledRestingOrderKeepsItsPriority) {
    limit(1, Side::Sell, 100, 10);
    limit(2, Side::Sell, 100, 10);

    limit(3, Side::Buy, 100, 4);
    EXPECT_EQ(trades, (Trades{{1, 3, 100, 4}}));
    EXPECT_EQ(book.best_ask(), (LevelInfo{100, 16}));

    limit(4, Side::Buy, 100, 8);
    EXPECT_EQ(trades, (Trades{{1, 4, 100, 6}, {2, 4, 100, 2}}));
}

TEST_F(OrderBookTest, EarlierOrderTradesFirstAtTheSamePrice) {
    limit(9, Side::Buy, 100, 5);
    limit(1, Side::Buy, 100, 5);
    limit(5, Side::Buy, 100, 5);

    limit(10, Side::Sell, 100, 15);
    EXPECT_EQ(trades, (Trades{{9, 10, 100, 5}, {1, 10, 100, 5}, {5, 10, 100, 5}}));
}

TEST_F(OrderBookTest, BetterPriceTradesBeforeEarlierOrder) {
    limit(1, Side::Sell, 101, 5);
    limit(2, Side::Sell, 100, 5);

    limit(3, Side::Buy, 101, 5);
    EXPECT_EQ(trades, (Trades{{2, 3, 100, 5}}));
}

TEST_F(OrderBookTest, LimitOrderSweepsLevelsAndStopsAtItsLimit) {
    limit(1, Side::Sell, 100, 5);
    limit(2, Side::Sell, 101, 5);
    limit(3, Side::Sell, 102, 5);

    EXPECT_EQ(limit(4, Side::Buy, 101, 20), (OrderResult{Status::Accepted, 10, 10}));
    EXPECT_EQ(trades, (Trades{{1, 4, 100, 5}, {2, 4, 101, 5}}));
    EXPECT_EQ(book.best_bid(), (LevelInfo{101, 10}));
    EXPECT_EQ(book.best_ask(), (LevelInfo{102, 5}));
}

TEST_F(OrderBookTest, TradesAreAppendedToTheCallersVector) {
    limit(1, Side::Sell, 100, 5);
    limit(2, Side::Sell, 101, 5);

    trades.clear();
    book.add_limit(3, Side::Buy, 100, 5, trades);
    book.add_limit(4, Side::Buy, 101, 5, trades);
    EXPECT_EQ(trades, (Trades{{1, 3, 100, 5}, {2, 4, 101, 5}}));
}

// --- Market orders ---

TEST_F(OrderBookTest, MarketBuySweepsAsksFromTheLowest) {
    limit(1, Side::Sell, 200, 5);
    limit(2, Side::Sell, 100, 5);

    EXPECT_EQ(market(3, Side::Buy, 8), (OrderResult{Status::Accepted, 8, 0}));
    EXPECT_EQ(trades, (Trades{{2, 3, 100, 5}, {1, 3, 200, 3}}));
    EXPECT_EQ(asks(), (Levels{{200, 2}}));
}

TEST_F(OrderBookTest, MarketSellSweepsBidsFromTheHighest) {
    limit(1, Side::Buy, 50, 5);
    limit(2, Side::Buy, 100, 5);

    EXPECT_EQ(market(3, Side::Sell, 8), (OrderResult{Status::Accepted, 8, 0}));
    EXPECT_EQ(trades, (Trades{{2, 3, 100, 5}, {1, 3, 50, 3}}));
    EXPECT_EQ(bids(), (Levels{{50, 2}}));
}

TEST_F(OrderBookTest, UnfilledMarketQuantityIsCancelledNotRested) {
    limit(1, Side::Sell, 100, 5);

    EXPECT_EQ(market(2, Side::Buy, 8), (OrderResult{Status::Accepted, 5, 3}));
    EXPECT_EQ(book.order_count(), 0u);
    EXPECT_EQ(book.best_bid(), std::nullopt);
    EXPECT_EQ(book.cancel(2), Status::UnknownOrderId);
}

TEST_F(OrderBookTest, MarketOrderOnAnEmptyBookDoesNothing) {
    EXPECT_EQ(market(1, Side::Buy, 8), (OrderResult{Status::Accepted, 0, 8}));
    EXPECT_TRUE(trades.empty());
    EXPECT_EQ(book.order_count(), 0u);
}

// --- Cancels ---

TEST_F(OrderBookTest, CancellingTheBestLevelExposesTheNext) {
    limit(1, Side::Buy, 100, 5);
    limit(2, Side::Buy, 99, 7);
    limit(3, Side::Sell, 101, 5);
    limit(4, Side::Sell, 102, 7);

    EXPECT_EQ(book.cancel(1), Status::Accepted);
    EXPECT_EQ(book.best_bid(), (LevelInfo{99, 7}));
    EXPECT_EQ(book.cancel(3), Status::Accepted);
    EXPECT_EQ(book.best_ask(), (LevelInfo{102, 7}));
    EXPECT_EQ(book.order_count(), 2u);
}

TEST_F(OrderBookTest, CancellingFromTheMiddleKeepsTheQueueOrder) {
    limit(1, Side::Sell, 100, 5);
    limit(2, Side::Sell, 100, 6);
    limit(3, Side::Sell, 100, 7);

    EXPECT_EQ(book.cancel(2), Status::Accepted);
    EXPECT_EQ(book.best_ask(), (LevelInfo{100, 12}));

    market(4, Side::Buy, 12);
    EXPECT_EQ(trades, (Trades{{1, 4, 100, 5}, {3, 4, 100, 7}}));
}

TEST_F(OrderBookTest, CancellingBothEndsOfTheQueueLeavesTheRest) {
    limit(1, Side::Sell, 100, 5);
    limit(2, Side::Sell, 100, 6);
    limit(3, Side::Sell, 100, 7);

    EXPECT_EQ(book.cancel(1), Status::Accepted);
    EXPECT_EQ(book.cancel(3), Status::Accepted);
    limit(4, Side::Sell, 100, 8);

    market(5, Side::Buy, 14);
    EXPECT_EQ(trades, (Trades{{2, 5, 100, 6}, {4, 5, 100, 8}}));
}

TEST_F(OrderBookTest, CancellingAPartiallyFilledOrderRemovesTheRemainder) {
    limit(1, Side::Buy, 100, 10);
    market(2, Side::Sell, 4);

    EXPECT_EQ(book.cancel(1), Status::Accepted);
    EXPECT_EQ(book.best_bid(), std::nullopt);
    EXPECT_EQ(book.order_count(), 0u);
}

TEST_F(OrderBookTest, CancelRejectsUnknownFilledAndAlreadyCancelledOrders) {
    EXPECT_EQ(book.cancel(1), Status::UnknownOrderId);

    limit(1, Side::Buy, 100, 5);
    EXPECT_EQ(book.cancel(1), Status::Accepted);
    EXPECT_EQ(book.cancel(1), Status::UnknownOrderId);

    limit(2, Side::Buy, 100, 5);
    market(3, Side::Sell, 5);
    EXPECT_EQ(book.cancel(2), Status::UnknownOrderId);
}

// --- Invalid input ---

TEST_F(OrderBookTest, ZeroQuantityIsRejected) {
    limit(1, Side::Sell, 100, 5);

    EXPECT_EQ(limit(2, Side::Buy, 100, 0), (OrderResult{Status::ZeroQuantity, 0, 0}));
    EXPECT_EQ(market(3, Side::Buy, 0), (OrderResult{Status::ZeroQuantity, 0, 0}));
    EXPECT_TRUE(trades.empty());
    EXPECT_EQ(asks(), (Levels{{100, 5}}));
    EXPECT_EQ(book.order_count(), 1u);
}

TEST_F(OrderBookTest, DuplicateIdIsRejectedAndLeavesTheBookUnchanged) {
    limit(1, Side::Buy, 100, 5);
    limit(2, Side::Sell, 105, 5);

    EXPECT_EQ(limit(1, Side::Buy, 105, 5), (OrderResult{Status::DuplicateOrderId, 0, 0}));
    EXPECT_EQ(market(1, Side::Buy, 5), (OrderResult{Status::DuplicateOrderId, 0, 0}));
    EXPECT_TRUE(trades.empty());
    EXPECT_EQ(bids(), (Levels{{100, 5}}));
    EXPECT_EQ(asks(), (Levels{{105, 5}}));
}

TEST_F(OrderBookTest, IdMayBeReusedOnceItsOrderIsFinished) {
    limit(1, Side::Buy, 100, 5);
    book.cancel(1);
    EXPECT_EQ(limit(1, Side::Buy, 101, 5).status, Status::Accepted);

    market(2, Side::Sell, 5);  // fills order 1
    EXPECT_EQ(limit(1, Side::Sell, 102, 5).status, Status::Accepted);
    EXPECT_EQ(limit(2, Side::Sell, 103, 5).status, Status::Accepted);
}

// --- Numeric limits ---

TEST_F(OrderBookTest, NegativeAndExtremePricesAreOrdinaryPrices) {
    constexpr Price lowest = std::numeric_limits<Price>::min();
    constexpr Price highest = std::numeric_limits<Price>::max();
    limit(1, Side::Buy, -5, 1);
    limit(2, Side::Buy, lowest, 1);
    limit(3, Side::Sell, highest, 1);
    EXPECT_EQ(book.best_bid(), (LevelInfo{-5, 1}));
    EXPECT_EQ(book.best_ask(), (LevelInfo{highest, 1}));

    market(4, Side::Sell, 2);
    EXPECT_EQ(trades, (Trades{{1, 4, -5, 1}, {2, 4, lowest, 1}}));
}

TEST_F(OrderBookTest, LevelTotalCanExceedOneOrdersMaximumQuantity) {
    constexpr Quantity largest = std::numeric_limits<Quantity>::max();
    limit(1, Side::Buy, 100, largest);
    limit(2, Side::Buy, 100, largest);

    EXPECT_EQ(book.best_bid(), (LevelInfo{100, TotalQuantity{largest} * 2}));
    EXPECT_EQ(market(3, Side::Sell, largest), (OrderResult{Status::Accepted, largest, 0}));
    EXPECT_EQ(book.best_bid(), (LevelInfo{100, largest}));
}

}  // namespace
}  // namespace ob
