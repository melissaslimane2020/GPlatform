#include <GPlatform/Runtime/Android/AndroidHostCoordinator.hpp>
#include <GPlatform/Runtime/Android/AndroidGameSessionApi.h>
#include <type_traits>
#include <string>
#include <cstdint>
static_assert(GPLATFORM_ANDROID_RUNTIME_ABI_V1 == 1u);
static_assert(std::is_standard_layout_v<GpAndroidRuntimeHostV1>);
static_assert(std::is_standard_layout_v<GpAndroidAssetApiV1>);
static_assert(std::is_standard_layout_v<GpAndroidRuntimeApiV1>);
static_assert(GPLATFORM_ANDROID_ASSET_API_V1 == 1u);
static_assert(sizeof(((GpAndroidInputPointerV1*)nullptr)->axes) / sizeof(float) == GPLATFORM_ANDROID_RUNTIME_AXIS_COUNT);
static_assert(sizeof(((GpAndroidInputEventV1*)nullptr)->edge_flags) == sizeof(std::int32_t));
static_assert(std::is_same_v<std::remove_reference_t<decltype(((GpAndroidRuntimeHostV1*)nullptr)->asset_api)>, const GpAndroidAssetApiV1*>);
static_assert(std::is_same_v<std::remove_reference_t<decltype(((GpAndroidRuntimeHostV1*)nullptr)->asset_store)>, void*>);
#include <cstdlib>
#include <limits>
#include <iostream>
using namespace GPlatform::Runtime::Android;
namespace {
int failures=0;
#define CHECK(x) do { if(!(x)){std::cerr<<"FAIL " #x " line "<<__LINE__<<'\n';++failures;} } while(false)
struct Session final : IAndroidGameSession { int starts=0,pauses=0,resumes=0,stops=0,frames=0; double lastDelta=0.0; bool Start() noexcept override{++starts;return true;} void Pause() noexcept override{++pauses;} void Resume() noexcept override{++resumes;} void Stop() noexcept override{++stops;} bool AdvanceFrame(double delta) noexcept override{++frames;lastDelta=delta;return true;} };
struct Renderer final : IAndroidRendererHost { int attaches=0,detaches=0,resizes=0,renders=0,configureCalls=0,order=0,configureOrder=0,attachOrder=0; std::uint32_t configuredMode=0; bool configureAccepted=true; std::uint64_t lastFrameIndex=0; bool ConfigureVulkanValidation(const AndroidVulkanValidationProfile& profile) noexcept override{++configureCalls;configureOrder=++order;configuredMode=profile.mode;return configureAccepted;} bool AttachWindow(void* w,std::uint64_t) noexcept override{++attaches;attachOrder=++order;return w!=nullptr;} void DetachWindow(std::uint64_t) noexcept override{++detaches;} bool ResizeWindow(void* w) noexcept override{++resizes;return w!=nullptr;} bool RenderFrame() noexcept override{++renders;return true;} bool RenderFrame(std::uint64_t index) noexcept override{lastFrameIndex=index;return RenderFrame();} };
struct Audio final : IAndroidAudioHost { int starts=0,pauses=0,resumes=0,stops=0,focusChanges=0; bool focused=true; bool Start() noexcept override{++starts;return true;} void Pause() noexcept override{++pauses;} void Resume() noexcept override{++resumes;} void Stop() noexcept override{++stops;} void SetFocused(bool value) noexcept override{focused=value;++focusChanges;} };
struct AdsHostState { bool foreground=false; int polls=0; };
int32_t AdsReady(void*) { return 1; }
int32_t AdsForeground(void* user,int32_t value) { static_cast<AdsHostState*>(user)->foreground=value!=0; return 1; }
int32_t AdsPoll(void* user,GpAndroidAdEventV1*) { ++static_cast<AdsHostState*>(user)->polls; return 0; }
void AdsShutdown(void*) {}
class AdsEvents final : public IAndroidAdsEvents { public: void OnAdEvent(const AndroidAdEvent&) noexcept override {} };

}
int main(){
 Session s; Renderer r; Audio a; AndroidHostCoordinator host(s,r,a);
 CHECK(!host.OnFrame(1.0));
 AndroidVulkanValidationProfile validationProfile{};
 validationProfile.mode=AndroidVulkanValidationCore|AndroidVulkanValidationSynchronization;
 validationProfile.requireLayer=true;
 validationProfile.enableDebugUtils=true;
 CHECK(host.SetVulkanValidationProfile(validationProfile));
 CHECK(host.Apply(LifecycleEvent::SurfaceCreated,reinterpret_cast<void*>(1)));
 CHECK(r.configureCalls==1 && r.configuredMode==validationProfile.mode && r.configureOrder<r.attachOrder);
 CHECK(host.Apply(LifecycleEvent::SurfaceCreated,reinterpret_cast<void*>(1)) && r.attaches==1);
 CHECK(host.OnWindowChanged(reinterpret_cast<void*>(1)) && r.resizes==1);
 CHECK(!host.OnWindowChanged(nullptr));
 CHECK(host.Apply(LifecycleEvent::Start)); CHECK(host.Apply(LifecycleEvent::Resume));
 CHECK(host.SessionStarted() && s.starts==1 && a.starts==1);
 CHECK(host.OnFrame(1.0/60.0) && s.frames==1 && r.renders==1 && r.lastFrameIndex==1 && host.FrameIndex()==1);
 CHECK(host.OnFrame(1.0) && s.lastDelta==0.25 && r.lastFrameIndex==2);
 CHECK(!host.OnFrame(0.0));
 CHECK(!host.OnFrame(std::numeric_limits<double>::quiet_NaN()));
 CHECK(host.Apply(LifecycleEvent::FocusLost) && !a.focused);
 CHECK(host.Apply(LifecycleEvent::FocusGained) && a.focused && a.focusChanges==2);
 CHECK(host.Apply(LifecycleEvent::Pause)); CHECK(!host.OnFrame(1.0/60.0));
 CHECK(host.Apply(LifecycleEvent::Resume)); CHECK(s.starts==1 && s.resumes==1 && a.resumes==1);
 CHECK(host.Apply(LifecycleEvent::SurfaceDestroyed)); CHECK(!host.OnFrame(1.0/60.0));
 CHECK(host.Apply(LifecycleEvent::SurfaceCreated,reinterpret_cast<void*>(2)));
 CHECK(host.State().surfaceGeneration==2 && host.OnFrame(1.0/60.0));
 CHECK(r.configureCalls==2 && r.configuredMode==validationProfile.mode);
 CHECK(r.lastFrameIndex==3 && host.FrameIndex()==3);
 CHECK(host.Apply(LifecycleEvent::Destroy)); CHECK(s.stops==1 && a.stops==1);
 CHECK(!host.Apply(LifecycleEvent::Start) && !host.OnFrame(1.0/60.0));

 // The optional Level 6 Ads session follows host lifecycle and is pumped by the existing frame callback.
 AdsHostState adsState; GpAndroidAdsApiV1 adsApi{};
 adsApi.struct_size=sizeof(adsApi); adsApi.abi_version=GPLATFORM_ANDROID_ADS_API_V1;
 adsApi.user_data=&adsState; adsApi.is_ready=&AdsReady; adsApi.set_foreground=&AdsForeground;
 adsApi.poll_event=&AdsPoll; adsApi.shutdown=&AdsShutdown;
 AdsEvents adsEvents; AndroidAdsSession adsSession(&adsApi,adsEvents); std::string adsError;
 CHECK(adsSession.ConfigureFromRuntimeManifest("{\\"schema\\":\\"gplatform.android-runtime-manifest.v1\\"}",adsError));
 Session adsGame; Renderer adsRenderer; Audio adsAudio;
 AndroidHostCoordinator adsHost(adsGame,adsRenderer,adsAudio,&adsSession);
 CHECK(adsHost.Apply(LifecycleEvent::SurfaceCreated,reinterpret_cast<void*>(4)));
 CHECK(adsHost.Apply(LifecycleEvent::Start)); CHECK(adsHost.Apply(LifecycleEvent::Resume));
 CHECK(adsState.foreground);
 CHECK(adsHost.OnFrame(1.0/60.0) && adsState.polls==1);
 CHECK(adsHost.Apply(LifecycleEvent::Pause) && !adsState.foreground);
 CHECK(adsHost.Apply(LifecycleEvent::Destroy) && !adsState.foreground);
 Session rejectedSession; Renderer rejectingRenderer; rejectingRenderer.configureAccepted=false;
 Audio rejectedAudio; AndroidHostCoordinator rejectingHost(rejectedSession,rejectingRenderer,rejectedAudio);
 CHECK(rejectingHost.SetVulkanValidationProfile(validationProfile));
 CHECK(!rejectingHost.Apply(LifecycleEvent::SurfaceCreated,reinterpret_cast<void*>(3)));
 CHECK(rejectingRenderer.configureCalls==1 && rejectingRenderer.attaches==0);
 if(failures){std::cerr<<failures<<" failed\n";return EXIT_FAILURE;}
 std::cout<<"Android host coordinator checks passed\n";return EXIT_SUCCESS;
}
