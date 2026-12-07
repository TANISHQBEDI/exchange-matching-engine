// Tests for the output event types (SPEC §7.1 – §7.3).
//
// Events are what the engine emits through the EventSink: execution reports,
// trades and market-data updates. Like Message, they are plain data. Field
// order follows the CSV column order in SPEC §7 so that the writers can emit
// them field by field, and designated initializers must use the same order.

#include "matching_engine/events.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <type_traits>

namespace mx = matching_engine;

// ---------------------------------------------------------------------------
// Type properties: plain, fixed-size, allocation-free data (SPEC §10)
// ---------------------------------------------------------------------------

static_assert(std::is_aggregate_v<mx::ExecutionReport>);
static_assert(std::is_aggregate_v<mx::Trade>);
static_assert(std::is_aggregate_v<mx::MarketDataUpdate>);
static_assert(std::is_aggregate_v<mx::PriceQuantity>);

static_assert(std::is_trivially_copyable_v<mx::ExecutionReport>);
static_assert(std::is_trivially_copyable_v<mx::Trade>);
static_assert(std::is_trivially_copyable_v<mx::MarketDataUpdate>);

// Market-data event kinds are a scoped enum stored in one byte, like the others.
static_assert(std::is_same_v<std::underlying_type_t<mx::MarketDataEvent>, std::uint8_t>);

// ---------------------------------------------------------------------------
// ExecutionReport (SPEC §7.1)
// Field order: seq, timestamp, instrument, order_id, client_id, side, status,
//              filled_qty, fill_price, remaining_qty, reason
// ---------------------------------------------------------------------------

// No fill has happened in ACCEPTED, REJECTED, CANCELLED and MODIFIED reports,
// so the fill price must be able to be absent (the CSV column is empty).
static_assert(std::is_same_v<decltype(mx::ExecutionReport::fill_price), std::optional<mx::Price>>);

TEST(ExecutionReport, DefaultsToNoFillAndNoReason) {
    const mx::ExecutionReport report{};

    EXPECT_EQ(report.fill_price, std::nullopt);
    EXPECT_EQ(report.filled_qty, mx::Quantity{0});
    EXPECT_EQ(report.reason, mx::Reason::None);
}

TEST(ExecutionReport, RepresentsAcceptedOrderFromWorkedExample) {
    // SPEC §8.3, executions.csv line 1:
    //   1,1000,ACME,9,42,BUY,ACCEPTED,0,,250,
    const mx::ExecutionReport report{
        .seq = mx::SequenceNumber{1},
        .timestamp = mx::Timestamp{1'000},
        .instrument = mx::InstrumentId{0},
        .order_id = mx::OrderId{9},
        .client_id = mx::ClientId{42},
        .side = mx::Side::Buy,
        .status = mx::ExecStatus::Accepted,
        .filled_qty = mx::Quantity{0},
        .fill_price = std::nullopt,
        .remaining_qty = mx::Quantity{250},
        .reason = mx::Reason::None,
    };

    EXPECT_EQ(report.seq, mx::SequenceNumber{1});
    EXPECT_EQ(report.status, mx::ExecStatus::Accepted);
    EXPECT_EQ(report.fill_price, std::nullopt);
    EXPECT_EQ(report.remaining_qty, mx::Quantity{250});
}

TEST(ExecutionReport, RepresentsPartialFillFromWorkedExample) {
    // SPEC §8.3, executions.csv line 3:
    //   4,1000,ACME,9,42,BUY,PARTIALLY_FILLED,200,100.5000,50,
    const mx::ExecutionReport report{
        .seq = mx::SequenceNumber{4},
        .timestamp = mx::Timestamp{1'000},
        .instrument = mx::InstrumentId{0},
        .order_id = mx::OrderId{9},
        .client_id = mx::ClientId{42},
        .side = mx::Side::Buy,
        .status = mx::ExecStatus::PartiallyFilled,
        .filled_qty = mx::Quantity{200},
        .fill_price = mx::Price{1'005'000},
        .remaining_qty = mx::Quantity{50},
    };

    EXPECT_EQ(report.status, mx::ExecStatus::PartiallyFilled);
    EXPECT_EQ(report.filled_qty, mx::Quantity{200});
    EXPECT_EQ(report.fill_price, std::optional{mx::Price{1'005'000}});
    EXPECT_EQ(report.remaining_qty, mx::Quantity{50});
    EXPECT_EQ(report.reason, mx::Reason::None); // omitted field -> default
}

TEST(ExecutionReport, RepresentsRejectionWithReason) {
    const mx::ExecutionReport report{
        .order_id = mx::OrderId{77},
        .status = mx::ExecStatus::Rejected,
        .reason = mx::Reason::PriceNotOnTick,
    };

    EXPECT_EQ(report.status, mx::ExecStatus::Rejected);
    EXPECT_EQ(report.reason, mx::Reason::PriceNotOnTick);
    EXPECT_EQ(report.fill_price, std::nullopt);
}

// ---------------------------------------------------------------------------
// Trade (SPEC §7.2)
// Field order: seq, timestamp, instrument, trade_id, buy_order_id,
//              sell_order_id, price, quantity, aggressor_side
// ---------------------------------------------------------------------------

// Every trade has a price (taken from the resting order), so it is NOT optional.
static_assert(std::is_same_v<decltype(mx::Trade::price), mx::Price>);

TEST(Trade, RepresentsFirstTradeFromWorkedExample) {
    // SPEC §8.3, trades.csv line 1:
    //   2,1000,ACME,1,9,3,100.5000,200,BUY
    const mx::Trade trade{
        .seq = mx::SequenceNumber{2},
        .timestamp = mx::Timestamp{1'000},
        .instrument = mx::InstrumentId{0},
        .trade_id = mx::TradeId{1},
        .buy_order_id = mx::OrderId{9},
        .sell_order_id = mx::OrderId{3},
        .price = mx::Price{1'005'000},
        .quantity = mx::Quantity{200},
        .aggressor_side = mx::Side::Buy,
    };

    EXPECT_EQ(trade.trade_id, mx::TradeId{1});
    EXPECT_EQ(trade.buy_order_id, mx::OrderId{9});
    EXPECT_EQ(trade.sell_order_id, mx::OrderId{3});
    EXPECT_EQ(trade.price, mx::Price{1'005'000});
    EXPECT_EQ(trade.quantity, mx::Quantity{200});
    EXPECT_EQ(trade.aggressor_side, mx::Side::Buy);
}

// ---------------------------------------------------------------------------
// MarketDataUpdate (SPEC §7.3)
// Field order: seq, timestamp, instrument, event, bid, ask, last
//
// A price and its quantity are always present or absent together, so they are
// grouped in PriceQuantity and the group is optional:
//   - BBO update:   bid and ask set (either may be empty if that side of the
//                   book is empty); last is empty.
//   - TRADE update: only last is set.
// ---------------------------------------------------------------------------

TEST(PriceQuantity, HoldsAPriceAndAQuantity) {
    const mx::PriceQuantity level{.price = mx::Price{1'000'000}, .quantity = mx::Quantity{500}};

    EXPECT_EQ(level.price, mx::Price{1'000'000});
    EXPECT_EQ(level.quantity, mx::Quantity{500});
}

TEST(PriceQuantity, ComparesByPriceAndQuantity) {
    // Needed to detect "the top of book changed" before publishing a BBO (FR-13).
    const mx::PriceQuantity a{.price = mx::Price{1'000'000}, .quantity = mx::Quantity{500}};
    const mx::PriceQuantity same{.price = mx::Price{1'000'000}, .quantity = mx::Quantity{500}};
    const mx::PriceQuantity other_qty{.price = mx::Price{1'000'000}, .quantity = mx::Quantity{50}};

    EXPECT_EQ(a, same);
    EXPECT_NE(a, other_qty);
}

TEST(MarketDataUpdate, RepresentsBboFromWorkedExample) {
    // SPEC §8.3, market_data.csv line 3:
    //   10,1000,ACME,BBO,100.0000,500,100.5000,50,,
    const mx::MarketDataUpdate update{
        .seq = mx::SequenceNumber{10},
        .timestamp = mx::Timestamp{1'000},
        .instrument = mx::InstrumentId{0},
        .event = mx::MarketDataEvent::Bbo,
        .bid = mx::PriceQuantity{.price = mx::Price{1'000'000}, .quantity = mx::Quantity{500}},
        .ask = mx::PriceQuantity{.price = mx::Price{1'005'000}, .quantity = mx::Quantity{50}},
        .last = std::nullopt,
    };

    EXPECT_EQ(update.event, mx::MarketDataEvent::Bbo);
    EXPECT_EQ(update.bid, (mx::PriceQuantity{mx::Price{1'000'000}, mx::Quantity{500}}));
    EXPECT_EQ(update.ask, (mx::PriceQuantity{mx::Price{1'005'000}, mx::Quantity{50}}));
    EXPECT_EQ(update.last, std::nullopt);
}

TEST(MarketDataUpdate, BboWithEmptySideHasNoValueForThatSide) {
    // After the last sell order is filled, the ask side is empty:
    //   ...,BBO,100.0000,500,,,,
    const mx::MarketDataUpdate update{
        .event = mx::MarketDataEvent::Bbo,
        .bid = mx::PriceQuantity{.price = mx::Price{1'000'000}, .quantity = mx::Quantity{500}},
        .ask = std::nullopt,
    };

    EXPECT_TRUE(update.bid.has_value());
    EXPECT_FALSE(update.ask.has_value());
}

TEST(MarketDataUpdate, RepresentsTradeFromWorkedExample) {
    // SPEC §8.3, market_data.csv line 1:
    //   5,1000,ACME,TRADE,,,,,100.5000,200
    const mx::MarketDataUpdate update{
        .seq = mx::SequenceNumber{5},
        .timestamp = mx::Timestamp{1'000},
        .instrument = mx::InstrumentId{0},
        .event = mx::MarketDataEvent::Trade,
        .last = mx::PriceQuantity{.price = mx::Price{1'005'000}, .quantity = mx::Quantity{200}},
    };

    EXPECT_EQ(update.event, mx::MarketDataEvent::Trade);
    EXPECT_EQ(update.bid, std::nullopt);
    EXPECT_EQ(update.ask, std::nullopt);
    EXPECT_EQ(update.last, (mx::PriceQuantity{mx::Price{1'005'000}, mx::Quantity{200}}));
}
