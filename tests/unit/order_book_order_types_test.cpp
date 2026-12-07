// Tests for the Phase 2 order types of OrderBook (SPEC §5.1, §5.2).
//
// FR-5 IOC: fill what is possible now, cancel the rest (IOC_REMAINDER).
// FR-6 FOK: all or nothing, decided BEFORE matching (FOK_UNFILLABLE, I-8).
// FR-7 Market: any price, never rests (NO_LIQUIDITY for an unfilled remainder).
// FR-9 Modify: keeps time priority only when the quantity goes down at the
//      same price; otherwise the order goes to the back of the queue.

#include "matching_engine/event_sink.hpp"
#include "matching_engine/order_book.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <variant>
#include <vector>

#include "order_book_fixture.hpp"

namespace mx = matching_engine;

using mx::test_support::kAcme;
using mx::test_support::kTime;
using mx::test_support::level;
using mx::test_support::only;
using mx::test_support::px;
using mx::test_support::qty;

namespace {

class OrderBookTimeInForceTest : public mx::test_support::OrderBookFixture {};
class OrderBookMarketOrderTest : public mx::test_support::OrderBookFixture {};
class OrderBookModifyTest : public mx::test_support::OrderBookFixture {};

/// The CANCELLED report the book sends for an unfilled IOC/FOK/market remainder.
mx::ExecutionReport cancelled(std::uint64_t order_id, mx::Side side, mx::Reason reason) {
    return mx::ExecutionReport{
        .timestamp = kTime,
        .instrument = kAcme,
        .order_id = mx::OrderId{order_id},
        .client_id = mx::ClientId{1},
        .side = side,
        .status = mx::ExecStatus::Cancelled,
        .remaining_qty = qty(0),
        .reason = reason,
    };
}

mx::ExecutionReport accepted(std::uint64_t order_id, mx::Side side, std::int64_t quantity) {
    return mx::ExecutionReport{
        .timestamp = kTime,
        .instrument = kAcme,
        .order_id = mx::OrderId{order_id},
        .client_id = mx::ClientId{1},
        .side = side,
        .status = mx::ExecStatus::Accepted,
        .remaining_qty = qty(quantity),
    };
}

} // namespace

// ---------------------------------------------------------------------------
// IOC: Immediate Or Cancel (FR-5)
// ---------------------------------------------------------------------------

TEST_F(OrderBookTimeInForceTest, IocFillsWhatItCanThenCancelsTheRest) {
    sell(1, "100.50", 100);
    sink.clear();

    buy(2, "100.50", 250, mx::TimeInForce::Ioc);

    // ACCEPTED, the fill (4 events), then the remainder is cancelled BEFORE
    // the BBO update (SPEC §8.2 step 4 comes before step 5).
    const auto& events = sink.events();
    ASSERT_EQ(events.size(), 7U);
    EXPECT_EQ(events.at(0), mx::Event{accepted(2, mx::Side::Buy, 250)});
    EXPECT_TRUE(std::holds_alternative<mx::Trade>(events.at(1)));
    EXPECT_EQ(events.at(5), mx::Event{cancelled(2, mx::Side::Buy, mx::Reason::IocRemainder)});
    EXPECT_TRUE(std::holds_alternative<mx::MarketDataUpdate>(events.at(6)));

    EXPECT_EQ(trades().at(0).quantity, qty(100));
    EXPECT_FALSE(book.contains(mx::OrderId{2})); // the remainder did NOT rest
    EXPECT_EQ(book.best_bid(), std::nullopt);
}

TEST_F(OrderBookTimeInForceTest, IocThatFillsCompletelyIsNotCancelled) {
    sell(1, "100.50", 300);

    buy(2, "100.50", 100, mx::TimeInForce::Ioc);

    for (const auto& report : reports()) {
        EXPECT_NE(report.status, mx::ExecStatus::Cancelled);
    }
    EXPECT_EQ(book.best_ask(), level("100.50", 200));
}

TEST_F(OrderBookTimeInForceTest, IocWithNothingToTradeIsCancelledAndChangesNothing) {
    sell(1, "100.50", 100);
    sink.clear();

    buy(2, "100.00", 100, mx::TimeInForce::Ioc); // below the best ask

    const std::vector<mx::Event> expected{
        accepted(2, mx::Side::Buy, 100),
        cancelled(2, mx::Side::Buy, mx::Reason::IocRemainder),
        // No BBO: the top of the book did not change.
    };
    EXPECT_EQ(sink.events(), expected);
}

// ---------------------------------------------------------------------------
// FOK: Fill Or Kill (FR-6, invariant I-8)
// ---------------------------------------------------------------------------

TEST_F(OrderBookTimeInForceTest, FokThatCanFillCompletelyTradesAcrossLevels) {
    sell(1, "100.50", 100);
    sell(2, "100.60", 100);

    buy(3, "100.60", 200, mx::TimeInForce::Fok);

    ASSERT_EQ(trades().size(), 2U);
    EXPECT_EQ(reports().back().status, mx::ExecStatus::Filled);
    EXPECT_EQ(book.order_count(), 0U);
}

TEST_F(OrderBookTimeInForceTest, FokThatCannotFillCompletelyDoesNothingAtAll) {
    sell(1, "100.50", 100);
    sell(2, "100.70", 100); // beyond the limit, so it does not count
    sink.clear();

    buy(3, "100.60", 200, mx::TimeInForce::Fok);

    // I-8: zero trades, and the book is exactly as before.
    const std::vector<mx::Event> expected{
        accepted(3, mx::Side::Buy, 200),
        cancelled(3, mx::Side::Buy, mx::Reason::FokUnfillable),
    };
    EXPECT_EQ(sink.events(), expected);
    EXPECT_EQ(book.best_ask(), level("100.50", 100));
    EXPECT_EQ(book.order_count(), 2U);
}

TEST_F(OrderBookTimeInForceTest, FokThatExactlyMatchesAvailableQuantityFills) {
    sell(1, "100.50", 100);
    sell(2, "100.50", 50);
    sell(3, "100.60", 50);

    sell(4, "200.00", 1); // far away; must not be needed

    buy(5, "100.60", 200, mx::TimeInForce::Fok); // 100 + 50 + 50 = 200 exactly

    EXPECT_EQ(trades().size(), 3U);
    EXPECT_EQ(book.best_ask(), level("200.00", 1));
}

TEST_F(OrderBookTimeInForceTest, FokOneShareShortIsKilled) {
    sell(1, "100.50", 100);
    sell(2, "100.60", 99);

    buy(3, "100.60", 200, mx::TimeInForce::Fok);

    EXPECT_TRUE(trades().empty());
    EXPECT_EQ(reports().back().reason, mx::Reason::FokUnfillable);
}

TEST_F(OrderBookTimeInForceTest, FokSellChecksTheBidSide) {
    buy(1, "100.00", 100);
    buy(2, "99.00", 100);

    sell(3, "99.50", 150, mx::TimeInForce::Fok); // only 100 is at 99.50 or better

    EXPECT_TRUE(trades().empty());
    EXPECT_EQ(book.best_bid(), level("100.00", 100));
}

// ---------------------------------------------------------------------------
// Market orders (FR-7)
// ---------------------------------------------------------------------------

TEST_F(OrderBookMarketOrderTest, AMarketBuyTakesAnyPriceBestFirst) {
    sell(1, "100.50", 100);
    sell(2, "105.00", 100);
    sell(3, "200.00", 100);

    market(4, mx::Side::Buy, 300);

    const auto t = trades();
    ASSERT_EQ(t.size(), 3U);
    // Each trade is at the resting order's price, best first.
    EXPECT_EQ(t.at(0).price, px("100.50"));
    EXPECT_EQ(t.at(1).price, px("105.00"));
    EXPECT_EQ(t.at(2).price, px("200.00"));
    EXPECT_EQ(book.order_count(), 0U);
}

TEST_F(OrderBookMarketOrderTest, AMarketSellTradesAgainstTheBids) {
    buy(1, "100.00", 100);
    buy(2, "99.00", 100);

    market(3, mx::Side::Sell, 150);

    const auto t = trades();
    ASSERT_EQ(t.size(), 2U);
    EXPECT_EQ(t.at(0).buy_order_id, mx::OrderId{1});
    EXPECT_EQ(t.at(1).price, px("99.00"));
    EXPECT_EQ(t.at(1).quantity, qty(50));
    EXPECT_EQ(t.at(1).aggressor_side, mx::Side::Sell);
}

TEST_F(OrderBookMarketOrderTest, AnUnfilledRemainderIsCancelledWithNoLiquidity) {
    sell(1, "100.50", 100);

    market(2, mx::Side::Buy, 150);

    EXPECT_EQ(trades().size(), 1U);
    EXPECT_EQ(reports().back(), cancelled(2, mx::Side::Buy, mx::Reason::NoLiquidity));
    EXPECT_FALSE(book.contains(mx::OrderId{2})); // never rests
}

TEST_F(OrderBookMarketOrderTest, OnAnEmptySideItIsCancelledImmediately) {
    market(1, mx::Side::Buy, 100);

    const std::vector<mx::Event> expected{
        accepted(1, mx::Side::Buy, 100),
        cancelled(1, mx::Side::Buy, mx::Reason::NoLiquidity),
    };
    EXPECT_EQ(sink.events(), expected);
}

TEST_F(OrderBookMarketOrderTest, AnUnfillableMarketFokIsKilledWithoutTrading) {
    sell(1, "100.50", 100);
    sink.clear();

    market(2, mx::Side::Buy, 150, mx::TimeInForce::Fok);

    const std::vector<mx::Event> expected{
        accepted(2, mx::Side::Buy, 150),
        cancelled(2, mx::Side::Buy, mx::Reason::FokUnfillable),
    };
    EXPECT_EQ(sink.events(), expected);
    EXPECT_EQ(book.best_ask(), level("100.50", 100));
}

TEST_F(OrderBookMarketOrderTest, AFillableMarketFokTradesEverything) {
    sell(1, "100.50", 100);
    sell(2, "300.00", 100);

    market(3, mx::Side::Buy, 200, mx::TimeInForce::Fok);

    EXPECT_EQ(trades().size(), 2U);
    EXPECT_EQ(reports().back().status, mx::ExecStatus::Filled);
}

TEST_F(OrderBookMarketOrderTest, AGtcMarketOrderIsTreatedAsIocAndNeverRests) {
    // The validator rejects MARKET + GTC (INVALID_TIF). If one gets through,
    // the book must still never rest an order that has no price.
    market(1, mx::Side::Buy, 100, mx::TimeInForce::Gtc);

    EXPECT_EQ(book.order_count(), 0U);
    EXPECT_EQ(reports().back().reason, mx::Reason::NoLiquidity);
}

// ---------------------------------------------------------------------------
// Modify (FR-9, SPEC §5.2)
// ---------------------------------------------------------------------------

TEST_F(OrderBookModifyTest, IsAcknowledgedWithTheNewOpenQuantity) {
    sell(1, "100.50", 300);
    sink.clear();

    modify(1, "100.50", 200);

    ASSERT_FALSE(sink.events().empty());
    EXPECT_EQ(sink.events().at(0), (mx::Event{mx::ExecutionReport{
                                       .timestamp = kTime,
                                       .instrument = kAcme,
                                       .order_id = mx::OrderId{1},
                                       .client_id = mx::ClientId{1},
                                       .side = mx::Side::Sell,
                                       .status = mx::ExecStatus::Modified,
                                       .remaining_qty = qty(200),
                                   }}));
}

TEST_F(OrderBookModifyTest, DecreasingTheQuantityKeepsTimePriority) {
    sell(1, "100.50", 300);
    sell(2, "100.50", 100);

    modify(1, "100.50", 200);
    buy(3, "100.50", 100);

    EXPECT_EQ(trades().at(0).sell_order_id, mx::OrderId{1}); // still first in line
    EXPECT_EQ(book.best_ask(), level("100.50", 200));        // 100 left of #1, plus #2
}

TEST_F(OrderBookModifyTest, DecreasingTheQuantityPublishesTheNewSize) {
    sell(1, "100.50", 300);
    sink.clear();

    modify(1, "100.50", 200);

    const auto updates = only<mx::MarketDataUpdate>(sink.events());
    ASSERT_EQ(updates.size(), 1U);
    EXPECT_EQ(updates.at(0).ask, level("100.50", 200));
}

TEST_F(OrderBookModifyTest, ChangingNothingIsReportedButPublishesNoBbo) {
    sell(1, "100.50", 300);
    sink.clear();

    modify(1, "100.50", 300);

    ASSERT_EQ(sink.events().size(), 1U); // just MODIFIED
    EXPECT_EQ(reports().at(0).status, mx::ExecStatus::Modified);
}

TEST_F(OrderBookModifyTest, IncreasingTheQuantityLosesTimePriority) {
    sell(1, "100.50", 100);
    sell(2, "100.50", 100);

    modify(1, "100.50", 400); // adding risk costs the place in line
    buy(3, "100.50", 100);

    EXPECT_EQ(trades().at(0).sell_order_id, mx::OrderId{2});
    EXPECT_EQ(book.best_ask(), level("100.50", 400));
}

TEST_F(OrderBookModifyTest, ChangingThePriceMovesTheOrderToTheBackOfTheNewLevel) {
    sell(1, "100.50", 100);
    sell(2, "100.60", 100);

    modify(2, "100.50", 100); // joins 100.50 BEHIND order 1
    buy(3, "100.50", 100);

    EXPECT_EQ(trades().at(0).sell_order_id, mx::OrderId{1});
    EXPECT_EQ(book.best_ask(), level("100.50", 100));
    EXPECT_EQ(book.order_count(), 1U); // the 100.60 level is gone (I-5)
}

TEST_F(OrderBookModifyTest, ANewPriceThatCrossesTradesImmediately) {
    buy(1, "100.00", 100);
    sell(2, "100.50", 300);
    sink.clear();

    modify(2, "100.00", 300); // now willing to sell at 100.00: crosses the bid

    // MODIFIED, then one fill against order 1 at ITS price, then the BBO.
    const auto& events = sink.events();
    ASSERT_EQ(events.size(), 6U);
    EXPECT_EQ(reports().at(0).status, mx::ExecStatus::Modified);

    const auto t = trades();
    ASSERT_EQ(t.size(), 1U);
    EXPECT_EQ(t.at(0).price, px("100.00"));
    EXPECT_EQ(t.at(0).buy_order_id, mx::OrderId{1});
    EXPECT_EQ(t.at(0).sell_order_id, mx::OrderId{2});
    EXPECT_EQ(t.at(0).aggressor_side, mx::Side::Sell);

    // The 200 left over rests at the new price (GTC).
    EXPECT_EQ(book.best_bid(), std::nullopt);
    EXPECT_EQ(book.best_ask(), level("100.00", 200));
    EXPECT_TRUE(book.contains(mx::OrderId{2}));
}

TEST_F(OrderBookModifyTest, AModifiedOrderCanStillBeCancelled) {
    buy(1, "100.00", 100);

    modify(1, "99.00", 300); // moved to a new level: the index must follow
    cancel(1);

    EXPECT_EQ(book.order_count(), 0U);
    EXPECT_EQ(book.best_bid(), std::nullopt);
}

TEST_F(OrderBookModifyTest, ModifyingAnUnknownOrderDoesNothing) {
    buy(1, "100.00", 100);
    sink.clear();

    modify(99, "100.00", 50);

    EXPECT_TRUE(sink.events().empty());
    EXPECT_EQ(book.best_bid(), level("100.00", 100));
}
