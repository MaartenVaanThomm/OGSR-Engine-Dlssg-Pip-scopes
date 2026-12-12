# D3D11 visibility and fixed bins

This experiment classifies the shared static-leaf union on a hardware
D3D11 device. It needs the D3D11 debug layer, Shader Model 5 and the
[Phase 4 input archives](../overlap/CANDIDATES.md). It does no drawing.
The GPU receives only geometry.bin. Keep the CPU reference, metadata and
submitted slots offline until the process has exited.

## Reproduce

From the repository root with PowerShell 7, Python 3.10+ and VS 2022 x64,
choose a fresh output directory. The supplied runner takes the shared T3
GPU lock separately for each executable invocation. The lock path can be
specified with -Lock for another installation.

~~~powershell
$build = 'E:/Build/r5-link-check'
cmake -S tools/renderer_research -B $build -G 'Visual Studio 17 2022' -A x64
cmake --build $build --config Release --target visibility11 visibility_geometry_test
ctest --test-dir $build -C Release -R 'visibility_geometry_test|overlap_python_tests' --output-on-failure
& ./tools/renderer_research/visibility/run.ps1 -Exe "$build/visibility/Release/visibility11.exe" -Output "E:/Build/visibility-$(New-Guid)" -CaptureRoot E:/Build/r4-p4-bounds-d09e35240
~~~

Accept only a completed series with five successful processes, validated
reports and eight rows in results.csv. Discard partial exports. Check the
adapter and debug messages in each log. The runner records code and input
hashes and the checker pins all three files of each game capture against
the [frozen manifest](../../../docs/renderer/evidence/2026-12-12-visibility.csv).
The shader include must sit beside cull.hlsl.

## Execution and independent checks

Each lane transforms the eight corners of one world-space box through both
cameras. Binary32 roundoff can differ from the CPU double-precision result.
Report a differing decision even at a grazing plane. The tolerance remains
0.0001 in homogeneous clip coordinates as specified in
[decision 0017](../../../docs/renderer/decisions/0017-visibility.md).

A bin spans 64 consecutive candidate indices in one view. A group computes
two inclusive prefix sums in shared memory. A visible lane writes its ID
to its one-based rank. Lane 63 writes the counts, even when it represents
padding. All lanes participate in the barriers. Padding contributes zero.
The bin size bounds each count and the order follows the candidate list
without atomic append races. These are visibility bins. They make no
assumption about which materials or resources can share a draw.

The command takes geometry.bin and cull.hlsl as positional arguments.
Standard output contains the following ASCII records in sequence.

~~~text
R5MASK 1 FRAME COUNT
ID PIP_BIT MAIN_BIT
...
BIN GROUP pip COUNT [ID ...]
BIN GROUP main COUNT [ID ...]
...
~~~

There is one mask row per leaf, followed by two bin rows per group.
Groups are zero-based. The verifier checks IDs, bits and bin contents in
order against a fresh eight-corner evaluation and the archived CPU result.
The synthetic case has hand-labelled tests for each plane per view, a
complete bin per camera, an empty group and a one-lane tail. IDs descend
to expose accidental sorting. A separate fault run swaps the two packed
camera blocks. It must fail the original mask comparison and pass the
reversed reference exactly, including each bin. See swapped.json.

The offline report assigns a route to every original slot. An eligible
visible leaf stays selected. A rejected original stays on the control
path. Fallbacks remain at their original positions. Objects without a
slot in that view create no draws. Each route digest includes the original
scope, slot index, route and packet with its recorded history. This checks
classification and establishes the expected ordering for later indirect
work. It cannot verify shader use of history, occlusion, shadow membership,
draw execution, or frame time.
