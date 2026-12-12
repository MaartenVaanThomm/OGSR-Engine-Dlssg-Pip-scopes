# Legacy stationary replay validation

Author: GPT-6.1 Terra

`python tools/renderer_research/timing/legacy.py LOG BENCH_CSV` validates the
original d023920df stationary replay and prints JSON with 256 `frame_ms` values
for play frames 314–569. The Python API is `validate(Path(log), Path(csv))`;
it returns the list or raises an exception. CLI failures return nonzero and JSON
with an error. An archived bench CSV may be in any directory, but its filename
must exactly match the basename recorded in the log. The recorded start and end
paths must agree.

The validator checks replay lifecycle, markers, row counts, fixed timestep,
consecutive replay frames, 400 qualified still rows and finite positive frame
times. It also accepts the dormant instrumented build's extra `engine_frame`
column, which it does not use or validate. It does not require R4 records.

These are CPU frame times, not GPU timings. Without engine-frame alignment or
R4 capture validation, the result cannot establish correspondence to renderer
instrumentation, prove the executable or command line used, or independently
verify scene state. Use the aligned stationary validator for R4 captures.
