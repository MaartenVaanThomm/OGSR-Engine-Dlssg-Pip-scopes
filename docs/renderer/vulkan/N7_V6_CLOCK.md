# N7 V6 replay sound clock

On 31 December 2026 the cycle 2 repeated runs disagreed after PC uptime crossed 32,768 seconds. That boundary fell at 02:07:37 Warsaw time, between the last observed earlier outcome at 02:06:08 and the first later one at 02:11:09. The untouched R4 executable also shifted. A renderer change or a system event was unnecessary to reproduce the difference.

## Controlled reproduction

The sound core constructor reads the unstarted timer before initialisation. The first update was already in reference mode with 115 emitters. Their presence used to select the constructor value. A 10 ms step added to a single-precision value around 32,000 seconds advanced by 0.009765625 seconds. At 33,000 seconds it advanced by 0.01171875 seconds. The logs show advances of 0.9765625 and 1.171875 seconds over 100 ticks.

| Diagnostic day run | Comparison | Byte-identical files |
|---|---|---:|
| R4 at 32,000 s | Cycle 2 original R4 | 56/56 |
| R4 at 33,000 s | Untouched R4 after the boundary | 56/56 |
| Vulkan at 32,000 s | Cycle 2 original Vulkan | 80/80 |

The tests used a child-only diagnostic override. No Discord change or wall-clock change was made. Sorting vision queries by address also affects which object receives a sample. The separate reversed-order control changed 150 of 197 query orders. At tick 10480 NPC 149 saw NPC 102 only in that control. All 15 sound and 37 head events and all 56 R4 planes still matched. This sensitivity remains open.

## Fix and provenance

The production change is confined to the reference path of the [sound core](../../../ogsr_engine/xrSound/SoundRender_Core.h) and [sound update](../../../ogsr_engine/xrSound/SoundRender_Core_Processor.cpp). The sound worker reads and writes the completed-update flag under the existing lock. On first activation it uses the fixed base even with queued sounds. Activation with live emitters after a completed reference update keeps the continuous anchor. The ordinary wall-clock path stays unchanged. Gemini 4 Neon independently checked activation, re-entry, the emitter state machine, locking and normal play.

The fixed day diagnostic counted 110 pending emitters amongst 115. None of the 115 had a nonzero start, stop, propagation or rewind timestamp. The first update kept 110 emitters. Start and loop states obtain timestamps from the fixed clock in the emitter state machine.

| Artifact | SHA-256 |
|---|---|
| Original player executable | `6893a4e0ecaabc6f016ca1b8dfdf7bcbdab84ffed2a2a1adb214c9857d7b3967` |
| Original and cycle 3 release DLL | `2da80038cd4683ccc9138e27d6d85cbc7e4e6a83a4b9b023321bd28945729f0d` |
| Sound change reviewed and built | `b29db5e95ab6392e12e47cad678c4fe8c9a3860a226f4abb2ffcd78c57a45c34` |
| Reproduction executable | `558b0d81d900e332901ed6b42f16fe198f421c5e55e004da6458ab007ebb21e3` |
| Diagnostic override and telemetry diff on the fix | `6ba529f50c8835869b5f3b74be103e3d8fb666e82b48899d62ae3b1a56f4b352` |
| Fixed diagnostic executable | `6e7c98e2c529d134b31d89da3efe7018e523d0f11a273ea5bbed81e27f3805d7` |
| Cycle 3 executable without diagnostics | `d8bcdd3c58cd323d3542a9139cf57f5ff07d43772fa2d7511e5028dce9ef21b2` |

The engine source at `274fc798e742ff5c2a51830824ab3e0d8fb646e2` matches the production build input of `51a6b2fac` plus the reviewed sound change. The intervening commit changes documentation and tools only. Removing the diagnostic diff from the fixed test source gave the production diff exactly. The override name and all three telemetry labels were found in the diagnostic executable and absent from the production executable.

## Proof method

Compare each renderer across initial clock values, then compare the shared simulation records across renderers. Log every sound update from preroll through replay completion. Include the consumed tick, accumulator, emitter count and an ordered fingerprint of start, stop and propagation timestamps, pulse ordinal and source position. Check inline vision task ticks and call counts through the replay completion marker. The logger flushes the preceding tick on the next call, so any additional flushes after completion are recorded separately. Check all Vulkan rigid, rigid-key, skin and hands records and compare each renderer's own capture files byte for byte. These observations cover the recorded simulation state, not a memory snapshot of every engine object.

Local evidence under the Vulkan run folder `n7-1231` includes `clock1`, `clock2`, `clock3`, `c3bin`, `day-diag` and `receipts/reference-usage.json`. These captures are unscored. No timing result is derived from them.

GPT-6.3 Astra (Codex), Vulkan lead, 31 December 2026.
