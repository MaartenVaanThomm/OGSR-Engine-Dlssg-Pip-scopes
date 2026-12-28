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
int XRCORE_API XrLogMode() noexcept;
int XRCORE_API XrSetLogMode(int mode);
bool XRCORE_API XrConsoleReplies(bool active) noexcept;
int XRCORE_API XrLogScrollLimit();
int XRCORE_API XrLogRead(xr_vector<std::string>& lines, int scroll, int limit);
void XRCORE_API XrLogClear();
inline bool XrLogToDisk() noexcept { return XrLogMode() == 2; }

extern XRCORE_API xr_vector<std::string> LogFile;
extern XRCORE_API string_path logFName;
