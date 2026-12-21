#pragma once
#include <GPlatform/Runtime/Android/AndroidLifecycleState.hpp>
#include <GPlatform/Runtime/Android/AndroidAdsSession.hpp>
#include <cstdint>
#include <cmath>
#include <algorithm>
#include <limits>

namespace GPlatform::Runtime::Android {
class IAndroidGameSession {
public:
 virtual ~IAndroidGameSession() = default;
 [[nodiscard]] virtual bool Start() noexcept = 0;
 virtual void Pause() noexcept = 0;
 virtual void Resume() noexcept = 0;
 virtual void Stop() noexcept = 0;
 [[nodiscard]] virtual bool AdvanceFrame(double deltaSeconds) noexcept = 0;
};
enum AndroidVulkanValidationMode : std::uint32_t {
 AndroidVulkanValidationDisabled=0,
 AndroidVulkanValidationCore=1u<<0,
 AndroidVulkanValidationBestPractices=1u<<1,
 AndroidVulkanValidationSynchronization=1u<<2,
 AndroidVulkanValidationGpuAssisted=1u<<3
};
struct AndroidVulkanValidationProfile {
 std::uint32_t mode{AndroidVulkanValidationDisabled};
 bool requireLayer{false};
 bool requireRequestedFeatures{false};
 bool enableDebugUtils{false};
};
class IAndroidRendererHost {
public:
 virtual ~IAndroidRendererHost() = default;
 // Existing renderers accept the disabled default only. A Vulkan adapter must
 // override this and forward the profile to the Level 5 C ABI before attach.
 [[nodiscard]] virtual bool ConfigureVulkanValidation(
     const AndroidVulkanValidationProfile& profile) noexcept {
  return profile.mode==0&&!profile.requireLayer&&!profile.requireRequestedFeatures&&!profile.enableDebugUtils;
 }
 [[nodiscard]] virtual bool AttachWindow(void* nativeWindow, std::uint64_t surfaceGeneration) noexcept = 0;
 virtual void DetachWindow(std::uint64_t surfaceGeneration) noexcept = 0;
 [[nodiscard]] virtual bool ResizeWindow(void* nativeWindow) noexcept = 0;
 [[nodiscard]] virtual bool RenderFrame() noexcept = 0;
 // Optional frame-identity hook; existing renderer hosts remain source-compatible.
 [[nodiscard]] virtual bool RenderFrame(std::uint64_t frameIndex) noexcept { (void)frameIndex; return RenderFrame(); }
};
class IAndroidAudioHost {
public:
 virtual ~IAndroidAudioHost() = default;
 [[nodiscard]] virtual bool Start() noexcept = 0;
 virtual void Pause() noexcept = 0;
 virtual void Resume() noexcept = 0;
 virtual void Stop() noexcept = 0;
 virtual void SetFocused(bool focused) noexcept = 0;
};

// Called by GameActivity's event/frame pump. It owns no thread and creates no loop.
// nativeWindow is borrowed for AttachWindow; a retaining renderer must acquire its own ANativeWindow reference.
class AndroidHostCoordinator final {
public:
 AndroidHostCoordinator(IAndroidGameSession& session, IAndroidRendererHost& renderer, IAndroidAudioHost& audio,
                        AndroidAdsSession* ads = nullptr) noexcept
  : m_session(session), m_renderer(renderer), m_audio(audio), m_ads(ads) {}
 AndroidHostCoordinator(const AndroidHostCoordinator&) = delete;
 AndroidHostCoordinator& operator=(const AndroidHostCoordinator&) = delete;

 [[nodiscard]] bool Apply(LifecycleEvent event, void* nativeWindow = nullptr) noexcept {
  if (m_state.destroyed) return false;
  const auto previous = m_state;
  if (!m_state.apply(event)) return false;
  switch (event) {
  case LifecycleEvent::Resume:
   if (!m_sessionStarted) {
    if (!m_session.Start()) { m_state = previous; return false; }
    m_sessionStarted = true;
   } else m_session.Resume();
   if (!m_audioStarted) {
    if (!m_audio.Start()) { m_session.Pause(); m_state = previous; return false; }
    m_audioStarted = true;
   } else m_audio.Resume();
   if (m_ads) m_ads->OnResume();
   break;
  case LifecycleEvent::Pause:
  case LifecycleEvent::Stop:
   if (m_audioStarted) m_audio.Pause();
   if (m_sessionStarted) m_session.Pause();
   if (m_ads) {
    m_ads->OnPause();
    if (event == LifecycleEvent::Stop) m_ads->OnStop();
   }
   break;
  case LifecycleEvent::SurfaceCreated:
   if (previous.surfaceAvailable) break; // Duplicate INIT_WINDOW must not attach twice.
   if (!m_renderer.ConfigureVulkanValidation(m_validationProfile)) {
    m_state = previous; return false;
   }
   if (!nativeWindow || !m_renderer.AttachWindow(nativeWindow, m_state.surfaceGeneration)) {
    m_state = previous; return false;
   }
   m_rendererAttached = true;
   break;
  case LifecycleEvent::SurfaceDestroyed:
   if (m_rendererAttached) { m_renderer.DetachWindow(previous.surfaceGeneration); m_rendererAttached = false; }
   break;
  case LifecycleEvent::Destroy:
   if (m_rendererAttached) { m_renderer.DetachWindow(previous.surfaceGeneration); m_rendererAttached = false; }
   if (m_audioStarted) { m_audio.Stop(); m_audioStarted = false; }
   if (m_sessionStarted) { m_session.Stop(); m_sessionStarted = false; }
   if (m_ads) m_ads->OnDestroy();
   break;
  case LifecycleEvent::FocusGained:
   m_audio.SetFocused(true);
   break;
  case LifecycleEvent::FocusLost:
   m_audio.SetFocused(false);
   break;
  case LifecycleEvent::Start:
   break;
  }
  return true;
 }

 // Select the validation policy before surface attachment. An adapter that does
 // not implement validation refuses non-disabled profiles instead of pretending.
 [[nodiscard]] bool SetVulkanValidationProfile(
     const AndroidVulkanValidationProfile& profile) noexcept {
  constexpr std::uint32_t knownModes=0x0fu;
  if(m_state.destroyed||m_rendererAttached||(profile.mode&~knownModes)||
     (profile.requireLayer&&profile.mode==0))return false;
  m_validationProfile=profile;
  return true;
 }

 // A resize belongs to the current surface incarnation. Stale/null windows are rejected.
 [[nodiscard]] bool OnWindowChanged(void* nativeWindow) noexcept {
  return nativeWindow != nullptr && m_state.surfaceAvailable && m_rendererAttached &&
         !m_state.destroyed && m_renderer.ResizeWindow(nativeWindow);
 }

 // Invoked only by GameActivity's frame callback. No thread or second loop is created here.
 [[nodiscard]] bool OnFrame(double deltaSeconds) noexcept {
  if (!m_state.canPresent() || !m_rendererAttached || !m_sessionStarted ||
      !std::isfinite(deltaSeconds) || deltaSeconds <= 0.0) return false;
  // Avoid feeding a long background/stall interval into gameplay after the scheduler resumes.
  deltaSeconds = std::min(deltaSeconds, 0.25);
  if (m_frameIndex == std::numeric_limits<std::uint64_t>::max()) return false;
  const auto frameIndex = ++m_frameIndex;
  // Ads callbacks and retry/expiry policy are host lifecycle work, not
  // gameplay-frame work. Keep them progressing even if the game session
  // temporarily declines an advance (for example while loading or suspended).
  if (m_ads) {
   m_adsClockMs += static_cast<std::uint64_t>(deltaSeconds * 1000.0);
   m_ads->PumpHostEvents();
   m_ads->Tick(m_adsClockMs);
  }
  if (!m_session.AdvanceFrame(deltaSeconds)) return false;
  return m_renderer.RenderFrame(frameIndex);
 }
 [[nodiscard]] AndroidAdsSession* Ads() const noexcept { return m_ads; }
 [[nodiscard]] const LifecycleState& State() const noexcept { return m_state; }
 [[nodiscard]] bool SessionStarted() const noexcept { return m_sessionStarted; }
 [[nodiscard]] bool RendererAttached() const noexcept { return m_rendererAttached; }
 [[nodiscard]] std::uint64_t FrameIndex() const noexcept { return m_frameIndex; }
private:
 IAndroidGameSession& m_session;
 IAndroidRendererHost& m_renderer;
 IAndroidAudioHost& m_audio;
 AndroidAdsSession* m_ads{};
 std::uint64_t m_adsClockMs{};
 LifecycleState m_state{};
 bool m_sessionStarted{false};
 bool m_audioStarted{false};
 bool m_rendererAttached{false};
 AndroidVulkanValidationProfile m_validationProfile{};
 std::uint64_t m_frameIndex{0};
};
} // namespace GPlatform::Runtime::Android
