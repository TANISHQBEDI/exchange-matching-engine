/// @file
/// @brief The instrument config file (SPEC §6.2) and the symbol table built from it.

#ifndef MATCHING_ENGINE_IO_INSTRUMENTS_HPP
#define MATCHING_ENGINE_IO_INSTRUMENTS_HPP

#include "matching_engine/types.hpp"
#include "matching_engine/validator.hpp"

#include <cstddef>
#include <functional>
#include <istream>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace matching_engine::io {

/// @brief A problem with a whole input file that stops the program.
///
/// SPEC §6.2: an invalid config is a fatal startup error, not a rejection. The
/// same goes for an order file without its header row. (A single bad order
/// line is not fatal: it becomes a MALFORMED rejection.) The message names the
/// file, the line and the problem, so the user can fix it.
class InputError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

/// One row of the instrument config.
struct Instrument {
    std::string symbol{};  ///< 1 to 8 printable ASCII characters, no comma.
    InstrumentSpec spec{}; ///< Tick size, lot size and price band.
};

/// @brief Reads an instrument config in the format of SPEC §6.2.
///
/// The header must be exactly `symbol,tick_size,lot_size,min_price,max_price`.
/// Checks every row: symbol 1 – 8 printable ASCII characters and unique;
/// tick_size, lot_size and min_price positive; min_price <= max_price. Empty
/// lines are ignored; at least one instrument is required.
///
/// @return The instruments in file order. The position is the InstrumentId.
/// @throws InputError on the first problem found.
[[nodiscard]] std::vector<Instrument> read_instruments(std::istream& in);

/// @return Just the trading rules, in InstrumentId order, as Engine expects them.
[[nodiscard]] std::vector<InstrumentSpec> specs_of(const std::vector<Instrument>& instruments);

/// @brief Maps symbols to InstrumentIds and back, for the input and output adapters.
///
/// Configured instruments get IDs 0 .. N-1 in config order. A symbol that is
/// not configured still gets its own ID (N, N+1, ...) the first time it is
/// seen: the validator rejects it as UNKNOWN_SYMBOL because the ID is out of
/// the configured range, and the output can still print the symbol the client
/// actually sent. Once the 16-bit ID space is exhausted, unknown symbols map to
/// kUnknownInstrument.
class SymbolTable {
public:
    explicit SymbolTable(const std::vector<Instrument>& configured);

    /// @return The ID of @p symbol, assigning a new one to an unknown symbol.
    [[nodiscard]] InstrumentId intern(std::string_view symbol);

    /// @return The symbol of @p instrument, or "" if no symbol has that ID.
    [[nodiscard]] std::string_view name(InstrumentId instrument) const;

    /// @return The number of configured instruments (the valid IDs are below it).
    [[nodiscard]] std::size_t configured_count() const noexcept { return configured_count_; }

private:
    std::vector<std::string> names_;                       ///< Indexed by InstrumentId.
    std::map<std::string, InstrumentId, std::less<>> ids_; ///< less<> allows string_view lookup.
    std::size_t configured_count_;
};

} // namespace matching_engine::io

#endif // MATCHING_ENGINE_IO_INSTRUMENTS_HPP
