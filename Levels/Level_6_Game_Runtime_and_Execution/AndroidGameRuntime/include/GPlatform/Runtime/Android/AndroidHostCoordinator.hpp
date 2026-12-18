#pragma once
#include <GPlatform/Runtime/Android/AndroidLifecycleState.hpp>
#include <cstdint>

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
class IAndroidRendererHost {
public:
 virtual ~IAndroidRendererHost() = default;
 [[nodiscard]] virtual bool AttachWindow(void* nativeWindow, std::uint64_t surfaceGeneration) noexcept = 0;
 virtual void DetachWindow(std::uint64_t surfaceGeneration) noexcept = 0;
 [[nodiscard]] virtual bool RenderFrame() noexcept = 0;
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
 AndroidHostCoordinator(IAndroidGameSession& session, IAndroidRendererHost& renderer, IAndroidAudioHost& audio) noexcept
  : m_session(session), m_renderer(renderer), m_audio(audio) {}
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
   break;
  case LifecycleEvent::Pause:
  case LifecycleEvent::Stop:
   if (m_audioStarted) m_audio.Pause();
   if (m_sessionStarted) m_session.Pause();
   break;
  case LifecycleEvent::SurfaceCreated:
   if (previous.surfaceAvailable) break; // Duplicate INIT_WINDOW must not attach twice.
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

 // Invoked only by the platform frame scheduler. Simulation remains owned by Level 6's session.
 [[nodiscard]] bool OnFrame(double deltaSeconds) noexcept {
  if (!m_state.canPresent() || !m_rendererAttached || !m_sessionStarted ||
      deltaSeconds < 0.0) return false;
  if (!m_session.AdvanceFrame(deltaSeconds)) return false;
  return m_renderer.RenderFrame();
 }
 [[nodiscard]] const LifecycleState& State() const noexcept { return m_state; }
 [[nodiscard]] bool SessionStarted() const noexcept { return m_sessionStarted; }
 [[nodiscard]] bool RendererAttached() const noexcept { return m_rendererAttached; }
private:
 IAndroidGameSession& m_session;
 IAndroidRendererHost& m_renderer;
 IAndroidAudioHost& m_audio;
 LifecycleState m_state{};
 bool m_sessionStarted{false};
 bool m_audioStarted{false};
 bool m_rendererAttached{false};
};
} // namespace GPlatform::Runtime::Android
