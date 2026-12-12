# 0015 · Qualify linked colour and moving velocity separately

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026 · Phase 3

## Evidence and risk

In the exploratory linked capture (frame 878), the D3D11 tonemap was exact.
The lens differed on 374 pixels even with its own archived input. D3D12
tonemapping differed on 533 pixels. Strict replay stopped there. The isolated
D3D12 lens differed on 10,314 pixels. Maximum component errors were 0.001221
or less. The images use linear binary16 colour. These measurements do not
establish a cause or a perceptual threshold. Clearing the retained source in
D3D11 increased the lens difference from 449 to 999,746 bytes.

For moving frame 925, the largest measured main velocity difference was
0.000611 pixel. The deliberate current-as-history error reached 0.885 pixel.
The previous projection came from main in both views. This is a test of the
recorded R4 behaviour, without endorsing that history model for R5.

## Acceptance rules for fresh launches

Always keep strict replay as the default and retain its transcript. Use a
separate opt-in numerical result for the following bounded experiments.
Apply thresholds per component, across all 2560 × 1440 pixels. There are
no masks for edges or text. Reject nonfinite values.

* Linked colour only, one RGBA16_FLOAT output per stage. Require an observable
  change in each original pass and in each replay. For each stage and channel
  require maximum absolute error at most 1/512 and full-image RMS at most
  1/65536. Cap per-component binary16 distance at 8 steps, with signed zero
  equal. Require exact bytes outside the enabled scissor. A before pixel may
  equal an after pixel by coincidence inside a fullscreen draw. Log these
  differences. All non-colour data remains exact. Poison and skipped lens
  controls must pass the producer and fail the consumer.
* Moving main only. For each single archived static draw in a verified moving
  pair, apply the same 1/256 pixel component limit as decision 0013 on pixels
  with changed low-24 depth. Keep everything else byte-exact. Require both a
  changed camera and matching previous world and view matrices in the ledger.
  Check the previous projection against the actual shared main history.
  Current-as-history must fail on velocity. PiP remains exact with no velocity.

These are engineering checks for one measured rendering profile. They cannot
qualify temporal reconstruction, a full scene, unseen shader permutations or
a performance result. Assess fresh samples without changing limits to fit.
