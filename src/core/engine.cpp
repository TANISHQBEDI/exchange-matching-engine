#include "matching_engine/engine.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <variant>

namespace matching_engine {

namespace {

/// The "overloaded" idiom: builds one callable out of several lambdas, so
/// std::visit can pick the lambda that matches the variant's current type.
/// If a case is missing, std::visit does not compile: the compiler checks
/// that every alternative is handled.
///
/// Inheriting from several lambda types is the point of the idiom: each is an
/// empty class with one operator(), so none of the usual multiple-inheritance
/// problems (diamonds, shared state) can arise.
template <typename... Lambdas>
struct Overloaded : Lambdas... { // NOLINT(misc-multiple-inheritance): see above
    using Lambdas::operator()...;
};

} // namespace

Engine::Engine(const std::vector<InstrumentSpec>& instruments, EventSink& output)
    : validator_{instruments}
    , output_{output} {
    books_.reserve(instruments.size());
    for (std::size_t index = 0; index < instruments.size(); ++index) {
        books_.emplace_back(InstrumentId{static_cast<std::uint16_t>(index)});
    }
}

void Engine::process(const Message& message) {
    const ValidationResult result = validator_.validate(message, *this);

    // After validation succeeded, the instrument is known to exist, so .at()
    // never throws here; it just keeps the indexing checked.
    std::visit(Overloaded{
                   [&](const Rejection& rejection) {
                       // Only a new order has a side; a cancel or modify leaves it empty.
                       const bool new_order =
                           message.type == OrderType::Limit || message.type == OrderType::Market;
                       reject(message, rejection.reason,
                              new_order ? std::optional{message.side} : std::nullopt);
                   },
                   [&](const LimitOrder& order) {
                       books_.at(message.instrument.value()).add_limit(order, output_);
                   },
                   [&](const MarketOrder& order) {
                       books_.at(message.instrument.value()).add_market(order, output_);
                   },
                   [&](const CancelRequest& request) {
                       books_.at(message.instrument.value()).cancel(request, output_);
                   },
                   [&](const ModifyRequest& request) {
                       books_.at(message.instrument.value()).modify(request, output_);
                   },
               },
               result);
}

void Engine::reject_malformed(const Message& best_effort) {
    reject(best_effort, Reason::Malformed, std::nullopt);
}

const OrderBook& Engine::book(InstrumentId instrument) const {
    return books_.at(instrument.value());
}

std::optional<ClientId> Engine::owner_of(InstrumentId instrument, OrderId order_id) const {
    if (instrument.value() >= books_.size()) {
        return std::nullopt;
    }
    return books_.at(instrument.value()).owner_of(order_id);
}

void Engine::reject(const Message& message, Reason reason, std::optional<Side> side) {
    // SPEC §8.2 step 1: a single REJECTED report, then stop. The fields come
    // from the message as sent; nothing was filled and nothing stays open.
    output_.on_execution_report(ExecutionReport{
        .timestamp = message.timestamp,
        .instrument = message.instrument,
        .order_id = message.order_id,
        .client_id = message.client_id,
        .side = side,
        .status = ExecStatus::Rejected,
        .remaining_qty = Quantity{0},
        .reason = reason,
    });
}

} // namespace matching_engine
