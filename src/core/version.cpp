#include "matching_engine/version.hpp"

#include "matching_engine/build_info.hpp"

namespace matching_engine {

std::string_view version() noexcept {
    return build_info::kVersion;
}

} // namespace matching_engine
