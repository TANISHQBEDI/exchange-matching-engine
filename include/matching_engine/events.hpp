/// @file
/// @brief The output event types the engine emits through its EventSink.
///
/// Each type maps to one output stream (SPEC §7.1–§7.3). Every event carries a
/// `seq` from a single counter shared by all three streams, so the streams can
/// be merged back into the exact order the engine produced them (SPEC §7, §8.2).
/// Fields follow the CSV column order so the writers can emit them in sequence.

#ifndef MATCHING_ENGINE_EVENTS_HPP
#define MATCHING_ENGINE_EVENTS_HPP

#include "matching_engine/types.hpp"

#include <cstdint>
#include <optional>

namespace matching_engine {

/// @brief A change in the state of one order, sent to the order's owner (SPEC §7.1).
///
/// Emitted when an order is accepted, rejected, filled (partly or fully),
/// cancelled or modified.
struct ExecutionReport {
    SequenceNumber seq{};              ///< Global output sequence number.
    Timestamp timestamp{};             ///< Timestamp of the input message that caused this report.
    InstrumentId instrument{};         ///< Instrument the order belongs to.
    OrderId order_id{};                ///< The order this report is about.
    ClientId client_id{};              ///< Owner of the order.
    std::optional<Side> side{};        ///< Side of the order. Empty only on the REJECTED report
                                       ///< of a message without a side (cancel, modify, malformed).
    ExecStatus status{};               ///< What happened to the order.
    Quantity filled_qty{};             ///< Quantity traded in this event; zero if nothing traded.
    std::optional<Price> fill_price{}; ///< Price of this fill. Empty for reports without a fill
                                       ///< (accepted, rejected, cancelled, modified).
    Quantity remaining_qty{};          ///< Quantity still open after this event.
    Reason reason{};                   ///< Why the order was rejected or cancelled; otherwise None.

    /// Field-by-field comparison; lets tests compare whole events.
    friend constexpr bool operator==(const ExecutionReport&, const ExecutionReport&) = default;
};

/// @brief One match between an aggressor and a resting order (SPEC §7.2).
struct Trade {
    SequenceNumber seq{};      ///< Global output sequence number.
    Timestamp timestamp{};     ///< Timestamp of the aggressor's message.
    InstrumentId instrument{}; ///< Instrument that traded.
    TradeId trade_id{};        ///< Global trade counter, starting at 1.
    OrderId buy_order_id{};    ///< The buying order, whether it was aggressor or resting.
    OrderId sell_order_id{};   ///< The selling order, whether it was aggressor or resting.
    Price price{};             ///< Always the resting order's price, so never empty (I-7).
    Quantity quantity{};       ///< Quantity exchanged; always positive.
    Side aggressor_side{};     ///< Side of the incoming order that triggered the trade.

    /// Field-by-field comparison; lets tests compare whole events.
    friend constexpr bool operator==(const Trade&, const Trade&) = default;
};

/// @brief A price together with the quantity available or traded at it.
///
/// The two are always present or absent together, so they are grouped and made
/// optional as a unit in MarketDataUpdate.
struct PriceQuantity {
    Price price{};       ///< The price.
    Quantity quantity{}; ///< Total quantity at that price (BBO), or the traded quantity (trade).

    /// Equal when both price and quantity match. Used to detect whether the top
    /// of the book changed before publishing a BBO update (FR-13).
    friend constexpr bool operator==(const PriceQuantity&, const PriceQuantity&) = default;
};

/// Kind of market-data update (SPEC §7.3). Stored in one byte, like the other enums.
enum class MarketDataEvent : std::uint8_t {
    Bbo,   ///< The best bid and/or best ask changed.
    Trade, ///< A trade happened; reports its price and quantity.
};

/// @brief Public market data: a change to the top of the book, or a trade (SPEC §7.3).
///
/// Unlike ExecutionReport, this is visible to every participant and contains no
/// order or client IDs.
struct MarketDataUpdate {
    SequenceNumber seq{};                ///< Global output sequence number.
    Timestamp timestamp{};               ///< Timestamp of the message that caused the change.
    InstrumentId instrument{};           ///< Instrument whose market data changed.
    MarketDataEvent event{};             ///< Which kind of update this is.
    std::optional<PriceQuantity> bid{};  ///< Best bid. BBO only; empty if there are no buy orders.
    std::optional<PriceQuantity> ask{};  ///< Best ask. BBO only; empty if there are no sell orders.
    std::optional<PriceQuantity> last{}; ///< The trade's price and quantity. TRADE only.

    /// Field-by-field comparison; lets tests compare whole events.
    friend constexpr bool operator==(const MarketDataUpdate&, const MarketDataUpdate&) = default;
};

} // namespace matching_engine

#endif // MATCHING_ENGINE_EVENTS_HPP
