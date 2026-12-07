/// @file
/// @brief The engine: the single inbound port of the matching core (SPEC §11.1).
///
/// `Engine::process(const Message&)` is the only way in. Every adapter (the CSV
/// replay tool, the benchmark, the server) feeds messages here, one at a time
/// and in input order (SPEC §8.1), and receives events through its EventSink.

#ifndef MATCHING_ENGINE_ENGINE_HPP
#define MATCHING_ENGINE_ENGINE_HPP

#include "matching_engine/event_sink.hpp"
#include "matching_engine/message.hpp"
#include "matching_engine/order_book.hpp"
#include "matching_engine/types.hpp"
#include "matching_engine/validator.hpp"

#include <cstddef>
#include <optional>
#include <vector>

namespace matching_engine {

/// @brief Validates messages, routes them to per-instrument books, and numbers the output.
///
/// For each message (SPEC §8.2):
///   1. Validation. On failure, one REJECTED report with the reason, and
///      nothing else happens.
///   2. Routing to the OrderBook of the message's instrument. Each instrument
///      has an independent book (FR-10); order IDs are unique across all of them.
///   3. All events pass through one SequencingEventSink, so `seq` and
///      `trade_id` are global across instruments, as SPEC §7 requires.
///
/// Single-threaded by design (ADR-0002): call process() from one thread only.
class Engine final : private OrderDirectory {
public:
    /// @param instruments Rules per instrument; the index is the InstrumentId.
    /// @param output      Receives every event. Must outlive the engine.
    Engine(const std::vector<InstrumentSpec>& instruments, EventSink& output);

    // The engine is a long-lived service with internal state; copying one
    // would duplicate the books and the counters. Not copyable or movable.
    Engine(const Engine&) = delete;
    Engine(Engine&&) = delete;
    Engine& operator=(const Engine&) = delete;
    Engine& operator=(Engine&&) = delete;
    ~Engine() override = default;

    /// Processes one input message completely, emitting all of its events.
    void process(const Message& message);

    /// @brief Rejects input that could not be decoded at all (MALFORMED, SPEC §5.3).
    ///
    /// For adapters: a line or record that does not parse never becomes a
    /// valid Message, but it still needs its REJECTED report in sequence with
    /// everything else. @p best_effort carries whatever fields could be read,
    /// so the report can identify the order. Like any rejection, it has no
    /// other effect. The report's side is empty: an unreadable line has no
    /// trustworthy side.
    void reject_malformed(const Message& best_effort);

    /// @return The number of configured instruments.
    [[nodiscard]] std::size_t instrument_count() const noexcept { return books_.size(); }

    /// @return The book of @p instrument. Read-only: changes go through process().
    /// @pre `instrument.value() < instrument_count()`.
    [[nodiscard]] const OrderBook& book(InstrumentId instrument) const;

private:
    /// OrderDirectory, for the validator: is this order live, and whose is it?
    [[nodiscard]] std::optional<ClientId> owner_of(InstrumentId instrument,
                                                   OrderId order_id) const override;

    void reject(const Message& message, Reason reason, std::optional<Side> side);

    Validator validator_;
    std::vector<OrderBook> books_; ///< One per instrument, indexed by InstrumentId.
    SequencingEventSink output_;   ///< Stamps seq/trade_id, then forwards to the caller's sink.
};

} // namespace matching_engine

#endif // MATCHING_ENGINE_ENGINE_HPP
