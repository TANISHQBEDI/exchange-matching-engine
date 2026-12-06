#ifndef MATCHING_ENGINE_VERSION_HPP
#define MATCHING_ENGINE_VERSION_HPP

#include <string_view>

namespace matching_engine {

/// Semantic version of the matching engine library, e.g. "0.1.0".
[[nodiscard]] std::string_view version() noexcept;

} // namespace matching_engine

#endif // MATCHING_ENGINE_VERSION_HPP
