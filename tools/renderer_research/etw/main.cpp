#include <windows.h>
#include <evntrace.h>
#include <evntcons.h>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <set>
#include <string>
#include <tuple>
#include <vector>

namespace {
const GUID d3d = {0xdb6f6ddb,0xac77,0x4e88,{0x82,0x53,0x81,0x9d,0xf9,0xbb,0xf1,0x40}};
const GUID dxg = {0x802ec45a,0x1e99,0x4b83,{0x99,0x20,0x87,0xc9,0x82,0x77,0xba,0x9d}};
struct Row {
    long long qpc; unsigned pid, tid, id, version;
    bool direct;
    uint64_t context = 0, command = 0, packet = 0, dma = 0, queue = 0, fence = 0;
    uint32_t packet_type = 0, sequence = 0;
};
struct State { unsigned pid; std::vector<Row> rows; std::string error; std::ofstream* schedule = nullptr; };
struct Reader {
    const unsigned char* p; size_t size, offset = 0; bool ok = true;
    template<class T> T get() {
        T value{};
        if (offset > size || sizeof(T) > size - offset) { ok = false; return value; }
        std::memcpy(&value, p + offset, sizeof(T)); offset += sizeof(T); return value;
    }
};
void WINAPI on_event(PEVENT_RECORD e) {
    auto& s = *static_cast<State*>(e->UserContext);
    if (!s.error.empty()) return;
    const bool direct = IsEqualGUID(e->EventHeader.ProviderId, d3d) != 0;
    const bool kernel = IsEqualGUID(e->EventHeader.ProviderId, dxg) != 0;
    auto id = e->EventHeader.EventDescriptor.Id;
    if (kernel && id == 432 && s.schedule) {
        const auto flags = e->EventHeader.Flags;
        if (e->EventHeader.EventDescriptor.Version != 0 || !(flags & EVENT_HEADER_FLAG_64_BIT_HEADER) || (flags & EVENT_HEADER_FLAG_32_BIT_HEADER)) {
            s.error = "unsupported event version or non-x64 event header (event 432)"; return;
        }
        Reader r{static_cast<const unsigned char*>(e->UserData), e->UserDataLength};
        const auto adapter = r.get<uint64_t>();
        const auto node = r.get<uint32_t>(), engine = r.get<uint32_t>();
        const auto cpu0 = r.get<uint64_t>(), gpu0 = r.get<uint64_t>();
        const auto cpu1 = r.get<uint64_t>(), gpu1 = r.get<uint64_t>();
        const auto bytes = r.get<uint32_t>();
        if (!r.ok || bytes != r.size - r.offset || bytes % 32 != 0) {
            s.error = "unsupported payload size for event 432: " + std::to_string(r.size); return;
        }
        unsigned index = 0;
        while (r.offset < r.size) {
            const auto gpu = r.get<uint64_t>();
            const auto op = r.get<uint32_t>(); (void)r.get<uint32_t>();
            const auto context = r.get<uint64_t>();
            const auto state = r.get<uint32_t>(); (void)r.get<uint32_t>();
            if (!r.ok || op != 0 || state > 3) { s.error = "unsupported scheduling log entry"; return; }
            *s.schedule << e->EventHeader.TimeStamp.QuadPart << ',' << e->EventHeader.ProcessId << ',' << e->EventHeader.ThreadId << ','
                << index++ << ',' << adapter << ',' << node << ',' << engine << ',' << cpu0 << ',' << gpu0 << ',' << cpu1 << ',' << gpu1
                << ',' << gpu << ',' << context << ',' << state << '\n';
        }
        if (!*s.schedule) s.error = "schedule CSV write failed";
        return;
    }
    if (!(direct && (id == 42 || id == 43)) && !(kernel && (id == 178 || id == 450 || id == 451))) return;
    if (id != 451 && e->EventHeader.ProcessId != s.pid) return;
    const auto version = e->EventHeader.EventDescriptor.Version;
    const auto flags = e->EventHeader.Flags;
    if (version != (kernel && id == 178 ? 1 : 0) || !(flags & EVENT_HEADER_FLAG_64_BIT_HEADER) || (flags & EVENT_HEADER_FLAG_32_BIT_HEADER)) {
        s.error = "unsupported event version or non-x64 event header (event " + std::to_string(id) + ")"; return;
    }
    Reader r{static_cast<const unsigned char*>(e->UserData), e->UserDataLength};
    Row row{e->EventHeader.TimeStamp.QuadPart,e->EventHeader.ProcessId,e->EventHeader.ThreadId,id,version,direct};
    if (direct) { row.context = r.get<uint64_t>(); row.command = r.get<uint64_t>(); }
    else if (id == 178) {
        row.context = r.get<uint64_t>(); row.packet_type = r.get<uint32_t>(); row.sequence = r.get<uint32_t>();
        (void)r.get<uint64_t>(); (void)r.get<uint32_t>(); (void)r.get<uint32_t>(); (void)r.get<uint32_t>();
        row.dma = r.get<uint64_t>(); row.packet = r.get<uint64_t>(); row.fence = r.get<uint64_t>();
    } else {
        row.queue = r.get<uint64_t>(); row.fence = r.get<uint64_t>();
        if (id == 450) { row.dma = r.get<uint64_t>(); (void)r.get<uint32_t>(); (void)r.get<uint32_t>(); }
    }
    if (!r.ok || r.offset != r.size) { s.error = "unsupported payload size for event " + std::to_string(id) + ": " + std::to_string(r.size); return; }
    s.rows.push_back(row);
}
}
int wmain(int argc, wchar_t** argv) {
    if (argc != 3 && !(argc == 5 && std::wstring(argv[3]) == L"--schedule")) { std::cerr << "Usage: etl_export <trace.etl> <pid> [--schedule <path>] > events.csv\n"; return 2; }
    wchar_t* end = nullptr; errno = 0;
    unsigned long pid = wcstoul(argv[2], &end, 10);
    if (errno || !*argv[2] || *end || !pid || pid > std::numeric_limits<unsigned>::max() || *argv[2] == L'-') {
        std::cerr << "Invalid PID\n"; return 2;
    }
    State state{static_cast<unsigned>(pid), {}, {}};
    std::ofstream schedule;
    if (argc == 5) {
        std::error_code ec;
        if (std::filesystem::equivalent(argv[1], argv[4], ec) && !ec) { std::cerr << "Schedule path is the input trace\n"; return 2; }
        schedule.open(std::filesystem::path(argv[4]), std::ios::out | std::ios::trunc);
        if (!schedule) { std::cerr << "Cannot open schedule CSV\n"; return 1; }
        schedule << "qpc,pid,tid,entry_index,adapter,node,engine,cpu_timestamp0,gpu_timestamp0,cpu_timestamp1,gpu_timestamp1,gpu_timestamp,context,state\n";
        state.schedule = &schedule;
    }
    EVENT_TRACE_LOGFILEW log{}; log.LogFileName = argv[1];
    log.ProcessTraceMode = PROCESS_TRACE_MODE_EVENT_RECORD | PROCESS_TRACE_MODE_RAW_TIMESTAMP;
    log.EventRecordCallback = on_event; log.Context = &state;
    TRACEHANDLE trace = OpenTraceW(&log);
    if (trace == INVALID_PROCESSTRACE_HANDLE) { std::cerr << "OpenTraceW failed: " << GetLastError() << '\n'; return 1; }
    if (log.LogfileHeader.ReservedFlags != 1 || log.LogfileHeader.PerfFreq.QuadPart <= 0 || log.LogfileHeader.EventsLost || log.LogfileHeader.BuffersLost) {
        std::cerr << "Trace must use QPC and have a positive frequency and zero lost events/buffers (clock=" << log.LogfileHeader.ReservedFlags
                  << ", events=" << log.LogfileHeader.EventsLost << ", buffers=" << log.LogfileHeader.BuffersLost << ")\n";
        CloseTrace(trace); return 1;
    }
    auto status = ProcessTrace(&trace, 1, nullptr, nullptr);
    CloseTrace(trace);
    if (state.schedule) { schedule.close(); if (!schedule) state.error = "schedule CSV write failed"; }
    if (status != ERROR_SUCCESS || !state.error.empty() || log.EventsLost) {
        std::cerr << "Trace processing failed: status=" << status << ", lost=" << log.EventsLost << " " << state.error << '\n'; return 1;
    }
    std::set<std::pair<uint64_t,uint64_t>> keys;
    for (const auto& r : state.rows) if (!r.direct && r.id == 450) keys.emplace(r.queue, r.fence);
    std::cerr << "QPC frequency: " << log.LogfileHeader.PerfFreq.QuadPart << " Hz\n";
    std::cout << "qpc,pid,tid,provider,event_id,version,context,command_list,packet_type,submit_sequence,dma_buffer,queue_packet,hw_queue,progress_fence\n";
    for (const auto& r : state.rows) {
        if (!r.direct && r.id == 451 && !keys.count({r.queue,r.fence})) continue;
        std::cout << r.qpc << ',' << r.pid << ',' << r.tid << ',' << (r.direct ? "Direct3D11" : "DxgKrnl") << ',' << r.id << ',' << r.version << ',';
        if (r.direct || r.id == 178) std::cout << r.context;
        std::cout << ','; if (r.direct) std::cout << r.command;
        std::cout << ','; if (r.id == 178 && !r.direct) std::cout << r.packet_type;
        std::cout << ','; if (r.id == 178 && !r.direct) std::cout << r.sequence;
        std::cout << ','; if (!r.direct && (r.id == 178 || r.id == 450)) std::cout << r.dma;
        std::cout << ','; if (!r.direct && r.id == 178) std::cout << r.packet;
        std::cout << ','; if (!r.direct && (r.id == 450 || r.id == 451)) std::cout << r.queue;
        std::cout << ','; if (!r.direct) std::cout << r.fence;
        std::cout << '\n';
    }
    if (!std::cout) { std::cerr << "CSV write failed\n"; return 1; }
}
