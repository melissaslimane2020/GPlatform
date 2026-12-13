#include "GPlatform/Timeline/TimelineVideoCompositionRuntime.hpp"
#include "GPlatform/Timeline/TimelineVisualEffectsEngine.hpp"
#include <cassert>
#include <cstddef>
#include <limits>
#include <vector>

namespace {
unsigned char Channel(const GPlatform::Media::DecodedSample& frame, std::size_t channel) {
    return std::to_integer<unsigned char>(frame.data[channel]);
}
void SetPixel(GPlatform::Media::DecodedSample& frame, unsigned char b, unsigned char g, unsigned char r) {
    frame.kind=GPlatform::Media::DecoderStreamKind::Video;
    frame.width=frame.height=1; frame.strideBytes=4; frame.duration=333333;
    frame.data={std::byte{b},std::byte{g},std::byte{r},std::byte{255}};
}
}

int main() {
    using namespace GPlatform; using namespace GPlatform::Timeline;
    Media::DecodedSample red, blue;
    SetPixel(red,0,0,255); SetPixel(blue,255,0,0);
    red.presentationTime=100; blue.presentationTime=200;
    TimelineVideoCompositionRuntime c; Media::DecodedSample out;

    assert(c.Compose(900000, {{&blue,1,0.5f},{&red,0,1.0f}}, out));
    assert(out.presentationTime==900000 && out.width==1 && out.height==1 && out.strideBytes==4);
    assert(Channel(out,0)==128 && Channel(out,2)==128 && Channel(out,3)==255);
    assert(!c.Compose(0,{},out) && out.data.empty());

    // Cross dissolve uses both source frames and preserves the requested timeline PTS.
    assert(c.ComposeTransition(700,red,blue,TimelineTransitionType::CrossDissolve,0.5,out));
    assert(out.presentationTime==700 && Channel(out,0)==128 && Channel(out,2)==128);
    // Fade boundaries are black-to-incoming and outgoing-to-black.
    assert(c.ComposeTransition(701,red,blue,TimelineTransitionType::FadeIn,0.0,out));
    assert(Channel(out,0)==0 && Channel(out,2)==0);
    assert(c.ComposeTransition(702,red,blue,TimelineTransitionType::FadeIn,1.0,out));
    assert(Channel(out,0)==255 && Channel(out,2)==0);
    assert(c.ComposeTransition(703,red,blue,TimelineTransitionType::FadeOut,1.0,out));
    assert(Channel(out,0)==0 && Channel(out,2)==0);
    // Dip transitions reach their intermediate color at the midpoint.
    assert(c.ComposeTransition(704,red,blue,TimelineTransitionType::DipToBlack,0.5,out));
    assert(Channel(out,0)==0 && Channel(out,1)==0 && Channel(out,2)==0);
    assert(c.ComposeTransition(705,red,blue,TimelineTransitionType::DipToWhite,0.5,out));
    assert(Channel(out,0)==255 && Channel(out,1)==255 && Channel(out,2)==255);
    // Directional and radial masks have deterministic endpoints.
    for (const auto type : {TimelineTransitionType::WipeLeft,TimelineTransitionType::WipeRight,
        TimelineTransitionType::WipeUp,TimelineTransitionType::WipeDown,
        TimelineTransitionType::IrisIn,TimelineTransitionType::IrisOut,
        TimelineTransitionType::RadialWipe}) {
        assert(c.ComposeTransition(706,red,blue,type,0.0,out));
        assert(c.ComposeTransition(707,red,blue,type,1.0,out));
        assert(Channel(out,0)==255 && Channel(out,2)==0);
    }
    // Spatial, blur and luma transitions also reach deterministic source endpoints.
    for (const auto type : {TimelineTransitionType::PushLeft,TimelineTransitionType::PushRight,
        TimelineTransitionType::SlideLeft,TimelineTransitionType::SlideRight,
        TimelineTransitionType::ZoomIn,TimelineTransitionType::ZoomOut,
        TimelineTransitionType::BlurDissolve,TimelineTransitionType::LumaFade}) {
        assert(c.ComposeTransition(712,red,blue,type,0.0,out));
        assert(Channel(out,0)==0 && Channel(out,2)==255);
        assert(c.ComposeTransition(709,red,blue,type,1.0,out));
        assert(Channel(out,0)==255 && Channel(out,2)==0);
    }
    assert(c.ComposeTransition(710,red,blue,TimelineTransitionType::IrisOut,0.0,out));
    assert(Channel(out,0)==255 && Channel(out,2)==0);

    // Invalid dimensions, NaN progress and non-video frames fail closed.
    auto invalid=blue; invalid.strideBytes=1;
    assert(!c.ComposeTransition(711,red,invalid,TimelineTransitionType::CrossDissolve,0.5,out));
    assert(!c.ComposeTransition(708,red,blue,TimelineTransitionType::CrossDissolve,
        std::numeric_limits<double>::quiet_NaN(),out));
    // The shared effects engine preserves PTS and applies deterministic pixel operations.
    TimelineVisualEffectsEngine effectsEngine(c);
    std::vector<TimelineVisualEffect> exposure{{TimelineVisualEffectType::Exposure, 1.0, 1.0, true}};
    assert(effectsEngine.ApplyEffects(red, exposure, out));
    assert(out.presentationTime == red.presentationTime && Channel(out,2) == 255);
    std::vector<TimelineVisualEffect> grayscale{{TimelineVisualEffectType::Saturation, 0.0, 1.0, true}};
    assert(effectsEngine.ApplyEffects(red, grayscale, out));
    assert(Channel(out,0) == Channel(out,1) && Channel(out,1) == Channel(out,2));
    std::vector<TimelineVisualEffect> blur{{TimelineVisualEffectType::GaussianBlur, 2.0, 1.0, true}};
    assert(effectsEngine.ApplyEffects(red, blur, out) && out.data.size() == red.data.size());
    assert(effectsEngine.EvaluateLayers(1234, {{&red,0,1.0f}}, exposure, out));
    assert(out.presentationTime == 1234 && Channel(out,2) == 255);
    assert(effectsEngine.EvaluateTransition(1235, red, blue, TimelineTransitionType::CrossDissolve,
        0.5, exposure, out) && out.presentationTime == 1235);
    // Spatial blur/sharpen and vignette alter actual neighboring pixels.
    Media::DecodedSample stripe;
    stripe.kind=Media::DecoderStreamKind::Video; stripe.width=3; stripe.height=1;
    stripe.strideBytes=12; stripe.presentationTime=88; stripe.duration=333333;
    stripe.data={
        std::byte{64},std::byte{64},std::byte{64},std::byte{255},
        std::byte{128},std::byte{128},std::byte{128},std::byte{255},
        std::byte{192},std::byte{192},std::byte{192},std::byte{255}};
    assert(effectsEngine.ApplyEffects(stripe, blur, out));
    assert(Channel(out,4) < 255 && Channel(out,0) > 0);
    std::vector<TimelineVisualEffect> sharpen{{TimelineVisualEffectType::Sharpen, 1.0, 1.0, true}};
    assert(effectsEngine.ApplyEffects(stripe, sharpen, out));
    assert(Channel(out,0) > 0);
    Media::DecodedSample vignetteFrame;
    vignetteFrame.kind=Media::DecoderStreamKind::Video; vignetteFrame.width=3; vignetteFrame.height=3;
    vignetteFrame.strideBytes=12; vignetteFrame.data.resize(36, std::byte{255});
    for (std::size_t i=3;i<36;i+=4) vignetteFrame.data[i]=std::byte{255};
    std::vector<TimelineVisualEffect> vignette{{TimelineVisualEffectType::Vignette, 1.0, 1.0, true}};
    assert(effectsEngine.ApplyEffects(vignetteFrame, vignette, out));
    assert(Channel(out,0) < Channel(out,16));
    std::vector<TimelineVisualEffect> brightness{{TimelineVisualEffectType::BrightnessContrast, 0.1, 1.0, true}};
    assert(effectsEngine.ApplyEffects(stripe, brightness, out));
    assert(Channel(out,4) > 128);
    std::vector<TimelineVisualEffect> invalidEffect{{TimelineVisualEffectType::Gamma, 0.0, 1.0, true}};
    assert(!effectsEngine.ApplyEffects(red, invalidEffect, out) && out.data.empty());
    return 0;
}
