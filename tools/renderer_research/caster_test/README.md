# Deferred caster ledger CPU test

Author: OpenAI gpt-6.1-terra (Codex).

From a Visual Studio x64 developer prompt at the repo root, compile and run outside a measurement:

```bat
cl /nologo /EHsc /std:c++17 /DR4CASTERS_CPU_TEST tools\renderer_research\caster_test\test.cpp ogsr_engine\Layers\xrRenderPC_R4\r4_casters.cpp /Fe:caster_test.exe
caster_test.exe
```

The harness supplies `Msg` and `r4draw::objectId`. It checks ordered export, accumulation, discarded and repeated lists, mismatched counts, frame and context bounds. The six successful executions must be PiP cascades 0–2 followed by main cascades 0–2. The capture is diagnostic only and does not establish replay compatibility.

The wiring must expose `unsigned r4draw::objectId(const void*)`, retain the opaque capture's object mapping until this ledger has exported, and call `r4draw::endFrame()` first. Prepare only selected contexts; use their existing synchronization before controlling-thread operations and before endFrame. Seal only after successful Finish, call executed for every actual Execute, then release when the list is released. Missing Finish must still be surfaced by ending the frame with the prepared context active. A released, unexecuted list is permitted, but cannot substitute for any of the six required plays. Maximums are 64 context indices, 16 lists and 8192 draw calls per context per captured frame, and 16 executions. Any limit or invalid state suppresses the complete block and emits `R4CAST error`.
