# Self-lit resolve pass: the tolerance file by path.
# Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/passes/resolve_emissive.cpp" APPEND PROPERTY COMPILE_DEFINITIONS
    "RESOLVE_EMISSIVE_TOLERANCE=\"${CMAKE_CURRENT_SOURCE_DIR}/passes/resolve_emissive_tolerance.txt\"")
