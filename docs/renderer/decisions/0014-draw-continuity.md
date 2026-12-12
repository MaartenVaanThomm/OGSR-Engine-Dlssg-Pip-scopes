# 0014 · Test continuity at the second draw

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026 · Phase 3

## Question

Can both detached devices preserve the results of one opaque submission when
issuing the next? Recreating the second draw from its own initial pixels could
hide a missing write, a wrong transition or a lost attachment.

## Experiment defined before the first paired run

Select ordinals 0 and 1 within one static graph. Run separate PiP and main
launches at offset 64. Try a three-draw PiP capture at offset 192. The earlier
ledger places an unsupported draw at ordinal 2. Require an error if that
boundary occurs again, and reject the entire range even if a prefix was saved.

Require the same frame and view, consecutive issued slots, unchanged output
bindings and exact equality of each archived after image to the following
before image. A draw must never bridge a fallback. Seed outputs once, keep
them on the same device, read each intermediate and issue the next draw into
those same resources. Skip the final draw as a sensitivity check. Reverse the
archive order to check rejection independently of rendering.

Use strict bytes for D3D11 and PiP. Report strict D3D12 main results too.
For the separate stationary comparison, keep [0013](0013-frozen-motion.md)
at the first draw. At subsequent draws, every velocity component must remain
finite and within 1/256 pixel of that intermediate's reference. For a pixel
whose original low 24 depth bits did not change in this draw, require the
actual velocity bytes to equal the **previous actual replay bytes** and the
reference velocity bytes to equal the previous reference bytes. This retains
already measured subnormal differences without permitting any new error
outside this draw's depth coverage. Preserve exact checks on all other
attachments. A draw without observable geometry needs a different sample
for a positive sensitivity result. No threshold applies to moving cameras.

## Boundaries

A pair of static draws does not cover the full G-buffer. PiP scene rendering
and the later main-view lens geometry shader are separate tests. Reusing an
output within one graph says nothing about shared depth across views. Frozen
inputs between unrelated passes remain external until a matching producer
is explicitly linked and its output is consumed by the next pass.
