/// @file
/// @brief Reads the order file (SPEC §6.3) one message at a time.

#ifndef MATCHING_ENGINE_IO_ORDER_READER_HPP
#define MATCHING_ENGINE_IO_ORDER_READER_HPP

#include "matching_engine/io/instruments.hpp"
#include "matching_engine/message.hpp"

#include <cstddef>
#include <istream>
#include <optional>
#include <string>

namespace matching_engine::io {

/// One line of the order file, decoded.
struct OrderLine {
    /// The decoded message. If the line is malformed, this holds whatever
    /// fields could be read (timestamp, order ID, symbol, client ID), so the
    /// REJECTED report can still identify the order; unreadable fields are 0.
    Message message{};

    /// True if the line could not be decoded (SPEC §5.3: MALFORMED). Pass the
    /// message to Engine::reject_malformed instead of Engine::process.
    bool malformed{false};

    std::size_t line_number{0}; ///< 1-based line in the file, for diagnostics.
};

/// @brief Streams messages from an order file in the CSV format of SPEC §6.3.
///
/// Decoding is strict and local to one line: a line with the wrong number of
/// fields, a value that does not parse, a missing required field or a field
/// that must be empty but isn't makes that line MALFORMED. Reading continues
/// with the next line.
///
/// Some content checks are left to the validator on purpose, so that every
/// input format (CSV, binary, server) gets the same reason codes: an unknown
/// symbol (UNKNOWN_SYMBOL), a non-positive quantity (INVALID_QUANTITY), a
/// price on a market order (INVALID_PRICE) and GTC on a market order
/// (INVALID_TIF).
///
/// Empty lines are skipped. A trailing '\r' (Windows line ending) is ignored.
class OrderReader {
public:
    /// Reads and checks the header row.
    /// @throws InputError if the header is missing or differs from SPEC §6.3.
    /// @param in      The order file. Must outlive the reader.
    /// @param symbols Resolves symbols to InstrumentIds. Must outlive the reader.
    OrderReader(std::istream& in, SymbolTable& symbols);

    /// @return The next non-empty line, or nothing at the end of the file.
    [[nodiscard]] std::optional<OrderLine> next();

private:
    std::istream* in_; // pointers, not references: see C.12
    SymbolTable* symbols_;
    std::string line_; // reused for every line, so reading doesn't allocate per line
    std::size_t line_number_{1};
};

} // namespace matching_engine::io

#endif // MATCHING_ENGINE_IO_ORDER_READER_HPP
