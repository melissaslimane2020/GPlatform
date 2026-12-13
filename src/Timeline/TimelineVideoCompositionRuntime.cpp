#include "GPlatform/Timeline/TimelineVideoCompositionRuntime.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace GPlatform::Timeline {
namespace {
bool ValidVideoFrame(const Media::DecodedSample& f) noexcept {
    if (f.kind != Media::DecoderStreamKind::Video || f.width == 0 || f.height == 0 ||
        f.width > 16384 || f.height > 16384 || f.strideBytes <= 0) return false;
    const auto row = static_cast<std::uint64_t>(f.width) * 4U;
    const auto stride = static_cast<std::uint32_t>(f.strideBytes);
    return stride >= row && static_cast<std::uint64_t>(stride) * f.height <= f.data.size();
}
const unsigned char* Pixel(const Media::DecodedSample& f, std::uint32_t x, std::uint32_t y) noexcept {
    return reinterpret_cast<const unsigned char*>(f.data.data() +
        static_cast<std::size_t>(y) * static_cast<std::size_t>(f.strideBytes) +
        static_cast<std::size_t>(x) * 4U);
}
void Sample(const Media::DecodedSample& f, double x, double y, unsigned char out[4]) noexcept {
    const auto sx = static_cast<std::uint32_t>((std::clamp)(std::llround(x), 0LL, static_cast<long long>(f.width - 1)));
    const auto sy = static_cast<std::uint32_t>((std::clamp)(std::llround(y), 0LL, static_cast<long long>(f.height - 1)));
    const auto* p = Pixel(f, sx, sy);
    for (int c=0;c<4;++c) out[c]=p[c];
}
double Smooth(double x) noexcept { x=(std::clamp)(x,0.0,1.0); return x*x*(3.0-2.0*x); }
double BlurChannel(const Media::DecodedSample& f, int x, int y, int channel, int radius) noexcept {
    unsigned int sum=0, count=0;
    for(int oy=-radius;oy<=radius;++oy) for(int ox=-radius;ox<=radius;++ox) {
        const int sx=(std::clamp)(x+ox,0,static_cast<int>(f.width)-1);
        const int sy=(std::clamp)(y+oy,0,static_cast<int>(f.height)-1);
        sum += Pixel(f,static_cast<std::uint32_t>(sx),static_cast<std::uint32_t>(sy))[channel]; ++count;
    }
    return static_cast<double>(sum)/count;
}
}

bool TimelineVideoCompositionRuntime::Compose(const Tick timelinePts,
    const std::vector<TimelineVideoCompositionLayer>& layers,
    Media::DecodedSample& output) const noexcept {
    output = {};
    if (timelinePts < 0 || layers.empty()) return false;
    try {
        std::vector<const TimelineVideoCompositionLayer*> ordered;
        ordered.reserve(layers.size());
        std::uint32_t width = 0, height = 0;
        Tick duration = (std::numeric_limits<Tick>::max)();
        for (const auto& layer : layers) {
            if (!layer.frame || !ValidVideoFrame(*layer.frame) || !std::isfinite(layer.opacity)) return false;
            if (layer.opacity <= 0.0f) continue;
            width=(std::max)(width,layer.frame->width); height=(std::max)(height,layer.frame->height);
            if(layer.frame->duration>0) duration=(std::min)(duration,layer.frame->duration);
            ordered.push_back(&layer);
        }
        if(ordered.empty()||width==0||height==0) return false;
        const std::uint64_t bytes=static_cast<std::uint64_t>(width)*height*4U;
        if(bytes>(std::numeric_limits<std::size_t>::max)() || width > static_cast<std::uint32_t>((std::numeric_limits<std::int32_t>::max)()/4)) return false;
        std::stable_sort(ordered.begin(),ordered.end(),[](const auto* a,const auto* b){return a->trackOrder<b->trackOrder;});
        Media::DecodedSample result;
        result.kind=Media::DecoderStreamKind::Video; result.presentationTime=timelinePts;
        result.duration=duration==(std::numeric_limits<Tick>::max)()?0:duration;
        result.width=width; result.height=height; result.strideBytes=static_cast<std::int32_t>(width*4U);
        result.data.assign(static_cast<std::size_t>(bytes),std::byte{0});
        for(const auto* layer:ordered) {
            const auto& f=*layer->frame; const float alpha=(std::clamp)(layer->opacity,0.0f,1.0f);
            for(std::uint32_t y=0;y<height;++y) {
                const auto sy=static_cast<std::uint32_t>((static_cast<std::uint64_t>(y)*f.height)/height);
                auto* dst=reinterpret_cast<unsigned char*>(result.data.data()+static_cast<std::size_t>(y)*result.strideBytes);
                for(std::uint32_t x=0;x<width;++x) {
                    const auto sx=static_cast<std::uint32_t>((static_cast<std::uint64_t>(x)*f.width)/width);
                    const auto* src=Pixel(f,sx,sy); const auto d=static_cast<std::size_t>(x)*4U;
                    for(int c=0;c<3;++c) dst[d+c]=static_cast<unsigned char>(std::lround(src[c]*alpha+dst[d+c]*(1.0f-alpha)));
                    dst[d+3]=255;
                }
            }
        }
        output=std::move(result); return true;
    } catch(...) { output={}; return false; }
}

bool TimelineVideoCompositionRuntime::ComposeTransition(Tick timelinePts,
    const Media::DecodedSample& outgoing,const Media::DecodedSample& incoming,
    TimelineTransitionType type,double progress,Media::DecodedSample& output) const noexcept {
    output={};
    if(timelinePts<0||!ValidVideoFrame(outgoing)||!ValidVideoFrame(incoming)||
       outgoing.width!=incoming.width||outgoing.height!=incoming.height||!std::isfinite(progress)) return false;
    if(static_cast<unsigned>(type)>static_cast<unsigned>(TimelineTransitionType::LumaFade)) return false;
    try {
        const double p=(std::clamp)(progress,0.0,1.0);
        Media::DecodedSample result;
        result.kind=Media::DecoderStreamKind::Video; result.presentationTime=timelinePts;
        result.duration=(outgoing.duration>0&&incoming.duration>0)?(std::min)(outgoing.duration,incoming.duration):
            (std::max)(outgoing.duration,incoming.duration);
        result.width=outgoing.width; result.height=outgoing.height;
        result.strideBytes=static_cast<std::int32_t>(result.width*4U);
        const std::uint64_t bytes=static_cast<std::uint64_t>(result.width)*result.height*4U;
        if(bytes>(std::numeric_limits<std::size_t>::max)()||result.width>static_cast<std::uint32_t>((std::numeric_limits<std::int32_t>::max)()/4)) return false;
        result.data.resize(static_cast<std::size_t>(bytes));
        const double w=result.width,cx=(w-1.0)*0.5,cy=(static_cast<double>(result.height)-1.0)*0.5;
        const double maxRadius=std::sqrt(cx*cx+cy*cy);
        const double angle=p*6.283185307179586;
        const double blurStrength=std::sin(p*3.141592653589793);
        for(std::uint32_t y=0;y<result.height;++y) for(std::uint32_t x=0;x<result.width;++x) {
                const double dx=static_cast<double>(x)-cx,dy=static_cast<double>(y)-cy;
            const double nx=(static_cast<double>(x)+0.5)/result.width;
            const double ny=(static_cast<double>(y)+0.5)/result.height;
            double mix=p, sxOut=x,syOut=y,sxIn=x,syIn=y;
            bool spatial=false, spatialBlend=false, solid=false; double solidValue=0.0;
            switch(type) {
            case TimelineTransitionType::CrossDissolve: break;
            case TimelineTransitionType::FadeIn: mix=p; solid=true; solidValue=0.0; break;
            case TimelineTransitionType::FadeOut: mix=1.0-p; solid=true; solidValue=0.0; break;
            case TimelineTransitionType::DipToBlack:
            case TimelineTransitionType::DipToWhite: {
                const double q=p<0.5?1.0-2.0*p:2.0*p-1.0;
                mix=p<0.5?0.0:1.0; solid=true;
                solidValue=type==TimelineTransitionType::DipToBlack?0.0:255.0;
                mix=p<0.5?0.0:1.0;
                // q is the fade amount toward/from the intermediate color.
                (void)q; break;
            }
            case TimelineTransitionType::WipeLeft: mix=nx<=p?1.0:0.0; break;
            case TimelineTransitionType::WipeRight: mix=nx>=1.0-p?1.0:0.0; break;
            case TimelineTransitionType::WipeUp: mix=ny<=p?1.0:0.0; break;
            case TimelineTransitionType::WipeDown: mix=ny>=1.0-p?1.0:0.0; break;
            case TimelineTransitionType::IrisIn: mix=p<=0.0?0.0:(p>=1.0?1.0:(std::sqrt(dx*dx+dy*dy)<=maxRadius*p?1.0:0.0)); break;
            case TimelineTransitionType::IrisOut: mix=p<=0.0?0.0:(p>=1.0?1.0:(std::sqrt(dx*dx+dy*dy)>=maxRadius*(1.0-p)?1.0:0.0)); break;
            case TimelineTransitionType::RadialWipe: {
                double a=std::atan2(dy,dx); if(a<0)a+=6.283185307179586;
                mix=p<=0.0?0.0:(p>=1.0?1.0:(a<=angle?1.0:0.0)); break;
            }
            case TimelineTransitionType::PushLeft: spatial=true; sxOut=x+p*w; sxIn=x-(1.0-p)*w; break;
            case TimelineTransitionType::PushRight: spatial=true; sxOut=x-p*w; sxIn=x+(1.0-p)*w; break;
            case TimelineTransitionType::SlideLeft: spatial=true; sxIn=x-(1.0-p)*w; break;
            case TimelineTransitionType::SlideRight: spatial=true; sxIn=x+(1.0-p)*w; break;
            case TimelineTransitionType::ZoomIn: spatial=true; spatialBlend=true; {
                const double outScale=1.0-0.2*p, inScale=1.35-0.35*p;
                sxOut=cx+(x-cx)/outScale; syOut=cy+(y-cy)/outScale;
                sxIn=cx+(x-cx)*inScale; syIn=cy+(y-cy)*inScale; } break;
            case TimelineTransitionType::ZoomOut: spatial=true; spatialBlend=true; {
                const double outScale=1.0+0.2*p, inScale=0.65+0.35*p;
                sxOut=cx+(x-cx)/outScale; syOut=cy+(y-cy)/outScale;
                sxIn=cx+(x-cx)/inScale; syIn=cy+(y-cy)/inScale; } break;
            case TimelineTransitionType::BlurDissolve: break;
            case TimelineTransitionType::LumaFade: {
                const auto* ip=Pixel(incoming,x,y);
                const double luma=(0.114*ip[0]+0.587*ip[1]+0.299*ip[2])/255.0;
                const double threshold=(1.0-p)*1.15-0.075;
                mix=Smooth((luma-threshold+0.08)/0.16); break;
            }
            }
            unsigned char a[4]{},b[4]{};
            if(spatial) {
                Sample(outgoing,sxOut,syOut,a); Sample(incoming,sxIn,syIn,b);
                if(type==TimelineTransitionType::PushLeft) mix=(x+0.5)>=(1.0-p)*w?1.0:0.0;
                else if(type==TimelineTransitionType::PushRight) mix=(x+0.5)<p*w?1.0:0.0;
                else if(type==TimelineTransitionType::SlideLeft) mix=(x+0.5)>=(1.0-p)*w?1.0:0.0;
                else if(type==TimelineTransitionType::SlideRight) mix=(x+0.5)<p*w?1.0:0.0;
                else if(!spatialBlend) mix=1.0;
            } else {
                const auto* op=Pixel(outgoing,x,y); const auto* ip=Pixel(incoming,x,y);
                for(int c=0;c<4;++c){a[c]=op[c];b[c]=ip[c];}
            }
            const auto offset=(static_cast<std::size_t>(y)*result.width+x)*4U;
            auto* dst=reinterpret_cast<unsigned char*>(result.data.data()+offset);
            for(int c=0;c<4;++c) {
                double value=0.0;
                if(type==TimelineTransitionType::DipToBlack||type==TimelineTransitionType::DipToWhite) {
                    const double middle=type==TimelineTransitionType::DipToBlack?0.0:255.0;
                    value=p<0.5?(a[c]*(1.0-2.0*p)+middle*(2.0*p)):(middle*(2.0-2.0*p)+b[c]*(2.0*p-1.0));
                } else if(solid) {
                    value=type==TimelineTransitionType::FadeIn?b[c]*p:
                        type==TimelineTransitionType::FadeOut?a[c]*(1.0-p):
                        (type==TimelineTransitionType::DipToWhite?solidValue:solidValue);
                } else if(type==TimelineTransitionType::BlurDissolve) {
                    const int radius=static_cast<int>(std::lround(3.0*blurStrength));
                    const double av=radius?BlurChannel(outgoing,static_cast<int>(x),static_cast<int>(y),c,radius):a[c];
                    const double bv=radius?BlurChannel(incoming,static_cast<int>(x),static_cast<int>(y),c,radius):b[c];
                    value=av*(1.0-p)+bv*p;
                } else value=a[c]*(1.0-mix)+b[c]*mix;
                dst[c]=static_cast<unsigned char>((std::clamp)(std::lround(value),0L,255L));
            }
            dst[3]=255;
        }
        output=std::move(result); return true;
    } catch(...) { output={}; return false; }
}
}
