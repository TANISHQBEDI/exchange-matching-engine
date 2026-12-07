# libFuzzer targets (SPEC §13). Built only with -DMATCHING_ENGINE_BUILD_FUZZERS=ON
# (the `fuzz` preset), which also compiles every target with coverage
# instrumentation (-fsanitize=fuzzer-no-link) so the fuzzer can see inside the core.

# matching_engine_add_fuzzer(<name> <source>)
# Builds <name> as a libFuzzer executable linked against the core library.
function(matching_engine_add_fuzzer name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE matching_engine::core matching_engine_project_options)
    # -fsanitize=fuzzer links libFuzzer, which provides main().
    target_link_options(${name} PRIVATE -fsanitize=fuzzer)
endfunction()

matching_engine_add_fuzzer(price_parser_fuzz price_parser_fuzz.cpp)
