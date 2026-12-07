# matching_engine_io — file adapters: instrument config, order CSV in, event CSVs out (SPEC §6, §7).
# Depends on matching_engine_core only; the core never depends on this (SPEC §12.3).

add_library(matching_engine_io
    csv_writer.cpp
    instruments.cpp
    order_reader.cpp
    text.cpp
)
add_library(matching_engine::io ALIAS matching_engine_io)

target_include_directories(matching_engine_io
    PUBLIC
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>"
        "$<INSTALL_INTERFACE:include>"
)

target_link_libraries(matching_engine_io
    PUBLIC matching_engine::core
    PRIVATE "$<BUILD_INTERFACE:matching_engine_project_options>"
)
