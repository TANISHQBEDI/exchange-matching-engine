// Private helpers for the CSV adapters: splitting lines and parsing integers.
// Not part of the public API (it lives in src/, not include/).

#ifndef MATCHING_ENGINE_SRC_IO_CSV_FIELDS_HPP
#define MATCHING_ENGINE_SRC_IO_CSV_FIELDS_HPP

#include <charconv>
#include <cstddef>
#include <optional>
#include <string_view>
#include <system_error>
#include <vector>

namespace matching_engine::io::detail {

/// Splits @p line at every comma. The formats of SPEC §6 never quote fields,
/// so a plain split is exact. "a,,b" gives three fields, the middle one empty.
[[nodiscard]] inline std::vector<std::string_view> split_fields(std::string_view line) {
    std::vector<std::string_view> fields;
    while (true) {
        const std::size_t comma = line.find(',');
        fields.push_back(line.substr(0, comma));
        if (comma == std::string_view::npos) {
            return fields;
        }
        line.remove_prefix(comma + 1);
    }
}

/// Removes a trailing '\r', so files with Windows line endings read the same.
[[nodiscard]] inline std::string_view strip_carriage_return(std::string_view line) {
    if (line.ends_with('\r')) {
        line.remove_suffix(1);
    }
    return line;
}

/// Parses a whole field as a decimal integer of type T.
///
/// std::from_chars is the strict, fast, locale-independent standard parser:
/// no whitespace, no '+', no exceptions, and it reports overflow. The whole
/// field must be consumed ("12a" fails).
template <typename T>
[[nodiscard]] std::optional<T> parse_integer(std::string_view text) {
    T value{};
    // from_chars takes a [first, last) pointer range, not a null-terminated
    // string, so the pointer arithmetic and the bare data() are its intended use.
    const char* const end = text.data() + text.size(); // NOLINT(*-pointer-arithmetic)
    // NOLINTNEXTLINE(bugprone-suspicious-stringview-data-usage)
    const auto [stop, error] = std::from_chars(text.data(), end, value);
    if (error != std::errc{} || stop != end || text.empty()) {
        return std::nullopt;
    }
    return value;
}

} // namespace matching_engine::io::detail

#endif // MATCHING_ENGINE_SRC_IO_CSV_FIELDS_HPP
