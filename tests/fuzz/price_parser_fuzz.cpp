// libFuzzer target for parse_price (SPEC §13, Fuzzing).
//
// libFuzzer calls LLVMFuzzerTestOneInput millions of times with generated
// inputs, mutating the ones that reach new code paths. Combined with ASan and
// UBSan, any out-of-bounds read, signed overflow or other undefined behaviour
// becomes a crash with a reproducer file.
//
// Beyond "does not crash", it checks properties that must hold for EVERY input.
// Any violation calls std::abort(), which libFuzzer reports as a failure.

#include "matching_engine/price.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string_view>

namespace {

namespace mx = matching_engine;

void require(bool condition) {
    if (!condition) {
        std::abort();
    }
}

/// Checks the shape of a text that parse_price accepted: only digits, at most
/// one point, and a minus sign only in front.
void check_accepted_text(std::string_view text) {
    std::size_t points = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text.at(i);
        const bool digit = c >= '0' && c <= '9';
        const bool leading_minus = c == '-' && i == 0;
        if (c == '.') {
            ++points;
        }
        require(digit || leading_minus || c == '.');
    }
    require(points <= 1);
}

} // namespace

// The entry point libFuzzer calls. Its name and signature are fixed by libFuzzer.
// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    // The fuzzer hands over raw bytes; view them as characters without copying.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    const std::string_view text{reinterpret_cast<const char*>(data), size};

    const auto price = mx::parse_price(text);

    // Deterministic: the same text always gives the same result.
    require(mx::parse_price(text) == price);

    if (price) {
        check_accepted_text(text);
        // The sign of the result matches the sign in the text.
        if (text.starts_with('-')) {
            require(price->value() <= 0);
        } else {
            require(price->value() >= 0);
        }
    }
    return 0; // libFuzzer requires 0; other values are reserved.
}
