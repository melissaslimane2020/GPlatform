#include "GPlatform/Audio/AudioClockDriftCompensator.hpp"
#include <cassert>
#include <cmath>
#include <cstdint>
using GPlatform::Audio::AudioClockDriftCompensator;
int main() {
 constexpr std::uint64_t sec=1000000000ull;
 {
  AudioClockDriftCompensator d;
  assert(d.Observe(0,0,sec)==AudioClockDriftCompensator::ObservationResult::Primed);
  for(std::uint64_t i=1;i<=40;++i)
   assert(d.Observe(48000ull*i+4800ull*i/1000ull,48000ull*i,sec*(i+1))==AudioClockDriftCompensator::ObservationResult::Updated);
  auto s=d.GetSnapshot(); assert(s.synchronized && s.correctionPpm>90 && s.correctionPpm<110);
  assert(s.sourceFramesPerTargetFrame>1.00009 && s.sourceFramesPerTargetFrame<1.00011 && s.acceptedObservations==40);
 }
 {
  AudioClockDriftCompensator d;
  assert(d.Observe(0,0,sec)==AudioClockDriftCompensator::ObservationResult::Primed);
  for(std::uint64_t i=1;i<=40;++i)
   assert(d.Observe(48000ull*i-4800ull*i/1000ull,48000ull*i,sec*(i+1))==AudioClockDriftCompensator::ObservationResult::Updated);
  assert(d.GetSnapshot().correctionPpm < -90);
 }
 {
  AudioClockDriftCompensator::Config c{}; c.sourceSampleRate=44100; c.targetSampleRate=48000;
  AudioClockDriftCompensator d(c); assert(d.Observe(0,0,sec)==AudioClockDriftCompensator::ObservationResult::Primed);
  for(std::uint64_t i=1;i<=35;++i)
   assert(d.Observe(44100ull*i+4410ull*i/1000ull,48000ull*i,sec*(i+1))==AudioClockDriftCompensator::ObservationResult::Updated);
  assert(std::abs(d.GetSnapshot().sourceFramesPerTargetFrame-(44100.0/48000.0)*1.0001)<0.000002);
 }
 {
  AudioClockDriftCompensator d; assert(d.Observe(0,0,sec)==AudioClockDriftCompensator::ObservationResult::Primed);
  assert(d.Observe(240,240,sec+5000000ull)==AudioClockDriftCompensator::ObservationResult::TooSoon);
  assert(d.Observe(4800,4800,sec+100000000ull)==AudioClockDriftCompensator::ObservationResult::Updated);
 }
 {
  AudioClockDriftCompensator d; assert(d.Observe(0,0,sec,3,7)==AudioClockDriftCompensator::ObservationResult::Primed);
  for(std::uint64_t i=1;i<=30;++i)
   assert(d.Observe(48000ull*i+4800ull*i/1000ull,48000ull*i,sec*(i+1),3,7)==AudioClockDriftCompensator::ObservationResult::Updated);
  assert(d.GetSnapshot().correctionPpm>90);
  assert(d.Observe(0,0,sec*40,4,7)==AudioClockDriftCompensator::ObservationResult::Reprimed);
  auto s=d.GetSnapshot(); assert(s.generationResets==1 && s.correctionPpm==0 && !s.synchronized);
 }
 {
  AudioClockDriftCompensator d; assert(d.Observe(0,0,sec)==AudioClockDriftCompensator::ObservationResult::Primed);
  assert(d.Observe(4800,4800,sec+6000000000ull)==AudioClockDriftCompensator::ObservationResult::Reprimed);
  assert(d.Observe(4800,4800,sec+6100000000ull)==AudioClockDriftCompensator::ObservationResult::Rejected);
  assert(d.Observe(4700,4900,sec+6200000000ull)==AudioClockDriftCompensator::ObservationResult::Reprimed);
  assert(d.GetSnapshot().rejectedObservations>=2);
 }
 {
  AudioClockDriftCompensator::Config c{}; c.maximumCorrectionPpm=500; c.maximumSlewPpmPerSecond=20;
  AudioClockDriftCompensator d(c); assert(d.Observe(0,0,sec)==AudioClockDriftCompensator::ObservationResult::Primed);
  assert(d.Observe(96000,48000,sec*2)==AudioClockDriftCompensator::ObservationResult::Updated);
  auto s=d.GetSnapshot(); assert(s.measuredDriftPpm==500 && s.correctionPpm<=20);
 }
 {
  AudioClockDriftCompensator d; AudioClockDriftCompensator::Config c{}; c.sourceSampleRate=0;
  assert(!d.Configure(c));
  assert(d.Observe(0,0,sec)==AudioClockDriftCompensator::ObservationResult::InvalidConfiguration);
 }
 return 0;
}
