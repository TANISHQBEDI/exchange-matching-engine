// Tests for the CSV text forms: enum names (io/text.hpp) and format_price.

#include "matching_engine/events.hpp"
#include "matching_engine/io/text.hpp"
#include "matching_engine/price.hpp"
#include "matching_engine/types.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

#include "printers.hpp"

namespace mx = matching_engine;
namespace io = matching_engine::io;

// ---------------------------------------------------------------------------
// Enum names
// ---------------------------------------------------------------------------

TEST(IoText, NamesEveryEnumeratorAsInTheSpec) {
    EXPECT_EQ(io::to_string(mx::Side::Buy), "BUY");
    EXPECT_EQ(io::to_string(mx::Side::Sell), "SELL");
    EXPECT_EQ(io::to_string(mx::OrderType::Limit), "LIMIT");
    EXPECT_EQ(io::to_string(mx::OrderType::Market), "MARKET");
    EXPECT_EQ(io::to_string(mx::OrderType::Cancel), "CANCEL");
    EXPECT_EQ(io::to_string(mx::OrderType::Modify), "MODIFY");
    EXPECT_EQ(io::to_string(mx::TimeInForce::Gtc), "GTC");
    EXPECT_EQ(io::to_string(mx::TimeInForce::Ioc), "IOC");
    EXPECT_EQ(io::to_string(mx::TimeInForce::Fok), "FOK");
    EXPECT_EQ(io::to_string(mx::ExecStatus::Accepted), "ACCEPTED");
    EXPECT_EQ(io::to_string(mx::ExecStatus::Rejected), "REJECTED");
    EXPECT_EQ(io::to_string(mx::ExecStatus::PartiallyFilled), "PARTIALLY_FILLED");
    EXPECT_EQ(io::to_string(mx::ExecStatus::Filled), "FILLED");
    EXPECT_EQ(io::to_string(mx::ExecStatus::Cancelled), "CANCELLED");
    EXPECT_EQ(io::to_string(mx::ExecStatus::Modified), "MODIFIED");
    EXPECT_EQ(io::to_string(mx::MarketDataEvent::Bbo), "BBO");
    EXPECT_EQ(io::to_string(mx::MarketDataEvent::Trade), "TRADE");
}

TEST(IoText, NamesEveryReasonCodeAsInTheSpec) {
    EXPECT_EQ(io::to_string(mx::Reason::None), ""); // empty CSV field
    EXPECT_EQ(io::to_string(mx::Reason::Malformed), "MALFORMED");
    EXPECT_EQ(io::to_string(mx::Reason::UnknownSymbol), "UNKNOWN_SYMBOL");
    EXPECT_EQ(io::to_string(mx::Reason::DuplicateOrderId), "DUPLICATE_ORDER_ID");
    EXPECT_EQ(io::to_string(mx::Reason::UnknownOrder), "UNKNOWN_ORDER");
    EXPECT_EQ(io::to_string(mx::Reason::NotOwner), "NOT_OWNER");
    EXPECT_EQ(io::to_string(mx::Reason::InvalidQuantity), "INVALID_QUANTITY");
    EXPECT_EQ(io::to_string(mx::Reason::QtyNotOnLot), "QTY_NOT_ON_LOT");
    EXPECT_EQ(io::to_string(mx::Reason::InvalidPrice), "INVALID_PRICE");
    EXPECT_EQ(io::to_string(mx::Reason::PriceNotOnTick), "PRICE_NOT_ON_TICK");
    EXPECT_EQ(io::to_string(mx::Reason::PriceOutOfBand), "PRICE_OUT_OF_BAND");
    EXPECT_EQ(io::to_string(mx::Reason::InvalidTif), "INVALID_TIF");
    EXPECT_EQ(io::to_string(mx::Reason::TimestampRegression), "TIMESTAMP_REGRESSION");
    EXPECT_EQ(io::to_string(mx::Reason::ClientRequest), "CLIENT_REQUEST");
    EXPECT_EQ(io::to_string(mx::Reason::IocRemainder), "IOC_REMAINDER");
    EXPECT_EQ(io::to_string(mx::Reason::FokUnfillable), "FOK_UNFILLABLE");
    EXPECT_EQ(io::to_string(mx::Reason::NoLiquidity), "NO_LIQUIDITY");
}

TEST(IoText, ParsesTheNamesItPrints) {
    for (const auto side : {mx::Side::Buy, mx::Side::Sell}) {
        EXPECT_EQ(io::parse_side(io::to_string(side)), side);
    }
    for (const auto type : {
             mx::OrderType::Limit,
             mx::OrderType::Market,
             mx::OrderType::Cancel,
             mx::OrderType::Modify,
         }) {
        EXPECT_EQ(io::parse_order_type(io::to_string(type)), type);
    }
    for (const auto tif : {mx::TimeInForce::Gtc, mx::TimeInForce::Ioc, mx::TimeInForce::Fok}) {
        EXPECT_EQ(io::parse_time_in_force(io::to_string(tif)), tif);
    }
}

TEST(IoText, ParsingIsExactAndCaseSensitive) {
    EXPECT_EQ(io::parse_side("buy"), std::nullopt);
    EXPECT_EQ(io::parse_side("Buy"), std::nullopt);
    EXPECT_EQ(io::parse_side(" BUY"), std::nullopt);
    EXPECT_EQ(io::parse_side("BUY "), std::nullopt);
    EXPECT_EQ(io::parse_side(""), std::nullopt);
    EXPECT_EQ(io::parse_order_type("LIMITS"), std::nullopt);
    EXPECT_EQ(io::parse_order_type("LIM"), std::nullopt);
    EXPECT_EQ(io::parse_time_in_force("DAY"), std::nullopt);
}

// ---------------------------------------------------------------------------
// format_price (SPEC §7: exactly four decimals)
// ---------------------------------------------------------------------------

TEST(FormatPrice, PrintsExactlyFourDecimals) {
    EXPECT_EQ(mx::format_price(mx::Price{1'005'000}), "100.5000");
    EXPECT_EQ(mx::format_price(mx::Price{1'000'000}), "100.0000");
    EXPECT_EQ(mx::format_price(mx::Price{1'002'525}), "100.2525");
}

TEST(FormatPrice, PadsSmallFractionsWithZeros) {
    EXPECT_EQ(mx::format_price(mx::Price{1}), "0.0001");
    EXPECT_EQ(mx::format_price(mx::Price{100}), "0.0100");
    EXPECT_EQ(mx::format_price(mx::Price{0}), "0.0000");
}

TEST(FormatPrice, PrintsNegativePrices) {
    EXPECT_EQ(mx::format_price(mx::Price{-1}), "-0.0001");
    EXPECT_EQ(mx::format_price(mx::Price{-1'005'000}), "-100.5000");
}

TEST(FormatPrice, HandlesTheExtremesWithoutOverflow) {
    constexpr auto max = std::numeric_limits<std::int64_t>::max();
    constexpr auto min = std::numeric_limits<std::int64_t>::min();
    EXPECT_EQ(mx::format_price(mx::Price{max}), "922337203685477.5807");
    EXPECT_EQ(mx::format_price(mx::Price{min}), "-922337203685477.5808");
}

TEST(FormatPrice, RoundTripsThroughParsePrice) {
    constexpr auto max = std::numeric_limits<std::int64_t>::max();
    for (const std::int64_t raw : {
             std::int64_t{0},
             std::int64_t{1},
             std::int64_t{-1},
             std::int64_t{99'999},
             std::int64_t{1'005'000},
             max,
             -max,
         }) {
        EXPECT_EQ(mx::parse_price(mx::format_price(mx::Price{raw})), mx::Price{raw}) << raw;
    }
}

TEST(FormatPrice, TheMostNegativePriceIsTheOneThatDoesNotRoundTrip) {
    // parse_price's range is symmetric (+/- int64 max); the most negative
    // int64 is one beyond it. Documented in price.hpp; no valid config band
    // comes anywhere near it.
    const auto lowest = mx::Price{std::numeric_limits<std::int64_t>::min()};
    EXPECT_EQ(mx::parse_price(mx::format_price(lowest)), std::nullopt);
}
