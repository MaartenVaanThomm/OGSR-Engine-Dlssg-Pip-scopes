# Real indexed indirect ranges

Use the approved stationary setup and existing freeze procedure with
`-r4_bounds` in the same game launch. Preserve both the ledger and the
archives locally. The checked-in evidence contains hashes and measurements.
Select at most eight consecutive, visible, non-fallback static slots.

~~~powershell
python -B ../overlap/indirect_slots.py game.log run.slots run.bin run.bin.1 > run.json
./run_indirect.ps1 -Mode reference -Exe $frozen11 -Prefix run
./run_indirect.ps1 -Mode indirect -Exe $frozen12 -Prefix run
~~~

Add `--pip` to the exporter for PiP. Name the archives PREFIX.bin,
PREFIX.bin.1 and so on. The runner checks them against the SHA-256 values
in PREFIX.json. Use fresh output names. It takes the machine lock around
each replay process. Do not wrap the entire script in another lease.

The exporter joins each original issued draw to its archive, view, object,
world box and current camera. It rejects a geometric miss even if the
renderer issued that leaf. Such draws still belong on the control path.
The manifest is ASCII. The header `R5SLOTS 1 FRAME COUNT` is followed by
two rows of 16 row-major floats for view and projection, then COUNT rows
of `ORDINAL LEAF MIN_X MIN_Y MIN_Z MAX_X MAX_Y MAX_Z`. Nine significant
digits preserve the source binary32 values. No visibility answer is sent.

Each prefix fault uses the first N archives, a manifest shortened to N
entries and a zero count on the last draw. Require the previous N−1
readbacks to remain correct and the missing final draw to invalidate depth.
The reference arm instead omits that draw directly. The shared checker
requires a real pixel change, matching coverage on both backends and
a clean D3D12 debug queue. Main retains the stationary velocity rule.
The GPU-based validation and synchronous readbacks preclude timing.
