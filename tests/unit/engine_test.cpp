// Tests for Engine: validation, routing to per-instrument books (FR-10),
// global sequencing (SPEC §7), REJECTED reports (§8.2) and determinism (§8).

#include "matching_engine/engine.hpp"
#include "matching_engine/event_sink.hpp"
#include "matching_engine/message.hpp"
#include "matching_engine/price.hpp"
#include "matching_engine/validator.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <string_view>
#include <variant>
#include <vector>

#include "printers.hpp"

namespace mx = matching_engine;

namespace {

constexpr mx::InstrumentId kAcme{0};
constexpr mx::InstrumentId kGlobx{1};

mx::Price px(std::string_view text) {
    const auto parsed = mx::parse_price(text);
    if (!parsed) {
        ADD_FAILURE() << "bad price literal in test: " << text;
        return mx::Price{};
    }
    return *parsed;
}

std::vector<mx::InstrumentSpec> two_instruments() {
    const mx::InstrumentSpec spec{
        .tick_size = px("0.01"),
        .lot_size = mx::Quantity{1},
        .min_price = px("0.01"),
        .max_price = px("10000.00"),
    };
    return {spec, spec}; // ACME and GLOBX, same rules
}

/// How many events of type T are in @p events.
template <typename T>
std::size_t count_of(const std::vector<mx::Event>& events) {
    std::size_t count = 0;
    for (const auto& event : events) {
        count += std::holds_alternative<T>(event) ? 1U : 0U;
    }
    return count;
}

/// Sequence number of any event, whatever its type.
mx::SequenceNumber seq_of(const mx::Event& event) {
    return std::visit([](const auto& e) { return e.seq; }, event);
}

class EngineTest : public ::testing::Test {
public:
    mx::InMemoryEventSink sink;
    mx::Engine engine{two_instruments(), sink};
    std::uint64_t clock = 1'000; // every message gets a later timestamp

    void limit(std::uint64_t id, mx::InstrumentId instrument, mx::Side side, std::string_view price,
               std::int64_t quantity, std::uint64_t client = 1) {
        engine.process(mx::Message{
            .timestamp = mx::Timestamp{++clock},
            .type = mx::OrderType::Limit,
            .order_id = mx::OrderId{id},
            .instrument = instrument,
            .side = side,
            .price = px(price),
            .quantity = mx::Quantity{quantity},
            .time_in_force = mx::TimeInForce::Gtc,
            .client_id = mx::ClientId{client},
        });
    }

    void cancel(std::uint64_t id, mx::InstrumentId instrument, std::uint64_t client = 1) {
        engine.process(mx::Message{
            .timestamp = mx::Timestamp{++clock},
            .type = mx::OrderType::Cancel,
            .order_id = mx::OrderId{id},
            .instrument = instrument,
            .client_id = mx::ClientId{client},
        });
    }

    [[nodiscard]] const mx::ExecutionReport& last_report() const {
        // Newest first: std::views::reverse walks the vector backwards (C++20).
        for (const mx::Event& event : std::views::reverse(sink.events())) {
            if (const auto* report = std::get_if<mx::ExecutionReport>(&event)) {
                return *report;
            }
        }
        throw std::logic_error{"no execution report"};
    }
};

} // namespace

// ---------------------------------------------------------------------------
// Construction
// ---------------------------------------------------------------------------

TEST_F(EngineTest, CreatesOneEmptyBookPerInstrument) {
    EXPECT_EQ(engine.instrument_count(), 2U);
    EXPECT_EQ(engine.book(kAcme).order_count(), 0U);
    EXPECT_EQ(engine.book(kGlobx).order_count(), 0U);
}

// ---------------------------------------------------------------------------
// Rejections: one REJECTED report and nothing else (SPEC §8.2 step 1)
// ---------------------------------------------------------------------------

TEST_F(EngineTest, ARejectedMessageProducesExactlyOneRejectedReport) {
    limit(1, kAcme, mx::Side::Buy, "100.00", 0, /*client=*/42); // INVALID_QUANTITY

    const std::vector<mx::Event> expected{
        mx::ExecutionReport{
            .seq = mx::SequenceNumber{1},
            .timestamp = mx::Timestamp{1'001},
            .instrument = kAcme,
            .order_id = mx::OrderId{1},
            .client_id = mx::ClientId{42},
            .side = mx::Side::Buy,
            .status = mx::ExecStatus::Rejected,
            .remaining_qty = mx::Quantity{0},
            .reason = mx::Reason::InvalidQuantity,
        },
    };
    EXPECT_EQ(sink.events(), expected);
    EXPECT_EQ(engine.book(kAcme).order_count(), 0U); // no other effect
}

TEST_F(EngineTest, UnknownSymbolIsRejected) {
    limit(1, mx::kUnknownInstrument, mx::Side::Buy, "100.00", 10);

    EXPECT_EQ(last_report().status, mx::ExecStatus::Rejected);
    EXPECT_EQ(last_report().reason, mx::Reason::UnknownSymbol);
}

TEST_F(EngineTest, ARejectedNewOrderKeepsItsSide) {
    limit(1, kAcme, mx::Side::Sell, "100.00", 0); // INVALID_QUANTITY
    EXPECT_EQ(last_report().side, mx::Side::Sell);
}

TEST_F(EngineTest, ARejectedCancelHasNoSide) {
    // A cancel carries no side, so its REJECTED report must not invent one.
    cancel(99, kAcme); // UNKNOWN_ORDER
    EXPECT_EQ(last_report().reason, mx::Reason::UnknownOrder);
    EXPECT_EQ(last_report().side, std::nullopt);
}

TEST_F(EngineTest, RejectMalformedEmitsOneMalformedReportWithoutASide) {
    engine.reject_malformed(mx::Message{
        .timestamp = mx::Timestamp{1'001},
        .order_id = mx::OrderId{5},
        .instrument = kAcme,
        .side = mx::Side::Sell, // not trustworthy on a malformed line: dropped
        .client_id = mx::ClientId{11},
    });

    const std::vector<mx::Event> expected{
        mx::ExecutionReport{
            .seq = mx::SequenceNumber{1},
            .timestamp = mx::Timestamp{1'001},
            .instrument = kAcme,
            .order_id = mx::OrderId{5},
            .client_id = mx::ClientId{11},
            .side = std::nullopt,
            .status = mx::ExecStatus::Rejected,
            .remaining_qty = mx::Quantity{0},
            .reason = mx::Reason::Malformed,
        },
    };
    EXPECT_EQ(sink.events(), expected);
}

TEST_F(EngineTest, AMalformedLineUsesNoOrderIdAndDoesNotMoveTheClock) {
    engine.reject_malformed(
        mx::Message{.timestamp = mx::Timestamp{9'999}, .order_id = mx::OrderId{1}});

    limit(1, kAcme, mx::Side::Buy, "100.00", 10); // same ID, earlier timestamp: both fine
    EXPECT_EQ(last_report().status, mx::ExecStatus::Accepted);
}

// ---------------------------------------------------------------------------
// Routing (FR-10)
// ---------------------------------------------------------------------------

TEST_F(EngineTest, EachInstrumentHasItsOwnBook) {
    limit(1, kAcme, mx::Side::Buy, "100.00", 10);
    limit(2, kGlobx, mx::Side::Sell, "50.00", 20);

    EXPECT_EQ(engine.book(kAcme).best_bid(), (mx::PriceQuantity{px("100.00"), mx::Quantity{10}}));
    EXPECT_EQ(engine.book(kAcme).best_ask(), std::nullopt);
    EXPECT_EQ(engine.book(kGlobx).best_ask(), (mx::PriceQuantity{px("50.00"), mx::Quantity{20}}));
    EXPECT_EQ(engine.book(kGlobx).best_bid(), std::nullopt);
}

TEST_F(EngineTest, OrdersOnDifferentInstrumentsNeverMatch) {
    limit(1, kAcme, mx::Side::Sell, "100.00", 10);

    limit(2, kGlobx, mx::Side::Buy, "200.00", 10); // would cross ACME, but it's GLOBX

    EXPECT_EQ(count_of<mx::Trade>(sink.events()), 0U);
}

TEST_F(EngineTest, OrderIdsAreUniqueAcrossInstruments) {
    limit(1, kAcme, mx::Side::Buy, "100.00", 10);

    limit(1, kGlobx, mx::Side::Buy, "100.00", 10);

    EXPECT_EQ(last_report().reason, mx::Reason::DuplicateOrderId);
    EXPECT_EQ(engine.book(kGlobx).order_count(), 0U);
}

// ---------------------------------------------------------------------------
// Cancels go through validation against the live books
// ---------------------------------------------------------------------------

TEST_F(EngineTest, ACancelByTheOwnerRemovesTheOrder) {
    limit(1, kAcme, mx::Side::Buy, "100.00", 10, /*client=*/7);

    cancel(1, kAcme, /*client=*/7);

    EXPECT_EQ(last_report().status, mx::ExecStatus::Cancelled);
    EXPECT_EQ(last_report().reason, mx::Reason::ClientRequest);
    EXPECT_EQ(engine.book(kAcme).order_count(), 0U);
}

TEST_F(EngineTest, ACancelByAnotherClientIsRejected) {
    limit(1, kAcme, mx::Side::Buy, "100.00", 10, /*client=*/7);

    cancel(1, kAcme, /*client=*/8);

    EXPECT_EQ(last_report().reason, mx::Reason::NotOwner);
    EXPECT_EQ(engine.book(kAcme).order_count(), 1U);
}

TEST_F(EngineTest, ACancelOfAFilledOrderIsUnknownOrder) {
    limit(1, kAcme, mx::Side::Sell, "100.00", 10);
    limit(2, kAcme, mx::Side::Buy, "100.00", 10); // fills order 1

    cancel(1, kAcme);

    EXPECT_EQ(last_report().reason, mx::Reason::UnknownOrder);
}

// ---------------------------------------------------------------------------
// Global sequencing (SPEC §7)
// ---------------------------------------------------------------------------

TEST_F(EngineTest, SeqIsOneCounterAcrossAllStreamsAndInstruments) {
    limit(1, kAcme, mx::Side::Sell, "100.00", 10);
    limit(2, kGlobx, mx::Side::Sell, "50.00", 10);
    limit(3, kAcme, mx::Side::Buy, "100.00", 10); // trades
    limit(4, kGlobx, mx::Side::Buy, "50.00", 0);  // rejected
    limit(5, kGlobx, mx::Side::Buy, "50.00", 10); // trades

    // 1, 2, 3, ... with no gaps and no repeats, whatever the event type.
    const auto& events = sink.events();
    ASSERT_FALSE(events.empty());
    for (std::size_t i = 0; i < events.size(); ++i) {
        EXPECT_EQ(seq_of(events.at(i)), mx::SequenceNumber{static_cast<std::uint64_t>(i) + 1})
            << "event index " << i;
    }
}

TEST_F(EngineTest, TradeIdsAreGlobalAcrossInstruments) {
    limit(1, kAcme, mx::Side::Sell, "100.00", 10);
    limit(2, kAcme, mx::Side::Buy, "100.00", 10);
    limit(3, kGlobx, mx::Side::Sell, "50.00", 10);
    limit(4, kGlobx, mx::Side::Buy, "50.00", 10);

    std::vector<mx::Trade> trades;
    for (const auto& event : sink.events()) {
        if (const auto* trade = std::get_if<mx::Trade>(&event)) {
            trades.push_back(*trade);
        }
    }
    ASSERT_EQ(trades.size(), 2U);
    EXPECT_EQ(trades.at(0).trade_id, mx::TradeId{1});
    EXPECT_EQ(trades.at(0).instrument, kAcme);
    EXPECT_EQ(trades.at(1).trade_id, mx::TradeId{2}); // not 1 again
    EXPECT_EQ(trades.at(1).instrument, kGlobx);
}

// ---------------------------------------------------------------------------
// FR-11 and determinism
// ---------------------------------------------------------------------------

TEST_F(EngineTest, EveryMessageProducesAnExecutionReportFirst) {
    // FR-11: at least one report per message, and it comes first (§8.2).
    const auto check = [&](auto&& send) {
        const std::size_t before = sink.events().size();
        send();
        ASSERT_GT(sink.events().size(), before);
        EXPECT_TRUE(std::holds_alternative<mx::ExecutionReport>(sink.events().at(before)));
    };
    check([&] { limit(1, kAcme, mx::Side::Sell, "100.00", 10); }); // accepted, rests
    check([&] { limit(2, kAcme, mx::Side::Buy, "100.00", 4); });   // accepted, trades
    check([&] { limit(3, kAcme, mx::Side::Buy, "100.00", -1); });  // rejected
    check([&] { cancel(1, kAcme); });                              // cancelled
    check([&] { cancel(1, kAcme); });                              // rejected: gone
}

TEST(EngineDeterminism, TheSameInputAlwaysProducesTheSameOutput) {
    // SPEC §8: byte-identical output for identical input. Two independent
    // engines must emit exactly the same events.
    std::vector<mx::Message> messages;
    std::uint64_t id = 0;
    for (int round = 0; round < 50; ++round) {
        const auto side = (round % 3 == 0) ? mx::Side::Buy : mx::Side::Sell;
        const auto cents = 10'000 + ((round * 37) % 11) - 5; // prices around 100.00
        messages.push_back(mx::Message{
            .timestamp = mx::Timestamp{static_cast<std::uint64_t>(1'000 + round)},
            .type = mx::OrderType::Limit,
            .order_id = mx::OrderId{++id},
            .instrument = (round % 2 == 0) ? kAcme : kGlobx,
            .side = side,
            .price = mx::Price{static_cast<std::int64_t>(cents) * 100},
            .quantity = mx::Quantity{10 + (round % 7)},
            .time_in_force = mx::TimeInForce::Gtc,
            .client_id = mx::ClientId{static_cast<std::uint64_t>(round % 4)},
        });
    }

    mx::InMemoryEventSink first_output;
    mx::InMemoryEventSink second_output;
    mx::Engine first{two_instruments(), first_output};
    mx::Engine second{two_instruments(), second_output};
    for (const auto& message : messages) {
        first.process(message);
        second.process(message);
    }

    ASSERT_FALSE(first_output.events().empty());
    EXPECT_EQ(first_output.events(), second_output.events());
}
