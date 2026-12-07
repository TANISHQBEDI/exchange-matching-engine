#include "matching_engine/price.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>

namespace matching_engine {

// Helpers used only in this file: internal linkage (SF.22).
namespace {

/// Number of decimal digits a price may have. kPriceScale is 10^kMaxDecimals.
constexpr std::size_t kMaxDecimals = 4;

/// @return Whether @p c is one of the ASCII digits '0'..'9'. std::isdigit is
///         avoided because it depends on the C locale and is undefined for
///         negative char values.
[[nodiscard]] constexpr bool is_digit(char c) noexcept {
    return c >= '0' && c <= '9';
}

/// Appends one decimal digit to @p value, i.e. computes `value * 10 + digit`.
///
/// The overflow check happens BEFORE the arithmetic, because signed overflow
/// is undefined behaviour in C++ and cannot be detected afterwards. Rearranged,
/// `value * 10 + digit <= max` is `value <= (max - digit) / 10`.
///
/// @return false, leaving @p value unchanged, if the result would not fit.
[[nodiscard]] constexpr bool append_digit(std::int64_t& value, std::int64_t digit) noexcept {
    constexpr std::int64_t max = std::numeric_limits<std::int64_t>::max();
    if (value > (max - digit) / 10) {
        return false;
    }
    value = (value * 10) + digit;
    return true;
}

/// Consumes the run of digits at the front of @p text, appending each to @p value.
///
/// @p text shrinks as characters are consumed, so the caller continues from
/// the first character that is not a digit. A string_view is just a pointer and
/// a length, so remove_prefix is cheap and never copies.
///
/// @return The number of digits consumed, or std::nullopt on overflow.
[[nodiscard]] constexpr std::optional<std::size_t> consume_digits(std::string_view& text,
                                                                  std::int64_t& value) noexcept {
    std::size_t count = 0;
    while (!text.empty() && is_digit(text.front())) {
        if (!append_digit(value, text.front() - '0')) {
            return std::nullopt;
        }
        text.remove_prefix(1);
        ++count;
    }
    return count;
}

} // namespace

// `text` is taken by value, so this function works on its own copy of the view
// (not of the characters) and can consume it from the front as it goes.
std::optional<Price> parse_price(std::string_view text) noexcept {
    // 1. Optional minus sign. The digits are parsed as a positive magnitude
    //    and negated at the end, so the sign never affects the digit loops.
    const bool negative = text.starts_with('-');
    if (negative) {
        text.remove_prefix(1);
    }

    // 2. Whole part: one or more digits. The digits of the whole part and of
    //    the decimals are accumulated into ONE integer: "100.25" is read as
    //    10025, then scaled by the missing decimals to 1002500.
    std::int64_t magnitude = 0;
    const std::optional<std::size_t> whole_digits = consume_digits(text, magnitude);
    if (!whole_digits || *whole_digits == 0) {
        return std::nullopt; // overflow, or no digit before the point: "", "-", ".5"
    }

    // 3. Optional fractional part: a point followed by one to four digits.
    std::size_t decimals = 0;
    if (text.starts_with('.')) {
        text.remove_prefix(1);
        const std::optional<std::size_t> fraction_digits = consume_digits(text, magnitude);
        if (!fraction_digits || *fraction_digits == 0 || *fraction_digits > kMaxDecimals) {
            return std::nullopt; // overflow, "5.", or more than four decimals
        }
        decimals = *fraction_digits;
    }

    // 4. Everything must have been consumed. Any leftover character ("1a",
    //    "1.2.3", "5 ", an embedded '\0') makes the whole text invalid.
    if (!text.empty()) {
        return std::nullopt;
    }

    // 5. Scale up for the decimals that were not written: "100.5" has one,
    //    so three more zeros are appended (1005 -> 1005000). This can
    //    overflow too, e.g. for "922337203685478".
    for (; decimals < kMaxDecimals; ++decimals) {
        if (!append_digit(magnitude, 0)) {
            return std::nullopt;
        }
    }

    // Negating a non-negative int64_t can never overflow.
    return Price{negative ? -magnitude : magnitude};
}

std::string format_price(Price price) {
    // Work with the magnitude as an UNSIGNED number: the most negative int64_t
    // has no positive counterpart, so `-value` would overflow for it.
    const std::int64_t value = price.value();
    const bool negative = value < 0;
    const std::uint64_t magnitude = negative ? std::uint64_t{0} - static_cast<std::uint64_t>(value)
                                             : static_cast<std::uint64_t>(value);
    constexpr auto scale = static_cast<std::uint64_t>(kPriceScale);

    std::string fraction = std::to_string(magnitude % scale);
    fraction.insert(0, kMaxDecimals - fraction.size(), '0'); // 5 -> "0005"

    std::string text = negative ? "-" : "";
    text += std::to_string(magnitude / scale);
    text += '.';
    text += fraction;
    return text;
}

} // namespace matching_engine
