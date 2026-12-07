find_package(GTest CONFIG REQUIRED)
include(GoogleTest)

add_executable(matching_engine_unit_tests
    unit/engine_test.cpp
    unit/event_sink_test.cpp
    unit/events_test.cpp
    unit/io_csv_writer_test.cpp
    unit/io_instruments_test.cpp
    unit/io_order_reader_test.cpp
    unit/io_text_test.cpp
    unit/message_test.cpp
    unit/order_book_order_types_test.cpp
    unit/order_book_test.cpp
    unit/price_test.cpp
    unit/types_test.cpp
    unit/validator_test.cpp
    unit/version_test.cpp
    # Add new test files here, one file per component
)

target_link_libraries(matching_engine_unit_tests
    PRIVATE
        matching_engine::core
        matching_engine::io
        GTest::gtest_main
        matching_engine_project_options
)

target_compile_definitions(matching_engine_unit_tests PRIVATE MATCHING_ENGINE_EXPECTED_VERSION="${PROJECT_VERSION}")

# PRE_TEST: discover tests when ctest runs, not at build time
# (avoids DLL-path problems on Windows and slow builds).
gtest_discover_tests(matching_engine_unit_tests DISCOVERY_MODE PRE_TEST)
