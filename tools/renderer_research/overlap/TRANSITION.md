# PiP lens transition trace

Author: GPT-6.1 Terra.

Launch with the exact command-line argument `-r4_lens_trace`. Capture a real replay with the PiP lens bounds optimization enabled, starting before zoom-in and continuing until after zoom-exit. Run `python -B tools/renderer_research/overlap/transition.py game.log`. This diagnostic logs every invocation of `RenderPipScopePass`, independently of the selected `R4LENS` twin capture. Logging can affect timing.

The validator requires increasing frames and an observed zoom-in followed by zoom-exit. It checks active rectangles against render dimensions, validates scales and flags, and outputs all records plus the observed path sequence. `tight` and `formula` identify the selected bounds; `disabled` means no scissor is applied and the recorded rectangle is nominal. `inactive` and `unavailable` mean the pass returned before calculating bounds; their dimensions, rectangle and effective scale are zero. Zoom is the engine's zoom flag; aim is its transition factor. Requested scale is the configured value, and effective scale includes the field-of-view cap.

Fallback is not required: platforms and replay timing can produce different sequences. Inspect the reported sequence to see whether tight, formula, or disabled paths actually occurred. This validates trace consistency and bounds, not visual correctness or replay determinism. A trace contains only invocations; frames where the renderer never invokes the pass are absent.
