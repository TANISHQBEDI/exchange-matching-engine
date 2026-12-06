# Runtime sanitizers (SPEC §10, §13). GCC and Clang only.
#
# Usage: matching_engine_enable_sanitizers(<interface-target> "address;undefined")
#   address   - out-of-bounds, use-after-free, leaks          (ASan)
#   undefined - signed overflow, misaligned access, ...       (UBSan)
#   thread    - data races                                    (TSan)
# ASan and TSan cannot be combined in one build.

function(matching_engine_enable_sanitizers target sanitizers)
    if(NOT sanitizers)
        return()
    endif()

    if(MSVC)
        message(FATAL_ERROR "MATCHING_ENGINE_SANITIZERS is only supported with GCC and Clang")
    endif()

    if("address" IN_LIST sanitizers AND "thread" IN_LIST sanitizers)
        message(FATAL_ERROR "AddressSanitizer and ThreadSanitizer cannot be enabled together")
    endif()

    list(JOIN sanitizers "," sanitizer_list)
    message(STATUS "Sanitizers enabled: ${sanitizer_list}")

    target_compile_options(${target} INTERFACE
        -fsanitize=${sanitizer_list}
        -fno-omit-frame-pointer      # readable stack traces
        -fno-sanitize-recover=all    # any finding fails the run
    )
    target_link_options(${target} INTERFACE -fsanitize=${sanitizer_list})
endfunction()
