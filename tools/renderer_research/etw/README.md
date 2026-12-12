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
