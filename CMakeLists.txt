cmake_minimum_required(VERSION 3.25)

# Single source of truth for the version (SPEC §12.3). Bump this on release.
project(
    exchange_matching_engine
    VERSION 0.1.0
    DESCRIPTION "Low-latency, deterministic exchange matching engine"
    LANGUAGES CXX)

if(PROJECT_SOURCE_DIR STREQUAL PROJECT_BINARY_DIR)
    message(FATAL_ERROR "In-source builds are not allowed. Use a preset: cmake --preset debug")
endif()

# ---------------------------------------------------------------------------
# Options
# ---------------------------------------------------------------------------
option(MATCHING_ENGINE_BUILD_TESTS "Build the test suite" ${PROJECT_IS_TOP_LEVEL})
option(MATCHING_ENGINE_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)
option(MATCHING_ENGINE_BUILD_FUZZERS "Build libFuzzer targets (Clang only)" OFF)
set(MATCHING_ENGINE_SANITIZERS "" CACHE STRING "Semicolon-separated sanitizers, e.g. 'address;undefined' or 'thread'")

# Use -std=c++20, not -std=gnu++20: no compiler-specific extensions.
set(CMAKE_CXX_EXTENSIONS OFF)

list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")
include(CompilerWarnings)
include(Sanitizers)

# ---------------------------------------------------------------------------
# Project-wide settings as an INTERFACE target.
# Every target links this privately instead of using global flags, so flags
# never leak to consumers of the library or to third-party code.
# ---------------------------------------------------------------------------
add_library(matching_engine_project_options INTERFACE)
target_compile_features(matching_engine_project_options INTERFACE cxx_std_20)
matching_engine_set_project_warnings(matching_engine_project_options ${MATCHING_ENGINE_WARNINGS_AS_ERRORS})
matching_engine_enable_sanitizers(matching_engine_project_options "${MATCHING_ENGINE_SANITIZERS}")

if(MATCHING_ENGINE_BUILD_FUZZERS)
    # libFuzzer ships with LLVM Clang only: not GCC, MSVC or Apple's Xcode Clang.
    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        message(FATAL_ERROR
            "MATCHING_ENGINE_BUILD_FUZZERS needs LLVM Clang (found ${CMAKE_CXX_COMPILER_ID}). "
            "On macOS: CXX=$(brew --prefix llvm)/bin/clang++ cmake --preset fuzz")
    endif()
    # Coverage instrumentation for every target, so libFuzzer can tell which
    # inputs reach new code in the core library.
    target_compile_options(matching_engine_project_options INTERFACE -fsanitize=fuzzer-no-link)
endif()

# ---------------------------------------------------------------------------
# Targets
# ---------------------------------------------------------------------------
add_subdirectory(src)

if(MATCHING_ENGINE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(MATCHING_ENGINE_BUILD_FUZZERS)
    add_subdirectory(tests/fuzz)
endif()
