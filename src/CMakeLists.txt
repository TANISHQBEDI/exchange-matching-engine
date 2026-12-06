# Each architectural layer is its own target (SPEC §12.3).
# Dependencies point inward only:  apps -> matching_engine_io / matching_engine_gateway -> matching_engine_core
add_subdirectory(core)
# add_subdirectory(io)       # Phase 2
# add_subdirectory(gateway)  # Phase 6
