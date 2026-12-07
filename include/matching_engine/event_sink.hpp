/// @file
/// @brief The outbound port of the engine (SPEC §11.1) and two core implementations.
///
/// The core never writes files or sockets. It hands every event to an
/// EventSink, and adapters (CSV writers, the WebSocket publisher) implement the
/// interface. This header also provides:
///   - InMemoryEventSink:   records events in a vector (tests, benchmarks).
///   - SequencingEventSink: stamps `seq` and `trade_id`, then forwards.

#ifndef MATCHING_ENGINE_EVENT_SINK_HPP
#define MATCHING_ENGINE_EVENT_SINK_HPP

#include "matching_engine/events.hpp"
#include "matching_engine/types.hpp"

#include <cstdint>
#include <variant>
#include <vector>

namespace matching_engine {

/// @brief Receives the engine's output events, in the order of SPEC §8.2.
///
/// An abstract base class: it has only pure virtual functions, and callers use
/// it through a reference (`EventSink&`) so any implementation can be plugged in.
class EventSink {
public:
    EventSink() = default;

    /// Virtual so that deleting a derived sink through an `EventSink*` runs the
    /// derived destructor (Core Guidelines C.35).
    virtual ~EventSink() = default;

    virtual void on_execution_report(const ExecutionReport& report) = 0;
    virtual void on_trade(const Trade& trade) = 0;
    virtual void on_market_data(const MarketDataUpdate& update) = 0;

protected:
    // Copying through a base reference would "slice" off the derived part, so
    // copy and move are only available to derived classes (C.67).
    EventSink(const EventSink&) = default;
    EventSink(EventSink&&) = default;
    EventSink& operator=(const EventSink&) = default;
    EventSink& operator=(EventSink&&) = default;
};

/// Any one output event. A std::variant holds exactly one of the listed types
/// and knows which one, like a type-safe union.
using Event = std::variant<ExecutionReport, Trade, MarketDataUpdate>;

/// @brief Records every event, in arrival order, in a single vector.
///
/// One vector rather than three keeps the relative order of the three streams,
/// which is exactly what SPEC §8.2 specifies and what the tests check.
class InMemoryEventSink final : public EventSink {
public:
    void on_execution_report(const ExecutionReport& report) override {
        events_.emplace_back(report);
    }
    void on_trade(const Trade& trade) override { events_.emplace_back(trade); }
    void on_market_data(const MarketDataUpdate& update) override { events_.emplace_back(update); }

    /// @return All events received so far, oldest first.
    [[nodiscard]] const std::vector<Event>& events() const noexcept { return events_; }

    /// Forgets all recorded events.
    void clear() noexcept { events_.clear(); }

private:
    std::vector<Event> events_;
};

/// @brief Stamps the global `seq` and `trade_id` counters, then forwards to another sink.
///
/// Order books emit events with `seq` and `trade_id` left at zero, because
/// both counters are global across all instruments (SPEC §7, §11.1), and a
/// single book cannot know about the others. The engine owns one
/// SequencingEventSink in front of its real output. This is the *decorator*
/// pattern: same interface, extra behaviour, then delegate.
class SequencingEventSink final : public EventSink {
public:
    /// @param next Where stamped events are forwarded. Must outlive this object.
    explicit SequencingEventSink(EventSink& next) noexcept
        : next_{&next} {}

    void on_execution_report(const ExecutionReport& report) override {
        ExecutionReport stamped = report;
        stamped.seq = next_seq();
        next_->on_execution_report(stamped);
    }

    void on_trade(const Trade& trade) override {
        Trade stamped = trade;
        stamped.seq = next_seq();
        stamped.trade_id = TradeId{++last_trade_id_};
        next_->on_trade(stamped);
    }

    void on_market_data(const MarketDataUpdate& update) override {
        MarketDataUpdate stamped = update;
        stamped.seq = next_seq();
        next_->on_market_data(stamped);
    }

private:
    /// @return The next sequence number: 1 for the first event, then 2, 3, ...
    SequenceNumber next_seq() noexcept { return SequenceNumber{++last_seq_}; }

    // A pointer, not a reference member: reference members make the class
    // impossible to assign (Core Guidelines C.12).
    EventSink* next_;
    std::uint64_t last_seq_{0};
    std::uint64_t last_trade_id_{0};
};

} // namespace matching_engine

#endif // MATCHING_ENGINE_EVENT_SINK_HPP
