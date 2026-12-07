// Tests for OrderBook: GTC limit orders, cancels and price-time matching.
//
// Requirements covered (SPEC §5): FR-2 price-time priority and trade price,
// FR-3 partial fills across orders and levels, FR-4 GTC remainder rests,
// FR-8 cancel, FR-13 BBO only on change. Event order follows SPEC §8.2, and
// every test checks the structural invariants of SPEC §9 after each operation.

#include "matching_engine/event_sink.hpp"
#include "matching_engine/order_book.hpp"
#include "matching_engine/price.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <variant>
#include <vector>

#include "printers.hpp"

namespace mx = matching_engine;

namespace {

constexpr mx::InstrumentId kAcme{0};
constexpr mx::Timestamp kTime{1'000};

/// "100.50" -> Price{1'005'000}. Reads far better in tests than raw integers.
mx::Price px(std::string_view text) {
    const auto parsed = mx::parse_price(text);
    if (!parsed) {
        ADD_FAILURE() << "bad price literal in test: " << text;
        return mx::Price{};
    }
    return *parsed;
}

mx::Quantity qty(std::int64_t value) {
    return mx::Quantity{value};
}

mx::PriceQuantity level(std::string_view price, std::int64_t quantity) {
    return mx::PriceQuantity{.price = px(price), .quantity = qty(quantity)};
}

/// The events of one kind, in order. Lets a test look at just the trades.
template <typename T>
std::vector<T> only(const std::vector<mx::Event>& events) {
    std::vector<T> result;
    for (const mx::Event& event : events) {
        if (const T* item = std::get_if<T>(&event)) {
            result.push_back(*item);
        }
    }
    return result;
}

/// Every test starts with an empty ACME book and a sink that records events.
/// Helpers check the SPEC §9 invariants after every operation.
class OrderBookTest : public ::testing::Test {
public:
    mx::OrderBook book{kAcme};
    mx::InMemoryEventSink sink;

    void add(std::uint64_t id, mx::Side side, std::string_view price, std::int64_t quantity,
             std::uint64_t client = 1) {
        book.add_limit(
            mx::LimitOrder{
                .timestamp = kTime,
                .order_id = mx::OrderId{id},
                .client_id = mx::ClientId{client},
                .side = side,
                .price = px(price),
                .quantity = qty(quantity),
            },
            sink);
        EXPECT_TRUE(book.invariants_hold()) << "after adding order " << id;
    }

    void buy(std::uint64_t id, std::string_view price, std::int64_t quantity) {
        add(id, mx::Side::Buy, price, quantity);
    }

    void sell(std::uint64_t id, std::string_view price, std::int64_t quantity) {
        add(id, mx::Side::Sell, price, quantity);
    }

    void cancel(std::uint64_t id) {
        book.cancel(kTime, mx::OrderId{id}, sink);
        EXPECT_TRUE(book.invariants_hold()) << "after cancelling order " << id;
    }

    [[nodiscard]] std::vector<mx::Trade> trades() const { return only<mx::Trade>(sink.events()); }
};

} // namespace

// ---------------------------------------------------------------------------
// Empty book and resting orders
// ---------------------------------------------------------------------------

TEST_F(OrderBookTest, StartsEmpty) {
    EXPECT_EQ(book.best_bid(), std::nullopt);
    EXPECT_EQ(book.best_ask(), std::nullopt);
    EXPECT_EQ(book.order_count(), 0U);
    EXPECT_TRUE(book.invariants_hold());
}

TEST_F(OrderBookTest, RestingBuyIsAcknowledgedThenPublishedAsBestBid) {
    add(1, mx::Side::Buy, "100.00", 500, /*client=*/11);

    const std::vector<mx::Event> expected{
        mx::ExecutionReport{
            .timestamp = kTime,
            .instrument = kAcme,
            .order_id = mx::OrderId{1},
            .client_id = mx::ClientId{11},
            .side = mx::Side::Buy,
            .status = mx::ExecStatus::Accepted,
            .remaining_qty = qty(500),
        },
        mx::MarketDataUpdate{
            .timestamp = kTime,
            .instrument = kAcme,
            .event = mx::MarketDataEvent::Bbo,
            .bid = level("100.00", 500),
            .ask = std::nullopt, // no sell orders yet
        },
    };
    EXPECT_EQ(sink.events(), expected);
    EXPECT_EQ(book.best_bid(), level("100.00", 500));
    EXPECT_TRUE(book.contains(mx::OrderId{1}));
}

TEST_F(OrderBookTest, BestBidIsTheHighestPriceAndBestAskTheLowest) {
    buy(1, "99.50", 100);
    buy(2, "100.00", 100);
    buy(3, "99.00", 100);
    sell(4, "101.00", 100);
    sell(5, "100.50", 100);
    sell(6, "102.00", 100);

    EXPECT_EQ(book.best_bid(), level("100.00", 100));
    EXPECT_EQ(book.best_ask(), level("100.50", 100));
    EXPECT_EQ(book.order_count(), 6U);
    EXPECT_TRUE(trades().empty()); // FR-4: nothing crosses, so everything rests
}

TEST_F(OrderBookTest, QuantitiesAtTheSamePriceAddUp) {
    buy(1, "100.00", 500);
    buy(2, "100.00", 300);

    EXPECT_EQ(book.best_bid(), level("100.00", 800));
}

TEST_F(OrderBookTest, ASecondOrderAtTheBestPricePublishesTheNewSize) {
    buy(1, "100.00", 500);
    sink.clear();

    buy(2, "100.00", 300);

    // FR-13: the price is unchanged but the size changed, so a BBO is published.
    const auto updates = only<mx::MarketDataUpdate>(sink.events());
    ASSERT_EQ(updates.size(), 1U);
    EXPECT_EQ(updates.at(0).bid, level("100.00", 800));
}

TEST_F(OrderBookTest, AnOrderBehindTheBestPublishesNoBbo) {
    buy(1, "100.00", 500);
    sink.clear();

    buy(2, "99.00", 300);

    // FR-13: the top of the book did not change, so only the ACCEPTED report.
    ASSERT_EQ(sink.events().size(), 1U);
    EXPECT_TRUE(std::holds_alternative<mx::ExecutionReport>(sink.events().at(0)));
}

// ---------------------------------------------------------------------------
// Matching: trade price (FR-2)
// ---------------------------------------------------------------------------

TEST_F(OrderBookTest, TradesAtTheRestingOrdersPrice) {
    sell(1, "100.50", 100);

    // Willing to pay 101.00, but the seller asked only 100.50. The buyer gets
    // the better price (price improvement).
    buy(2, "101.00", 100);

    const auto t = trades();
    ASSERT_EQ(t.size(), 1U);
    EXPECT_EQ(t.at(0).price, px("100.50"));
    EXPECT_EQ(t.at(0).quantity, qty(100));
    EXPECT_EQ(t.at(0).buy_order_id, mx::OrderId{2});
    EXPECT_EQ(t.at(0).sell_order_id, mx::OrderId{1});
    EXPECT_EQ(t.at(0).aggressor_side, mx::Side::Buy);
}

TEST_F(OrderBookTest, ASellAggressorTradesAtTheRestingBidPrice) {
    buy(1, "100.00", 100);

    sell(2, "99.00", 100);

    const auto t = trades();
    ASSERT_EQ(t.size(), 1U);
    EXPECT_EQ(t.at(0).price, px("100.00"));
    EXPECT_EQ(t.at(0).buy_order_id, mx::OrderId{1});
    EXPECT_EQ(t.at(0).sell_order_id, mx::OrderId{2});
    EXPECT_EQ(t.at(0).aggressor_side, mx::Side::Sell);
}

TEST_F(OrderBookTest, EqualPricesCross) {
    buy(1, "100.00", 100);

    sell(2, "100.00", 100);

    EXPECT_EQ(trades().size(), 1U);
    EXPECT_EQ(book.order_count(), 0U);
}

TEST_F(OrderBookTest, PricesThatDoNotCrossDoNotTrade) {
    buy(1, "100.00", 100);

    sell(2, "100.01", 100);

    EXPECT_TRUE(trades().empty());
    EXPECT_EQ(book.best_bid(), level("100.00", 100));
    EXPECT_EQ(book.best_ask(), level("100.01", 100));
}

// ---------------------------------------------------------------------------
// Matching: priority (FR-2)
// ---------------------------------------------------------------------------

TEST_F(OrderBookTest, AtTheSamePriceTheOlderOrderFillsFirst) {
    sell(1, "100.50", 100);
    sell(2, "100.50", 100);

    buy(3, "100.50", 100);

    const auto t = trades();
    ASSERT_EQ(t.size(), 1U);
    EXPECT_EQ(t.at(0).sell_order_id, mx::OrderId{1}); // time priority
    EXPECT_FALSE(book.contains(mx::OrderId{1}));
    EXPECT_TRUE(book.contains(mx::OrderId{2}));
}

TEST_F(OrderBookTest, ABetterPriceFillsBeforeAnEarlierArrival) {
    sell(1, "100.60", 100); // arrived first, worse price
    sell(2, "100.50", 100); // arrived later, better price

    buy(3, "100.60", 100);

    const auto t = trades();
    ASSERT_EQ(t.size(), 1U);
    EXPECT_EQ(t.at(0).sell_order_id, mx::OrderId{2}); // price beats time
    EXPECT_EQ(t.at(0).price, px("100.50"));
}

// ---------------------------------------------------------------------------
// Matching: partial fills (FR-3) and resting remainder (FR-4)
// ---------------------------------------------------------------------------

TEST_F(OrderBookTest, AnAggressorSweepsLevelsUpToItsLimitAndRestsTheRemainder) {
    sell(1, "100.50", 100);
    sell(2, "100.60", 100);
    sell(3, "100.70", 100);

    buy(4, "100.60", 300); // can reach 100.50 and 100.60, not 100.70

    const auto t = trades();
    ASSERT_EQ(t.size(), 2U);
    EXPECT_EQ(t.at(0).price, px("100.50"));
    EXPECT_EQ(t.at(1).price, px("100.60"));

    // 100 of 300 is left. GTC: it rests and becomes the new best bid.
    EXPECT_EQ(book.best_bid(), level("100.60", 100));
    EXPECT_EQ(book.best_ask(), level("100.70", 100));

    const auto reports = only<mx::ExecutionReport>(sink.events());
    const mx::ExecutionReport& last = reports.back();
    EXPECT_EQ(last.order_id, mx::OrderId{4});
    EXPECT_EQ(last.status, mx::ExecStatus::PartiallyFilled);
    EXPECT_EQ(last.remaining_qty, qty(100));
}

TEST_F(OrderBookTest, OneAggressorCanFillManyRestingOrders) {
    sell(1, "100.50", 100);
    sell(2, "100.50", 100);
    sell(3, "100.50", 100);

    buy(4, "100.50", 300);

    const auto t = trades();
    ASSERT_EQ(t.size(), 3U);
    EXPECT_EQ(t.at(0).sell_order_id, mx::OrderId{1});
    EXPECT_EQ(t.at(1).sell_order_id, mx::OrderId{2});
    EXPECT_EQ(t.at(2).sell_order_id, mx::OrderId{3});
    EXPECT_EQ(book.order_count(), 0U); // all filled, nothing rests
    EXPECT_EQ(book.best_ask(), std::nullopt);
}

TEST_F(OrderBookTest, APartiallyFilledRestingOrderKeepsItsPlaceInTheQueue) {
    sell(1, "100.50", 300);
    sell(2, "100.50", 100);

    buy(3, "100.50", 100); // takes 100 of order 1's 300
    buy(4, "100.50", 250); // order 1 is still first: 200 from it, then 50 from 2

    const auto t = trades();
    ASSERT_EQ(t.size(), 3U);
    EXPECT_EQ(t.at(1).sell_order_id, mx::OrderId{1});
    EXPECT_EQ(t.at(1).quantity, qty(200));
    EXPECT_EQ(t.at(2).sell_order_id, mx::OrderId{2});
    EXPECT_EQ(t.at(2).quantity, qty(50));
    EXPECT_EQ(book.best_ask(), level("100.50", 50));
}

TEST_F(OrderBookTest, AFullyFilledAggressorDoesNotRest) {
    sell(1, "100.50", 500);

    buy(2, "100.50", 200);

    EXPECT_FALSE(book.contains(mx::OrderId{2}));
    EXPECT_EQ(book.best_bid(), std::nullopt);
    EXPECT_EQ(book.best_ask(), level("100.50", 300));
}

// ---------------------------------------------------------------------------
// The worked example of SPEC §2.4, checked against SPEC §8.3 record by record
// ---------------------------------------------------------------------------

TEST(OrderBookWorkedExample, MatchesTheSpecRecordByRecord) {
    mx::OrderBook book{kAcme};

    // The book of SPEC §2.2. Its own events are not part of the example.
    mx::InMemoryEventSink setup;
    const auto rest = [&](std::uint64_t id, std::uint64_t client, mx::Side side,
                          std::string_view price, std::int64_t quantity) {
        book.add_limit(
            mx::LimitOrder{
                .timestamp = mx::Timestamp{900},
                .order_id = mx::OrderId{id},
                .client_id = mx::ClientId{client},
                .side = side,
                .price = px(price),
                .quantity = qty(quantity),
            },
            setup);
    };
    rest(7, 17, mx::Side::Sell, "101.00", 300);
    rest(3, 17, mx::Side::Sell, "100.50", 200);
    rest(5, 17, mx::Side::Sell, "100.50", 100);
    rest(2, 11, mx::Side::Buy, "100.00", 500);
    rest(4, 11, mx::Side::Buy, "99.50", 400);
    ASSERT_FALSE(setup.events().empty());
    ASSERT_TRUE(only<mx::Trade>(setup.events()).empty());

    // BUY 250 @ 100.50, GTC, order #9 from client 42. The engine puts a
    // SequencingEventSink in front of its output, so seq and trade_id count
    // from 1 exactly as in the SPEC.
    mx::InMemoryEventSink output;
    mx::SequencingEventSink sequenced{output};
    book.add_limit(
        mx::LimitOrder{
            .timestamp = kTime,
            .order_id = mx::OrderId{9},
            .client_id = mx::ClientId{42},
            .side = mx::Side::Buy,
            .price = px("100.50"),
            .quantity = qty(250),
        },
        sequenced);

    const auto report = [](std::uint64_t seq, std::uint64_t order, std::uint64_t client,
                           mx::Side side, mx::ExecStatus status, std::int64_t filled,
                           std::optional<mx::Price> price, std::int64_t remaining) {
        return mx::ExecutionReport{
            .seq = mx::SequenceNumber{seq},
            .timestamp = kTime,
            .instrument = kAcme,
            .order_id = mx::OrderId{order},
            .client_id = mx::ClientId{client},
            .side = side,
            .status = status,
            .filled_qty = qty(filled),
            .fill_price = price,
            .remaining_qty = qty(remaining),
        };
    };
    const auto trade = [](std::uint64_t seq, std::uint64_t id, std::uint64_t buy_id,
                          std::uint64_t sell_id, std::int64_t quantity) {
        return mx::Trade{
            .seq = mx::SequenceNumber{seq},
            .timestamp = kTime,
            .instrument = kAcme,
            .trade_id = mx::TradeId{id},
            .buy_order_id = mx::OrderId{buy_id},
            .sell_order_id = mx::OrderId{sell_id},
            .price = px("100.50"),
            .quantity = qty(quantity),
            .aggressor_side = mx::Side::Buy,
        };
    };
    const auto trade_print = [](std::uint64_t seq, std::int64_t quantity) {
        return mx::MarketDataUpdate{
            .seq = mx::SequenceNumber{seq},
            .timestamp = kTime,
            .instrument = kAcme,
            .event = mx::MarketDataEvent::Trade,
            .last = level("100.50", quantity),
        };
    };
    const auto buy = mx::Side::Buy;
    const auto sell = mx::Side::Sell;
    const std::optional<mx::Price> at = px("100.50");

    // Each line is one record of SPEC §8.3, in seq order across all three files.
    const std::vector<mx::Event> expected{
        // 1,1000,ACME,9,42,BUY,ACCEPTED,0,,250,
        report(1, 9, 42, buy, mx::ExecStatus::Accepted, 0, std::nullopt, 250),
        // 2,1000,ACME,1,9,3,100.5000,200,BUY
        trade(2, 1, 9, 3, 200),
        // 3,1000,ACME,3,17,SELL,FILLED,200,100.5000,0,
        report(3, 3, 17, sell, mx::ExecStatus::Filled, 200, at, 0),
        // 4,1000,ACME,9,42,BUY,PARTIALLY_FILLED,200,100.5000,50,
        report(4, 9, 42, buy, mx::ExecStatus::PartiallyFilled, 200, at, 50),
        // 5,1000,ACME,TRADE,,,,,100.5000,200
        trade_print(5, 200),
        // 6,1000,ACME,2,9,5,100.5000,50,BUY
        trade(6, 2, 9, 5, 50),
        // 7,1000,ACME,5,17,SELL,PARTIALLY_FILLED,50,100.5000,50,
        report(7, 5, 17, sell, mx::ExecStatus::PartiallyFilled, 50, at, 50),
        // 8,1000,ACME,9,42,BUY,FILLED,50,100.5000,0,
        report(8, 9, 42, buy, mx::ExecStatus::Filled, 50, at, 0),
        // 9,1000,ACME,TRADE,,,,,100.5000,50
        trade_print(9, 50),
        // 10,1000,ACME,BBO,100.0000,500,100.5000,50,,
        mx::MarketDataUpdate{
            .seq = mx::SequenceNumber{10},
            .timestamp = kTime,
            .instrument = kAcme,
            .event = mx::MarketDataEvent::Bbo,
            .bid = level("100.00", 500),
            .ask = level("100.50", 50),
        },
    };

    ASSERT_EQ(output.events().size(), expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        EXPECT_EQ(output.events().at(i), expected.at(i)) << "record with seq " << i + 1;
    }
    EXPECT_TRUE(book.invariants_hold());
}

// ---------------------------------------------------------------------------
// Cancel (FR-8)
// ---------------------------------------------------------------------------

TEST_F(OrderBookTest, CancelRemovesTheOrderAndReportsClientRequest) {
    add(1, mx::Side::Buy, "100.00", 500, /*client=*/11);
    sink.clear();

    cancel(1);

    const std::vector<mx::Event> expected{
        mx::ExecutionReport{
            .timestamp = kTime,
            .instrument = kAcme,
            .order_id = mx::OrderId{1},
            .client_id = mx::ClientId{11},
            .side = mx::Side::Buy,
            .status = mx::ExecStatus::Cancelled,
            .remaining_qty = qty(0),
            .reason = mx::Reason::ClientRequest,
        },
        mx::MarketDataUpdate{
            .timestamp = kTime,
            .instrument = kAcme,
            .event = mx::MarketDataEvent::Bbo,
            .bid = std::nullopt, // the book is empty again
            .ask = std::nullopt,
        },
    };
    EXPECT_EQ(sink.events(), expected);
    EXPECT_FALSE(book.contains(mx::OrderId{1}));
    EXPECT_EQ(book.order_count(), 0U);
}

TEST_F(OrderBookTest, CancellingOneOfTwoOrdersAtALevelKeepsTheLevel) {
    buy(1, "100.00", 500);
    buy(2, "100.00", 300);

    cancel(1);

    EXPECT_EQ(book.best_bid(), level("100.00", 300));
}

TEST_F(OrderBookTest, CancellingBehindTheBestPublishesNoBbo) {
    buy(1, "100.00", 500);
    buy(2, "99.00", 300);
    sink.clear();

    cancel(2);

    ASSERT_EQ(sink.events().size(), 1U); // only the CANCELLED report
    EXPECT_TRUE(std::holds_alternative<mx::ExecutionReport>(sink.events().at(0)));
}

TEST_F(OrderBookTest, ACancelledOrderNoLongerTrades) {
    sell(1, "100.50", 100);
    sell(2, "100.60", 100);
    cancel(1);

    buy(3, "100.60", 100);

    const auto t = trades();
    ASSERT_EQ(t.size(), 1U);
    EXPECT_EQ(t.at(0).sell_order_id, mx::OrderId{2});
    EXPECT_EQ(t.at(0).price, px("100.60"));
}

TEST_F(OrderBookTest, CancellingFromTheMiddleOfAQueueKeepsTheOthersInOrder) {
    sell(1, "100.50", 100);
    sell(2, "100.50", 100);
    sell(3, "100.50", 100);
    cancel(2);

    buy(4, "100.50", 200);

    const auto t = trades();
    ASSERT_EQ(t.size(), 2U);
    EXPECT_EQ(t.at(0).sell_order_id, mx::OrderId{1});
    EXPECT_EQ(t.at(1).sell_order_id, mx::OrderId{3});
}

TEST_F(OrderBookTest, CancellingAnUnknownOrderDoesNothing) {
    // The validator rejects this case (UNKNOWN_ORDER) before it reaches the
    // book. If it does arrive, the book must stay unchanged and silent.
    buy(1, "100.00", 500);
    sink.clear();

    cancel(99);

    EXPECT_TRUE(sink.events().empty());
    EXPECT_EQ(book.order_count(), 1U);
}
