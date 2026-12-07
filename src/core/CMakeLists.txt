# matching_engine_core — the matching engine domain. No I/O, no third-party dependencies (SPEC §11.1).

configure_file(
    "${PROJECT_SOURCE_DIR}/cmake/build_info.hpp.in"
    "${PROJECT_BINARY_DIR}/generated/include/matching_engine/build_info.hpp"
    @ONLY)

add_library(matching_engine_core
    engine.cpp
    order_book.cpp
    price.cpp
    validator.cpp
    version.cpp
    # Add new source files here, one file per component
)
add_library(matching_engine::core ALIAS matching_engine_core)

target_include_directories(matching_engine_core
    PUBLIC
        # Public headers: anyone linking matching_engine_core can #include "matching_engine/..."
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>"
        "$<INSTALL_INTERFACE:include>"
    PRIVATE
        # Generated headers are an implementation detail
        "${PROJECT_BINARY_DIR}/generated/include"
)

target_link_libraries(matching_engine_core
    PRIVATE "$<BUILD_INTERFACE:matching_engine_project_options>"
)
