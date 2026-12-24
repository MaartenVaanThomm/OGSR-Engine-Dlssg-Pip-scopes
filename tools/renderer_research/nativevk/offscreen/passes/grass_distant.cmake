# Distant LOD quads and mipmapped grass: the drawing code is grass.cmake's, the
# tolerance file by path.
# Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/passes/grass_distant.cpp" APPEND PROPERTY COMPILE_DEFINITIONS
    "GRASS_DISTANT_TOLERANCE=\"${CMAKE_CURRENT_SOURCE_DIR}/passes/grass_distant_tolerance.txt\"")
