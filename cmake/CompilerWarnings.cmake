# Strict compiler warnings — docs/CODING_STANDARDS.md.
#
# Usage: matching_engine_set_project_warnings(<interface-target> <warnings-as-errors: ON|OFF>)

function(matching_engine_set_project_warnings target warnings_as_errors)
    set(msvc_warnings
        /W4          # high warning level
        /permissive- # strict standard conformance
        /w14242      # conversion, possible loss of data
        /w14254      # larger bit field to smaller, possible loss of data
        /w14263      # member function hides base virtual function
        /w14265      # class has virtual functions but non-virtual destructor
        /w14287      # unsigned/negative constant mismatch
        /w14296      # expression is always true/false
        /w14311      # pointer truncation
        /w14545 /w14546 /w14547 /w14549 /w14555 # suspicious comma/operator usage
        /w14619      # unknown #pragma warning
        /w14640      # thread-unsafe static member initialization
        /w14826      # sign-extending conversion
        /w14905 /w14906 # wide/narrow string literal casts
        /w14928      # illegal copy-initialization
    )

    set(clang_warnings
        -Wall
        -Wextra
        -Wpedantic
        -Wshadow               # variable shadows one from an outer scope
        -Wnon-virtual-dtor     # polymorphic class without virtual destructor
        -Wold-style-cast       # C-style casts (ES.48)
        -Wcast-align
        -Wunused
        -Woverloaded-virtual
        -Wconversion           # lossy conversions (ES.46)
        -Wsign-conversion      # signed/unsigned mixing (ES.100)
        -Wnull-dereference
        -Wdouble-promotion
        -Wformat=2
        -Wimplicit-fallthrough
    )

    set(gcc_warnings
        ${clang_warnings}
        -Wmisleading-indentation
        -Wduplicated-cond
        -Wduplicated-branches
        -Wlogical-op
        -Wuseless-cast
    )

    if(warnings_as_errors)
        list(APPEND msvc_warnings /WX)
        list(APPEND clang_warnings -Werror)
        list(APPEND gcc_warnings -Werror)
    endif()

    if(MSVC)
        set(warnings ${msvc_warnings})
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang") # Clang and AppleClang
        set(warnings ${clang_warnings})
    elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        set(warnings ${gcc_warnings})
    else()
        message(WARNING "No warning flags configured for compiler '${CMAKE_CXX_COMPILER_ID}'")
    endif()

    target_compile_options(${target} INTERFACE ${warnings})
endfunction()
