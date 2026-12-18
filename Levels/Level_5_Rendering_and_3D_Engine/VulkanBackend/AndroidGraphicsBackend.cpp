#define VK_USE_PLATFORM_ANDROID_KHR
#include <GPlatform/Renderer/Android/AndroidGraphicsBackend.hpp>
#include <android/native_window.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <sstream>
#include <utility>
#include <vector>
#include <cstring>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <vulkan/vulkan.h>
#include <vulkan/vulkan_android.h>

namespace GPlatform::Renderer::Android {
struct AndroidGraphicsBackend::Impl {
 GraphicsApi api{GraphicsApi::None};
 GraphicsCapabilities caps{};
 std::string error;
 ANativeWindow* window{nullptr};
 EGLDisplay display{EGL_NO_DISPLAY}; EGLSurface eglSurface{EGL_NO_SURFACE}; EGLContext eglContext{EGL_NO_CONTEXT};
 VkInstance instance{VK_NULL_HANDLE}; VkSurfaceKHR surface{VK_NULL_HANDLE};
 VkPhysicalDevice physical{VK_NULL_HANDLE}; VkDevice device{VK_NULL_HANDLE};
 VkQueue queue{VK_NULL_HANDLE}; std::uint32_t queueFamily{0};
 VkSwapchainKHR swapchain{VK_NULL_HANDLE}; VkFormat format{VK_FORMAT_UNDEFINED};
 VkExtent2D extent{}; std::vector<VkImage> images; std::vector<VkImageLayout> layouts;
 VkCommandPool commandPool{VK_NULL_HANDLE}; VkCommandBuffer command{VK_NULL_HANDLE};
 VkSemaphore acquired{VK_NULL_HANDLE}; std::vector<VkSemaphore> presented; VkFence fence{VK_NULL_HANDLE};
 PFN_vkCmdBeginDebugUtilsLabelEXT beginDebugLabel{nullptr};
 PFN_vkCmdEndDebugUtilsLabelEXT endDebugLabel{nullptr};

 void SetError(const char* stage, VkResult result) {
  std::ostringstream s; s<<stage<<" failed (VkResult "<<static_cast<int>(result)<<")"; error=s.str();
 }
 void DestroyVulkan() noexcept {
  if(device) vkDeviceWaitIdle(device);
  if(device && fence) vkDestroyFence(device,fence,nullptr);
  if(device && acquired) vkDestroySemaphore(device,acquired,nullptr);
  if(device) for(auto semaphore:presented) if(semaphore) vkDestroySemaphore(device,semaphore,nullptr);
  if(device && commandPool) vkDestroyCommandPool(device,commandPool,nullptr);
  if(device && swapchain) vkDestroySwapchainKHR(device,swapchain,nullptr);
  if(device) vkDestroyDevice(device,nullptr);
  if(instance && surface) vkDestroySurfaceKHR(instance,surface,nullptr);
  if(instance) vkDestroyInstance(instance,nullptr);
  instance=VK_NULL_HANDLE;surface=VK_NULL_HANDLE;physical=VK_NULL_HANDLE;device=VK_NULL_HANDLE;
  queue=VK_NULL_HANDLE;swapchain=VK_NULL_HANDLE;commandPool=VK_NULL_HANDLE;command=VK_NULL_HANDLE;
  acquired=VK_NULL_HANDLE;presented.clear();fence=VK_NULL_HANDLE;images.clear();layouts.clear();
  beginDebugLabel=nullptr;endDebugLabel=nullptr;
 }
 bool CreateVulkan(ANativeWindow* native) noexcept {
  error.clear();
  bool debugUtilsAvailable=false;
#if defined(GPLATFORM_GPU_PROFILING)
  std::uint32_t instanceExtensionCount=0;
  if(vkEnumerateInstanceExtensionProperties(nullptr,&instanceExtensionCount,nullptr)!=VK_SUCCESS){error="Could not enumerate Vulkan instance extensions.";return false;}
  std::vector<VkExtensionProperties> instanceExtensions(instanceExtensionCount);
  if(instanceExtensionCount&&vkEnumerateInstanceExtensionProperties(nullptr,&instanceExtensionCount,instanceExtensions.data())!=VK_SUCCESS){error="Could not read Vulkan instance extensions.";return false;}
  debugUtilsAvailable=std::any_of(instanceExtensions.begin(),instanceExtensions.end(),[](const auto& e){return std::strcmp(e.extensionName,VK_EXT_DEBUG_UTILS_EXTENSION_NAME)==0;});
#endif
  std::vector<const char*> extensions{VK_KHR_SURFACE_EXTENSION_NAME,VK_KHR_ANDROID_SURFACE_EXTENSION_NAME};
  if(debugUtilsAvailable)extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
  VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};app.pApplicationName="GPlatform";app.apiVersion=VK_API_VERSION_1_0;
  VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};ici.pApplicationInfo=&app;ici.enabledExtensionCount=static_cast<std::uint32_t>(extensions.size());ici.ppEnabledExtensionNames=extensions.data();
  VkResult vr=vkCreateInstance(&ici,nullptr,&instance);if(vr!=VK_SUCCESS){SetError("vkCreateInstance",vr);return false;}
  VkAndroidSurfaceCreateInfoKHR sci{VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR};sci.window=native;
  vr=vkCreateAndroidSurfaceKHR(instance,&sci,nullptr,&surface);if(vr!=VK_SUCCESS){SetError("vkCreateAndroidSurfaceKHR",vr);return false;}
  std::uint32_t count=0;vr=vkEnumeratePhysicalDevices(instance,&count,nullptr);
  if(vr!=VK_SUCCESS||count==0){error="No Vulkan physical device is available.";return false;}
  std::vector<VkPhysicalDevice> devices(count);vr=vkEnumeratePhysicalDevices(instance,&count,devices.data());
  if(vr!=VK_SUCCESS){SetError("vkEnumeratePhysicalDevices",vr);return false;}
  for(auto candidate:devices){
   std::uint32_t qcount=0;vkGetPhysicalDeviceQueueFamilyProperties(candidate,&qcount,nullptr);
   std::vector<VkQueueFamilyProperties> queues(qcount);vkGetPhysicalDeviceQueueFamilyProperties(candidate,&qcount,queues.data());
   for(std::uint32_t q=0;q<qcount;++q){VkBool32 supported=VK_FALSE;
    if(queues[q].queueCount&&(queues[q].queueFlags&VK_QUEUE_GRAPHICS_BIT)&&vkGetPhysicalDeviceSurfaceSupportKHR(candidate,q,surface,&supported)==VK_SUCCESS&&supported){physical=candidate;queueFamily=q;break;}}
   if(physical)break;
  }
  if(!physical){error="No Vulkan queue family supports Android surface presentation.";return false;}
  std::uint32_t extCount=0;vkEnumerateDeviceExtensionProperties(physical,nullptr,&extCount,nullptr);
  std::vector<VkExtensionProperties> ext(extCount);vkEnumerateDeviceExtensionProperties(physical,nullptr,&extCount,ext.data());
  if(std::none_of(ext.begin(),ext.end(),[](const auto& e){return std::strcmp(e.extensionName,VK_KHR_SWAPCHAIN_EXTENSION_NAME)==0;})){error="VK_KHR_swapchain is unavailable.";return false;}
  const float priority=1.0f;VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};qci.queueFamilyIndex=queueFamily;qci.queueCount=1;qci.pQueuePriorities=&priority;
  const char* deviceExt=VK_KHR_SWAPCHAIN_EXTENSION_NAME;VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};dci.queueCreateInfoCount=1;dci.pQueueCreateInfos=&qci;dci.enabledExtensionCount=1;dci.ppEnabledExtensionNames=&deviceExt;
  vr=vkCreateDevice(physical,&dci,nullptr,&device);if(vr!=VK_SUCCESS){SetError("vkCreateDevice",vr);return false;}vkGetDeviceQueue(device,queueFamily,0,&queue);
#if defined(GPLATFORM_GPU_PROFILING)
  if(debugUtilsAvailable){beginDebugLabel=reinterpret_cast<PFN_vkCmdBeginDebugUtilsLabelEXT>(vkGetDeviceProcAddr(device,"vkCmdBeginDebugUtilsLabelEXT"));endDebugLabel=reinterpret_cast<PFN_vkCmdEndDebugUtilsLabelEXT>(vkGetDeviceProcAddr(device,"vkCmdEndDebugUtilsLabelEXT"));}
#endif
  VkSurfaceCapabilitiesKHR sc{};vr=vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical,surface,&sc);if(vr!=VK_SUCCESS){SetError("surface capabilities",vr);return false;}
  if(!(sc.supportedUsageFlags&VK_IMAGE_USAGE_TRANSFER_DST_BIT)){error="Vulkan surface images do not support transfer-destination clear.";return false;}
  std::uint32_t fc=0;vkGetPhysicalDeviceSurfaceFormatsKHR(physical,surface,&fc,nullptr);if(!fc){error="No Vulkan surface formats.";return false;}
  std::vector<VkSurfaceFormatKHR> formats(fc);vkGetPhysicalDeviceSurfaceFormatsKHR(physical,surface,&fc,formats.data());
  auto chosen=formats.front();
  if(chosen.format==VK_FORMAT_UNDEFINED) chosen.format=VK_FORMAT_R8G8B8A8_UNORM;
  for(const auto& f:formats) if(f.format==VK_FORMAT_R8G8B8A8_UNORM||f.format==VK_FORMAT_B8G8R8A8_UNORM){chosen=f;break;}
  format=chosen.format;
  if(sc.currentExtent.width!=UINT32_MAX)extent=sc.currentExtent;else{extent.width=static_cast<std::uint32_t>(std::max(1,ANativeWindow_getWidth(native)));extent.height=static_cast<std::uint32_t>(std::max(1,ANativeWindow_getHeight(native)));extent.width=std::clamp(extent.width,sc.minImageExtent.width,sc.maxImageExtent.width);extent.height=std::clamp(extent.height,sc.minImageExtent.height,sc.maxImageExtent.height);}
  std::uint32_t imageCount=sc.minImageCount+1;if(sc.maxImageCount&&imageCount>sc.maxImageCount)imageCount=sc.maxImageCount;
  VkSwapchainCreateInfoKHR sw{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};sw.surface=surface;sw.minImageCount=imageCount;sw.imageFormat=format;sw.imageColorSpace=chosen.colorSpace;sw.imageExtent=extent;sw.imageArrayLayers=1;sw.imageUsage=VK_IMAGE_USAGE_TRANSFER_DST_BIT;sw.imageSharingMode=VK_SHARING_MODE_EXCLUSIVE;sw.preTransform=sc.currentTransform;sw.compositeAlpha=(sc.supportedCompositeAlpha&VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)?VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR:
   (sc.supportedCompositeAlpha&VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR)?VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR:
   (sc.supportedCompositeAlpha&VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR)?VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR:
   VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
  if(!(sc.supportedCompositeAlpha&sw.compositeAlpha)){error="No supported Vulkan composite-alpha mode.";return false;}sw.presentMode=VK_PRESENT_MODE_FIFO_KHR;sw.clipped=VK_TRUE;
  vr=vkCreateSwapchainKHR(device,&sw,nullptr,&swapchain);if(vr!=VK_SUCCESS){SetError("vkCreateSwapchainKHR",vr);return false;}
  vr=vkGetSwapchainImagesKHR(device,swapchain,&imageCount,nullptr);if(vr!=VK_SUCCESS||imageCount==0){SetError("vkGetSwapchainImagesKHR(count)",vr);return false;}images.resize(imageCount);vr=vkGetSwapchainImagesKHR(device,swapchain,&imageCount,images.data());if(vr!=VK_SUCCESS){SetError("vkGetSwapchainImagesKHR(data)",vr);return false;}layouts.assign(imageCount,VK_IMAGE_LAYOUT_UNDEFINED);
  VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};pci.queueFamilyIndex=queueFamily;pci.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  vr=vkCreateCommandPool(device,&pci,nullptr,&commandPool);if(vr!=VK_SUCCESS){SetError("vkCreateCommandPool",vr);return false;}
  VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};cai.commandPool=commandPool;cai.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;cai.commandBufferCount=1;
  vr=vkAllocateCommandBuffers(device,&cai,&command);if(vr!=VK_SUCCESS){SetError("vkAllocateCommandBuffers",vr);return false;}
  VkSemaphoreCreateInfo sem{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
  if(vkCreateSemaphore(device,&sem,nullptr,&acquired)!=VK_SUCCESS){error="Could not create Vulkan acquire semaphore.";return false;}
  presented.resize(images.size(),VK_NULL_HANDLE);
  for(auto& semaphore:presented) if(vkCreateSemaphore(device,&sem,nullptr,&semaphore)!=VK_SUCCESS){error="Could not create per-image Vulkan present semaphore.";return false;}
  VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};fi.flags=VK_FENCE_CREATE_SIGNALED_BIT;vr=vkCreateFence(device,&fi,nullptr,&fence);if(vr!=VK_SUCCESS){SetError("vkCreateFence",vr);return false;}
  caps={GraphicsApi::Vulkan,1,0,true,true};return true;
 }
 bool CreateGles(ANativeWindow* native) noexcept {
  error.clear();display=eglGetDisplay(EGL_DEFAULT_DISPLAY);if(display==EGL_NO_DISPLAY){error="eglGetDisplay failed.";return false;}
  EGLint major=0,minor=0;if(!eglInitialize(display,&major,&minor)){error="eglInitialize failed.";return false;}
  const EGLint attrs[]={EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT,EGL_SURFACE_TYPE,EGL_WINDOW_BIT,EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_NONE};
  EGLConfig config{};EGLint n=0;if(!eglChooseConfig(display,attrs,&config,1,&n)||n==0){error="No EGL OpenGL ES 3 window config.";return false;}
  const EGLint ctxAttrs[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};eglBindAPI(EGL_OPENGL_ES_API);eglContext=eglCreateContext(display,config,EGL_NO_CONTEXT,ctxAttrs);
  if(eglContext==EGL_NO_CONTEXT){error="eglCreateContext GLES3 failed.";return false;}
  eglSurface=eglCreateWindowSurface(display,config,native,nullptr);if(eglSurface==EGL_NO_SURFACE){error="eglCreateWindowSurface failed.";return false;}
  if(!eglMakeCurrent(display,eglSurface,eglSurface,eglContext)){error="eglMakeCurrent failed.";return false;}
  const auto* version=reinterpret_cast<const char*>(glGetString(GL_VERSION));if(!version){error="GLES context has no GL_VERSION.";return false;}
  caps={GraphicsApi::OpenGLES,3,0,true,true};return true;
 }
 void DestroyGles() noexcept {
  if(display!=EGL_NO_DISPLAY){eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);if(eglSurface!=EGL_NO_SURFACE)eglDestroySurface(display,eglSurface);if(eglContext!=EGL_NO_CONTEXT)eglDestroyContext(display,eglContext);eglTerminate(display);}
  display=EGL_NO_DISPLAY;eglSurface=EGL_NO_SURFACE;eglContext=EGL_NO_CONTEXT;
 }
};
AndroidGraphicsBackend::AndroidGraphicsBackend() noexcept:m_impl(std::make_unique<Impl>()){}
AndroidGraphicsBackend::~AndroidGraphicsBackend(){Shutdown();}
bool AndroidGraphicsBackend::Initialize(ANativeWindow* w,bool preferVulkan) noexcept {
 Shutdown();if(!w){m_impl->error="ANativeWindow is null.";return false;}ANativeWindow_acquire(w);m_impl->window=w;
 if(preferVulkan&&m_impl->CreateVulkan(w)){m_impl->api=GraphicsApi::Vulkan;return true;}
 const auto vkError=m_impl->error;m_impl->DestroyVulkan();
 if(m_impl->CreateGles(w)){m_impl->api=GraphicsApi::OpenGLES;if(!vkError.empty())m_impl->error="Vulkan unavailable: "+vkError+"; using capability-checked GLES3 fallback.";return true;}
 const auto glError=m_impl->error;m_impl->DestroyGles();m_impl->api=GraphicsApi::None;m_impl->error="Vulkan: "+vkError+"; GLES: "+glError;ANativeWindow_release(m_impl->window);m_impl->window=nullptr;return false;
}
bool AndroidGraphicsBackend::Resize(ANativeWindow* w) noexcept {
 if(!w)return false;if(m_impl->window!=w){if(m_impl->window)ANativeWindow_release(m_impl->window);ANativeWindow_acquire(w);m_impl->window=w;}
 const bool prefer=m_impl->api==GraphicsApi::Vulkan;return Initialize(w,prefer);
}
bool AndroidGraphicsBackend::PresentClear(float r,float g,float b,float a) noexcept {
 if(m_impl->api==GraphicsApi::OpenGLES){if(!eglMakeCurrent(m_impl->display,m_impl->eglSurface,m_impl->eglSurface,m_impl->eglContext)){m_impl->error="eglMakeCurrent lost the surface.";return false;}glViewport(0,0,ANativeWindow_getWidth(m_impl->window),ANativeWindow_getHeight(m_impl->window));glClearColor(r,g,b,a);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);if(!eglSwapBuffers(m_impl->display,m_impl->eglSurface)){m_impl->error="eglSwapBuffers failed; surface recreation is required.";return false;}return true;}
 if(m_impl->api!=GraphicsApi::Vulkan)return false;
 auto& x=*m_impl;VkResult vr=vkWaitForFences(x.device,1,&x.fence,VK_TRUE,UINT64_MAX);if(vr!=VK_SUCCESS){x.SetError("vkWaitForFences",vr);x.api=GraphicsApi::None;return false;}
 std::uint32_t index=0;vr=vkAcquireNextImageKHR(x.device,x.swapchain,UINT64_MAX,x.acquired,VK_NULL_HANDLE,&index);if(vr==VK_ERROR_OUT_OF_DATE_KHR||vr==VK_SUBOPTIMAL_KHR){x.error="Vulkan swapchain recreation required.";return false;}if(vr!=VK_SUCCESS){x.SetError("vkAcquireNextImageKHR",vr);x.api=GraphicsApi::None;return false;}
 vr=vkResetCommandBuffer(x.command,0);if(vr!=VK_SUCCESS){x.SetError("vkResetCommandBuffer",vr);x.api=GraphicsApi::None;return false;}VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};bi.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;vr=vkBeginCommandBuffer(x.command,&bi);if(vr!=VK_SUCCESS){x.SetError("vkBeginCommandBuffer",vr);x.api=GraphicsApi::None;return false;}
 VkImageMemoryBarrier toDst{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};toDst.oldLayout=x.layouts[index];toDst.newLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;toDst.srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;toDst.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;toDst.image=x.images[index];toDst.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};toDst.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
 vkCmdPipelineBarrier(x.command,x.layouts[index]==VK_IMAGE_LAYOUT_UNDEFINED?VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT:VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,1,&toDst);
#if defined(GPLATFORM_GPU_PROFILING)
 VkDebugUtilsLabelEXT frameLabel{VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT};frameLabel.pLabelName="Frame/Begin";if(x.beginDebugLabel&&x.endDebugLabel)x.beginDebugLabel(x.command,&frameLabel);
 VkDebugUtilsLabelEXT clearLabel{VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT};clearLabel.pLabelName="Present/Clear";if(x.beginDebugLabel&&x.endDebugLabel)x.beginDebugLabel(x.command,&clearLabel);
#endif
 VkClearColorValue color{{r,g,b,a}};VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};vkCmdClearColorImage(x.command,x.images[index],VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,&color,1,&range);
#if defined(GPLATFORM_GPU_PROFILING)
 if(x.beginDebugLabel&&x.endDebugLabel)x.endDebugLabel(x.command);
 VkDebugUtilsLabelEXT presentLabel{VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT};presentLabel.pLabelName="Present";if(x.beginDebugLabel&&x.endDebugLabel)x.beginDebugLabel(x.command,&presentLabel);
#endif
 VkImageMemoryBarrier toPresent{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};toPresent.oldLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;toPresent.newLayout=VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;toPresent.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;toPresent.dstAccessMask=0;toPresent.srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;toPresent.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;toPresent.image=x.images[index];toPresent.subresourceRange=range;
#if defined(GPLATFORM_GPU_PROFILING)
 if(x.beginDebugLabel&&x.endDebugLabel){x.endDebugLabel(x.command);x.endDebugLabel(x.command);}
#endif
 vkCmdPipelineBarrier(x.command,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,0,0,nullptr,0,nullptr,1,&toPresent);vr=vkEndCommandBuffer(x.command);if(vr!=VK_SUCCESS){x.SetError("vkEndCommandBuffer",vr);x.api=GraphicsApi::None;return false;}
 vr=vkResetFences(x.device,1,&x.fence);if(vr!=VK_SUCCESS){x.SetError("vkResetFences",vr);x.api=GraphicsApi::None;return false;}const VkPipelineStageFlags waitStage=VK_PIPELINE_STAGE_TRANSFER_BIT;VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};si.waitSemaphoreCount=1;si.pWaitSemaphores=&x.acquired;si.pWaitDstStageMask=&waitStage;si.commandBufferCount=1;si.pCommandBuffers=&x.command;si.signalSemaphoreCount=1;si.pSignalSemaphores=&x.presented[index];vr=vkQueueSubmit(x.queue,1,&si,x.fence);if(vr!=VK_SUCCESS){x.SetError("vkQueueSubmit",vr);x.api=GraphicsApi::None;return false;}
 VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};pi.waitSemaphoreCount=1;pi.pWaitSemaphores=&x.presented[index];pi.swapchainCount=1;pi.pSwapchains=&x.swapchain;pi.pImageIndices=&index;vr=vkQueuePresentKHR(x.queue,&pi);x.layouts[index]=VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;if(vr==VK_ERROR_OUT_OF_DATE_KHR||vr==VK_SUBOPTIMAL_KHR){x.error="Vulkan swapchain recreation required.";return false;}if(vr!=VK_SUCCESS){x.SetError("vkQueuePresentKHR",vr);x.api=GraphicsApi::None;return false;}return true;
}
void AndroidGraphicsBackend::Shutdown() noexcept {if(!m_impl)return;m_impl->DestroyVulkan();m_impl->DestroyGles();if(m_impl->window){ANativeWindow_release(m_impl->window);m_impl->window=nullptr;}m_impl->api=GraphicsApi::None;m_impl->caps={};}
GraphicsApi AndroidGraphicsBackend::Api()const noexcept{return m_impl->api;}
GraphicsCapabilities AndroidGraphicsBackend::Capabilities()const noexcept{return m_impl->caps;}
const std::string& AndroidGraphicsBackend::LastError()const noexcept{return m_impl->error;}
}
