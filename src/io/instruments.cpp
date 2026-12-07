#include "matching_engine/io/instruments.hpp"

#include "matching_engine/price.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <istream>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "csv_fields.hpp"

namespace matching_engine::io {

namespace {

constexpr std::string_view kHeader = "symbol,tick_size,lot_size,min_price,max_price";
constexpr std::size_t kFieldCount = 5;
constexpr std::size_t kMaxSymbolLength = 8;

/// Builds the error for a problem on line @p line_number.
[[nodiscard]] InputError error_at(std::size_t line_number, std::string_view problem) {
    return InputError{"instrument config, line " + std::to_string(line_number) + ": " +
                      std::string{problem}};
}

/// Printable ASCII without space: '!' (0x21) to '~' (0x7E). Commas never get
/// here because they separate the fields.
[[nodiscard]] bool is_valid_symbol(std::string_view symbol) {
    if (symbol.empty() || symbol.size() > kMaxSymbolLength) {
        return false;
    }
    return std::ranges::all_of(symbol, [](char c) { return c >= '!' && c <= '~'; });
}

/// Parses a price field that must be strictly positive.
[[nodiscard]] Price positive_price(std::string_view text, std::size_t line_number,
                                   std::string_view field) {
    const std::optional<Price> price = parse_price(text);
    if (!price || *price <= Price{0}) {
        throw error_at(line_number, std::string{field} + " must be a positive price, got '" +
                                        std::string{text} + "'");
    }
    return *price;
}

/// Parses one data row. @throws InputError if anything in it is invalid.
[[nodiscard]] Instrument parse_row(std::string_view line, std::size_t line_number) {
    const std::vector<std::string_view> fields = detail::split_fields(line);
    if (fields.size() != kFieldCount) {
        throw error_at(line_number, "expected 5 fields, found " + std::to_string(fields.size()));
    }

    const std::string_view symbol = fields.at(0);
    if (!is_valid_symbol(symbol)) {
        throw error_at(line_number, "symbol must be 1 to 8 printable ASCII characters, got '" +
                                        std::string{symbol} + "'");
    }

    const Price tick_size = positive_price(fields.at(1), line_number, "tick_size");

    const std::optional<std::int64_t> lot = detail::parse_integer<std::int64_t>(fields.at(2));
    if (!lot || *lot <= 0) {
        throw error_at(line_number, "lot_size must be a positive whole number, got '" +
                                        std::string{fields.at(2)} + "'");
    }

    const Price min_price = positive_price(fields.at(3), line_number, "min_price");
    const Price max_price = positive_price(fields.at(4), line_number, "max_price");
    if (min_price > max_price) {
        throw error_at(line_number, "min_price must not be greater than max_price");
    }

    return Instrument{
        .symbol = std::string{symbol},
        .spec =
            InstrumentSpec{
                .tick_size = tick_size,
                .lot_size = Quantity{*lot},
                .min_price = min_price,
                .max_price = max_price,
            },
    };
}

} // namespace

std::vector<Instrument> read_instruments(std::istream& in) {
    std::string line;
    if (!std::getline(in, line) || detail::strip_carriage_return(line) != kHeader) {
        throw error_at(1, "expected the header '" + std::string{kHeader} + "'");
    }

    std::vector<Instrument> instruments;
    std::set<std::string, std::less<>> symbols;
    std::size_t line_number = 1;
    while (std::getline(in, line)) {
        ++line_number;
        const std::string_view row = detail::strip_carriage_return(line);
        if (row.empty()) {
            continue;
        }
        Instrument instrument = parse_row(row, line_number);
        if (!symbols.insert(instrument.symbol).second) {
            throw error_at(line_number, "duplicate symbol '" + instrument.symbol + "'");
        }
        // The highest ID is reserved for kUnknownInstrument.
        if (instruments.size() >= kUnknownInstrument.value()) {
            throw error_at(line_number, "too many instruments");
        }
        instruments.push_back(std::move(instrument));
    }

    if (instruments.empty()) {
        throw InputError{"instrument config: no instruments defined"};
    }
    return instruments;
}

std::vector<InstrumentSpec> specs_of(const std::vector<Instrument>& instruments) {
    std::vector<InstrumentSpec> specs;
    specs.reserve(instruments.size());
    for (const Instrument& instrument : instruments) {
        specs.push_back(instrument.spec);
    }
    return specs;
}

SymbolTable::SymbolTable(const std::vector<Instrument>& configured)
    : configured_count_{configured.size()} {
    for (const Instrument& instrument : configured) {
        // The IDs come out as 0, 1, 2, ... in config order; no need to keep them.
        static_cast<void>(intern(instrument.symbol));
    }
}

InstrumentId SymbolTable::intern(std::string_view symbol) {
    if (const auto found = ids_.find(symbol); found != ids_.end()) {
        return found->second;
    }
    if (names_.size() >= kUnknownInstrument.value()) {
        return kUnknownInstrument; // ID space exhausted
    }
    const InstrumentId id{static_cast<std::uint16_t>(names_.size())};
    names_.emplace_back(symbol);
    ids_.emplace(std::string{symbol}, id);
    return id;
}

std::string_view SymbolTable::name(InstrumentId instrument) const {
    if (instrument.value() >= names_.size()) {
        return {};
    }
    return names_.at(instrument.value());
}

} // namespace matching_engine::io
