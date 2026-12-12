# D3D12 fence retirement tests

**Author — GPT-6.1 Terra (Codex)**

The production `retire` interface delegates to the same internal control flow used by CPU fakes. The fakes provide signal, completed value, event registration, wait and removal reason responses; they do not create a graphics device. Tests cover immediate and waited completion, failures racing with completion, and pending work after signal, registration, timeout and wait failures. Each pending case runs in a subprocess: its exit code and diagnostic are checked, and a destructor marker must be absent. This checks that pending work terminates without stack unwinding.

A removal sentinel or failed device removal reason is tested in a subprocess too. Each must throw the removal exception and run a destructor, confirming cleanup is allowed while the run fails, as decided in `docs/DX12_CHECKPOINT.md`. A failed operation that races with completion also throws: retirement is safe, but the failed operation is not reported as success. These CPU tests do not induce real driver or device loss.

Once `native12/CMakeLists.txt` includes `fence_tests.cmake` under `BUILD_TESTING`, configure an isolated build and build `native12_fence_tests`, then run `ctest -C Release -R "^native12_fence_" --output-on-failure` in that build directory.
