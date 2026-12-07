// Tests for the EventSink port and its two core implementations (SPEC §11.1).

#include "matching_engine/event_sink.hpp"

#include <gtest/gtest.h>

#include <type_traits>
#include <variant>

#include "printers.hpp"

namespace mx = matching_engine;

// ---------------------------------------------------------------------------
// EventSink: an interface, not a concrete type
// ---------------------------------------------------------------------------

// Abstract: it cannot be instantiated, only implemented.
static_assert(std::is_abstract_v<mx::EventSink>);

// Deleting a sink through an EventSink* runs the derived destructor (C.35).
static_assert(std::has_virtual_destructor_v<mx::EventSink>);

// Copying through the base would slice off the derived part, so the base's
// copy operations are protected (C.67).
static_assert(!std::is_copy_constructible_v<mx::EventSink>);
static_assert(!std::is_copy_assignable_v<mx::EventSink>);

// Both implementations are usable through the interface.
static_assert(std::is_base_of_v<mx::EventSink, mx::InMemoryEventSink>);
static_assert(std::is_base_of_v<mx::EventSink, mx::SequencingEventSink>);

// ---------------------------------------------------------------------------
// InMemoryEventSink
// ---------------------------------------------------------------------------

TEST(InMemoryEventSink, StartsEmpty) {
    const mx::InMemoryEventSink sink;

    EXPECT_TRUE(sink.events().empty());
}

TEST(InMemoryEventSink, RecordsAllThreeStreamsInArrivalOrder) {
    mx::InMemoryEventSink sink;
    mx::EventSink& port = sink; // used through the interface, like the engine does

    port.on_execution_report(mx::ExecutionReport{.order_id = mx::OrderId{1}});
    port.on_trade(mx::Trade{.quantity = mx::Quantity{5}});
    port.on_market_data(mx::MarketDataUpdate{.event = mx::MarketDataEvent::Bbo});
    port.on_execution_report(mx::ExecutionReport{.order_id = mx::OrderId{2}});

    // One vector keeps the order *between* streams, which SPEC §8.2 defines.
    const std::vector<mx::Event> expected{
        mx::ExecutionReport{.order_id = mx::OrderId{1}},
        mx::Trade{.quantity = mx::Quantity{5}},
        mx::MarketDataUpdate{.event = mx::MarketDataEvent::Bbo},
        mx::ExecutionReport{.order_id = mx::OrderId{2}},
    };
    EXPECT_EQ(sink.events(), expected);
}

TEST(InMemoryEventSink, ClearForgetsEverything) {
    mx::InMemoryEventSink sink;
    sink.on_trade(mx::Trade{});

    sink.clear();

    EXPECT_TRUE(sink.events().empty());
}

// ---------------------------------------------------------------------------
// SequencingEventSink
// ---------------------------------------------------------------------------

TEST(SequencingEventSink, StampsOneSequenceAcrossAllStreamsStartingAtOne) {
    mx::InMemoryEventSink recorded;
    mx::SequencingEventSink sequencer{recorded};

    sequencer.on_execution_report(mx::ExecutionReport{});
    sequencer.on_trade(mx::Trade{});
    sequencer.on_market_data(mx::MarketDataUpdate{});
    sequencer.on_execution_report(mx::ExecutionReport{});

    const auto& events = recorded.events();
    ASSERT_EQ(events.size(), 4U);
    EXPECT_EQ(std::get<mx::ExecutionReport>(events.at(0)).seq, mx::SequenceNumber{1});
    EXPECT_EQ(std::get<mx::Trade>(events.at(1)).seq, mx::SequenceNumber{2});
    EXPECT_EQ(std::get<mx::MarketDataUpdate>(events.at(2)).seq, mx::SequenceNumber{3});
    EXPECT_EQ(std::get<mx::ExecutionReport>(events.at(3)).seq, mx::SequenceNumber{4});
}

TEST(SequencingEventSink, NumbersTradesSeparatelyFromSequence) {
    mx::InMemoryEventSink recorded;
    mx::SequencingEventSink sequencer{recorded};

    sequencer.on_trade(mx::Trade{});
    sequencer.on_execution_report(mx::ExecutionReport{});
    sequencer.on_trade(mx::Trade{});

    const auto& events = recorded.events();
    ASSERT_EQ(events.size(), 3U);
    // trade_id counts trades only: 1, 2. seq counts every event: 1, 3.
    EXPECT_EQ(std::get<mx::Trade>(events.at(0)).trade_id, mx::TradeId{1});
    EXPECT_EQ(std::get<mx::Trade>(events.at(2)).trade_id, mx::TradeId{2});
    EXPECT_EQ(std::get<mx::Trade>(events.at(2)).seq, mx::SequenceNumber{3});
}

TEST(SequencingEventSink, LeavesEveryOtherFieldUnchanged) {
    mx::InMemoryEventSink recorded;
    mx::SequencingEventSink sequencer{recorded};
    const mx::ExecutionReport report{
        .timestamp = mx::Timestamp{1'000},
        .order_id = mx::OrderId{9},
        .client_id = mx::ClientId{42},
        .status = mx::ExecStatus::Accepted,
        .remaining_qty = mx::Quantity{250},
    };

    sequencer.on_execution_report(report);

    mx::ExecutionReport expected = report;
    expected.seq = mx::SequenceNumber{1};
    ASSERT_EQ(recorded.events().size(), 1U);
    EXPECT_EQ(recorded.events().at(0), mx::Event{expected});
}
