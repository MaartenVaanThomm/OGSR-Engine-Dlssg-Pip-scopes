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

With the additional exact switch `-r4_cpu_detail`, callers use `detailStart` and `detailStop` on the engine thread. Inside each SunSync, record optional CalcWait, exactly one DrawWait or Inline, and Flush in that order. Generic sun detail hooks outside SunSync are ignored. Record exactly one SwapWait after both views and before Present. Malformed sequences invalidate the capture. In detail mode, each view line is followed by a sun line, and each present line is preceded by a swap line:

```text
R4CPU sun <frame> <pip|main> <calc0> <calc1> <draw|inline|none> <work0> <work1> <flush0> <flush1>
R4CPU swap <frame> <start> <end>
```

Absent CalcWait uses `0 0`; views without SunSync use `0 0 none 0 0 0 0`. Without the switch, output stays unchanged. `cpu_test --export` prints a complete synthetic detail transcript.

Standalone tests use a deterministic fake Windows clock and logging, without the engine, game, or GPU. From this directory use `cmake -S . -B <outside-checkout-build-dir>`, `cmake --build <outside-checkout-build-dir> --config Release`, and `ctest --test-dir <outside-checkout-build-dir> -C Release --output-on-failure`.
