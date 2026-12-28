#include "stdafx.h"

#include "log.h"

#include <fstream> //для std::ofstream
#include <iomanip> //для std::strftime
#include <array> //для std::array
#include <iostream>
#include <atomic>

static LogCallback LogCB = nullptr;
xr_vector<std::string> LogFile;
static std::ofstream logstream;
string_path logFName{};
namespace
{
std::atomic<int> logMode{0};
thread_local bool consoleReplies{};
std::recursive_mutex logCS;
string_path pendingLogName{};

inline bool WantsMessage() noexcept
{
    return logMode.load(std::memory_order_relaxed) != 0 || consoleReplies;
}

// Do not replace cout's buffer while other threads are writing. Install
// the proxy once at startup and serialize file access with ordinary Msg.
class LogOutput final : public std::streambuf
{
    std::streambuf* previous{};
public:
    void Attach() { if (!previous) previous = std::cout.rdbuf(this); }
    ~LogOutput() override { if (previous) std::cout.rdbuf(previous); }
    std::streamsize xsputn(const char* data, std::streamsize n) override
    {
        if (!XrLogToDisk()) return n;
        std::scoped_lock lock(logCS);
        if (logstream.is_open()) logstream.write(data,n);
        return n;
    }
    int_type overflow(int_type ch) override
    {
        if (!traits_type::eq_int_type(ch,traits_type::eof()))
        {
            const char c = traits_type::to_char_type(ch);
            xsputn(&c,1);
        }
        return traits_type::not_eof(ch);
    }
    int sync() override
    {
        if (!XrLogToDisk()) return 0;
        std::scoped_lock lock(logCS);
        if (logstream.is_open()) logstream.flush();
        return 0;
    }
} logOutput;
}

int XrLogMode() noexcept { return logMode.load(std::memory_order_relaxed); }

bool XrConsoleReplies(bool active) noexcept
{
    const bool old = consoleReplies;
    consoleReplies = active;
    return old;
}

int XrSetLogMode(int mode)
{
    std::scoped_lock lock(logCS);
    if (mode < 0 || mode > 2) return XrLogMode();
    if (mode != 2)
    {
        logMode.store(mode);
        if (logstream.is_open()) logstream.close();
        logFName[0] = 0;
        return mode;
    }
    if (!pendingLogName[0]) mode = 1; // -nolog
    else if (!logstream.is_open())
    {
        try
        {
            VerifyPath(pendingLogName);
            logstream.clear();
            logstream.open(pendingLogName,std::ios::out|std::ios::app);
        }
        catch (...) { mode = 1; }
        if (!logstream.is_open()) mode = 1;
        if (mode == 2) strcpy_s(logFName,pendingLogName);
    }
    logMode.store(mode);
    if (mode != 2) Msg("! xr_log 2 unavailable (-nolog or file open failed). Console only.");
    return mode;
}

static void AddOne(std::string& split, bool first_line)
{
    std::scoped_lock lock(logCS);
    if (!WantsMessage()) return;

    if (IsDebuggerPresent())
    { //Вывод в отладчик студии
        OutputDebugString(split.c_str());
        OutputDebugString("\n");
    }

    if (LogCB)
        LogCB(split.c_str()); //Вывод в логкаллбек

    auto insert_time = [&] {
        if (first_line)
        {
            string64 buf, curTime;
            using namespace std::chrono;
            const auto now = system_clock::now();
            const auto time = system_clock::to_time_t(now);
            const auto ms = duration_cast<milliseconds>(now.time_since_epoch()) - duration_cast<seconds>(now.time_since_epoch());
            std::strftime(buf, sizeof(buf), "%d.%m.%y %H:%M:%S", std::localtime(&time));
            sprintf_s(curTime, "\n[%s.%03lld] [%u] ", buf, ms.count(), _Thrd_id());
            split = curTime + split;
        }
        else
        {
            split = "\n" + split;
        }
    };

    // Console lines never need a disk timestamp.

    static std::string last_str;
    static int items_count;

    //LogFile.push_back(split); //Вывод в консоль

    if (!LogFile.empty() && last_str == split)
    {
        std::string tmp = split;

        if (items_count == 0)
            items_count = 2;
        else
            items_count++;

        tmp += " [";
        tmp += std::to_string(items_count);
        tmp += "]";

        LogFile.erase(LogFile.end() - 1);
        LogFile.push_back(tmp);
    }
    else
    {
        // DUMP_PHASE;
        LogFile.push_back(split);
        last_str = split;
        items_count = 0;
    }


    if (XrLogToDisk() && logstream.is_open())
    {
        insert_time();

        //Вывод в лог-файл
        logstream << split;
        logstream.flush();
    }
}

void Log(const std::string& str)
{
    if (!WantsMessage() || str.empty())
        return;

    bool not_first_line = false;

    constexpr std::array<char, 5> color_codes{'-', '~', '!', '*', '#'}; //Зелёный, Жёлтый, Красный, Серый, Бирюзовый
    const char& color_s = str.front();
    const bool have_color = std::find(color_codes.begin(), color_codes.end(), color_s) != color_codes.end(); //Ищем в начале строки цветовой код

    xr_vector<std::string> substrs;
    size_t beg{};
    for (size_t end{}; (end = str.find("\n", end)) != std::string::npos; ++end) // Разбиваем текст по "\n"
    {
        substrs.push_back(str.substr(beg, end - beg));
        beg = end + 1;
    }
    substrs.push_back(str.substr(beg));

    for (auto& str : substrs)
    {
        if (not_first_line && have_color)
        {
            str = ' ' + str;
            str = color_s + str; //Если надо, перед каждой строкой вставляем спец-символ цвета, чтобы в консоли цветными были все строки текста, а не только первая.
        }
        AddOne(str, !not_first_line);
        not_first_line = true;
    }
}

void Log(const char* s) { if (WantsMessage() && s) Log(std::string{s}); }

void __cdecl Msg(const char* format, ...)
{
    if (!WantsMessage()) return;
    string4096 strBuf;
    va_list args;
    va_start(args, format);
    int buf_len = std::vsnprintf(strBuf, sizeof(strBuf), format, args);
    va_end(args);
    if (buf_len > 0)
        Log(strBuf);
}

/////////////////////////////////////////////////////////////////////////////////////////////
void Log(const char* msg, const Fvector& dop)
{
    if (!WantsMessage()) return;
    char buf[1024];
    std::snprintf(buf, sizeof(buf), "%s (%f,%f,%f)", msg, dop.x, dop.y, dop.z);
    Log(buf);
}

void Log(const char* msg, const Fmatrix& dop)
{
    if (!WantsMessage()) return;
    char buf[1024];
    std::snprintf(buf, sizeof(buf), "%s:\n%f,%f,%f,%f\n%f,%f,%f,%f\n%f,%f,%f,%f\n%f,%f,%f,%f\n", msg, dop.i.x, dop.i.y, dop.i.z, dop._14_, dop.j.x, dop.j.y, dop.j.z, dop._24_,
                  dop.k.x, dop.k.y, dop.k.z, dop._34_, dop.c.x, dop.c.y, dop.c.z, dop._44_);
    Log(buf);
}
/////////////////////////////////////////////////////////////////////////////////////////////

void SetLogCB(LogCallback cb) { std::scoped_lock lock(logCS); LogCB = cb; }

void CreateLog(BOOL nl)
{
    // The configuration is loaded later. Do not create an empty file or
    // retain startup messages for a player who has disabled diagnostics.
    XrSetLogMode(0);
    pendingLogName[0] = 0;
    if (nl) return;
    logOutput.Attach();
    string_path name{};
    if (!strstr(Core.Params, "-no_unique_logs"))
    {
        string32 timeBuf;
        using namespace std::chrono;
        const auto time = system_clock::to_time_t(system_clock::now());
        std::strftime(timeBuf,sizeof(timeBuf),"%d-%m-%y_%H-%M-%S",std::localtime(&time));
        xr_strconcat(name,Core.ApplicationName,"_",Core.UserName,"_",timeBuf,".log");
    }
    else
        xr_strconcat(name,Core.ApplicationName,"_",Core.UserName,".log");
    if (FS.path_exist("$logs$"))
        FS.update_path(pendingLogName,"$logs$",name);
    else
        xr_strconcat(pendingLogName,"logs\\",name);
}
