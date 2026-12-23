#include "command.hpp"

#include <gtest/gtest.h>

#include <optional>

namespace ob {
namespace {

TEST(ParseCommandTest, ParsesEveryCommand) {
    EXPECT_EQ(parse_command("LIMIT 1 BUY 100 5"), Command(LimitCommand{1, Side::Buy, 100, 5}));
    EXPECT_EQ(parse_command("LIMIT 2 SELL -3 5"), Command(LimitCommand{2, Side::Sell, -3, 5}));
    EXPECT_EQ(parse_command("MARKET 3 SELL 7"), Command(MarketCommand{3, Side::Sell, 7}));
    EXPECT_EQ(parse_command("CANCEL 4"), Command(CancelCommand{4}));
    EXPECT_EQ(parse_command("PRINT"), Command(PrintCommand{}));
}

TEST(ParseCommandTest, IgnoresExtraWhitespaceAndWindowsLineEndings) {
    EXPECT_EQ(parse_command("  CANCEL \t 4 \r"), Command(CancelCommand{4}));
}

TEST(ParseCommandTest, LeavesZeroQuantityForTheBookToReject) {
    EXPECT_EQ(parse_command("MARKET 1 BUY 0"), Command(MarketCommand{1, Side::Buy, 0}));
}

TEST(ParseCommandTest, RejectsMalformedLines) {
    for (const char* line : {
             "",                               // nothing
             "   ",                            // only whitespace
             "HELLO 1",                        // unknown command
             "limit 1 BUY 100 5",              // wrong case
             "LIMIT 1 BUY 100",                // missing field
             "LIMIT 1 BUY 100 5 6",            // extra field
             "LIMIT 1 HOLD 100 5",             // bad side
             "LIMIT 1 BUY 100.5 5",            // price is not a whole number of ticks
             "LIMIT 1 BUY 100 -5",             // negative quantity
             "LIMIT 1 BUY 100 4294967296",     // quantity does not fit in 32 bits
             "LIMIT -1 BUY 100 5",             // negative ID
             "MARKET 1 BUY",                   // missing field
             "CANCEL x",                       // not a number
             "CANCEL 18446744073709551616",    // ID does not fit in 64 bits
             "PRINT 1",                        // extra field
         }) {
        EXPECT_EQ(parse_command(line), std::nullopt) << '"' << line << '"';
    }
}

}  // namespace
}  // namespace ob
