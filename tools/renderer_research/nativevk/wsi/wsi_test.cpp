// Bounded, self-driving WSI lifecycle test. Never simulates external input: it only resizes,
// minimizes, restores, activates and destroys windows that it created itself.
// Author: Claude Sonnet 5.5 (Claude Code), 13 December 2026.
#include "vkwsi.h"
#include "vkwsi_context.h"

#include <vulkan/vk_enum_string_helper.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>

using namespace vkwsi;
using Clock = std::chrono::steady_clock;

namespace {
// ------------------------------------------------------------------ logging
Clock::time_point g_start = Clock::now();
FILE *g_logFile = nullptr;
std::mutex g_logMutex;

void logLine(const std::string &s) {
  const long ms = static_cast<long>(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - g_start).count());
  std::lock_guard<std::mutex> lk(g_logMutex);
  std::fprintf(stdout, "[%6ld ms] %s\n", ms, s.c_str());
  std::fflush(stdout);
  if (g_logFile) {
    std::fprintf(g_logFile, "[%6ld ms] %s\n", ms, s.c_str());
    std::fflush(g_logFile);
  }
}
void logf(const char *fmt, ...) {
  char buf[1024];
  va_list ap;
  va_start(ap, fmt);
  std::vsnprintf(buf, sizeof buf, fmt, ap);
  va_end(ap);
  logLine(buf);
}

struct Args {
  int frames = 60;
  int timeoutMs = 60000;
  int gpu = -1;
  int width = 640, height = 360;
  bool validation = true;
  bool focusPhase = true, requireFocus = false, requireOod = false;
  VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;
  std::string fault = "none";
  std::string logPath;
};

void usage() {
  std::puts(
      "vkwsi_test [options]   (bounded automatic run; exit 0 pass, 1 fail, 2 usage, 3 environment unavailable)\n"
      "  --frames N            frames per steady phase (default 60, 10..2000)\n"
      "  --timeout-ms N        soft deadline for the whole run (default 60000); hard kill at +10 s\n"
      "  --size WxH            initial client size (default 640x360, min 320x200)\n"
      "  --present-mode M      fifo (default) | mailbox | immediate | fifo-relaxed\n"
      "  --gpu N               physical device index (default: best suitable)\n"
      "  --no-validation       run without validation layers (result is reported UNVALIDATED)\n"
      "  --no-focus-phase      skip the own-second-window focus/occlusion phase\n"
      "  --require-focus       fail when no WM_ACTIVATE deactivation reached the main window\n"
      "  --require-ood         fail when the driver never reported a natural OUT_OF_DATE\n"
      "  --fault NAME          negative control, must exit 1: bad-hwnd | window-lost | validation\n"
      "  --log PATH            also write the log to PATH\n");
}

bool parse(int argc, char **argv, Args &a) {
  for (int i = 1; i < argc; ++i) {
    const std::string k = argv[i];
    auto val = [&]() -> const char * { return i + 1 < argc ? argv[++i] : nullptr; };
    const char *v = nullptr;
    if (k == "--frames" && (v = val())) a.frames = std::clamp(std::atoi(v), 10, 2000);
    else if (k == "--timeout-ms" && (v = val())) a.timeoutMs = std::clamp(std::atoi(v), 5000, 600000);
    else if (k == "--gpu" && (v = val())) a.gpu = std::atoi(v);
    else if (k == "--size" && (v = val())) {
      if (std::sscanf(v, "%dx%d", &a.width, &a.height) != 2) return false;
      a.width = std::clamp(a.width, 320, 3840);
      a.height = std::clamp(a.height, 200, 2160);
    } else if (k == "--present-mode" && (v = val())) {
      const std::string m = v;
      if (m == "fifo") a.mode = VK_PRESENT_MODE_FIFO_KHR;
      else if (m == "mailbox") a.mode = VK_PRESENT_MODE_MAILBOX_KHR;
      else if (m == "immediate") a.mode = VK_PRESENT_MODE_IMMEDIATE_KHR;
      else if (m == "fifo-relaxed") a.mode = VK_PRESENT_MODE_FIFO_RELAXED_KHR;
      else return false;
    } else if (k == "--no-validation") a.validation = false;
    else if (k == "--no-focus-phase") a.focusPhase = false;
    else if (k == "--require-focus") a.requireFocus = true;
    else if (k == "--require-ood") a.requireOod = true;
    else if (k == "--fault" && (v = val())) a.fault = v;
    else if (k == "--log" && (v = val())) a.logPath = v;
    else return false;
  }
  return a.fault == "none" || a.fault == "bad-hwnd" || a.fault == "window-lost" || a.fault == "validation";
}

// ------------------------------------------------------------------ watchdog
std::atomic<long> g_deadlineMs{60000};
struct SoftTimeout {};
void checkDeadline() {
  const long ms = static_cast<long>(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - g_start).count());
  if (ms > g_deadlineMs.load()) throw SoftTimeout{};
}

// ------------------------------------------------------------------ windows
const wchar_t *kClass = L"vkwsi_test_window";

struct Win {
  HWND h = nullptr;
  const char *name = "";
  int activate = 0, deactivate = 0, setFocus = 0, killFocus = 0;
  int sizeMinimized = 0, sizeRestored = 0, sizeOther = 0, close = 0;
};

LRESULT CALLBACK wndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_NCCREATE) SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW *>(l)->lpCreateParams));
  Win *win = reinterpret_cast<Win *>(GetWindowLongPtrW(h, GWLP_USERDATA));
  if (win) {
    switch (m) {
    case WM_ACTIVATE: if (LOWORD(w) == WA_INACTIVE) ++win->deactivate; else ++win->activate; break;
    case WM_SETFOCUS: ++win->setFocus; break;
    case WM_KILLFOCUS: ++win->killFocus; break;
    case WM_SIZE:
      if (w == SIZE_MINIMIZED) ++win->sizeMinimized;
      else if (w == SIZE_RESTORED) ++win->sizeRestored;
      else ++win->sizeOther;
      break;
    case WM_CLOSE: ++win->close; return 0;  // the test, not the user, decides when windows die
    default: break;
    }
  }
  if (m == WM_ERASEBKGND) return 1;  // no GDI painting over a Vulkan surface
  if (m == WM_PAINT) { ValidateRect(h, nullptr); return 0; }
  return DefWindowProcW(h, m, w, l);
}

void registerClass() {
  WNDCLASSEXW wc{sizeof wc};
  wc.lpfnWndProc = wndProc;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
  wc.lpszClassName = kClass;
  RegisterClassExW(&wc);
}

constexpr DWORD kStyle = WS_OVERLAPPEDWINDOW;
bool makeWindow(Win &w, const wchar_t *title, int x, int y, int cw, int ch, int show) {
  RECT r{0, 0, cw, ch};
  AdjustWindowRect(&r, kStyle, FALSE);
  w.h = CreateWindowExW(0, kClass, title, kStyle, x, y, r.right - r.left, r.bottom - r.top, nullptr, nullptr, GetModuleHandleW(nullptr), &w);
  if (!w.h) return false;
  ShowWindow(w.h, show);  // SW_SHOWNOACTIVATE for the main window: do not steal focus at startup
  return true;
}
VkExtent2D clientSize(HWND h) {
  RECT r{};
  GetClientRect(h, &r);
  return {static_cast<uint32_t>(r.right - r.left), static_cast<uint32_t>(r.bottom - r.top)};
}
void setClientSize(HWND h, int cw, int ch) {
  RECT r{0, 0, cw, ch};
  AdjustWindowRect(&r, kStyle, FALSE);
  SetWindowPos(h, nullptr, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}
void pump() {
  checkDeadline();
  MSG m;
  while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
    TranslateMessage(&m);
    DispatchMessageW(&m);
  }
}
void pumpFor(int ms) {
  const auto end = Clock::now() + std::chrono::milliseconds(ms);
  while (Clock::now() < end) { pump(); Sleep(2); }
}

// ------------------------------------------------------------------ checks
int g_checksPassed = 0, g_checksFailed = 0;
void check(bool ok, const char *fmt, ...) {
  char buf[512];
  va_list ap;
  va_start(ap, fmt);
  std::vsnprintf(buf, sizeof buf, fmt, ap);
  va_end(ap);
  ++(ok ? g_checksPassed : g_checksFailed);
  logf("CHECK %s %s", ok ? "pass" : "FAIL", buf);
}

// ------------------------------------------------------------------ drawing
struct Color { float r, g, b; };

void clearRect(VkCommandBuffer cmd, VkExtent2D ext, int x, int y, int w, int h, Color c) {
  x = std::clamp(x, 0, static_cast<int>(ext.width) - 1);
  y = std::clamp(y, 0, static_cast<int>(ext.height) - 1);
  w = std::clamp(w, 1, static_cast<int>(ext.width) - x);
  h = std::clamp(h, 1, static_cast<int>(ext.height) - y);
  VkClearAttachment ca{};
  ca.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  ca.colorAttachment = 0;
  ca.clearValue.color = {{c.r, c.g, c.b, 1.0f}};
  VkClearRect cr{};
  cr.rect = {{x, y}, {static_cast<uint32_t>(w), static_cast<uint32_t>(h)}};
  cr.layerCount = 1;
  vkCmdClearAttachments(cmd, 1, &ca, 1, &cr);
}

// Phase-colored background, magenta border, R/G/B/white corner squares, moving white bar.
// Corner colors make orientation and extent errors visible to a human watching the window.
void drawPattern(const Frame &f, Color base, uint64_t tick) {
  VkRenderingAttachmentInfo att{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
  att.imageView = f.view;
  att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  att.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
  att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  att.clearValue.color = {{base.r, base.g, base.b, 1.0f}};
  VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
  ri.renderArea = {{0, 0}, f.extent};
  ri.layerCount = 1;
  ri.colorAttachmentCount = 1;
  ri.pColorAttachments = &att;
  vkCmdBeginRendering(f.cmd, &ri);
  const int w = static_cast<int>(f.extent.width), h = static_cast<int>(f.extent.height);
  const int b = std::max(2, std::min(w, h) / 64), q = std::max(4, std::min(w, h) / 8);
  const Color mg{1, 0, 1};
  clearRect(f.cmd, f.extent, 0, 0, w, b, mg);
  clearRect(f.cmd, f.extent, 0, h - b, w, b, mg);
  clearRect(f.cmd, f.extent, 0, 0, b, h, mg);
  clearRect(f.cmd, f.extent, w - b, 0, b, h, mg);
  clearRect(f.cmd, f.extent, b, b, q, q, {1, 0, 0});
  clearRect(f.cmd, f.extent, w - b - q, b, q, q, {0, 1, 0});
  clearRect(f.cmd, f.extent, b, h - b - q, q, q, {0, 0, 1});
  clearRect(f.cmd, f.extent, w - b - q, h - b - q, q, q, {1, 1, 1});
  const int bar = std::max(2, w / 32);
  clearRect(f.cmd, f.extent, static_cast<int>((tick * 7) % static_cast<uint64_t>(std::max(1, w - bar))), h / 2 - q / 2, bar, q, {1, 1, 1});
  vkCmdEndRendering(f.cmd);
}

struct RunStats {
  int presented = 0, minimized = 0, notReady = 0, outOfDate = 0, suboptimal = 0;
  bool fatal = false;
  Result last;
};

uint64_t g_tick = 0;
RunStats renderFrames(Presenter &p, int want, int maxMs, Color base) {
  RunStats s;
  const auto end = Clock::now() + std::chrono::milliseconds(maxMs);
  while (s.presented < want && Clock::now() < end) {
    pump();
    Frame f;
    Result r = p.beginFrame(f);
    s.last = r;
    if (r.status == Status::Ok) {
      drawPattern(f, base, g_tick++);
      r = p.endFrame(f);
      s.last = r;
      if (r.status == Status::Ok) ++s.presented;
      else if (r.status == Status::Suboptimal) { ++s.presented; ++s.suboptimal; }
      else if (r.status == Status::OutOfDate) ++s.outOfDate;
    } else if (r.status == Status::Minimized) { ++s.minimized; Sleep(4); }
    else if (r.status == Status::NotReady) ++s.notReady;
    if (r.fatal()) { s.fatal = true; break; }
  }
  return s;
}

void logStats(const char *tag, const Presenter &p) {
  const Stats &s = p.stats();
  logf("STATS %s begun=%llu presented=%llu acquire=%llu acqOOD=%llu acqSub=%llu presOOD=%llu presSub=%llu extentRecreate=%llu requested=%llu "
       "minimizedSkips=%llu notReady=%llu created=%llu destroyed=%llu live=%u retired=%u injAcq=%llu injPres=%llu",
       tag, (unsigned long long)s.framesBegun, (unsigned long long)s.framesPresented, (unsigned long long)s.acquireCalls,
       (unsigned long long)s.acquireOutOfDate, (unsigned long long)s.acquireSuboptimal, (unsigned long long)s.presentOutOfDate,
       (unsigned long long)s.presentSuboptimal, (unsigned long long)s.extentRecreate, (unsigned long long)s.requestedRecreate,
       (unsigned long long)s.minimizedSkips, (unsigned long long)s.notReady, (unsigned long long)s.swapchainsCreated,
       (unsigned long long)s.swapchainsDestroyed, p.liveSwapchains(), p.retiredSwapchains(),
       (unsigned long long)s.injectedAcquireOutOfDate, (unsigned long long)s.injectedPresentOutOfDate);
}

CreateInfo makeCreateInfo(const Context &ctx, HWND h, const Args &a) {
  CreateInfo ci;
  ci.instance = ctx.instance;
  ci.physical = ctx.physical;
  ci.device = ctx.device;
  ci.queue = ctx.queue;
  ci.queueFamily = ctx.family;
  ci.hwnd = h;
  ci.presentMode = a.mode;
  ci.log = [](const std::string &s) { logLine(s); };
  return ci;
}

void logResult(const char *what, const Result &r) {
  logf("%s -> %s vk=%s where=%s", what, toString(r.status), string_VkResult(r.vk), r.where);
}

// ------------------------------------------------------------------ phases
const Color kSteady{0.05f, 0.15f, 0.35f}, kResize{0.05f, 0.30f, 0.10f}, kOod{0.40f, 0.25f, 0.00f},
    kRestore{0.30f, 0.05f, 0.30f}, kFocus{0.25f, 0.25f, 0.05f}, kRetire{0.05f, 0.30f, 0.30f}, kAgain{0.20f, 0.20f, 0.20f};

void phaseErrorCreate(const Context &ctx, const Args &a) {
  logf("PHASE error-create");
  {
    Presenter p;
    Result r = p.create(makeCreateInfo(ctx, nullptr, a));
    logResult("create(null hwnd)", r);
    check(r.status == Status::WindowLost && p.failed() && !p.created(), "null HWND rejected with fatal WindowLost, nothing leaked");
    Frame f;
    r = p.beginFrame(f);
    check(r.fatal(), "beginFrame on a failed presenter propagates the error");
  }
  {
    Win w;
    makeWindow(w, L"vkwsi doomed", 50, 50, 320, 200, SW_HIDE);
    DestroyWindow(w.h);
    Presenter p;
    const Result r = p.create(makeCreateInfo(ctx, w.h, a));
    logResult("create(destroyed hwnd)", r);
    check(r.status == Status::WindowLost, "destroyed HWND rejected");
  }
}

void phaseSteady(Presenter &p, Win &main, const Args &a) {
  logf("PHASE steady frames=%d", a.frames);
  logf("swapchain %ux%u format=%s mode=%s images=%u framesInFlight=%u", p.extent().width, p.extent().height,
       string_VkFormat(p.format()), string_VkPresentModeKHR(p.presentMode()), p.imageCount(), p.framesInFlight());
  const uint64_t before = p.stats().swapchainsCreated;
  const RunStats s = renderFrames(p, a.frames, a.timeoutMs / 4, kSteady);
  check(s.presented == a.frames && !s.fatal, "steady: %d/%d frames presented", s.presented, a.frames);
  check(p.stats().swapchainsCreated == before, "steady: no swapchain recreation without a size change");
  const VkExtent2D c = clientSize(main.h);
  check(p.extent().width == c.width && p.extent().height == c.height, "steady: swapchain extent %ux%u == client %ux%u",
        p.extent().width, p.extent().height, c.width, c.height);
}

void phaseResize(Presenter &p, Win &main) {
  logf("PHASE resize");
  const Stats base = p.stats();
  const int sizes[][2] = {{800, 450}, {320, 200}, {1024, 576}, {641, 357}, {640, 360}};
  int steps = 0;
  for (const auto &sz : sizes) {
    const VkExtent2D before = clientSize(main.h);
    setClientSize(main.h, sz[0], sz[1]);
    pump();
    const VkExtent2D want = clientSize(main.h);  // the OS may clamp
    const RunStats s = renderFrames(p, 6, 3000, kResize);
    const VkExtent2D got = p.extent();
    check(!s.fatal && s.presented == 6 && got.width == want.width && got.height == want.height,
          "resize %ux%u -> %ux%u: swapchain %ux%u, %d frames", before.width, before.height, want.width, want.height,
          got.width, got.height, s.presented);
    if (want.width != before.width || want.height != before.height) ++steps;
  }
  // Rapid sequence: one frame per size step, swapchain must still end up consistent.
  for (int i = 0; i < 20; ++i) {
    setClientSize(main.h, 400 + (i * 37) % 500, 250 + (i * 23) % 300);
    pump();
    const RunStats s = renderFrames(p, 1, 2000, kResize);
    if (s.fatal) { check(false, "rapid resize step %d fatal", i); return; }
    ++steps;
  }
  setClientSize(main.h, 640, 360);
  pump();
  const RunStats s = renderFrames(p, 4, 3000, kResize);
  const VkExtent2D c = clientSize(main.h);
  check(!s.fatal && p.extent().width == c.width && p.extent().height == c.height, "rapid resize: final extent %ux%u == client %ux%u",
        p.extent().width, p.extent().height, c.width, c.height);
  const Stats now = p.stats();
  const uint64_t recreated = now.swapchainsCreated - base.swapchainsCreated;
  check(recreated >= static_cast<uint64_t>(steps) / 2, "resize: %llu swapchain recreations for %d size changes", (unsigned long long)recreated, steps);
  check(p.liveSwapchains() <= 2, "resize: at most 2 live swapchains (got %u)", p.liveSwapchains());
  logf("EVIDENCE natural_out_of_date acquire=%llu present=%llu suboptimal acquire=%llu present=%llu",
       (unsigned long long)(now.acquireOutOfDate - now.injectedAcquireOutOfDate), (unsigned long long)(now.presentOutOfDate - now.injectedPresentOutOfDate),
       (unsigned long long)now.acquireSuboptimal, (unsigned long long)now.presentSuboptimal);
}

void phaseOutOfDate(Presenter &p) {
  logf("PHASE out-of-date (injected; real driver events are counted in resize/focus)");
  Stats a = p.stats();
  p.injectOutOfDate(Inject::Acquire);
  RunStats s = renderFrames(p, 4, 3000, kOod);
  Stats b = p.stats();
  check(!s.fatal && s.presented == 4, "acquire OOD: recovered and presented %d/4", s.presented);
  check(b.acquireOutOfDate == a.acquireOutOfDate + 1 && b.swapchainsCreated == a.swapchainsCreated + 1,
        "acquire OOD: counted once, swapchain recreated once");
  a = p.stats();
  p.injectOutOfDate(Inject::Present);
  s = renderFrames(p, 4, 3000, kOod);
  b = p.stats();
  check(!s.fatal && s.outOfDate == 1 && s.presented == 4, "present OOD: reported once (%d), recovered, presented %d/4", s.outOfDate, s.presented);
  check(b.presentOutOfDate == a.presentOutOfDate + 1 && b.swapchainsCreated == a.swapchainsCreated + 1,
        "present OOD: counted once, swapchain recreated once");
  check(!p.failed(), "out-of-date is not latched as an error");
}

void phaseMinimize(Presenter &p, Win &main) {
  logf("PHASE minimize/restore");
  const int minBefore = main.sizeMinimized, resBefore = main.sizeRestored;
  ShowWindow(main.h, SW_MINIMIZE);
  pumpFor(300);
  check(IsIconic(main.h) != FALSE, "window is iconic after SW_MINIMIZE");
  const Stats a = p.stats();
  int minimized = 0, other = 0;
  for (int i = 0; i < 40; ++i) {
    pump();
    Frame f;
    const Result r = p.beginFrame(f);
    if (r.status == Status::Minimized) ++minimized;
    else { ++other; if (r.status == Status::Ok) p.endFrame(f); if (r.fatal()) break; }
    Sleep(5);
  }
  const Stats b = p.stats();
  check(minimized == 40 && other == 0, "minimized: 40/40 beginFrame calls returned Minimized (other=%d)", other);
  check(b.acquireCalls == a.acquireCalls && b.framesBegun == a.framesBegun, "minimized: no acquire / no frame begun while iconic");
  check(!p.failed(), "minimized: presenter healthy");
  ShowWindow(main.h, SW_RESTORE);
  pumpFor(300);
  check(!IsIconic(main.h), "window restored");
  const RunStats s = renderFrames(p, 20, 4000, kRestore);
  const VkExtent2D c = clientSize(main.h);
  check(!s.fatal && s.presented == 20 && p.extent().width == c.width && p.extent().height == c.height,
        "restored: %d/20 frames, swapchain %ux%u vs client %ux%u", s.presented, p.extent().width, p.extent().height, c.width, c.height);
  logf("EVIDENCE main WM_SIZE minimized +%d restored +%d", main.sizeMinimized - minBefore, main.sizeRestored - resBefore);
  check(main.sizeMinimized > minBefore, "WM_SIZE(SIZE_MINIMIZED) observed");
}

void phaseFocus(Presenter &p, Win &main, const Args &a) {
  logf("PHASE focus loss/recovery with own second window");
  Win peer;
  peer.name = "peer";
  RECT r{};
  GetWindowRect(main.h, &r);
  const int deact0 = main.deactivate, act0 = main.activate, kill0 = main.killFocus;
  if (!makeWindow(peer, L"vkwsi focus peer", r.left + 60, r.top + 60, 360, 240, SW_SHOW)) {
    check(false, "focus peer window created");
    return;
  }
  SetForegroundWindow(peer.h);
  SetActiveWindow(peer.h);
  pumpFor(300);
  logf("foreground is %s", GetForegroundWindow() == peer.h ? "peer" : GetForegroundWindow() == main.h ? "main" : "another window");
  RunStats s = renderFrames(p, 30, 4000, kFocus);  // main is unfocused and partly occluded
  check(!s.fatal && s.presented == 30, "unfocused/occluded: %d/30 frames presented", s.presented);
  logf("EVIDENCE main WM_ACTIVATE(inactive) +%d KILLFOCUS +%d", main.deactivate - deact0, main.killFocus - kill0);
  if (a.requireFocus) check(main.deactivate > deact0, "--require-focus: main window lost activation");
  else if (main.deactivate == deact0) logf("WARN focus loss not observed (OS refused foreground change); use --require-focus to make this fatal");

  SetForegroundWindow(main.h);
  SetActiveWindow(main.h);
  SetFocus(main.h);
  pumpFor(300);
  s = renderFrames(p, 30, 4000, kFocus);
  check(!s.fatal && s.presented == 30, "refocused: %d/30 frames presented", s.presented);
  logf("EVIDENCE main WM_ACTIVATE(active) +%d SETFOCUS=%d", main.activate - act0, main.setFocus);
  if (a.requireFocus) check(main.activate > act0 && main.deactivate > deact0, "--require-focus: main window regained activation");

  DestroyWindow(peer.h);  // own window only
  pumpFor(100);
  s = renderFrames(p, 10, 3000, kFocus);
  check(!s.fatal && s.presented == 10, "peer destroyed: %d/10 frames presented", s.presented);
}

void phaseRetire(Presenter &p) {
  logf("PHASE retirement");
  const uint64_t created0 = p.stats().swapchainsCreated, destroyed0 = p.stats().swapchainsDestroyed;
  bool invariant = true;
  for (int i = 0; i < 5; ++i) {
    p.requestRecreate();
    Frame f;
    Result r = p.beginFrame(f);
    if (r.status == Status::Ok) { drawPattern(f, kRetire, g_tick++); r = p.endFrame(f); }
    invariant = invariant && !r.fatal() && p.liveSwapchains() == 2 && p.retiredSwapchains() == 1;
    int frames = 1;
    while (p.retiredSwapchains() && frames < 12 && !p.failed()) { renderFrames(p, 1, 2000, kRetire); ++frames; }
    logf("retire cycle %d: reclaimed after %d presented frames, live=%u", i, frames, p.liveSwapchains());
    invariant = invariant && p.liveSwapchains() == 1;
  }
  check(invariant, "each recreation retires exactly one swapchain, reclaimed after framesInFlight+1 presents");
  // Back-to-back recreation before the previous one is reclaimed.
  for (int i = 0; i < 3; ++i) { p.requestRecreate(); renderFrames(p, 1, 2000, kRetire); }
  check(p.liveSwapchains() <= 2, "back-to-back recreation keeps live swapchains <= 2 (got %u)", p.liveSwapchains());
  renderFrames(p, 8, 3000, kRetire);
  const Stats s = p.stats();
  check(s.swapchainsCreated - created0 == 8, "8 swapchains created during retirement phase (got %llu)", (unsigned long long)(s.swapchainsCreated - created0));
  check(s.swapchainsCreated - s.swapchainsDestroyed == p.liveSwapchains(), "created-destroyed == live (%llu vs %u)",
        (unsigned long long)(s.swapchainsCreated - s.swapchainsDestroyed), p.liveSwapchains());
  check(s.swapchainsDestroyed > destroyed0 && !p.failed(), "retired swapchains were destroyed while running");
}

void phaseShutdownAndReuse(Context &ctx, Presenter &p, Win &main, const Args &a) {
  logf("PHASE shutdown");
  renderFrames(p, 2, 2000, kAgain);
  Frame f;
  if (p.beginFrame(f).status == Status::Ok) drawPattern(f, kAgain, g_tick++), p.endFrame(f);  // leave a frame in flight
  logStats("before-destroy", p);
  p.destroy();  // must wait for the in-flight frame
  p.destroy();  // idempotent
  check(!p.created() && p.liveSwapchains() == 0, "destroy releases every swapchain; second destroy is a no-op");
  Result r = p.beginFrame(f);
  check(r.status == Status::Error, "beginFrame after destroy returns Error instead of crashing (%s)", toString(r.status));
  r = p.create(makeCreateInfo(ctx, main.h, a));
  check(r.status == Status::Ok, "re-create on the same HWND after destroy");
  const RunStats s = renderFrames(p, 15, 4000, kAgain);
  check(!s.fatal && s.presented == 15, "re-created presenter: %d/15 frames", s.presented);
}

void phaseWindowLost(Presenter &p, Win &main) {
  logf("PHASE window-lost (error propagation)");
  DestroyWindow(main.h);
  main.h = nullptr;
  Frame f;
  Result r = p.beginFrame(f);
  logResult("beginFrame after DestroyWindow", r);
  check(r.status == Status::WindowLost && p.failed(), "destroyed window reported as fatal WindowLost");
  const Result again = p.beginFrame(f);
  check(again.status == Status::WindowLost && std::strcmp(again.where, r.where) == 0, "error is latched and identical on the next call");
  logf("lastError: %s", p.lastError().c_str());
}

// ------------------------------------------------------------------ fault runs (must exit 1)
int runFault(const Args &a, Context &ctx) {
  logf("FAULT %s: negative control, expecting a failing exit", a.fault.c_str());
  if (a.fault == "validation") {
    ctx.injectValidationMessage();
    return 0;  // Only the validation counter may fail this control.
  }
  Win main;
  registerClass();
  makeWindow(main, L"vkwsi fault", 80, 80, 320, 200, SW_SHOWNOACTIVATE);
  if (a.fault == "bad-hwnd") DestroyWindow(main.h);
  Presenter p;
  Result r = p.create(makeCreateInfo(ctx, main.h, a));
  logResult("create", r);
  if (r.fatal()) { logf("FAULT bad-hwnd detected: %s", p.lastError().c_str()); p.destroy(); return 1; }
  DestroyWindow(main.h);
  Frame f;
  r = p.beginFrame(f);
  logResult("beginFrame", r);
  if (r.fatal()) logf("FAULT window-lost detected: %s", p.lastError().c_str());
  p.destroy();
  return r.fatal() ? 1 : 0;
}

int run(const Args &a) {
  Context ctx;
  Context::Options co;
  co.validation = a.validation;
  co.gpu = a.gpu;
  co.log = [](const std::string &s) { logLine(s); };
  if (!ctx.create(co)) {
    logf("ENVIRONMENT UNAVAILABLE: %s", ctx.error().c_str());
    return ctx.environmentUnavailable() ? 3 : 1;
  }
  logf("adapter=%s validation=%s sync_validation=%s", ctx.adapter.c_str(), ctx.validationActive ? "on" : "off", ctx.validationActive ? "on" : "off");

  int exitCode = 0;
  if (a.fault != "none") {
    exitCode = runFault(a, ctx);
  } else {
    registerClass();
    Win main;
    main.name = "main";
    Presenter p;
    try {
      phaseErrorCreate(ctx, a);
      if (!makeWindow(main, L"vkwsi main", 80, 80, a.width, a.height, SW_SHOWNOACTIVATE)) {
        check(false, "main window created");
      } else {
        pump();
        const Result cr = p.create(makeCreateInfo(ctx, main.h, a));
        logResult("create(main)", cr);
        check(cr.status == Status::Ok, "presenter created on main HWND");
        if (cr.status == Status::Ok) {
          phaseSteady(p, main, a);
          phaseResize(p, main);
          phaseOutOfDate(p);
          phaseMinimize(p, main);
          if (a.focusPhase) phaseFocus(p, main, a);
          phaseRetire(p);
          const Stats st = p.stats();
          const uint64_t natural = (st.acquireOutOfDate - st.injectedAcquireOutOfDate) + (st.presentOutOfDate - st.injectedPresentOutOfDate);
          if (a.requireOod) check(natural > 0, "--require-ood: driver reported %llu natural OUT_OF_DATE", (unsigned long long)natural);
          else logf("EVIDENCE natural OUT_OF_DATE total=%llu (0 is legal: extent changes are also detected via surface caps)", (unsigned long long)natural);
          phaseShutdownAndReuse(ctx, p, main, a);
          phaseWindowLost(p, main);
        }
      }
    } catch (const SoftTimeout &) {
      check(false, "soft deadline of %d ms exceeded", a.timeoutMs);
    }
    logStats("final", p);
    p.destroy();
    if (main.h && IsWindow(main.h)) DestroyWindow(main.h);
    if (g_checksFailed) exitCode = 1;
  }
  const unsigned errs = ctx.validationErrors.load();
  ctx.destroy();  // destruction messages are still counted
  const unsigned errsFinal = ctx.validationErrors.load(), warns = ctx.validationWarnings.load();
  logf("VALIDATION errors=%u warnings=%u (errors at teardown +%u) active=%d", errsFinal, warns, errsFinal - errs, ctx.validationActive ? 1 : 0);
  if (errsFinal || warns) exitCode = 1;
  logf("CHECKS passed=%d failed=%d", g_checksPassed, g_checksFailed);
  logf("RESULT %s%s", exitCode == 0 ? "PASS" : "FAIL", (a.validation ? "" : " (UNVALIDATED)"));
  return exitCode;
}
}  // namespace

int main(int argc, char **argv) {
  SetProcessDPIAware();
  Args a;
  if (argc > 1 && (!std::strcmp(argv[1], "--help") || !std::strcmp(argv[1], "-h"))) { usage(); return 0; }
  if (!parse(argc, argv, a)) { usage(); return 2; }
  if (!a.logPath.empty()) {
    g_logFile = std::fopen(a.logPath.c_str(), "w");
    if (!g_logFile) { std::fprintf(stderr, "cannot open log %s\n", a.logPath.c_str()); return 2; }
  }
  g_deadlineMs = a.timeoutMs;
  logf("vkwsi_test: frames=%d timeout=%d ms size=%dx%d mode=%s validation=%d fault=%s", a.frames, a.timeoutMs, a.width, a.height,
       string_VkPresentModeKHR(a.mode), a.validation ? 1 : 0, a.fault.c_str());

  // Hard watchdog: a hung driver call cannot be interrupted, so terminate the process.
  std::mutex m;
  std::condition_variable cv;
  bool done = false;
  std::thread dog([&] {
    std::unique_lock<std::mutex> lk(m);
    if (!cv.wait_for(lk, std::chrono::milliseconds(a.timeoutMs + 10000), [&] { return done; })) {
      logLine("WATCHDOG hard timeout, terminating process");
      logLine("RESULT FAIL (hang)");
      TerminateProcess(GetCurrentProcess(), 4);
    }
  });
  int rc = 1;
  try {
    rc = run(a);
  } catch (const std::exception &e) {
    logf("EXCEPTION %s", e.what());
    logLine("RESULT FAIL");
  }
  {
    std::lock_guard<std::mutex> lk(m);
    done = true;
  }
  cv.notify_all();
  dog.join();
  if (g_logFile) std::fclose(g_logFile);
  return rc;
}
