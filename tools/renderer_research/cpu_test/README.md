# R4 CPU capture

Header-only engine-thread collector; include `r4_cpu.h` after engine declarations of `Core` and `Msg`. Instrument callers must invoke `begin(frame, pip)`, then start/stop Static, Dynamic, Light and exactly one RainSync or RainApply, optionally SunSync or SunApply, and `finish()`. Call in PiP then main order, followed by one Present start/stop outside the views and `endFrame(frame)` on every engine frame. Call `cancel()` on an abandoned view and `shutdown()` on exit. No hooks are installed by this header.

The exact whitespace-delimited switches `-r4_cpu -r4_stationary` are required; `-r4_capture` and `-r4_draw_capture` conflict. Once the stationary marker is armed, the collector requires all 256 consecutive frames from `startFrame + 64` through `startFrame + 319`. It buffers raw QPC ticks and frequency, emits after `startFrame + 330` at endFrame (or at shutdown), and emits only `R4CPU error <reason>` if invalid or incomplete. A premature shutdown can emit an error before the intended window ends.

Successful output is decimal, whitespace-delimited:

```text
R4CPU begin <firstFrame> <frequency>
R4CPU view <frame> <pip|main> <begin> <static0> <static1> <dynamic0> <dynamic1> <light0> <light1> <sync|apply> <rain0> <rain1> <sync|apply|off> <sun0> <sun1> <end>
R4CPU present <frame> <start> <end>
R4CPU end <lastFrame> 256
```

Disabled sun uses `off 0 0`. Each frame has two view lines followed by one present line.

Standalone tests use a deterministic fake Windows clock and logging, without the engine, game, or GPU. From this directory use `cmake -S . -B <outside-checkout-build-dir>`, `cmake --build <outside-checkout-build-dir> --config Release`, and `ctest --test-dir <outside-checkout-build-dir> -C Release --output-on-failure`.
