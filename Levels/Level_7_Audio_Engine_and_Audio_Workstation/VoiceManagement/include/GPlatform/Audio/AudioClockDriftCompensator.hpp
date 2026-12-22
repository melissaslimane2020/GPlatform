#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
namespace GPlatform::Audio {
// Estimates relative rate error between independent frame streams and provides
// a slewed ASRC input step. Observe() is control-plane only, never call it in RT.
class AudioClockDriftCompensator final {
public:
 struct Config {
  std::uint32_t sourceSampleRate=48000, targetSampleRate=48000;
  double maximumCorrectionPpm=2000.0, maximumSlewPpmPerSecond=250.0, filterCoefficient=0.2;
  std::uint64_t minimumObservationIntervalNanoseconds=100000000ull;
  std::uint64_t maximumObservationIntervalNanoseconds=5000000000ull;
 };
 enum class ObservationResult : std::uint8_t { Primed, Updated, TooSoon, Rejected, Reprimed, InvalidConfiguration };
 struct Snapshot {
  double sourceFramesPerTargetFrame=1.0, correctionPpm=0.0, measuredDriftPpm=0.0;
  std::uint64_t acceptedObservations=0, rejectedObservations=0, generationResets=0;
  bool synchronized=false;
 };
 AudioClockDriftCompensator() noexcept=default;
 explicit AudioClockDriftCompensator(const Config& c) noexcept { (void)Configure(c); }
 [[nodiscard]] bool Configure(const Config& c) noexcept {
  if (!c.sourceSampleRate || !c.targetSampleRate || !std::isfinite(c.maximumCorrectionPpm) ||
      !std::isfinite(c.maximumSlewPpmPerSecond) || !std::isfinite(c.filterCoefficient) ||
      c.maximumCorrectionPpm<=0 || c.maximumSlewPpmPerSecond<=0 || c.filterCoefficient<=0 ||
      c.filterCoefficient>1 || !c.minimumObservationIntervalNanoseconds ||
      c.maximumObservationIntervalNanoseconds<c.minimumObservationIntervalNanoseconds) {
   m_configured=false; return false;
  }
  m_config=c; m_configured=true; Reset(); return true;
 }
 // Both frame counters must be sampled together against one shared monotonic
 // host clock. Generations identify stream epochs, not device model/rate.
 [[nodiscard]] ObservationResult Observe(std::uint64_t sourceFrame,std::uint64_t targetFrame,
  std::uint64_t monotonicNs,std::uint64_t sourceGeneration=1,std::uint64_t targetGeneration=1) noexcept {
  if (!m_configured) { ++m_rejected; return ObservationResult::InvalidConfiguration; }
  if (!m_anchored) { Anchor(sourceFrame,targetFrame,monotonicNs,sourceGeneration,targetGeneration); return ObservationResult::Primed; }
  if (sourceGeneration!=m_sourceGeneration || targetGeneration!=m_targetGeneration) {
   Anchor(sourceFrame,targetFrame,monotonicNs,sourceGeneration,targetGeneration);
   m_correction=m_filtered=m_measured=0; m_synchronized=false; ++m_generationResets; return ObservationResult::Reprimed;
  }
  if (monotonicNs<=m_lastNs || sourceFrame<m_lastSource || targetFrame<m_lastTarget) {
   ++m_rejected; Anchor(sourceFrame,targetFrame,monotonicNs,sourceGeneration,targetGeneration);
   m_correction=m_filtered=m_measured=0; m_synchronized=false; return ObservationResult::Reprimed;
  }
  const auto elapsed=monotonicNs-m_lastNs;
  if (elapsed<m_config.minimumObservationIntervalNanoseconds) return ObservationResult::TooSoon;
  if (elapsed>m_config.maximumObservationIntervalNanoseconds) {
   ++m_rejected; Anchor(sourceFrame,targetFrame,monotonicNs,sourceGeneration,targetGeneration);
   m_correction=m_filtered=m_measured=0; m_synchronized=false; return ObservationResult::Reprimed;
  }
  const auto sd=sourceFrame-m_lastSource, td=targetFrame-m_lastTarget;
  if (!sd || !td) { ++m_rejected; return ObservationResult::Rejected; }
  // Compare elapsed source-clock seconds to target-clock seconds without an
  // overflowing integer cross-product.
  const long double sr=static_cast<long double>(sd)/m_config.sourceSampleRate;
  const long double tr=static_cast<long double>(td)/m_config.targetSampleRate;
  const long double raw=(sr/tr-1.0L)*1000000.0L;
  if (!std::isfinite(static_cast<double>(raw))) { ++m_rejected; return ObservationResult::Rejected; }
  const double limit=m_config.maximumCorrectionPpm;
  m_measured=std::clamp(static_cast<double>(raw),-limit,limit);
  m_filtered+=m_config.filterCoefficient*(m_measured-m_filtered);
  const double maxStep=m_config.maximumSlewPpmPerSecond*(static_cast<double>(elapsed)/1.0e9);
  m_correction+=std::clamp(m_filtered-m_correction,-maxStep,maxStep);
  m_correction=std::clamp(m_correction,-limit,limit);
  Anchor(sourceFrame,targetFrame,monotonicNs,sourceGeneration,targetGeneration);
  ++m_accepted; m_synchronized=true; return ObservationResult::Updated;
 }
 [[nodiscard]] Snapshot GetSnapshot() const noexcept {
  Snapshot s{}; s.correctionPpm=m_correction; s.measuredDriftPpm=m_measured;
  s.acceptedObservations=m_accepted; s.rejectedObservations=m_rejected;
  s.generationResets=m_generationResets; s.synchronized=m_anchored && m_synchronized;
  const double nominal=static_cast<double>(m_configured?m_config.sourceSampleRate:1u)/
   static_cast<double>(m_configured?m_config.targetSampleRate:1u);
  s.sourceFramesPerTargetFrame=nominal*(1.0+m_correction/1000000.0); return s;
 }
 void Reset() noexcept {
  m_anchored=false; m_lastSource=m_lastTarget=m_lastNs=m_sourceGeneration=m_targetGeneration=0;
  m_correction=m_filtered=m_measured=0; m_synchronized=false; m_accepted=m_rejected=m_generationResets=0;
 }
private:
 void Anchor(std::uint64_t s,std::uint64_t t,std::uint64_t ns,std::uint64_t sg,std::uint64_t tg) noexcept {
  m_lastSource=s; m_lastTarget=t; m_lastNs=ns; m_sourceGeneration=sg; m_targetGeneration=tg; m_anchored=true;
 }
 Config m_config{}; bool m_configured=true,m_anchored=false;
 std::uint64_t m_lastSource=0,m_lastTarget=0,m_lastNs=0,m_sourceGeneration=0,m_targetGeneration=0;
 double m_correction=0,m_filtered=0,m_measured=0; bool m_synchronized=false;
 std::uint64_t m_accepted=0,m_rejected=0,m_generationResets=0;
};
} // namespace GPlatform::Audio
