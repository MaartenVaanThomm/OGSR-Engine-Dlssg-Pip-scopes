# Independent image and grouping checks

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026

[expected_frame](validation.cpp) constructs a CPU reference without reading the fixture or shader outputs. [FrameResult](validation.h) owns its pass vectors and row-major pixel storage. No GPU lifetime or pitch survives this boundary. Call `compare` after copying each active attachment into tightly packed pixels. An empty error list means the submitted result matched that frame's contract. The caller must still iterate both frames.

## Expected coverage

For frame f in {0,1}, main and shadow start at x = 8 + 8f. PiP starts at 64 − (x + 24). Each rectangle is 24 pixels wide and covers rows 16 through 47. All 4,096 pixels per pass are checked. The CPU reference uses half-open ranges, with pixel centres away from rectangle edges.

| Region | RGBA8 bytes | R32_UINT | D32_FLOAT |
| --- | --- | --- | --- |
| Outside | 0, 0, 0, 255 | 0 | 1 |
| Main | 255, 0, 0, 255 | 11 | 0.25 |
| PiP | 0, 255, 0, 255 | 22 | 0.25 |
| Shadow interior | absent | absent | 0.25 |

Colour and IDs must match exactly. Depth must be finite and within absolute error 1e-6. Shadow ignores colour and ID throughout. The comparator reports the first bad pixel per pass alongside any order, skip, size or history errors. It expects visits [1,2] and skips [2]. The replays independently check that PiP did not overwrite main colour.

## Ordered grouping

`grouping` scans a supplied DrawState sequence without sorting. D counts input draws. B counts contiguous runs with equal mesh pool, pipeline, depth state and texture. M allows texture differences only when every draw in that run supports material indexing. A non-indexable draw prevents later texture changes in the same run and cannot join an already mixed run. `compare_grouping` also checks the ordered draw IDs.

| Four draws with fixed mesh pool and pipeline | D | B | M |
| --- | --- | --- | --- |
| All state equal | 4 | 1 | 1 |
| Alternating textures, all indexable | 4 | 4 | 1 |
| Alternating depth states | 4 | 4 | 4 |

The [tests](validation_tests.cpp) include both mixed-indexability boundaries and a reorder that leaves counts unchanged. Run `ctest --test-dir $out -C Release -R validation_tests --output-on-failure` after the [clean build](../../../docs/renderer/README.md). These are hand-built inputs. Measuring batching opportunities requires a real ordered draw stream and a complete compatibility key.
