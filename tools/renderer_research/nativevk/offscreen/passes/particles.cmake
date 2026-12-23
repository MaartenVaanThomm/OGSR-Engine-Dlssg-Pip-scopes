# Particle pass. Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
set(particle_spv "${CMAKE_CURRENT_BINARY_DIR}/particle_spv.h")
add_custom_command(OUTPUT "${particle_spv}"
    COMMAND "${Python3_EXECUTABLE}" -B compile_particles.py "${CMAKE_CURRENT_BINARY_DIR}/n7_spv" "${particle_spv}"
    WORKING_DIRECTORY "${game_root}"
    DEPENDS "${game_root}/compile_particles.py" "${n7_spv}" VERBATIM)
target_sources(n7_offscreen PRIVATE "${game_root}/particles.cpp" "${particle_spv}")
