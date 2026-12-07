/// @file
/// @brief The input message type: one decoded row of the order file.
///
/// Every input adapter (CSV, binary, server) turns its wire format into a
/// Message, so the engine core never deals with text or bytes (SPEC §11.1).

#ifndef MATCHING_ENGINE_MESSAGE_HPP
#define MATCHING_ENGINE_MESSAGE_HPP

#include "matching_engine/types.hpp"

#include <optional>

namespace matching_engine {

/// @brief A single request to the engine: a new order, a cancel or a modify.
///
/// Plain data with no invariants of its own. Which fields are required for
/// which message type is checked by validation (SPEC §5.3), not here. Fields
/// follow the CSV column order of SPEC §6.3, and every field has a default so
/// that fields a message type does not use are zero rather than garbage (ES.20).
///
/// Trivially copyable so it can be stored in queues and ring buffers on the hot
/// path without allocation.
struct Message {
    Timestamp timestamp{};     ///< Event time; must not decrease from one message to the next.
    OrderType type{};          ///< Which action this message requests.
    OrderId order_id{};        ///< The new order's ID, or the target of a cancel/modify.
    InstrumentId instrument{}; ///< Instrument index, resolved from the symbol by the input adapter.
    Side side{};               ///< Buy or sell. Unused for cancel and modify.
    std::optional<Price> price{}; ///< Limit price, or the new price of a modify. Empty for market
                                  ///< orders and cancels: "no price" must differ from "price 0".
    Quantity quantity{};          ///< Order size, or the new size of a modify. Unused for cancel.
    TimeInForce time_in_force{};  ///< GTC, IOC or FOK. Unused for cancel and modify.
    ClientId client_id{};         ///< Sender; for cancel/modify it must match the order's owner.

    /// Field-by-field comparison; lets tests compare whole messages.
    friend constexpr bool operator==(const Message&, const Message&) = default;
};

} // namespace matching_engine

#endif // MATCHING_ENGINE_MESSAGE_HPP
