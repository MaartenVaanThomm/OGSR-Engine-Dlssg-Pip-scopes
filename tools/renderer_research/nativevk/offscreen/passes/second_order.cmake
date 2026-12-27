# Second-order order pass; forward, particle, transparent and distortion shaders
# and sources come from their own fragments.
# Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
target_sources(n7_offscreen PRIVATE "${game_root}/second_order.cpp")
