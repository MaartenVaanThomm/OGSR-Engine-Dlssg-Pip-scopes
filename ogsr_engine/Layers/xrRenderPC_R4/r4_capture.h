#pragma once

struct ID3D11Resource;

// -r4_capture enables capture. With -r4_capture_pip_window, capture starts at
// the first PiP begin and covers 256 logical frame attempts, including its main
// view. Results are polled without waiting; shutdown before 256 emits incomplete.
// The window flag alone does not enable capture. Shutdown resets the window.
// R4CAP v1, whitespace-separated key=value fields. Decimal integers except hr
// (8 hex digits); view is pip/main. Records may be interleaved or delayed.
// sample: frame view invocation frequency t0 t1 t2 t3 t4 t5 t6 t7
// copies: frame view invocation observed skipped issued read_bytes write_bytes error
//         independent=unavailable; observed counts hooks, not independent submissions.
// event: reason frame, plus detail or hr; summary: pending_estimate dropped invalid errors cancelled skipped.
// pending_estimate counts completed frames awaiting results and can be imprecise
// after a query error on a cancelled frame. cancelled queries are not included.
// Copy error: 0 none, 1 missing, 2 unknown, 3 duplicate, 4 order,
// 5 invalid decision, 6 invalid descriptor, 7 unsupported descriptor,
// 8 count mismatch, 9 overflow. On error byte and issued totals are invalid.
// Markers t0..t7: render start, gbuffer begin/end, lights begin/end,
// combine begin/end, render end; ticks share the reported frequency.
// Missing samples/copies must not be interpreted as zero. Bytes are logical
// descriptor-based transfer sizes, not measured memory traffic.
// Implementation: OpenAI gpt-6.1-terra (Codex).
namespace r4capture {
void begin(unsigned frame, bool pip);
void mark(unsigned marker);
void gap(unsigned index);
void sun(unsigned index);
void cancel();
void depth(unsigned site, ID3D11Resource* source, ID3D11Resource* destination);
void skipDepth();
void endFrame();
void shutdown();
}
