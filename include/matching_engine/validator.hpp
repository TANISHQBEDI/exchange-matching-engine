/// @file
/// @brief Validation of incoming messages (SPEC §5.3).
///
/// The validator is the gate between untrusted input and the order books. It
/// turns each Message into either a Rejection with a reason code, or one of
/// the validated request types the OrderBook accepts. The books never see an
/// invalid request.

#ifndef MATCHING_ENGINE_VALIDATOR_HPP
#define MATCHING_ENGINE_VALIDATOR_HPP

#include "matching_engine/message.hpp"
#include "matching_engine/order_book.hpp"
#include "matching_engine/types.hpp"

#include <optional>
#include <set>
#include <variant>
#include <vector>

namespace matching_engine {

/// @brief Trading rules of one instrument, from the instrument config (SPEC §6.2).
///
/// The config loader guarantees tick_size > 0, lot_size > 0 and
/// 0 < min_price <= max_price.
struct InstrumentSpec {
    Price tick_size{};   ///< Prices must be a multiple of this.
    Quantity lot_size{}; ///< Quantities must be a multiple of this.
    Price min_price{};   ///< Lowest allowed limit price (inclusive).
    Price max_price{};   ///< Highest allowed limit price (inclusive).

    /// Field-by-field comparison; lets tests compare whole specs.
    friend constexpr bool operator==(const InstrumentSpec&, const InstrumentSpec&) = default;
};

/// Index of an InstrumentId that names no instrument. Input adapters use it
/// for a symbol that is not in the config, so validation can report
/// UNKNOWN_SYMBOL in sequence with everything else.
inline constexpr InstrumentId kUnknownInstrument{0xFFFF};

/// @brief Read-only view of the live orders, needed for UNKNOWN_ORDER and NOT_OWNER.
///
/// An interface so the validator does not depend on how the engine stores its
/// books, and so tests can supply a simple fake.
class OrderDirectory {
public:
    OrderDirectory() = default;
    virtual ~OrderDirectory() = default;

    /// @return The owner of live order @p order_id on @p instrument, or
    ///         std::nullopt if no such order is resting there.
    [[nodiscard]] virtual std::optional<ClientId> owner_of(InstrumentId instrument,
                                                           OrderId order_id) const = 0;

protected:
    OrderDirectory(const OrderDirectory&) = default;
    OrderDirectory(OrderDirectory&&) = default;
    OrderDirectory& operator=(const OrderDirectory&) = default;
    OrderDirectory& operator=(OrderDirectory&&) = default;
};

/// A message that failed validation, and why.
struct Rejection {
    Reason reason{};

    friend constexpr bool operator==(const Rejection&, const Rejection&) = default;
};

/// The outcome of validating one message: exactly one of these alternatives.
using ValidationResult =
    std::variant<Rejection, LimitOrder, MarketOrder, CancelRequest, ModifyRequest>;

/// @brief Checks messages against SPEC §5.3, in the order the table lists them.
///
/// The first failing check decides the reason, so a message with several
/// problems always gets the same rejection (determinism, SPEC §8).
///
/// A rejected message "has no other effect": its order ID is not consumed and
/// it does not move the timestamp clock forward. Only accepted messages do.
class Validator {
public:
    /// @param instruments Rules per instrument, indexed by InstrumentId.
    explicit Validator(std::vector<InstrumentSpec> instruments);

    /// @brief Validates @p message and, if it is accepted, records it.
    ///
    /// Recording means: a new order's ID counts as used from now on
    /// (DUPLICATE_ORDER_ID), and its timestamp becomes the one later messages
    /// must not go below (TIMESTAMP_REGRESSION).
    ///
    /// @param live_orders Used for CANCEL and MODIFY only.
    [[nodiscard]] ValidationResult validate(const Message& message,
                                            const OrderDirectory& live_orders);

private:
    [[nodiscard]] std::optional<Reason> check(const Message& message,
                                              const OrderDirectory& live_orders) const;

    /// DUPLICATE_ORDER_ID, UNKNOWN_ORDER and NOT_OWNER: the checks that need state.
    [[nodiscard]] std::optional<Reason>
    check_order_identity(const Message& message, const OrderDirectory& live_orders) const;

    std::vector<InstrumentSpec> instruments_;

    // Every order ID accepted in this session, live or not: an ID may never be
    // reused, even after its order has filled or been cancelled.
    std::set<OrderId> used_order_ids_;

    std::optional<Timestamp> last_timestamp_; ///< Of the last accepted message.
};

} // namespace matching_engine

#endif // MATCHING_ENGINE_VALIDATOR_HPP
