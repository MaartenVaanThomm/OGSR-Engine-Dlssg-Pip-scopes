# Offline ETL event exporter

Author: GPT-6.1-Terra

This standalone x64 Windows tool reads an existing ETL, without collecting a trace. It emits selected Direct3D11 and DxgKrnl events for a process and matching hardware queue completion notifications. The timestamps and notifications do not measure actual GPU busy time.

```powershell
cmake -S tools/renderer_research/etw -B build/etw -A x64
cmake --build build/etw --config Release
build/etw/Release/etl_export.exe path/to/trace.etl 57976 > events.csv
```

CSV goes to stdout; the QPC frequency in Hz and errors go to stderr. Exit status is zero on success. A failure can leave an empty or partial redirected output file; discard it. The exporter requires a QPC-clock ETL with positive frequency and zero header-reported lost events and buffers, and checks the consumer's lost-event count after processing. These counters cannot prove that the trace enabled every desired event or captured the entire workload. It rejects unsupported selected event versions, non-x64 headers and unexpected payload lengths. It buffers selected events in memory. An unrelated 451 with an unsupported shape also causes failure because it cannot safely be matched.

## CSV schema

All values are decimal integers except `provider`; empty fields do not apply. `qpc` is the unconverted raw timestamp; divide differences by the reported frequency for seconds. `pid` and `tid` are the original event header values. Pointer/handle values are opaque, trace-local identities, not dereferenceable addresses. Rows follow ETW processing order.

| Column | Meaning |
| --- | --- |
| qpc, pid, tid | Raw QPC timestamp and event header process/thread IDs |
| provider, event_id, version | `Direct3D11` or `DxgKrnl`, event ID and version |
| context | D3D11 device context (42/43) or DxgKrnl context (178) |
| command_list | D3D11 command list (42/43) |
| packet_type, submit_sequence | DxgKrnl queue packet type and submit sequence (178) |
| dma_buffer | DxgKrnl DMA buffer identity (178/450) |
| queue_packet | DxgKrnl queue packet identity (178) |
| hw_queue, progress_fence | Hardware queue and progress fence (450/451); 178 supplies only its progress fence |

Layouts were checked with local `Get-WinEvent -ListProvider Microsoft-Windows-Direct3D11,Microsoft-Windows-DxgKrnl`: D3D11 42/43 version 0 have two pointers; DxgKrnl 178 version 1 has context, packet type, submit sequence, DMA size, allocation and patch counts, present flag, DMA buffer, queue packet and fence; 450 version 0 has queue, fence, DMA buffer, status and pending flips; 451 version 0 has queue and fence. The tool validates version and byte length, not the trace's embedded schema, so an incompatible manifest using the same version and size cannot be detected.

Events 42/43, 178 and 450 require the requested header PID. Completion 451 often has PID 0; it is retained when its `(hw_queue, progress_fence)` occurs in any target 450 anywhere in the trace, including if processed earlier. This is a key match, not a causal or one-to-one pairing: queue/fence reuse, missing events, and trace boundaries can cause ambiguity. No relationship between D3D11 command lists and kernel queue events is inferred. A 450/451 interval is a submission/completion notification interval, not GPU execution duration.

## CPU cascade correlation

Author: GPT-6.1-Terra

First validate the saved log and its original bench CSV with `python -B tools/renderer_research/timing/stationary.py <log> <bench.csv> --mode sun`. The bench CSV path must match the path recorded in the log. This is a prerequisite: the correlation tool does not repeat the stationary validator's replay, GPU query, or complete timing checks. Then run:

```powershell
python -B tools/renderer_research/etw/verify_cpu.py <log> <events.csv> <pid> <qpc-frequency-hz>
python -B -m unittest discover -s tools/renderer_research/etw -v
```

Use the frequency reported by the exporter; it must match every R4SUN. Success prints JSON and exits 0; invalid input or correlation prints a JSON error to stderr and exits 1. The tool requires 512 ordered R4SUN records (256 frames, PiP then main) and their 1,536 ordered R4CAS records. For each cascade, exactly one adjacent 42/43 pair in the **Direct3D11 event stream** must have matching PID, thread, context and command-list identity. Other providers may appear between the two CSV rows. Event 42 must fall within FinishCommandList, and 43 must occur at or after execute_end and before the next cascade's Finish begins; each CSV event index can be used once. The last cascade has no next-cascade boundary. Per-view counts report these correlations, not independent proof of trace completeness.

The queue/fence report counts distinct `(hw_queue, progress_fence)` keys: matched means exactly one 450 and one later 451; missing_450 and missing_451 mean one side is absent; ambiguous means either side appears more than once; reversed means a unique 451 precedes its 450. Classification is separate from cascade matching and does not change qualification. The exporter filters 451s by keys found in 450s, so missing_450 cannot normally be observed in its output. These are notification associations only; they are not attributed to cascades and do not measure GPU busy time.
