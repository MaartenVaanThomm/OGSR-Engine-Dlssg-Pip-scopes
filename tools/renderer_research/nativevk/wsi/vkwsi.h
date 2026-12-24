// Native Vulkan Win32 WSI lifecycle (Phase 4B, diagnostic).
// Author: Claude Sonnet 5.5 (Claude Code), 13 December 2026.
//
// vkwsi::Presenter owns the surface, swapchain, per-frame sync objects and command
// buffers for ONE HWND. It borrows an existing instance/device/queue, so a game can
// hand it its own handles. It never creates windows and never pumps messages.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef VK_USE_PLATFORM_WIN32_KHR
#define VK_USE_PLATFORM_WIN32_KHR
#endif
#include <windows.h>

#include <vulkan/vulkan.h>

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace vkwsi {

enum class Status {
  Ok,          // frame acquired / presented
  Suboptimal,  // presented, swapchain will be recreated on the next beginFrame
  OutOfDate,   // present rejected, frame dropped, swapchain will be recreated
  Minimized,   // nothing acquired (window iconic or zero-sized); not an error
  NotReady,    // acquire or fence wait timed out; retry
  WindowLost,  // HWND destroyed or surface lost; fatal, latched
  Error,       // any other Vulkan failure; fatal, latched
  ExtentChanged,  // nothing acquired: the swapchain is not the size the caller expected
};

const char *toString(Status s);

struct Result {
  Status status = Status::Ok;
  VkResult vk = VK_SUCCESS;     // the failing Vulkan call result, if any
  const char *where = "";       // static string naming the failing step
  bool fatal() const { return status == Status::WindowLost || status == Status::Error; }
};

struct Stats {
  uint64_t framesBegun = 0, framesPresented = 0;
  uint64_t acquireCalls = 0, acquireOutOfDate = 0, acquireSuboptimal = 0;
  uint64_t presentOutOfDate = 0, presentSuboptimal = 0;
  uint64_t extentRecreate = 0, requestedRecreate = 0;
  uint64_t minimizedSkips = 0, notReady = 0;
  uint64_t swapchainsCreated = 0, swapchainsDestroyed = 0;
  uint64_t injectedAcquireOutOfDate = 0, injectedPresentOutOfDate = 0;
};

struct CreateInfo {
  VkInstance instance = VK_NULL_HANDLE;
  VkPhysicalDevice physical = VK_NULL_HANDLE;
  VkDevice device = VK_NULL_HANDLE;   // needs dynamicRendering + synchronization2 + VK_KHR_swapchain
  VkQueue queue = VK_NULL_HANDLE;     // graphics queue that can present to the surface
  uint32_t queueFamily = 0;
  HWND hwnd = nullptr;
  HINSTANCE hinstance = nullptr;      // default: GetModuleHandle(nullptr)
  uint32_t framesInFlight = 2;        // 1..4
  uint32_t minImageCount = 3;
  bool readback = false;
  VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;  // falls back to FIFO if unsupported
  uint64_t timeoutNs = 2'000'000'000ull;                    // fence wait / acquire timeout
  std::mutex *queueMutex = nullptr;   // optional: serializes this queue with the host application
  std::function<void(const std::string &)> log;             // optional
};

// One recording slot. Valid between beginFrame() and endFrame().
// beginFrame has already begun `cmd` and moved `image` UNDEFINED -> COLOR_ATTACHMENT_OPTIMAL
// (previous contents are discarded). Record rendering to `view`; leave the image in
// COLOR_ATTACHMENT_OPTIMAL. endFrame moves it to PRESENT_SRC_KHR and submits.
struct Frame {
  VkCommandBuffer cmd = VK_NULL_HANDLE;
  VkImage image = VK_NULL_HANDLE;
  VkImageView view = VK_NULL_HANDLE;
  VkExtent2D extent{};
  VkFormat format = VK_FORMAT_UNDEFINED;
  uint32_t imageIndex = 0;
  uint32_t slot = 0;
  uint64_t serial = 0;
};

enum class Inject { Acquire, Present };

class Presenter {
public:
  Presenter() = default;
  ~Presenter() { destroy(); }
  Presenter(const Presenter &) = delete;
  Presenter &operator=(const Presenter &) = delete;

  // A minimized window at creation is accepted: the swapchain is built on first beginFrame.
  Result create(const CreateInfo &ci);
  // Idempotent. Waits for the device to go idle, then destroys everything incl. the surface.
  // Call before destroying the HWND is NOT required (the surface may outlive the window),
  // but the device must still be valid.
  void destroy();

  // With expected, a swapchain of another size is not acquired from (ExtentChanged).
  Result beginFrame(Frame &out, const VkExtent2D *expected = nullptr);
  Result endFrame(const Frame &frame);

  void requestRecreate() { needsRecreate_ = true; ++stats_.requestedRecreate; }
  // Test hook: the next acquire/present is reported as VK_ERROR_OUT_OF_DATE_KHR
  // without calling the driver.
  void injectOutOfDate(Inject where) { (where == Inject::Acquire ? injectAcquire_ : injectPresent_) = true; }

  bool created() const { return device_ != VK_NULL_HANDLE; }
  bool failed() const { return failed_; }
  const Result &failure() const { return failure_; }
  const std::string &lastError() const { return lastError_; }
  const Stats &stats() const { return stats_; }
  VkExtent2D extent() const { return cur_.extent; }
  VkFormat format() const { return cur_.format; }
  VkPresentModeKHR presentMode() const { return mode_; }
  uint32_t imageCount() const { return static_cast<uint32_t>(cur_.images.size()); }
  uint32_t framesInFlight() const { return frames_; }
  // Current swapchain (0/1) + retired swapchains not yet destroyed.
  uint32_t liveSwapchains() const { return (cur_.handle ? 1u : 0u) + static_cast<uint32_t>(retired_.size()); }
  uint32_t retiredSwapchains() const { return static_cast<uint32_t>(retired_.size()); }
  HWND hwnd() const { return hwnd_; }

private:
  struct SwapchainRes {
    VkSwapchainKHR handle = VK_NULL_HANDLE;
    std::vector<VkImage> images;
    std::vector<VkImageView> views;
    std::vector<VkSemaphore> renderDone;  // one per image: reused only after re-acquire
    VkExtent2D extent{};
    VkFormat format = VK_FORMAT_UNDEFINED;
    uint32_t presentsSinceRetire = 0;
  };
  struct Slot {
    VkFence fence = VK_NULL_HANDLE;
    VkSemaphore acquire = VK_NULL_HANDLE;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
  };

  Result make(Status s, VkResult vk, const char *where, const std::string &detail);
  Result fatal(Status s, VkResult vk, const char *where, const std::string &detail);
  Result fatalVk(VkResult vk, const char *where);
  void say(const std::string &s) const { if (log_) log_(s); }
  Result createSwapchain();
  void destroyResources(SwapchainRes &r);
  void collectRetired(bool force);
  std::unique_lock<std::mutex> lockQueue() const;

  VkInstance instance_ = VK_NULL_HANDLE;
  VkPhysicalDevice physical_ = VK_NULL_HANDLE;
  VkDevice device_ = VK_NULL_HANDLE;
  VkQueue queue_ = VK_NULL_HANDLE;
  uint32_t family_ = 0;
  HWND hwnd_ = nullptr;
  VkSurfaceKHR surface_ = VK_NULL_HANDLE;
  VkCommandPool pool_ = VK_NULL_HANDLE;
  std::vector<Slot> slots_;
  SwapchainRes cur_;
  std::vector<SwapchainRes> retired_;
  bool readback_ = false;
  VkPresentModeKHR wantedMode_ = VK_PRESENT_MODE_FIFO_KHR, mode_ = VK_PRESENT_MODE_FIFO_KHR;
  uint32_t frames_ = 2, minImages_ = 3;
  uint64_t timeoutNs_ = 2'000'000'000ull;
  std::mutex *queueMutex_ = nullptr;
  std::function<void(const std::string &)> log_;

  bool needsRecreate_ = false, frameOpen_ = false, failed_ = false;
  bool injectAcquire_ = false, injectPresent_ = false;
  uint64_t serial_ = 0;
  Result failure_;
  std::string lastError_;
  Stats stats_;
};

}  // namespace vkwsi
