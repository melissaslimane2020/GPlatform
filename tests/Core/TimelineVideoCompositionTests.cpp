#include "GPlatform/Timeline/TimelineVideoCompositionRuntime.hpp"
#include <cassert>
#include <cstddef>
#include <vector>
int main() {
    using namespace GPlatform; using namespace GPlatform::Timeline;
    Media::DecodedSample red, blue;
    for (auto* f : {&red, &blue}) {
        f->kind=Media::DecoderStreamKind::Video; f->width=f->height=1;
        f->strideBytes=4; f->duration=333333;
        f->data.resize(4); f->data[3]=std::byte{0xff};
    }
    red.presentationTime=100; red.data[2]=std::byte{255};
    blue.presentationTime=200; blue.data[0]=std::byte{255};
    TimelineVideoCompositionRuntime c; Media::DecodedSample out;
    assert(c.Compose(900000, {{&blue,1,0.5f},{&red,0,1.0f}}, out));
    assert(out.presentationTime==900000 && out.width==1 && out.height==1 && out.strideBytes==4);
    assert(std::to_integer<unsigned char>(out.data[0])==128);
    assert(std::to_integer<unsigned char>(out.data[2])==128);
    assert(std::to_integer<unsigned char>(out.data[3])==255);
    assert(!c.Compose(0,{},out) && out.data.empty());
    return 0;
}
