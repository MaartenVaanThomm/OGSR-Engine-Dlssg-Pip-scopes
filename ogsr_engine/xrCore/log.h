#pragma once

#define VPUSH(a) a.x, a.y, a.z

void XRCORE_API __cdecl Msg(const char* format, ...);
void XRCORE_API Log(const std::string& msg);
void XRCORE_API Log(const char* msg);
void XRCORE_API Log(const char* msg, const Fvector& dop);
void XRCORE_API Log(const char* msg, const Fmatrix& dop);

using LogCallback = std::function<void(const char*)>;
void XRCORE_API SetLogCB(LogCallback cb);
void CreateLog(BOOL no_log = FALSE);

// 0 = manual console replies only, 1 = in-memory diagnostics, 2 = disk too.
// In modes 0 and 1 the recent lines stay in memory, and a fatal error writes them to the log file.
int XRCORE_API XrLogMode() noexcept;
int XRCORE_API XrSetLogMode(int mode);
// The xr_log command. -xr_log and -immersion_replay log to disk from the first line, and a
// configuration file cannot switch that off. The console can.
void XRCORE_API XrLogConfigure(int mode);
int XRCORE_API XrLogSavedMode() noexcept;
// Call first on every fatal path, before the error and the stack trace are logged. Respects -nolog.
void XRCORE_API XrLogFatal();
bool XRCORE_API XrConsoleReplies(bool active) noexcept;
int XRCORE_API XrLogScrollLimit();
int XRCORE_API XrLogRead(xr_vector<std::string>& lines, int scroll, int limit);
void XRCORE_API XrLogClear();
inline bool XrLogToDisk() noexcept { return XrLogMode() == 2; }

extern XRCORE_API xr_vector<std::string> LogFile;
extern XRCORE_API string_path logFName;
