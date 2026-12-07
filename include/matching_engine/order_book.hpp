/// @file
/// @brief The limit order book of one instrument, with price-time matching.
///
/// Version 1 is built on standard containers and favours clarity over speed
/// (SPEC §11.2, "correct first, fast second"). The optimized layout of SPEC
/// §11.3 replaces the internals later, behind the same interface and tests.

#ifndef MATCHING_ENGINE_ORDER_BOOK_HPP
#define MATCHING_ENGINE_ORDER_BOOK_HPP

#include "matching_engine/event_sink.hpp"
#include "matching_engine/events.hpp"
#include "matching_engine/types.hpp"

#include <cstddef>
#include <functional>
#include <list>
#include <map>
#include <optional>

namespace matching_engine {

// ---------------------------------------------------------------------------
// Validated requests
//
// The validator (SPEC §5.3) turns each accepted Message into one of these.
// Unlike Message, every field is required and already checked, so the book
// never has to handle an invalid request ("make invalid states
// unrepresentable"). For example, a MarketOrder has no price field at all.
// ---------------------------------------------------------------------------

/// @brief A new limit order: trade at `price` or better (SPEC §2.1).
struct LimitOrder {
    Timestamp timestamp{};       ///< Time of the message; copied into every resulting event.
    OrderId order_id{};          ///< New, unique order ID.
    ClientId client_id{};        ///< Owner of the order.
    Side side{};                 ///< Buy or sell.
    Price price{};               ///< Limit: the worst price the owner accepts. Positive.
    Quantity quantity{};         ///< Quantity to trade. Positive.
    TimeInForce time_in_force{}; ///< What happens to an unfilled remainder (default GTC).

    friend constexpr bool operator==(const LimitOrder&, const LimitOrder&) = default;
};

/// @brief A new market order: trade now at any available price (FR-7).
struct MarketOrder {
    Timestamp timestamp{}; ///< Time of the message; copied into every resulting event.
    OrderId order_id{};    ///< New, unique order ID.
    ClientId client_id{};  ///< Owner of the order.
    Side side{};           ///< Buy or sell.
    Quantity quantity{};   ///< Quantity to trade. Positive.
    TimeInForce time_in_force{TimeInForce::Ioc}; ///< IOC or FOK; never GTC (INVALID_TIF).

    friend constexpr bool operator==(const MarketOrder&, const MarketOrder&) = default;
};

/// @brief A request to remove a resting order (FR-8).
struct CancelRequest {
    Timestamp timestamp{}; ///< Time of the message; copied into every resulting event.
    OrderId order_id{};    ///< The resting order to remove; live and owned by the sender.

    friend constexpr bool operator==(const CancelRequest&, const CancelRequest&) = default;
};

/// @brief A request to change a resting order's price and open quantity (FR-9, SPEC §5.2).
struct ModifyRequest {
    Timestamp timestamp{}; ///< Time of the message; copied into every resulting event.
    OrderId order_id{};    ///< The resting order to change; live and owned by the sender.
    Price price{};         ///< New limit price. Positive.
    Quantity quantity{};   ///< New open (remaining) quantity. Positive.

    friend constexpr bool operator==(const ModifyRequest&, const ModifyRequest&) = default;
};

/// @brief The bids and asks of one instrument, matched by price-time priority.
///
/// Each operation emits its events through the EventSink it is given, in the
/// order of SPEC §8.2. `seq` and `trade_id` are left at zero; see
/// SequencingEventSink. The sink is passed per call rather than stored, so the
/// book holds no reference to the outside world.
///
/// Preconditions are the validator's job (SPEC §5.3): order IDs are new for
/// adds and live for cancels and modifies. A cancel or modify of an unknown ID
/// is ignored, so the book stays consistent even if that is ever violated.
class OrderBook {
public:
    /// Creates an empty book for @p instrument.
    explicit OrderBook(InstrumentId instrument) noexcept
        : instrument_{instrument} {}

    /// @brief Adds a limit order (FR-2 – FR-6).
    ///
    /// Emits ACCEPTED, then for each fill a trade, the resting order's report,
    /// the aggressor's report and a TRADE update. What happens to an unfilled
    /// remainder depends on the time in force:
    ///   - GTC: rests on the book silently (ACCEPTED already covered it).
    ///   - IOC: CANCELLED with reason IOC_REMAINDER.
    ///   - FOK: checked BEFORE any matching. If the full quantity cannot be
    ///     filled within the limit: CANCELLED with reason FOK_UNFILLABLE, no
    ///     trades, and the book is unchanged.
    /// Finally a BBO update if the top of the book changed.
    void add_limit(const LimitOrder& order, EventSink& sink);

    /// @brief Adds a market order (FR-7): like an IOC or FOK limit order without a limit.
    ///
    /// An unfilled IOC remainder is CANCELLED with reason NO_LIQUIDITY. A market
    /// order never rests: a GTC time in force (rejected by the validator) is
    /// treated as IOC.
    void add_market(const MarketOrder& order, EventSink& sink);

    /// @brief Cancels a resting order at its owner's request (FR-8).
    ///
    /// Emits CANCELLED with reason CLIENT_REQUEST, then a BBO update if the top
    /// of the book changed.
    void cancel(const CancelRequest& request, EventSink& sink);

    /// @brief Changes a resting order's price and/or open quantity (FR-9, SPEC §5.2).
    ///
    /// Emits MODIFIED with the new open quantity. Then:
    ///   - same price, same or lower quantity: updated in place, and the order
    ///     KEEPS its time priority;
    ///   - higher quantity or a new price: the order LOSES priority. It is taken
    ///     off the book and re-entered like a new GTC order, so a new price that
    ///     crosses the spread trades immediately, and any remainder rests at the
    ///     back of its level.
    /// Finally a BBO update if the top of the book changed.
    void modify(const ModifyRequest& request, EventSink& sink);

    /// @return The highest bid price and the total quantity resting there, if any.
    [[nodiscard]] std::optional<PriceQuantity> best_bid() const;

    /// @return The lowest ask price and the total quantity resting there, if any.
    [[nodiscard]] std::optional<PriceQuantity> best_ask() const;

    /// @return Whether @p order_id is resting in this book.
    [[nodiscard]] bool contains(OrderId order_id) const;

    /// @return The client that owns resting order @p order_id, or std::nullopt
    ///         if it is not resting here (never existed, filled or cancelled).
    ///         Used by validation for UNKNOWN_ORDER and NOT_OWNER (SPEC §5.3).
    [[nodiscard]] std::optional<ClientId> owner_of(OrderId order_id) const;

    /// @return The number of resting orders on both sides.
    [[nodiscard]] std::size_t order_count() const noexcept { return orders_.size(); }

    /// @brief Checks the book's structural invariants (SPEC §9).
    ///
    /// I-3 (best bid < best ask), I-4 (each level's total matches its orders)
    /// and I-5 (no empty levels), plus agreement between the order index and
    /// the levels. Linear time, so meant for tests and debug checks.
    [[nodiscard]] bool invariants_hold() const;

private:
    /// An order waiting on the book.
    struct RestingOrder {
        OrderId order_id;
        ClientId client_id;
        Quantity remaining; ///< Open quantity; always positive while resting.
    };

    /// All orders at one price, oldest first (time priority, FIFO).
    ///
    /// std::list because a cancel must remove an order from the middle of the
    /// queue without invalidating the stored iterators of the other orders.
    struct PriceLevel {
        std::list<RestingOrder> orders;
        Quantity total; ///< Sum of `remaining` over `orders` (I-4).
    };

    // Price levels keyed by price, sorted so that begin() is always the BEST
    // level: highest price first for bids, lowest first for asks. The
    // comparator is part of the map's type, so the two sides are different types.
    using Bids = std::map<Price, PriceLevel, std::greater<>>;
    using Asks = std::map<Price, PriceLevel, std::less<>>;

    /// Where a resting order lives, so a cancel can find it without searching.
    struct OrderLocation {
        Side side{};
        Price price;
        std::list<RestingOrder>::iterator position;
    };

    using OrderIndex = std::map<OrderId, OrderLocation>;

    /// The incoming side of a match: a new order, or a modified order being
    /// re-entered. `limit` is empty for a market order, which takes any price.
    struct Aggressor {
        Timestamp timestamp;
        OrderId order_id;
        ClientId client_id;
        Side side{};
        std::optional<Price> limit;
        Quantity remaining;
    };

    /// Runs @p aggressor against the book according to @p time_in_force: the
    /// FOK pre-check, matching, then resting or cancelling the remainder.
    void execute(Aggressor& aggressor, TimeInForce time_in_force, EventSink& sink);

    template <typename Levels>
    void match(Aggressor& aggressor, Levels& opposite_levels, EventSink& sink);

    template <typename Levels>
    [[nodiscard]] static bool can_fill_completely(const Aggressor& aggressor,
                                                  const Levels& opposite_levels);

    template <typename Levels>
    void rest(const Aggressor& aggressor, Price price, Levels& own_side);

    template <typename Levels>
    void remove_from_level(const OrderLocation& location, Levels& levels);

    /// Takes a resting order off its level and out of the index.
    void erase_order(OrderIndex::iterator found);

    void report_cancelled(const Aggressor& aggressor, Reason reason, EventSink& sink) const;

    void publish_bbo_if_changed(Timestamp timestamp, EventSink& sink);

    template <typename Levels>
    [[nodiscard]] static std::optional<PriceQuantity> top_of(const Levels& levels);

    template <typename Levels>
    [[nodiscard]] bool levels_consistent(const Levels& levels, Side side,
                                         std::size_t& orders_seen) const;

    InstrumentId instrument_;
    Bids bids_;
    Asks asks_;

    // Ordered map rather than unordered_map: iteration order is deterministic
    // (SPEC §8.1), and no hash function is needed for OrderId. O(log n) is fine
    // for version 1.
    OrderIndex orders_;

    // The top of book as last published, to detect changes (FR-13).
    std::optional<PriceQuantity> published_bid_;
    std::optional<PriceQuantity> published_ask_;
};

} // namespace matching_engine

#endif // MATCHING_ENGINE_ORDER_BOOK_HPP
