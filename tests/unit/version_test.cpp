#include "matching_engine/version.hpp"

#include <gtest/gtest.h>

// Smoke test: proves the build, the test framework and CI are wired up.
TEST(Version, MatchesProjectVersion) {
    EXPECT_EQ(matching_engine::version(), MATCHING_ENGINE_EXPECTED_VERSION);
}
