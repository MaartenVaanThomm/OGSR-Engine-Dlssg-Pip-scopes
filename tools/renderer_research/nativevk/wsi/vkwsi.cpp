// Author: Claude Sonnet 5.5 (Claude Code), 13 December 2026.
#include "vkwsi.h"

#include <vulkan/vk_enum_string_helper.h>

#include <algorithm>
#include <utility>

namespace vkwsi {

const char *toString(Status s) {
  switch (s) {
  case Status::Ok: return "Ok";
  case Status::Suboptimal: return "Suboptimal";
  case Status::OutOfDate: return "OutOfDate";
  case Status::Minimized: return "Minimized";
  case Status::NotReady: return "NotReady";
  case Status::WindowLost: return "WindowLost";
  case Status::Error: return "Error";
  case Status::ExtentChanged: return "ExtentChanged";
  }
  return "?";
}

namespace {
constexpr uint32_t kAnyExtent = 0xFFFFFFFFu;

void barrier(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to,
             VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess,
             VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess) {
  VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
  b.srcStageMask = srcStage;
  b.srcAccessMask = srcAccess;
  b.dstStageMask = dstStage;
  b.dstAccessMask = dstAccess;
  b.oldLayout = from;
  b.newLayout = to;
  b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  b.image = image;
  b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
  d.imageMemoryBarrierCount = 1;
  d.pImageMemoryBarriers = &b;
  vkCmdPipelineBarrier2(cmd, &d);
}
}  // namespace

// ---------------------------------------------------------------- error plumbing
Result Presenter::make(Status s, VkResult vk, const char *where, const std::string &detail) {
  lastError_ = std::string(where) + ": " + detail;
  Result r;
  r.status = s;
  r.vk = vk;
  r.where = where;
  if (s != Status::Minimized && s != Status::NotReady)  // those two are routine, keep logs bounded
    say("vkwsi: " + std::string(toString(s)) + " at " + lastError_);
  return r;
}

Result Presenter::fatal(Status s, VkResult vk, const char *where, const std::string &detail) {
  Result r = make(s, vk, where, detail);
  failed_ = true;
  failure_ = r;
  return r;
}

Result Presenter::fatalVk(VkResult vk, const char *where) {
  const Status s = vk == VK_ERROR_SURFACE_LOST_KHR ? Status::WindowLost : Status::Error;
  return fatal(s, vk, where, string_VkResult(vk));
}

std::unique_lock<std::mutex> Presenter::lockQueue() const {
  return queueMutex_ ? std::unique_lock<std::mutex>(*queueMutex_) : std::unique_lock<std::mutex>();
}

// ---------------------------------------------------------------- create / destroy
Result Presenter::create(const CreateInfo &ci) {
  if (device_) return make(Status::Error, VK_SUCCESS, "create", "already created");
  failed_ = false;
  failure_ = {};
  if (!ci.instance || !ci.physical || !ci.device || !ci.queue)
    return fatal(Status::Error, VK_SUCCESS, "create:handles", "null Vulkan handle");
  if (ci.framesInFlight < 1 || ci.framesInFlight > 4)
    return fatal(Status::Error, VK_SUCCESS, "create:frames", "framesInFlight must be 1..4");
  if (!ci.hwnd || !IsWindow(ci.hwnd)) {
    Result r = fatal(Status::WindowLost, VK_SUCCESS, "create:invalid-window", "HWND is null or not a window");
    return r;
  }
  instance_ = ci.instance;
  physical_ = ci.physical;
  device_ = ci.device;
  queue_ = ci.queue;
  family_ = ci.queueFamily;
  hwnd_ = ci.hwnd;
  frames_ = ci.framesInFlight;
  minImages_ = ci.minImageCount;
  wantedMode_ = ci.presentMode;
  readback_ = ci.readback;
  timeoutNs_ = ci.timeoutNs;
  queueMutex_ = ci.queueMutex;
  log_ = ci.log;
  stats_ = {};
  serial_ = 0;
  needsRecreate_ = frameOpen_ = injectAcquire_ = injectPresent_ = false;

  auto bail = [&](Result r) {
    // Partial create: tear down and leave the object reusable but report the failure.
    const Result keep = r;
    const std::string err = lastError_;
    destroy();
    lastError_ = err;
    failure_ = keep;
    failed_ = keep.fatal();
    return keep;
  };

  VkWin32SurfaceCreateInfoKHR sci{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
  sci.hinstance = ci.hinstance ? ci.hinstance : GetModuleHandleW(nullptr);
  sci.hwnd = hwnd_;
  VkResult vr = vkCreateWin32SurfaceKHR(instance_, &sci, nullptr, &surface_);
  if (vr != VK_SUCCESS) return bail(fatalVk(vr, "vkCreateWin32SurfaceKHR"));

  VkBool32 canPresent = VK_FALSE;
  vr = vkGetPhysicalDeviceSurfaceSupportKHR(physical_, family_, surface_, &canPresent);
  if (vr != VK_SUCCESS) return bail(fatalVk(vr, "vkGetPhysicalDeviceSurfaceSupportKHR"));
  if (!canPresent)
    return bail(fatal(Status::Error, VK_SUCCESS, "create:present-support", "queue family cannot present to this surface"));

  VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
  pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  pci.queueFamilyIndex = family_;
  vr = vkCreateCommandPool(device_, &pci, nullptr, &pool_);
  if (vr != VK_SUCCESS) return bail(fatalVk(vr, "vkCreateCommandPool"));

  slots_.assign(frames_, {});
  std::vector<VkCommandBuffer> cmds(frames_);
  VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
  cai.commandPool = pool_;
  cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cai.commandBufferCount = frames_;
  vr = vkAllocateCommandBuffers(device_, &cai, cmds.data());
  if (vr != VK_SUCCESS) return bail(fatalVk(vr, "vkAllocateCommandBuffers"));
  for (uint32_t i = 0; i < frames_; ++i) {
    slots_[i].cmd = cmds[i];
    VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    fi.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    vr = vkCreateFence(device_, &fi, nullptr, &slots_[i].fence);
    if (vr != VK_SUCCESS) return bail(fatalVk(vr, "vkCreateFence"));
    VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    vr = vkCreateSemaphore(device_, &si, nullptr, &slots_[i].acquire);
    if (vr != VK_SUCCESS) return bail(fatalVk(vr, "vkCreateSemaphore(acquire)"));
  }

  const Result sc = createSwapchain();
  if (sc.fatal()) return bail(sc);  // Minimized/NotReady are accepted: built lazily
  return {};
}

void Presenter::destroyResources(SwapchainRes &r) {
  for (VkSemaphore s : r.renderDone) vkDestroySemaphore(device_, s, nullptr);
  for (VkImageView v : r.views) vkDestroyImageView(device_, v, nullptr);
  if (r.handle) {
    vkDestroySwapchainKHR(device_, r.handle, nullptr);
    ++stats_.swapchainsDestroyed;
  }
  r = {};
}

void Presenter::destroy() {
  if (!device_) return;
  vkDeviceWaitIdle(device_);  // results ignored on purpose: teardown must continue
  for (SwapchainRes &r : retired_) destroyResources(r);
  retired_.clear();
  destroyResources(cur_);
  for (Slot &s : slots_) {
    if (s.fence) vkDestroyFence(device_, s.fence, nullptr);
    if (s.acquire) vkDestroySemaphore(device_, s.acquire, nullptr);
  }
  slots_.clear();
  if (pool_) vkDestroyCommandPool(device_, pool_, nullptr);  // frees the command buffers
  pool_ = VK_NULL_HANDLE;
  if (surface_) vkDestroySurfaceKHR(instance_, surface_, nullptr);
  surface_ = VK_NULL_HANDLE;
  say("vkwsi: destroyed (swapchains created=" + std::to_string(stats_.swapchainsCreated) +
      " destroyed=" + std::to_string(stats_.swapchainsDestroyed) + ")");
  device_ = VK_NULL_HANDLE;
  instance_ = VK_NULL_HANDLE;
  physical_ = VK_NULL_HANDLE;
  queue_ = VK_NULL_HANDLE;
  hwnd_ = nullptr;
  frameOpen_ = false;
  failed_ = false;
}

// ---------------------------------------------------------------- swapchain
Result Presenter::createSwapchain() {
  VkSurfaceCapabilitiesKHR caps{};
  VkResult vr = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical_, surface_, &caps);
  if (vr != VK_SUCCESS) return fatalVk(vr, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");

  VkExtent2D extent = caps.currentExtent;
  if (extent.width == kAnyExtent) {
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    extent.width = std::clamp<uint32_t>(static_cast<uint32_t>(rc.right - rc.left), caps.minImageExtent.width, caps.maxImageExtent.width);
    extent.height = std::clamp<uint32_t>(static_cast<uint32_t>(rc.bottom - rc.top), caps.minImageExtent.height, caps.maxImageExtent.height);
  }
  if (extent.width == 0 || extent.height == 0) return make(Status::Minimized, VK_SUCCESS, "createSwapchain", "zero-sized surface");

  uint32_t n = 0;
  vr = vkGetPhysicalDeviceSurfaceFormatsKHR(physical_, surface_, &n, nullptr);
  if (vr != VK_SUCCESS || n == 0) return fatalVk(vr == VK_SUCCESS ? VK_ERROR_FORMAT_NOT_SUPPORTED : vr, "vkGetPhysicalDeviceSurfaceFormatsKHR");
  std::vector<VkSurfaceFormatKHR> formats(n);
  vr = vkGetPhysicalDeviceSurfaceFormatsKHR(physical_, surface_, &n, formats.data());
  if (vr != VK_SUCCESS && vr != VK_INCOMPLETE) return fatalVk(vr, "vkGetPhysicalDeviceSurfaceFormatsKHR(2)");
  VkSurfaceFormatKHR chosen = formats[0];
  for (const VkSurfaceFormatKHR &f : formats)
    if (f.format == VK_FORMAT_B8G8R8A8_UNORM && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) { chosen = f; break; }

  n = 0;
  vr = vkGetPhysicalDeviceSurfacePresentModesKHR(physical_, surface_, &n, nullptr);
  if (vr != VK_SUCCESS) return fatalVk(vr, "vkGetPhysicalDeviceSurfacePresentModesKHR");
  std::vector<VkPresentModeKHR> modes(n);
  vr = vkGetPhysicalDeviceSurfacePresentModesKHR(physical_, surface_, &n, modes.data());
  if (vr != VK_SUCCESS && vr != VK_INCOMPLETE) return fatalVk(vr, "vkGetPhysicalDeviceSurfacePresentModesKHR(2)");
  VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;  // always available
  if (std::find(modes.begin(), modes.end(), wantedMode_) != modes.end()) mode = wantedMode_;
  else say(std::string("vkwsi: present mode ") + string_VkPresentModeKHR(wantedMode_) + " unsupported, using FIFO");

  uint32_t images = std::max(minImages_, caps.minImageCount);
  if (caps.maxImageCount) images = std::min(images, caps.maxImageCount);

  VkCompositeAlphaFlagBitsKHR alpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
  if (!(caps.supportedCompositeAlpha & alpha)) {
    for (VkCompositeAlphaFlagBitsKHR c : {VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR, VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR, VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR})
      if (caps.supportedCompositeAlpha & c) { alpha = c; break; }
  }

  // A second recreation soon after the first: reclaim older retired swapchains first so at
  // most one retired chain is ever parented to the new one.
  if (!retired_.empty()) collectRetired(true);

  VkSwapchainCreateInfoKHR sci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
  sci.surface = surface_;
  sci.minImageCount = images;
  sci.imageFormat = chosen.format;
  sci.imageColorSpace = chosen.colorSpace;
  sci.imageExtent = extent;
  sci.imageArrayLayers = 1;
  sci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
  if (readback_) {
    if (!(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT))
      return fatal(Status::Error, VK_ERROR_FORMAT_NOT_SUPPORTED, "create:usage", "swapchain readback unsupported");
    sci.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
  }
  sci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
  sci.preTransform = caps.currentTransform;
  sci.compositeAlpha = alpha;
  sci.presentMode = mode;
  sci.clipped = VK_TRUE;
  sci.oldSwapchain = cur_.handle;

  SwapchainRes next;
  vr = vkCreateSwapchainKHR(device_, &sci, nullptr, &next.handle);
  if (vr != VK_SUCCESS) return fatalVk(vr, "vkCreateSwapchainKHR");  // old chain untouched on failure

  // Success: the old swapchain is now retired regardless of what follows.
  if (cur_.handle) {
    cur_.presentsSinceRetire = 0;
    retired_.push_back(std::move(cur_));
    cur_ = {};
  }
  ++stats_.swapchainsCreated;
  next.extent = extent;
  next.format = chosen.format;
  mode_ = mode;

  auto adopt = [&](Result r) {
    // Failure while building the new chain's views/semaphores: keep the partial object so
    // destroy() reclaims it.
    cur_ = std::move(next);
    return r;
  };
  n = 0;
  vr = vkGetSwapchainImagesKHR(device_, next.handle, &n, nullptr);
  if (vr != VK_SUCCESS) return adopt(fatalVk(vr, "vkGetSwapchainImagesKHR"));
  next.images.resize(n);
  vr = vkGetSwapchainImagesKHR(device_, next.handle, &n, next.images.data());
  if (vr != VK_SUCCESS) return adopt(fatalVk(vr, "vkGetSwapchainImagesKHR(2)"));
  for (VkImage img : next.images) {
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = img;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = chosen.format;
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkImageView v = VK_NULL_HANDLE;
    vr = vkCreateImageView(device_, &vi, nullptr, &v);
    if (vr != VK_SUCCESS) return adopt(fatalVk(vr, "vkCreateImageView"));
    next.views.push_back(v);
    VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    VkSemaphore s = VK_NULL_HANDLE;
    vr = vkCreateSemaphore(device_, &si, nullptr, &s);
    if (vr != VK_SUCCESS) return adopt(fatalVk(vr, "vkCreateSemaphore(renderDone)"));
    next.renderDone.push_back(s);
  }
  cur_ = std::move(next);
  needsRecreate_ = false;
  say("vkwsi: swapchain " + std::to_string(extent.width) + "x" + std::to_string(extent.height) + " " +
      string_VkFormat(chosen.format) + " " + string_VkPresentModeKHR(mode) + " images=" +
      std::to_string(cur_.images.size()) + " retired=" + std::to_string(retired_.size()));
  return {};
}

void Presenter::collectRetired(bool force) {
  if (retired_.empty()) return;
  bool due = force;
  for (const SwapchainRes &r : retired_) due = due || r.presentsSinceRetire > frames_;
  if (!due) return;
  // A swapchain cannot be proven idle from the host without VK_EXT_swapchain_maintenance1,
  // so we drain the presenting queue first (documented limitation).
  {
    auto lk = lockQueue();
    const VkResult vr = vkQueueWaitIdle(queue_);
    if (vr != VK_SUCCESS) {
      say(std::string("vkwsi: vkQueueWaitIdle during retirement: ") + string_VkResult(vr));
      if (!failed_) fatalVk(vr, "vkQueueWaitIdle(retire)");
      return;
    }
  }
  std::vector<SwapchainRes> keep;
  for (SwapchainRes &r : retired_) {
    if (force || r.presentsSinceRetire > frames_) {
      say("vkwsi: retired swapchain destroyed after " + std::to_string(r.presentsSinceRetire) + " presents");
      destroyResources(r);
    } else {
      keep.push_back(std::move(r));
    }
  }
  retired_ = std::move(keep);
}

// ---------------------------------------------------------------- frame loop
Result Presenter::beginFrame(Frame &out, const VkExtent2D *expected) {
  if (!device_) return make(Status::Error, VK_SUCCESS, "beginFrame", "presenter not created");
  if (failed_) return failure_;
  if (frameOpen_) return fatal(Status::Error, VK_SUCCESS, "beginFrame", "previous frame not ended");
  if (!IsWindow(hwnd_)) return fatal(Status::WindowLost, VK_SUCCESS, "beginFrame:window", "HWND destroyed");
  if (IsIconic(hwnd_)) {
    needsRecreate_ = true; // Restore with a fresh swapchain even at the same extent.
    ++stats_.minimizedSkips;
    return make(Status::Minimized, VK_SUCCESS, "beginFrame", "window is iconic");
  }

  VkSurfaceCapabilitiesKHR caps{};
  VkResult vr = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical_, surface_, &caps);
  if (vr != VK_SUCCESS) return fatalVk(vr, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
  if (caps.currentExtent.width == 0 || caps.currentExtent.height == 0) {
    needsRecreate_ = true; // Restore with a fresh swapchain even at the same extent.
    ++stats_.minimizedSkips;
    return make(Status::Minimized, VK_SUCCESS, "beginFrame", "zero-sized surface");
  }
  if (!cur_.handle) needsRecreate_ = true;
  else if (caps.currentExtent.width != kAnyExtent &&
           (caps.currentExtent.width != cur_.extent.width || caps.currentExtent.height != cur_.extent.height)) {
    if (!needsRecreate_) ++stats_.extentRecreate;
    needsRecreate_ = true;
  }
  if (needsRecreate_) {
    const Result r = createSwapchain();
    if (r.status != Status::Ok) return r;
  }

  const auto otherSize = [&] {
    return expected && (cur_.extent.width != expected->width || cur_.extent.height != expected->height);
  };
  if (otherSize()) return make(Status::ExtentChanged, VK_SUCCESS, "beginFrame", "swapchain size");

  Slot &slot = slots_[serial_ % frames_];
  vr = vkWaitForFences(device_, 1, &slot.fence, VK_TRUE, timeoutNs_);
  if (vr == VK_TIMEOUT) {
    ++stats_.notReady;
    return make(Status::NotReady, vr, "vkWaitForFences", "timeout");
  }
  if (vr != VK_SUCCESS) return fatalVk(vr, "vkWaitForFences");

  uint32_t index = 0;
  for (int attempt = 0;; ++attempt) {
    ++stats_.acquireCalls;
    if (injectAcquire_) {
      injectAcquire_ = false;
      ++stats_.injectedAcquireOutOfDate;
      vr = VK_ERROR_OUT_OF_DATE_KHR;
    } else {
      vr = vkAcquireNextImageKHR(device_, cur_.handle, timeoutNs_, slot.acquire, VK_NULL_HANDLE, &index);
    }
    if (vr == VK_SUCCESS) break;
    if (vr == VK_SUBOPTIMAL_KHR) {  // image acquired and semaphore signaled: render, then recreate
      ++stats_.acquireSuboptimal;
      needsRecreate_ = true;
      break;
    }
    if (vr == VK_ERROR_OUT_OF_DATE_KHR) {
      ++stats_.acquireOutOfDate;
      if (attempt >= 2) return fatal(Status::Error, vr, "vkAcquireNextImageKHR", "still out of date after recreation");
      const Result r = createSwapchain();
      if (r.status != Status::Ok) return r;  // Minimized is fine: caller retries next frame
      if (otherSize()) return make(Status::ExtentChanged, VK_SUCCESS, "beginFrame", "swapchain size");
      continue;
    }
    if (vr == VK_TIMEOUT || vr == VK_NOT_READY) {
      ++stats_.notReady;
      return make(Status::NotReady, vr, "vkAcquireNextImageKHR", string_VkResult(vr));
    }
    return fatalVk(vr, "vkAcquireNextImageKHR");
  }

  vr = vkResetFences(device_, 1, &slot.fence);
  if (vr != VK_SUCCESS) return fatalVk(vr, "vkResetFences");
  vr = vkResetCommandBuffer(slot.cmd, 0);
  if (vr != VK_SUCCESS) return fatalVk(vr, "vkResetCommandBuffer");
  VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vr = vkBeginCommandBuffer(slot.cmd, &bi);
  if (vr != VK_SUCCESS) return fatalVk(vr, "vkBeginCommandBuffer");
  barrier(slot.cmd, cur_.images[index], VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
          VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, 0,
          VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);

  out.cmd = slot.cmd;
  out.image = cur_.images[index];
  out.view = cur_.views[index];
  out.extent = cur_.extent;
  out.format = cur_.format;
  out.imageIndex = index;
  out.slot = static_cast<uint32_t>(serial_ % frames_);
  out.serial = serial_;
  frameOpen_ = true;
  ++stats_.framesBegun;
  return {};
}

Result Presenter::endFrame(const Frame &f) {
  if (!device_) return make(Status::Error, VK_SUCCESS, "endFrame", "presenter not created");
  if (failed_) return failure_;
  if (!frameOpen_ || f.serial != serial_) return fatal(Status::Error, VK_SUCCESS, "endFrame", "no matching open frame");
  frameOpen_ = false;
  Slot &slot = slots_[f.slot];

  barrier(f.cmd, f.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
          VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, 0, 0);
  VkResult vr = vkEndCommandBuffer(f.cmd);
  if (vr != VK_SUCCESS) return fatalVk(vr, "vkEndCommandBuffer");

  VkSemaphoreSubmitInfo wait{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
  wait.semaphore = slot.acquire;
  wait.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
  VkSemaphoreSubmitInfo signal{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
  signal.semaphore = cur_.renderDone[f.imageIndex];
  signal.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
  VkCommandBufferSubmitInfo cb{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
  cb.commandBuffer = f.cmd;
  VkSubmitInfo2 si{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
  si.waitSemaphoreInfoCount = 1;
  si.pWaitSemaphoreInfos = &wait;
  si.commandBufferInfoCount = 1;
  si.pCommandBufferInfos = &cb;
  si.signalSemaphoreInfoCount = 1;
  si.pSignalSemaphoreInfos = &signal;
  {
    auto lk = lockQueue();
    vr = vkQueueSubmit2(queue_, 1, &si, slot.fence);
  }
  if (vr != VK_SUCCESS) return fatalVk(vr, "vkQueueSubmit2");
  ++serial_;  // the slot is now owned by the GPU until its fence signals

  if (injectPresent_) {
    // Reported as out of date without calling the driver; the acquired image is never
    // presented and is reclaimed together with its swapchain.
    injectPresent_ = false;
    ++stats_.injectedPresentOutOfDate;
    ++stats_.presentOutOfDate;
    needsRecreate_ = true;
    return make(Status::OutOfDate, VK_ERROR_OUT_OF_DATE_KHR, "vkQueuePresentKHR", "injected");
  }

  VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
  pi.waitSemaphoreCount = 1;
  pi.pWaitSemaphores = &cur_.renderDone[f.imageIndex];
  pi.swapchainCount = 1;
  pi.pSwapchains = &cur_.handle;
  pi.pImageIndices = &f.imageIndex;
  {
    auto lk = lockQueue();
    vr = vkQueuePresentKHR(queue_, &pi);
  }
  if (vr == VK_ERROR_OUT_OF_DATE_KHR) {
    ++stats_.presentOutOfDate;
    needsRecreate_ = true;
    return make(Status::OutOfDate, vr, "vkQueuePresentKHR", string_VkResult(vr));
  }
  if (vr != VK_SUCCESS && vr != VK_SUBOPTIMAL_KHR) return fatalVk(vr, "vkQueuePresentKHR");

  ++stats_.framesPresented;
  for (SwapchainRes &r : retired_) ++r.presentsSinceRetire;
  collectRetired(false);
  if (failed_) return failure_;
  if (vr == VK_SUBOPTIMAL_KHR) {
    ++stats_.presentSuboptimal;
    needsRecreate_ = true;
    return {Status::Suboptimal, vr, "vkQueuePresentKHR"};
  }
  return {};
}

}  // namespace vkwsi
