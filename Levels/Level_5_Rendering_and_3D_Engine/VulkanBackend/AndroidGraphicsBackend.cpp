#define VK_USE_PLATFORM_ANDROID_KHR
#include <GPlatform/Renderer/Android/AndroidGraphicsBackend.hpp>
#include "Resources/VulkanMeshResources.hpp"
#include <android/native_window.h>
#include <algorithm>
#include <cmath>
#include <sstream>
#include <utility>
#include <vector>
#include <cstring>
#include <array>
#include <atomic>
#include <cstdio>
#include <limits>
#include <mutex>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <vulkan/vulkan.h>
#include <vulkan/vulkan_android.h>
#if defined(GPLATFORM_GPU_PROFILING)
#include <android/trace.h>
#endif

namespace {
class ScopedAndroidTraceSection final {
public:
 explicit ScopedAndroidTraceSection(const char* name) noexcept {
#if defined(GPLATFORM_GPU_PROFILING)
  ATrace_beginSection(name);
#else
  (void)name;
#endif
 }
 ~ScopedAndroidTraceSection() noexcept {
#if defined(GPLATFORM_GPU_PROFILING)
  ATrace_endSection();
#endif
 }
 ScopedAndroidTraceSection(const ScopedAndroidTraceSection&) = delete;
 ScopedAndroidTraceSection& operator=(const ScopedAndroidTraceSection&) = delete;
};
} // namespace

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
 VulkanValidationConfig validationConfig{};
 VulkanValidationStatus validationStatus{};
 VkDebugUtilsMessengerEXT debugMessenger{VK_NULL_HANDLE};
 PFN_vkDestroyDebugUtilsMessengerEXT destroyDebugMessenger{nullptr};
 struct DiagnosticMessage { char text[1024]{}; };
 std::array<DiagnosticMessage,64> diagnosticQueue{};
 std::size_t diagnosticHead{0}, diagnosticTail{0}, diagnosticCount{0};
 std::mutex diagnosticMutex;
 std::mutex shaderMutex;
 std::mutex queueMutex;
 std::mutex meshResourceMutex;
 std::unique_ptr<Detail::VulkanMeshResources> meshResources;
 std::vector<std::pair<std::uint64_t,VkShaderModule>> shaderModules;
 std::vector<std::pair<std::uint64_t,GLuint>> glesPrograms;
 std::uint64_t nextShaderModuleHandle{1};
 std::uint64_t nextGlesProgramHandle{1};
 std::atomic<std::uint64_t> validationErrors{0}, validationWarnings{0}, droppedDiagnostics{0};

 static VKAPI_ATTR VkBool32 VKAPI_CALL OnValidationMessage(
  VkDebugUtilsMessageSeverityFlagBitsEXT severity,
  VkDebugUtilsMessageTypeFlagsEXT,
  const VkDebugUtilsMessengerCallbackDataEXT* data, void* userData) noexcept {
  auto* self=static_cast<Impl*>(userData);
  if(!self||!data)return VK_FALSE;
  if(severity&VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)self->validationErrors.fetch_add(1,std::memory_order_relaxed);
  else if(severity&VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT)self->validationWarnings.fetch_add(1,std::memory_order_relaxed);
  if(!self->diagnosticMutex.try_lock()){
   self->droppedDiagnostics.fetch_add(1,std::memory_order_relaxed);return VK_FALSE;
  }
  if(self->diagnosticCount==self->diagnosticQueue.size()){
   self->diagnosticMutex.unlock();
   self->droppedDiagnostics.fetch_add(1,std::memory_order_relaxed);return VK_FALSE;
  }
  auto& slot=self->diagnosticQueue[self->diagnosticTail];
  const char* id=data->pMessageIdName?data->pMessageIdName:"Vulkan";
  const char* message=data->pMessage?data->pMessage:"(no diagnostic text)";
  std::snprintf(slot.text,sizeof(slot.text),"[%s:%d] %s",id,data->messageIdNumber,message);
  self->diagnosticTail=(self->diagnosticTail+1)%self->diagnosticQueue.size();
  ++self->diagnosticCount;
  self->diagnosticMutex.unlock();
  return VK_FALSE;
 }

 static bool EnumerateLayers(std::vector<VkLayerProperties>& output) {
  for(int attempt=0;attempt<3;++attempt){
   std::uint32_t count=0;VkResult result=vkEnumerateInstanceLayerProperties(&count,nullptr);
   if(result!=VK_SUCCESS)return false;
   std::vector<VkLayerProperties> values(count);
   std::uint32_t actual=count;
   result=vkEnumerateInstanceLayerProperties(&actual,values.empty()?nullptr:values.data());
   if(result==VK_SUCCESS){values.resize(actual);output=std::move(values);return true;}
   if(result!=VK_INCOMPLETE)return false;
  }
  return false;
 }
 static bool EnumerateExtensions(const char* layer,std::vector<VkExtensionProperties>& output) {
  for(int attempt=0;attempt<3;++attempt){
   std::uint32_t count=0;VkResult result=vkEnumerateInstanceExtensionProperties(layer,&count,nullptr);
   if(result!=VK_SUCCESS)return false;
   std::vector<VkExtensionProperties> values(count);
   std::uint32_t actual=count;
   result=vkEnumerateInstanceExtensionProperties(layer,&actual,values.empty()?nullptr:values.data());
   if(result==VK_SUCCESS){values.resize(actual);output=std::move(values);return true;}
   if(result!=VK_INCOMPLETE)return false;
  }
  return false;
 }
 static bool HasExtension(const std::vector<VkExtensionProperties>& values,const char* name) {
  return std::any_of(values.begin(),values.end(),[&](const auto& value){return std::strcmp(value.extensionName,name)==0;});
 }

 void SetError(const char* stage, VkResult result) {
  std::ostringstream s; s<<stage<<" failed (VkResult "<<static_cast<int>(result)<<")"; error=s.str();
 }
 void DestroyVulkan() noexcept {
  std::lock_guard<std::mutex> meshLock(meshResourceMutex);
  std::lock_guard<std::mutex> queueLock(queueMutex);
  std::lock_guard<std::mutex> shaderLock(shaderMutex);
  if(device) vkDeviceWaitIdle(device);
  meshResources.reset();
  if(device) for(const auto& item:shaderModules) if(item.second) vkDestroyShaderModule(device,item.second,nullptr);
  shaderModules.clear();
  if(device && fence) vkDestroyFence(device,fence,nullptr);
  if(device && acquired) vkDestroySemaphore(device,acquired,nullptr);
  if(device) for(auto semaphore:presented) if(semaphore) vkDestroySemaphore(device,semaphore,nullptr);
  if(device && commandPool) vkDestroyCommandPool(device,commandPool,nullptr);
  if(device && swapchain) vkDestroySwapchainKHR(device,swapchain,nullptr);
  if(device) vkDestroyDevice(device,nullptr);
  if(instance&&debugMessenger&&destroyDebugMessenger)destroyDebugMessenger(instance,debugMessenger,nullptr);
  if(instance && surface) vkDestroySurfaceKHR(instance,surface,nullptr);
  if(instance) vkDestroyInstance(instance,nullptr);
  instance=VK_NULL_HANDLE;surface=VK_NULL_HANDLE;physical=VK_NULL_HANDLE;device=VK_NULL_HANDLE;
  queue=VK_NULL_HANDLE;swapchain=VK_NULL_HANDLE;commandPool=VK_NULL_HANDLE;command=VK_NULL_HANDLE;
  acquired=VK_NULL_HANDLE;presented.clear();fence=VK_NULL_HANDLE;images.clear();layouts.clear();
  beginDebugLabel=nullptr;endDebugLabel=nullptr;
  debugMessenger=VK_NULL_HANDLE;destroyDebugMessenger=nullptr;
  validationStatus.layerEnabled=false;validationStatus.debugUtilsEnabled=false;
  validationStatus.validationFeaturesEnabled=false;validationStatus.gpuAssistedConfigured=false;
 }
 bool CreateVulkan(ANativeWindow* native) noexcept {
  error.clear();
  validationStatus={};validationStatus.requestedMode=validationConfig.mode;
  validationStatus.gpuAssistedRequested=(validationConfig.mode&VulkanValidationGpuAssisted)!=0;
  validationErrors.store(0,std::memory_order_relaxed);
  validationWarnings.store(0,std::memory_order_relaxed);
  droppedDiagnostics.store(0,std::memory_order_relaxed);
  {
   std::lock_guard<std::mutex> lock(diagnosticMutex);
   diagnosticHead=diagnosticTail=diagnosticCount=0;
  }
  constexpr std::uint32_t knownModes=VulkanValidationCore|VulkanValidationBestPractices|
      VulkanValidationSynchronization|VulkanValidationGpuAssisted;
  if(validationConfig.mode&~knownModes){error="Unknown Vulkan validation mode bits.";return false;}
  std::vector<VkLayerProperties> availableLayers;
  if(validationConfig.mode!=VulkanValidationDisabled){
   if(!EnumerateLayers(availableLayers)){error="vkEnumerateInstanceLayerProperties failed or remained VK_INCOMPLETE.";return false;}
   const bool found=std::any_of(availableLayers.begin(),availableLayers.end(),[](const auto& layer){
    return std::strcmp(layer.layerName,"VK_LAYER_KHRONOS_validation")==0;});
   validationStatus.layerEnumerated=found;
   if(!found&&validationConfig.requireLayer){error="Required VK_LAYER_KHRONOS_validation is unavailable on this Android process.";return false;}
   validationStatus.layerEnabled=found;
  }
  std::vector<const char*> enabledLayers;
  if(validationStatus.layerEnabled)enabledLayers.push_back("VK_LAYER_KHRONOS_validation");
  std::vector<VkExtensionProperties> globalExtensions,layerExtensions;
  if(!EnumerateExtensions(nullptr,globalExtensions)){error="Could not enumerate Vulkan instance extensions.";return false;}
  if(validationStatus.layerEnabled&&!EnumerateExtensions("VK_LAYER_KHRONOS_validation",layerExtensions)){
   error="Could not enumerate extensions exposed by VK_LAYER_KHRONOS_validation.";return false;
  }
  std::vector<const char*> extensions{VK_KHR_SURFACE_EXTENSION_NAME,VK_KHR_ANDROID_SURFACE_EXTENSION_NAME};
  const bool debugUtilsAvailable=validationConfig.enableDebugUtils&&
      (HasExtension(globalExtensions,VK_EXT_DEBUG_UTILS_EXTENSION_NAME)||
       HasExtension(layerExtensions,VK_EXT_DEBUG_UTILS_EXTENSION_NAME));
  if(debugUtilsAvailable)extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
  validationStatus.debugUtilsEnabled=debugUtilsAvailable;
  const std::uint32_t requestedFeatures=validationConfig.mode&
      (VulkanValidationBestPractices|VulkanValidationSynchronization|VulkanValidationGpuAssisted);
  const bool validationFeaturesAvailable=validationStatus.layerEnabled&&
      HasExtension(layerExtensions,VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME);
  if(requestedFeatures&&!validationFeaturesAvailable&&validationConfig.requireRequestedFeatures){
   error="The selected Vulkan validation feature profile requires VK_EXT_validation_features, which the installed layer does not expose.";
   return false;
  }
  std::array<VkValidationFeatureEnableEXT,3> featureEnables{};
  std::uint32_t featureCount=0;
  if(validationFeaturesAvailable){
   if(validationConfig.mode&VulkanValidationBestPractices)featureEnables[featureCount++]=VK_VALIDATION_FEATURE_ENABLE_BEST_PRACTICES_EXT;
   if(validationConfig.mode&VulkanValidationSynchronization)featureEnables[featureCount++]=VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT;
   if(validationConfig.mode&VulkanValidationGpuAssisted)featureEnables[featureCount++]=VK_VALIDATION_FEATURE_ENABLE_GPU_ASSISTED_EXT;
   if(featureCount){extensions.push_back(VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME);validationStatus.validationFeaturesEnabled=true;}
   validationStatus.gpuAssistedConfigured=(validationConfig.mode&VulkanValidationGpuAssisted)!=0&&validationStatus.validationFeaturesEnabled;
  }
  VkDebugUtilsMessengerCreateInfoEXT debugInfo{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
  debugInfo.messageSeverity=VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT|VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
  debugInfo.messageType=VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT|VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT|VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
  debugInfo.pfnUserCallback=&Impl::OnValidationMessage;debugInfo.pUserData=this;
  VkValidationFeaturesEXT validationInfo{VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT};
  validationInfo.enabledValidationFeatureCount=featureCount;
  validationInfo.pEnabledValidationFeatures=featureCount?featureEnables.data():nullptr;
  validationInfo.pNext=debugUtilsAvailable?&debugInfo:nullptr;
  VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};app.pApplicationName="GPlatform";app.apiVersion=VK_API_VERSION_1_0;
  VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};ici.pApplicationInfo=&app;
  ici.enabledLayerCount=static_cast<std::uint32_t>(enabledLayers.size());ici.ppEnabledLayerNames=enabledLayers.empty()?nullptr:enabledLayers.data();
  ici.enabledExtensionCount=static_cast<std::uint32_t>(extensions.size());ici.ppEnabledExtensionNames=extensions.data();
  ici.pNext=featureCount?static_cast<const void*>(&validationInfo):(debugUtilsAvailable?static_cast<const void*>(&debugInfo):nullptr);
  VkResult vr=vkCreateInstance(&ici,nullptr,&instance);if(vr!=VK_SUCCESS){SetError("vkCreateInstance",vr);return false;}
  if(debugUtilsAvailable){
   auto createMessenger=reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(vkGetInstanceProcAddr(instance,"vkCreateDebugUtilsMessengerEXT"));
   destroyDebugMessenger=reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(vkGetInstanceProcAddr(instance,"vkDestroyDebugUtilsMessengerEXT"));
   if(createMessenger&&destroyDebugMessenger){
    VkResult messengerResult=createMessenger(instance,&debugInfo,nullptr,&debugMessenger);
    if(messengerResult!=VK_SUCCESS){SetError("vkCreateDebugUtilsMessengerEXT",messengerResult);return false;}
   }else{validationStatus.debugUtilsEnabled=false;destroyDebugMessenger=nullptr;}
  }
  if(validationConfig.mode!=VulkanValidationDisabled&&!validationStatus.layerEnabled)
   error="VK_LAYER_KHRONOS_validation was requested but not enumerated; Vulkan is running without validation.";
  else if(requestedFeatures&&!validationStatus.validationFeaturesEnabled)
   error="The optional Vulkan validation feature profile is unavailable; only the enumerated core layer can run.";
  else if(validationConfig.enableDebugUtils&&!validationStatus.debugUtilsEnabled)
   error="VK_EXT_debug_utils was requested but is unavailable; validation callback diagnostics are disabled.";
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
  std::lock_guard<std::mutex> shaderLock(shaderMutex);
  if(display!=EGL_NO_DISPLAY){
   if(eglContext!=EGL_NO_CONTEXT&&eglSurface!=EGL_NO_SURFACE&&eglMakeCurrent(display,eglSurface,eglSurface,eglContext))
    for(const auto& program:glesPrograms) if(program.second) glDeleteProgram(program.second);
   glesPrograms.clear();
   eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
   if(eglSurface!=EGL_NO_SURFACE)eglDestroySurface(display,eglSurface);
   if(eglContext!=EGL_NO_CONTEXT)eglDestroyContext(display,eglContext);
   eglTerminate(display);
  }
  glesPrograms.clear();
  display=EGL_NO_DISPLAY;eglSurface=EGL_NO_SURFACE;eglContext=EGL_NO_CONTEXT;
 }
};
AndroidGraphicsBackend::AndroidGraphicsBackend() noexcept:m_impl(std::make_unique<Impl>()){}
AndroidGraphicsBackend::~AndroidGraphicsBackend(){Shutdown();}
bool AndroidGraphicsBackend::Initialize(ANativeWindow* w,bool preferVulkan) noexcept {
 Shutdown();m_impl->error.clear();
 if(!w){m_impl->error="ANativeWindow is null.";return false;}ANativeWindow_acquire(w);m_impl->window=w;
 if(preferVulkan&&m_impl->CreateVulkan(w)){m_impl->api=GraphicsApi::Vulkan;return true;}
 if(!preferVulkan&&m_impl->validationConfig.mode!=VulkanValidationDisabled)
  m_impl->error="Vulkan validation was requested but Vulkan backend selection is disabled; validation was not run.";
 const auto vkError=m_impl->error;m_impl->DestroyVulkan();
 const std::uint32_t requiredFeatureModes=VulkanValidationBestPractices|
     VulkanValidationSynchronization|VulkanValidationGpuAssisted;
 const bool requiredValidation=m_impl->validationConfig.requireLayer||
     (m_impl->validationConfig.requireRequestedFeatures&&
      (m_impl->validationConfig.mode&requiredFeatureModes)!=0);
 if(requiredValidation){
  if(m_impl->window){ANativeWindow_release(m_impl->window);m_impl->window=nullptr;}
  m_impl->error=vkError.empty()?"A required Vulkan validation profile could not be initialized.":vkError;
  return false;
 }
 if(m_impl->CreateGles(w)){m_impl->api=GraphicsApi::OpenGLES;if(!vkError.empty())m_impl->error="Vulkan unavailable: "+vkError+"; using capability-checked GLES3 fallback.";return true;}
 const auto glError=m_impl->error;m_impl->DestroyGles();m_impl->api=GraphicsApi::None;m_impl->error="Vulkan: "+vkError+"; GLES: "+glError;ANativeWindow_release(m_impl->window);m_impl->window=nullptr;return false;
}
bool AndroidGraphicsBackend::Resize(ANativeWindow* w) noexcept {
 if(!w)return false;if(m_impl->window!=w){if(m_impl->window)ANativeWindow_release(m_impl->window);ANativeWindow_acquire(w);m_impl->window=w;}
 const bool prefer=m_impl->api==GraphicsApi::Vulkan;return Initialize(w,prefer);
}
bool AndroidGraphicsBackend::PresentClear(float r,float g,float b,float a) noexcept {
 ScopedAndroidTraceSection frameTrace("GPlatform.Renderer.PresentClear");
 if(m_impl->api==GraphicsApi::OpenGLES){
  ScopedAndroidTraceSection glesTrace("GPlatform.Renderer.GLES.PresentClear");if(!eglMakeCurrent(m_impl->display,m_impl->eglSurface,m_impl->eglSurface,m_impl->eglContext)){m_impl->error="eglMakeCurrent lost the surface.";return false;}glViewport(0,0,ANativeWindow_getWidth(m_impl->window),ANativeWindow_getHeight(m_impl->window));glClearColor(r,g,b,a);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);if(!eglSwapBuffers(m_impl->display,m_impl->eglSurface)){m_impl->error="eglSwapBuffers failed; surface recreation is required.";return false;}return true;}
 if(m_impl->api!=GraphicsApi::Vulkan)return false;
 auto& x=*m_impl;
 ScopedAndroidTraceSection vulkanTrace("GPlatform.Renderer.Vulkan.PresentClear");
 VkResult vr=vkWaitForFences(x.device,1,&x.fence,VK_TRUE,UINT64_MAX);if(vr!=VK_SUCCESS){x.SetError("vkWaitForFences",vr);x.api=GraphicsApi::None;return false;}
 std::uint32_t index=0;
 { ScopedAndroidTraceSection acquireTrace("GPlatform.Renderer.Vulkan.AcquireImage");
  vr=vkAcquireNextImageKHR(x.device,x.swapchain,UINT64_MAX,x.acquired,VK_NULL_HANDLE,&index); }
 if(vr==VK_ERROR_OUT_OF_DATE_KHR||vr==VK_SUBOPTIMAL_KHR){x.error="Vulkan swapchain recreation required.";return false;}if(vr!=VK_SUCCESS){x.SetError("vkAcquireNextImageKHR",vr);x.api=GraphicsApi::None;return false;}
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
 vr=vkResetFences(x.device,1,&x.fence);if(vr!=VK_SUCCESS){x.SetError("vkResetFences",vr);x.api=GraphicsApi::None;return false;}const VkPipelineStageFlags waitStage=VK_PIPELINE_STAGE_TRANSFER_BIT;VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};si.waitSemaphoreCount=1;si.pWaitSemaphores=&x.acquired;si.pWaitDstStageMask=&waitStage;si.commandBufferCount=1;si.pCommandBuffers=&x.command;si.signalSemaphoreCount=1;si.pSignalSemaphores=&x.presented[index];{ ScopedAndroidTraceSection submitTrace("GPlatform.Renderer.Vulkan.QueueSubmit");
  { std::lock_guard<std::mutex> queueLock(x.queueMutex); vr=vkQueueSubmit(x.queue,1,&si,x.fence); } }
 if(vr!=VK_SUCCESS){x.SetError("vkQueueSubmit",vr);x.api=GraphicsApi::None;return false;}
 VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};pi.waitSemaphoreCount=1;pi.pWaitSemaphores=&x.presented[index];pi.swapchainCount=1;pi.pSwapchains=&x.swapchain;pi.pImageIndices=&index;
 { ScopedAndroidTraceSection presentTrace("GPlatform.Renderer.Vulkan.QueuePresent");
  { std::lock_guard<std::mutex> queueLock(x.queueMutex); vr=vkQueuePresentKHR(x.queue,&pi); } }
 x.layouts[index]=VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;if(vr==VK_ERROR_OUT_OF_DATE_KHR||vr==VK_SUBOPTIMAL_KHR){x.error="Vulkan swapchain recreation required.";return false;}if(vr!=VK_SUCCESS){x.SetError("vkQueuePresentKHR",vr);x.api=GraphicsApi::None;return false;}return true;
}


bool AndroidGraphicsBackend::CreateVulkanMesh(const void* vertices, std::size_t vertexBytes,
 std::uint32_t vertexCount, std::uint32_t vertexStride, const void* indices,
 std::size_t indexBytes, std::uint32_t indexCount, std::uint32_t indexElementSize,
 std::uint64_t* meshHandle) noexcept {
 if(meshHandle)*meshHandle=0;
 if(!m_impl||!meshHandle||m_impl->api!=GraphicsApi::Vulkan||
    m_impl->device==VK_NULL_HANDLE||m_impl->physical==VK_NULL_HANDLE||m_impl->queue==VK_NULL_HANDLE) {
  if(m_impl)m_impl->error="Vulkan mesh creation requires an initialized Vulkan backend.";
  return false;
 }
 std::lock_guard<std::mutex> lock(m_impl->meshResourceMutex);
 try {
  if(!m_impl->meshResources) {
   m_impl->meshResources=std::make_unique<Detail::VulkanMeshResources>(
       m_impl->physical,m_impl->device,m_impl->queue,m_impl->queueFamily,m_impl->queueMutex);
  }
 } catch(...) {
  m_impl->error="Unable to allocate Vulkan mesh resource manager state.";
  return false;
 }
 const char* diagnostic="";
 if(!m_impl->meshResources->Create(vertices,vertexBytes,vertexCount,vertexStride,
                                   indices,indexBytes,indexCount,indexElementSize,
                                   meshHandle,&diagnostic)) {
  m_impl->error=diagnostic?diagnostic:"Vulkan mesh creation failed.";
  return false;
 }
 m_impl->error.clear();
 return true;
}

bool AndroidGraphicsBackend::RecordVulkanMeshDraw(void* commandBuffer, std::uint64_t meshHandle,
 std::uint32_t instanceCount) noexcept {
 if(!m_impl)return false;
 std::lock_guard<std::mutex> lock(m_impl->meshResourceMutex);
 if(m_impl->api!=GraphicsApi::Vulkan||!m_impl->meshResources) {
  m_impl->error="Vulkan mesh draw requires a created mesh and initialized Vulkan backend.";
  return false;
 }
 const char* diagnostic="";
 if(!m_impl->meshResources->RecordDraw(reinterpret_cast<VkCommandBuffer>(commandBuffer),
                                       meshHandle,instanceCount,&diagnostic)) {
  m_impl->error=diagnostic?diagnostic:"Vulkan mesh draw recording failed.";
  return false;
 }
 m_impl->error.clear();
 return true;
}

void AndroidGraphicsBackend::DestroyVulkanMesh(std::uint64_t meshHandle) noexcept {
 if(!m_impl||meshHandle==0)return;
 std::lock_guard<std::mutex> lock(m_impl->meshResourceMutex);
 if(m_impl->meshResources)m_impl->meshResources->Destroy(meshHandle);
}

namespace {
constexpr std::uint32_t kSha256RoundConstants[64] = {
 0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
 0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
 0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
 0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
 0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
 0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
 0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
 0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
};
constexpr std::uint32_t RotateRight(std::uint32_t value,unsigned shift) noexcept {
 return (value>>shift)|(value<<(32u-shift));
}
void Sha256Transform(std::uint32_t state[8],const std::uint8_t block[64]) noexcept {
 std::uint32_t words[64]{};
 for(std::size_t i=0;i<16;++i)
  words[i]=(static_cast<std::uint32_t>(block[i*4])<<24u)|
           (static_cast<std::uint32_t>(block[i*4+1])<<16u)|
           (static_cast<std::uint32_t>(block[i*4+2])<<8u)|
           static_cast<std::uint32_t>(block[i*4+3]);
 for(std::size_t i=16;i<64;++i){
  const auto s0=RotateRight(words[i-15],7)^RotateRight(words[i-15],18)^(words[i-15]>>3u);
  const auto s1=RotateRight(words[i-2],17)^RotateRight(words[i-2],19)^(words[i-2]>>10u);
  words[i]=words[i-16]+s0+words[i-7]+s1;
 }
 auto a=state[0],b=state[1],c=state[2],d=state[3],e=state[4],f=state[5],g=state[6],h=state[7];
 for(std::size_t i=0;i<64;++i){
  const auto sum1=RotateRight(e,6)^RotateRight(e,11)^RotateRight(e,25);
  const auto choose=(e&f)^(~e&g);
  const auto temp1=h+sum1+choose+kSha256RoundConstants[i]+words[i];
  const auto sum0=RotateRight(a,2)^RotateRight(a,13)^RotateRight(a,22);
  const auto majority=(a&b)^(a&c)^(b&c);
  const auto temp2=sum0+majority;
  h=g;g=f;f=e;e=d+temp1;d=c;c=b;b=a;a=temp1+temp2;
 }
 state[0]+=a;state[1]+=b;state[2]+=c;state[3]+=d;
 state[4]+=e;state[5]+=f;state[6]+=g;state[7]+=h;
}
void ComputeSha256Hex(const void* data,std::size_t length,char output[65]) noexcept {
 std::uint32_t state[8]={0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,
                         0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u};
 const auto* bytes=static_cast<const std::uint8_t*>(data);
 const std::size_t fullBlocks=length/64u;
 for(std::size_t i=0;i<fullBlocks;++i)Sha256Transform(state,bytes+i*64u);
 std::uint8_t tail[128]{};
 const std::size_t remainder=length%64u;
 if(remainder)std::memcpy(tail,bytes+fullBlocks*64u,remainder);
 tail[remainder]=0x80u;
 const std::size_t paddedBytes=remainder<56u?64u:128u;
 const std::uint64_t bitLength=static_cast<std::uint64_t>(length)*8u;
 for(std::size_t i=0;i<8;++i)tail[paddedBytes-1u-i]=static_cast<std::uint8_t>(bitLength>>(i*8u));
 Sha256Transform(state,tail);
 if(paddedBytes==128u)Sha256Transform(state,tail+64u);
 constexpr char hex[]="0123456789abcdef";
 for(std::size_t i=0;i<8;++i)for(std::size_t j=0;j<4;++j){
  const auto byte=static_cast<std::uint8_t>(state[i]>>(24u-j*8u));
  output[(i*4u+j)*2u]=hex[byte>>4u];
  output[(i*4u+j)*2u+1u]=hex[byte&0x0fu];
 }
 output[64]='\0';
}
bool Sha256Matches(const void* data,std::size_t length,const char* expected) noexcept {
 if(!data||!expected||std::strlen(expected)!=64)return false;
 char actual[65]{};ComputeSha256Hex(data,length,actual);
 return std::strcmp(actual,expected)==0;
}
bool CopyShaderDiagnostic(const char* message, char* destination,
                          std::uint32_t capacity, std::uint32_t* requiredBytes) noexcept {
 if(!message)message="";
 const auto length=std::strlen(message);
 if(requiredBytes)*requiredBytes=static_cast<std::uint32_t>(length+1);
 if(!destination||capacity<length+1)return false;
 std::memcpy(destination,message,length+1);
 return true;
}
bool CopyShaderDiagnostic(const std::string& message, char* destination,
                          std::uint32_t capacity, std::uint32_t* requiredBytes) noexcept {
 return CopyShaderDiagnostic(message.c_str(),destination,capacity,requiredBytes);
}
std::string ReadShaderLog(GLuint object, bool program) {
 GLint length=0;
 if(program)glGetProgramiv(object,GL_INFO_LOG_LENGTH,&length);
 else glGetShaderiv(object,GL_INFO_LOG_LENGTH,&length);
 if(length<=1)return {};
 const auto bounded=std::min<GLint>(length,16384);
 std::vector<char> buffer(static_cast<std::size_t>(bounded),'\0');
 GLsizei written=0;
 if(program)glGetProgramInfoLog(object,bounded,&written,buffer.data());
 else glGetShaderInfoLog(object,bounded,&written,buffer.data());
 return std::string(buffer.data(),static_cast<std::size_t>(std::max<GLsizei>(0,written)));
}
bool CompileGlesStage(GLenum type,const char* source,std::size_t bytes,GLuint& shader,std::string& error) {
 shader=glCreateShader(type);
 if(!shader){error="glCreateShader returned zero.";return false;}
 const auto* text=reinterpret_cast<const GLchar*>(source);
 const GLint length=static_cast<GLint>(bytes);
 glShaderSource(shader,1,&text,&length);
 glCompileShader(shader);
 GLint compiled=GL_FALSE;glGetShaderiv(shader,GL_COMPILE_STATUS,&compiled);
 if(compiled==GL_TRUE)return true;
 error=ReadShaderLog(shader,false);
 if(error.empty())error="OpenGL ES shader compilation failed without an info log.";
 glDeleteShader(shader);shader=0;return false;
}
}
bool AndroidGraphicsBackend::CompileOpenGLESProgram(const char* vertexSource,std::size_t vertexBytes,
 const char* fragmentSource,std::size_t fragmentBytes,const char* expectedVertexSha256,
 const char* expectedFragmentSha256,std::uint64_t* programHandle,
 char* diagnostic,std::uint32_t diagnosticCapacity,std::uint32_t* requiredBytes) noexcept {
 try {
 if(programHandle)*programHandle=0;
 if(requiredBytes)*requiredBytes=0;
 if(!m_impl||!programHandle||!vertexSource||!fragmentSource||!expectedVertexSha256||!expectedFragmentSha256||vertexBytes==0||fragmentBytes==0||
    vertexBytes>4u*1024u*1024u||fragmentBytes>4u*1024u*1024u||
    vertexBytes>static_cast<std::size_t>(std::numeric_limits<GLint>::max())||fragmentBytes>static_cast<std::size_t>(std::numeric_limits<GLint>::max())||
    std::memchr(vertexSource,'\0',vertexBytes)||std::memchr(fragmentSource,'\0',fragmentBytes)) {
  CopyShaderDiagnostic("Invalid GLES shader source arguments or source size.",diagnostic,diagnosticCapacity,requiredBytes);
  return false;
 }
 if(!Sha256Matches(vertexSource,vertexBytes,expectedVertexSha256)||
    !Sha256Matches(fragmentSource,fragmentBytes,expectedFragmentSha256)) {
  CopyShaderDiagnostic("GLES shader source SHA-256 mismatch.",diagnostic,diagnosticCapacity,requiredBytes);
  return false;
 }
 if(m_impl->api!=GraphicsApi::OpenGLES||m_impl->eglContext==EGL_NO_CONTEXT||
    m_impl->eglSurface==EGL_NO_SURFACE||m_impl->display==EGL_NO_DISPLAY) {
  CopyShaderDiagnostic("GLES program compilation requires an initialized OpenGL ES backend.",diagnostic,diagnosticCapacity,requiredBytes);
  return false;
 }
 std::lock_guard<std::mutex> shaderLock(m_impl->shaderMutex);
 if(eglGetCurrentContext()!=m_impl->eglContext&&
    !eglMakeCurrent(m_impl->display,m_impl->eglSurface,m_impl->eglSurface,m_impl->eglContext)) {
  CopyShaderDiagnostic("Unable to make the renderer GLES context current on this thread; compile on the serialized render/context thread.",diagnostic,diagnosticCapacity,requiredBytes);
  return false;
 }
 GLuint vertex=0,fragment=0;
 std::string error;
 if(!CompileGlesStage(GL_VERTEX_SHADER,vertexSource,vertexBytes,vertex,error)) {
  CopyShaderDiagnostic("Vertex shader compile failed: "+error,diagnostic,diagnosticCapacity,requiredBytes);
  return false;
 }
 if(!CompileGlesStage(GL_FRAGMENT_SHADER,fragmentSource,fragmentBytes,fragment,error)) {
  glDeleteShader(vertex);
  CopyShaderDiagnostic("Fragment shader compile failed: "+error,diagnostic,diagnosticCapacity,requiredBytes);
  return false;
 }
 const GLuint linked=glCreateProgram();
 if(!linked) {
  glDeleteShader(vertex);glDeleteShader(fragment);
  CopyShaderDiagnostic("glCreateProgram returned zero.",diagnostic,diagnosticCapacity,requiredBytes);
  return false;
 }
 glAttachShader(linked,vertex);glAttachShader(linked,fragment);glLinkProgram(linked);
 glDeleteShader(vertex);glDeleteShader(fragment);
 GLint status=GL_FALSE;glGetProgramiv(linked,GL_LINK_STATUS,&status);
 if(status!=GL_TRUE) {
  error=ReadShaderLog(linked,true);glDeleteProgram(linked);
  if(error.empty())error="OpenGL ES program link failed without an info log.";
  CopyShaderDiagnostic("GLES program link failed: "+error,diagnostic,diagnosticCapacity,requiredBytes);
  return false;
 }
 std::uint64_t handle=0;
 for(std::size_t attempt=0;attempt<=m_impl->glesPrograms.size()+1;++attempt) {
  const auto candidate=m_impl->nextGlesProgramHandle++;
  if(candidate==0)continue;
  const bool alreadyUsed=std::any_of(m_impl->glesPrograms.begin(),m_impl->glesPrograms.end(),
   [candidate](const auto& item){return item.first==candidate;});
  if(!alreadyUsed){handle=candidate;break;}
 }
 if(handle==0) {
  glDeleteProgram(linked);
  CopyShaderDiagnostic("No unique GLES program handle is available.",diagnostic,diagnosticCapacity,requiredBytes);
  return false;
 }
 try { m_impl->glesPrograms.emplace_back(handle,linked); }
 catch(...) {
  glDeleteProgram(linked);
  CopyShaderDiagnostic("Unable to retain GLES program ownership.",diagnostic,diagnosticCapacity,requiredBytes);
  return false;
 }
 *programHandle=handle;
 CopyShaderDiagnostic("",diagnostic,diagnosticCapacity,requiredBytes);
 return true;
 } catch(...) {
  if(programHandle)*programHandle=0;
  CopyShaderDiagnostic("Unexpected failure while compiling or linking the GLES program.",diagnostic,diagnosticCapacity,requiredBytes);
  return false;
 }
}
void AndroidGraphicsBackend::DestroyOpenGLESProgram(std::uint64_t programHandle) noexcept {
 if(!m_impl||programHandle==0)return;
 std::lock_guard<std::mutex> shaderLock(m_impl->shaderMutex);
 const auto found=std::find_if(m_impl->glesPrograms.begin(),m_impl->glesPrograms.end(),
  [programHandle](const auto& item){return item.first==programHandle;});
 if(found==m_impl->glesPrograms.end())return;
 bool deleted=false;
 if(m_impl->api==GraphicsApi::OpenGLES&&m_impl->display!=EGL_NO_DISPLAY&&
    m_impl->eglContext!=EGL_NO_CONTEXT&&m_impl->eglSurface!=EGL_NO_SURFACE) {
  if(eglGetCurrentContext()==m_impl->eglContext||
     eglMakeCurrent(m_impl->display,m_impl->eglSurface,m_impl->eglSurface,m_impl->eglContext)) {
   glDeleteProgram(found->second);
   deleted=true;
  }
 }
 if(deleted)m_impl->glesPrograms.erase(found);
}
bool AndroidGraphicsBackend::CreateVulkanShaderModule(const void* spirvBytes,std::size_t byteCount,
 const char* targetEnvironment,const char* expectedSha256,std::uint64_t* moduleHandle,char* diagnostic,
 std::uint32_t diagnosticCapacity,std::uint32_t* requiredBytes) noexcept {
 if(moduleHandle)*moduleHandle=0;
 if(requiredBytes)*requiredBytes=0;
 if(!m_impl||!moduleHandle||!spirvBytes||!targetEnvironment||!expectedSha256||byteCount<20||
    byteCount>16u*1024u*1024u||byteCount%4u!=0) {
  CopyShaderDiagnostic("Invalid SPIR-V shader module arguments or byte count.",diagnostic,diagnosticCapacity,requiredBytes);
  return false;
 }
 if(!Sha256Matches(spirvBytes,byteCount,expectedSha256)) {
  CopyShaderDiagnostic("SPIR-V artifact SHA-256 mismatch.",diagnostic,diagnosticCapacity,requiredBytes);
  return false;
 }
 if(m_impl->api!=GraphicsApi::Vulkan||m_impl->device==VK_NULL_HANDLE||m_impl->physical==VK_NULL_HANDLE) {
  CopyShaderDiagnostic("SPIR-V module creation requires an initialized Vulkan backend.",diagnostic,diagnosticCapacity,requiredBytes);
  return false;
 }
 std::uint32_t requestedMajor=0,requestedMinor=0,maxSpirvMinor=0;
 if(std::strcmp(targetEnvironment,"vulkan1.0")==0){requestedMajor=1;requestedMinor=0;maxSpirvMinor=0;}
 else if(std::strcmp(targetEnvironment,"vulkan1.1")==0){requestedMajor=1;requestedMinor=1;maxSpirvMinor=3;}
 else if(std::strcmp(targetEnvironment,"vulkan1.2")==0){requestedMajor=1;requestedMinor=2;maxSpirvMinor=5;}
 else if(std::strcmp(targetEnvironment,"vulkan1.3")==0){requestedMajor=1;requestedMinor=3;maxSpirvMinor=6;}
 else {
  CopyShaderDiagnostic("Unsupported Vulkan target environment.",diagnostic,diagnosticCapacity,requiredBytes);
  return false;
 }
 std::uint32_t header[5]{};
 std::memcpy(header,spirvBytes,sizeof(header));
 if(header[0]!=0x07230203u||((header[1]>>16u)&0xffu)!=1u||((header[1]>>8u)&0xffu)>maxSpirvMinor||
    header[3]==0u||header[4]!=0u) {
  CopyShaderDiagnostic("SPIR-V header is invalid or exceeds the declared Vulkan target's SPIR-V version.",diagnostic,diagnosticCapacity,requiredBytes);
  return false;
 }
 VkPhysicalDeviceProperties properties{};vkGetPhysicalDeviceProperties(m_impl->physical,&properties);
 const auto deviceMajor=VK_API_VERSION_MAJOR(properties.apiVersion);
 const auto deviceMinor=VK_API_VERSION_MINOR(properties.apiVersion);
 if(deviceMajor<requestedMajor||(deviceMajor==requestedMajor&&deviceMinor<requestedMinor)) {
  CopyShaderDiagnostic("The selected Vulkan device API version is below the shader target environment.",diagnostic,diagnosticCapacity,requiredBytes);
  return false;
 }
 std::lock_guard<std::mutex> shaderLock(m_impl->shaderMutex);
 try {
  std::vector<std::uint32_t> words(byteCount/sizeof(std::uint32_t));
  std::memcpy(words.data(),spirvBytes,byteCount);
  VkShaderModuleCreateInfo createInfo{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
  createInfo.codeSize=byteCount;createInfo.pCode=words.data();
  const VkResult result=vkCreateShaderModule(m_impl->device,&createInfo,nullptr,&createdModule);
  if(result!=VK_SUCCESS) {
   std::ostringstream message;message<<"vkCreateShaderModule failed (VkResult "<<static_cast<int>(result)<<").";
   CopyShaderDiagnostic(message.str(),diagnostic,diagnosticCapacity,requiredBytes);
   return false;
  }
  std::uint64_t handle=0;
  for(std::size_t attempt=0;attempt<=m_impl->shaderModules.size()+1;++attempt) {
   const auto candidate=m_impl->nextShaderModuleHandle++;
   if(candidate==0)continue;
   const bool alreadyUsed=std::any_of(m_impl->shaderModules.begin(),m_impl->shaderModules.end(),
    [candidate](const auto& item){return item.first==candidate;});
   if(!alreadyUsed){handle=candidate;break;}
  }
  if(handle==0) {
   vkDestroyShaderModule(m_impl->device,createdModule,nullptr);
   createdModule=VK_NULL_HANDLE;
   CopyShaderDiagnostic("No unique Vulkan shader-module handle is available.",diagnostic,diagnosticCapacity,requiredBytes);
   return false;
  }
  m_impl->shaderModules.emplace_back(handle,createdModule);
  createdModule=VK_NULL_HANDLE;
  *moduleHandle=handle;
 } catch(...) {
  if(createdModule!=VK_NULL_HANDLE)vkDestroyShaderModule(m_impl->device,createdModule,nullptr);
  CopyShaderDiagnostic("Unable to allocate or retain Vulkan shader module state.",diagnostic,diagnosticCapacity,requiredBytes);
  return false;
 }
 CopyShaderDiagnostic("",diagnostic,diagnosticCapacity,requiredBytes);
 return true;
}
void AndroidGraphicsBackend::DestroyVulkanShaderModule(std::uint64_t moduleHandle) noexcept {
 if(!m_impl||moduleHandle==0)return;
 std::lock_guard<std::mutex> shaderLock(m_impl->shaderMutex);
 const auto found=std::find_if(m_impl->shaderModules.begin(),m_impl->shaderModules.end(),
  [&](const auto& item){return item.first==moduleHandle;});
 if(found==m_impl->shaderModules.end())return;
 if(m_impl->device!=VK_NULL_HANDLE)vkDestroyShaderModule(m_impl->device,found->second,nullptr);
 m_impl->shaderModules.erase(found);
}
void AndroidGraphicsBackend::Shutdown() noexcept {if(!m_impl)return;m_impl->DestroyVulkan();m_impl->DestroyGles();if(m_impl->window){ANativeWindow_release(m_impl->window);m_impl->window=nullptr;}m_impl->api=GraphicsApi::None;m_impl->caps={};}
GraphicsApi AndroidGraphicsBackend::Api()const noexcept{return m_impl->api;}
GraphicsCapabilities AndroidGraphicsBackend::Capabilities()const noexcept{return m_impl->caps;}
const std::string& AndroidGraphicsBackend::LastError()const noexcept{return m_impl->error;}
bool AndroidGraphicsBackend::ConfigureValidation(const VulkanValidationConfig& config) noexcept {
 if(m_impl->api!=GraphicsApi::None){m_impl->error="Validation profile must be configured before attaching an Android window.";return false;}
 constexpr std::uint32_t known=VulkanValidationCore|VulkanValidationBestPractices|
  VulkanValidationSynchronization|VulkanValidationGpuAssisted;
 if(config.mode&~known){m_impl->error="Unknown Vulkan validation mode bits.";return false;}
 if(config.requireLayer&&config.mode==VulkanValidationDisabled){m_impl->error="A required validation layer cannot be requested with mode Disabled.";return false;}
 m_impl->validationConfig=config;m_impl->validationStatus={};m_impl->validationStatus.requestedMode=config.mode;
 return true;
}
VulkanValidationStatus AndroidGraphicsBackend::ValidationStatus()const noexcept {
 auto result=m_impl->validationStatus;
 result.errorCount=m_impl->validationErrors.load(std::memory_order_relaxed);
 result.warningCount=m_impl->validationWarnings.load(std::memory_order_relaxed);
 result.droppedMessageCount=m_impl->droppedDiagnostics.load(std::memory_order_relaxed);
 return result;
}
bool AndroidGraphicsBackend::TryPopValidationMessage(char* destination,std::uint32_t capacity,
 std::uint32_t* requiredBytes) noexcept {
 if(requiredBytes)*requiredBytes=0;
 if(!destination||capacity==0||!m_impl->diagnosticMutex.try_lock())return false;
 if(m_impl->diagnosticCount==0){m_impl->diagnosticMutex.unlock();return false;}
 const auto& message=m_impl->diagnosticQueue[m_impl->diagnosticHead].text;
 const auto required=static_cast<std::uint32_t>(std::strlen(message)+1);
 if(requiredBytes)*requiredBytes=required;
 if(capacity<required){m_impl->diagnosticMutex.unlock();return false;}
 std::memcpy(destination,message,required);
 m_impl->diagnosticHead=(m_impl->diagnosticHead+1)%m_impl->diagnosticQueue.size();
 --m_impl->diagnosticCount;m_impl->diagnosticMutex.unlock();return true;
}
}
