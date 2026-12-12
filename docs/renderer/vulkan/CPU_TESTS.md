# Shared renderer fixture: CPU tests

**Author — gpt-6.1-terra (Codex, low reasoning)** · 12 December 2026

Source revision: `b124dca9e6d9c763d4cb582e7548d466b5fb7d90`. The checkout was clean before this report. Fixture: `tools/renderer_research/fixture/example.fixture`, SHA-256 `43a0f359a2e229d0f1ed44c75d86ce233c3ae3c595019657c1aa1e044e445185` (file bytes). Visual Studio 2022 x64 Release, MSVC 19.44.35230.0, Windows SDK 10.0.26100.0.

From PowerShell 7, in `E:/Programming Projects/OGSR-vulkan-research`:

```powershell
cmake -S tools/renderer_research -B D:/Build/OGSR-vulkan-research/cpu -G 'Visual Studio 17 2022' -A x64 -DBUILD_TESTING=ON
cmake --build D:/Build/OGSR-vulkan-research/cpu --config Release --target fixture_tests replay_tests validation_tests
ctest --test-dir D:/Build/OGSR-vulkan-research/cpu -C Release -R '^(fixture_tests|replay_tests|validation_tests)$' --output-on-failure
```

Configure and build succeeded. CTest passed **3/3**: `fixture_tests`, `validation_tests`, `replay_tests` (0.17 seconds total). These are CPU-only tests; no graphics test was run.

- Fixture tests round-trip the example and check two frames, ordered shadow/main/PiP passes, history, geometry, IDs, colors and six draws plus six skips. Thirteen corrupt inputs are rejected: wrong version, missing shader, wrong pass order, stale history, invalid fallback, out-of-range geometry, NaN, swapped or aliased targets (four cases), trailing record and truncation.
- Replay tests check typed geometry, transforms, clear values, fallback and metadata. They reject stale frame, view and world history, ambiguous or missing prior draws, reordered draws and an unsupported viewport.
- Validation tests exercise the independent expected frames, rectangle boundaries and grouping, and detect modified color, ID, NaN depth, pass and draw order, missing fallback, and stale or missing history.

These tests cover the existing synthetic v1 contract, not arbitrary malformed inputs or GPU rendering. The existing negative cases were executed; no new tests or production code were changed.
