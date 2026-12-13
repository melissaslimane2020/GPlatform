#pragma once

#include "GPlatform/Timeline/ColorCorrection.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <istream>
#include <fstream>
#include <filesystem>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

namespace GPlatform::Timeline {

struct CurvePoint { double x = 0.0; double y = 0.0; };
struct ColorCurve {
    std::vector<CurvePoint> points{{0.0, 0.0}, {1.0, 1.0}};
};
struct ColorWheel {
    std::array<double, 3> offset{0.0, 0.0, 0.0};
    double strength = 0.0;
};
struct HueBand {
    double centerDegrees = 0.0;
    double widthDegrees = 45.0;
    double hueShiftDegrees = 0.0;
    double saturation = 1.0;
    double luma = 1.0;
};
enum class CubeInterpolation : std::uint8_t { Trilinear, Tetrahedral };

struct ColorGradingParameters {
    ColorCurve master;
    ColorCurve red;
    ColorCurve green;
    ColorCurve blue;
    ColorCurve luma;
    ColorWheel shadows;
    ColorWheel midtones;
    ColorWheel highlights;
    std::array<HueBand, 6> hueBands{{
        {0.0, 45.0, 0.0, 1.0, 1.0}, {60.0, 45.0, 0.0, 1.0, 1.0},
        {120.0, 45.0, 0.0, 1.0, 1.0}, {180.0, 45.0, 0.0, 1.0, 1.0},
        {240.0, 45.0, 0.0, 1.0, 1.0}, {300.0, 45.0, 0.0, 1.0, 1.0}
    }};
    std::string lutReference;
    double lutIntensity = 1.0;
    CubeInterpolation lutInterpolation = CubeInterpolation::Tetrahedral;
};

class CubeLut final {
public:
    [[nodiscard]] bool Parse(std::istream& input, std::string* error = nullptr) {
        m_size1D = 0; m_size3D = 0; m_values1D.clear(); m_values3D.clear();
        m_domainMin = {0.0, 0.0, 0.0}; m_domainMax = {1.0, 1.0, 1.0};
        bool saw1D = false, saw3D = false;
        std::string line;
        while (std::getline(input, line)) {
            const auto comment = line.find('#');
            if (comment != std::string::npos) line.resize(comment);
            std::istringstream row(line);
            std::string token;
            if (!(row >> token)) continue;
            if (token == "TITLE") continue;
            if (token == "LUT_1D_SIZE") {
                if (saw1D || saw3D || !(row >> m_size1D) || m_size1D < 2 || m_size1D > 65536)
                    return Fail(error, "Invalid LUT_1D_SIZE");
                saw1D = true; continue;
            }
            if (token == "LUT_3D_SIZE") {
                if (saw3D || !(row >> m_size3D) || m_size3D < 2 || m_size3D > 64)
                    return Fail(error, "Invalid LUT_3D_SIZE");
                saw3D = true; continue;
            }
            if (token == "DOMAIN_MIN" || token == "DOMAIN_MAX") {
                std::array<double, 3> value{};
                if (!(row >> value[0] >> value[1] >> value[2]) ||
                    !std::isfinite(value[0]) || !std::isfinite(value[1]) || !std::isfinite(value[2]))
                    return Fail(error, "Invalid LUT domain");
                (token == "DOMAIN_MIN" ? m_domainMin : m_domainMax) = value;
                continue;
            }
            if (token == "3DLUT") return Fail(error, "Unsupported directive");
            double first = 0.0, second = 0.0, third = 0.0;
            try { std::size_t parsed = 0; first = std::stod(token, &parsed); if (parsed != token.size()) return Fail(error, "Invalid LUT sample"); } catch (...) { return Fail(error, "Unknown .cube directive"); }
            if (!(row >> second >> third) || !std::isfinite(first) ||
                !std::isfinite(second) || !std::isfinite(third))
                return Fail(error, "Invalid LUT sample");
            const std::array<double, 3> sample{first, second, third};
            if (m_size1D != 0 && m_values1D.size() < m_size1D) m_values1D.push_back(sample);
            else if (m_size3D != 0 && m_values3D.size() < static_cast<std::size_t>(m_size3D) * m_size3D * m_size3D) m_values3D.push_back(sample);
            else return Fail(error, "LUT sample appears before a size directive");
            std::string extra;
            if (row >> extra) return Fail(error, "Unexpected data after LUT sample");
        }
        if (m_size1D && m_values1D.size() != m_size1D) return Fail(error, "1D LUT sample count mismatch");
        if (m_size3D && m_values3D.size() != static_cast<std::size_t>(m_size3D) * m_size3D * m_size3D)
            return Fail(error, "3D LUT sample count mismatch");
        if (!m_size1D && !m_size3D) return Fail(error, "No LUT size directive");
        for (std::size_t c = 0; c < 3; ++c)
            if (!(m_domainMax[c] > m_domainMin[c])) return Fail(error, "Invalid LUT domain range");
        return true;
    }

    [[nodiscard]] bool IsValid() const noexcept { return m_size1D >= 2 || m_size3D >= 2; }
    [[nodiscard]] std::uint32_t Size1D() const noexcept { return m_size1D; }
    [[nodiscard]] std::uint32_t Size3D() const noexcept { return m_size3D; }

    [[nodiscard]] std::array<double, 3> Apply(std::array<double, 3> rgb,
        CubeInterpolation interpolation = CubeInterpolation::Tetrahedral) const noexcept {
        if (!IsValid()) return rgb;
        for (std::size_t c = 0; c < 3; ++c)
            rgb[c] = (std::clamp)((rgb[c] - m_domainMin[c]) /
                (m_domainMax[c] - m_domainMin[c]), 0.0, 1.0);
        if (m_size1D) {
            for (std::size_t c = 0; c < 3; ++c) {
                const double p = rgb[c] * (m_size1D - 1);
                const auto lo = static_cast<std::uint32_t>(p);
                const auto hi = (std::min)(lo + 1, m_size1D - 1);
                const double t = p - lo;
                rgb[c] = m_values1D[lo][c] * (1.0 - t) + m_values1D[hi][c] * t;
            }
        }
        if (m_size3D) rgb = interpolation == CubeInterpolation::Trilinear
            ? ApplyTrilinear(rgb) : ApplyTetrahedral(rgb);
        return rgb;
    }

private:
    static bool Fail(std::string* error, const char* message) {
        if (error) *error = message;
        return false;
    }
    [[nodiscard]] std::array<double, 3> Sample(std::uint32_t r, std::uint32_t g,
        std::uint32_t b) const noexcept {
        const auto index = (static_cast<std::size_t>(b) * m_size3D + g) * m_size3D + r;
        return m_values3D[index];
    }
    [[nodiscard]] std::array<double, 3> ApplyTrilinear(const std::array<double, 3>& c) const noexcept {
        const double scale = m_size3D - 1;
        const std::array<double, 3> p{c[0] * scale, c[1] * scale, c[2] * scale};
        const std::array<std::uint32_t, 3> lo{
            static_cast<std::uint32_t>(p[0]), static_cast<std::uint32_t>(p[1]), static_cast<std::uint32_t>(p[2])};
        const std::array<std::uint32_t, 3> hi{
            (std::min)(lo[0] + 1, m_size3D - 1), (std::min)(lo[1] + 1, m_size3D - 1),
            (std::min)(lo[2] + 1, m_size3D - 1)};
        const std::array<double, 3> t{p[0] - lo[0], p[1] - lo[1], p[2] - lo[2]};
        std::array<double, 3> out{};
        for (unsigned z = 0; z < 2; ++z) for (unsigned y = 0; y < 2; ++y) for (unsigned x = 0; x < 2; ++x) {
            const double w = (x ? t[0] : 1.0-t[0]) * (y ? t[1] : 1.0-t[1]) * (z ? t[2] : 1.0-t[2]);
            const auto v = Sample(x ? hi[0] : lo[0], y ? hi[1] : lo[1], z ? hi[2] : lo[2]);
            for (std::size_t c = 0; c < 3; ++c) out[c] += v[c] * w;
        }
        return out;
    }
    [[nodiscard]] std::array<double, 3> ApplyTetrahedral(const std::array<double, 3>& c) const noexcept {
        const double scale = m_size3D - 1;
        const std::array<double, 3> p{c[0] * scale, c[1] * scale, c[2] * scale};
        const std::array<std::uint32_t, 3> lo{
            static_cast<std::uint32_t>(p[0]), static_cast<std::uint32_t>(p[1]), static_cast<std::uint32_t>(p[2])};
        const std::array<std::uint32_t, 3> hi{
            (std::min)(lo[0] + 1, m_size3D - 1), (std::min)(lo[1] + 1, m_size3D - 1),
            (std::min)(lo[2] + 1, m_size3D - 1)};
        const double r = p[0] - lo[0], g = p[1] - lo[1], b = p[2] - lo[2];
        const auto c000 = Sample(lo[0],lo[1],lo[2]), c100 = Sample(hi[0],lo[1],lo[2]);
        const auto c010 = Sample(lo[0],hi[1],lo[2]), c001 = Sample(lo[0],lo[1],hi[2]);
        const auto c110 = Sample(hi[0],hi[1],lo[2]), c101 = Sample(hi[0],lo[1],hi[2]);
        const auto c011 = Sample(lo[0],hi[1],hi[2]), c111 = Sample(hi[0],hi[1],hi[2]);
        std::array<double, 3> out{};
        for (std::size_t c = 0; c < 3; ++c) {
            if (r >= g) {
                if (g >= b) out[c] = c000[c] + r*(c100[c]-c000[c]) + g*(c110[c]-c100[c]) + b*(c111[c]-c110[c]);
                else if (r >= b) out[c] = c000[c] + r*(c100[c]-c000[c]) + b*(c101[c]-c100[c]) + g*(c111[c]-c101[c]);
                else out[c] = c000[c] + b*(c001[c]-c000[c]) + r*(c101[c]-c001[c]) + g*(c111[c]-c101[c]);
            } else {
                if (r >= b) out[c] = c000[c] + g*(c010[c]-c000[c]) + r*(c110[c]-c010[c]) + b*(c111[c]-c110[c]);
                else if (g >= b) out[c] = c000[c] + g*(c010[c]-c000[c]) + b*(c011[c]-c010[c]) + r*(c111[c]-c011[c]);
                else out[c] = c000[c] + b*(c001[c]-c000[c]) + g*(c011[c]-c001[c]) + r*(c111[c]-c011[c]);
            }
        }
        return out;
    }
    std::uint32_t m_size1D = 0, m_size3D = 0;
    std::array<double, 3> m_domainMin{0.0,0.0,0.0}, m_domainMax{1.0,1.0,1.0};
    std::vector<std::array<double, 3>> m_values1D, m_values3D;
};

namespace ColorGradingDetail {
inline bool ValidCurve(const ColorCurve& curve) noexcept {
    if (curve.points.size() < 2 || curve.points.size() > 64) return false;
    double previous = -std::numeric_limits<double>::infinity();
    for (const auto& p : curve.points) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || p.x < 0.0 || p.x > 1.0 ||
            p.y < 0.0 || p.y > 1.0 || p.x <= previous) return false;
        previous = p.x;
    }
    return curve.points.front().x == 0.0 && curve.points.back().x == 1.0;
}
inline double EvaluateCurve(const ColorCurve& curve, double x) noexcept {
    x = (std::clamp)(x, 0.0, 1.0);
    const auto& pts = curve.points;
    auto upper = std::upper_bound(pts.begin(), pts.end(), x,
        [](double value, const CurvePoint& point) { return value < point.x; });
    if (upper == pts.begin()) return pts.front().y;
    if (upper == pts.end()) return pts.back().y;
    const std::size_t i = static_cast<std::size_t>(upper - pts.begin() - 1);
    const auto& a = pts[i]; const auto& b = pts[i+1];
    const double h = b.x - a.x, t = (x - a.x) / h;
    const double d = (b.y - a.y) / h;
    const auto slope = [&](std::size_t left, std::size_t right) {
        return (pts[right].y - pts[left].y) / (pts[right].x - pts[left].x);
    };
    const auto monotoneTangent = [&](std::size_t point) {
        if (point == 0) return slope(0, 1);
        if (point + 1 >= pts.size()) return slope(pts.size()-2, pts.size()-1);
        const double before = slope(point-1, point), after = slope(point, point+1);
        if (before * after <= 0.0) return 0.0;
        const double h0 = pts[point].x - pts[point-1].x;
        const double h1 = pts[point+1].x - pts[point].x;
        const double w1 = 2.0*h1 + h0, w2 = h1 + 2.0*h0;
        return (w1+w2)/(w1/before+w2/after);
    };
    const double m0 = monotoneTangent(i), m1 = monotoneTangent(i+1);
    const double t2 = t*t, t3 = t2*t;
    return (2*t3-3*t2+1)*a.y + (t3-2*t2+t)*h*m0 +
        (-2*t3+3*t2)*b.y + (t3-t2)*h*m1;
}
inline bool ValidWheel(const ColorWheel& wheel) noexcept {
    if (!std::isfinite(wheel.strength) || wheel.strength < 0.0 || wheel.strength > 1.0) return false;
    for (double v : wheel.offset) if (!std::isfinite(v) || v < -1.0 || v > 1.0) return false;
    return true;
}
inline bool Valid(const ColorGradingParameters& p) noexcept {
    if (!ValidCurve(p.master) || !ValidCurve(p.red) || !ValidCurve(p.green) ||
        !ValidCurve(p.blue) || !ValidCurve(p.luma) ||
        !ValidWheel(p.shadows) || !ValidWheel(p.midtones) || !ValidWheel(p.highlights) ||
        p.lutReference.size() > 4096 || !std::isfinite(p.lutIntensity) ||
        p.lutIntensity < 0.0 || p.lutIntensity > 1.0 ||
        static_cast<unsigned>(p.lutInterpolation) > static_cast<unsigned>(CubeInterpolation::Tetrahedral)) return false;
    for (const auto& h : p.hueBands)
        if (!std::isfinite(h.centerDegrees) || !std::isfinite(h.widthDegrees) ||
            !std::isfinite(h.hueShiftDegrees) || !std::isfinite(h.saturation) || !std::isfinite(h.luma) ||
            h.centerDegrees < 0.0 || h.centerDegrees >= 360.0 || h.widthDegrees < 1.0 ||
            h.widthDegrees > 180.0 || h.hueShiftDegrees < -180.0 || h.hueShiftDegrees > 180.0 ||
            h.saturation < 0.0 || h.saturation > 3.0 || h.luma < 0.0 || h.luma > 3.0) return false;
    return true;
}
inline bool IsNeutral(const ColorGradingParameters& p) noexcept {
    const auto identity=[](const ColorCurve& c) {
        return c.points.size()==2 && c.points[0].x==0.0 && c.points[0].y==0.0 &&
            c.points[1].x==1.0 && c.points[1].y==1.0;
    };
    const auto neutralWheel=[](const ColorWheel& w) {
        return w.strength==0.0 && w.offset[0]==0.0 && w.offset[1]==0.0 && w.offset[2]==0.0;
    };
    if(!identity(p.master)||!identity(p.red)||!identity(p.green)||!identity(p.blue)||!identity(p.luma)||
        !neutralWheel(p.shadows)||!neutralWheel(p.midtones)||!neutralWheel(p.highlights)||!p.lutReference.empty()) return false;
    for(const auto& h:p.hueBands)
        if(h.hueShiftDegrees!=0.0||h.saturation!=1.0||h.luma!=1.0) return false;
    return true;
}
inline double HueDegrees(double r, double g, double b) noexcept {
    const double mx = (std::max)({r,g,b}), mn = (std::min)({r,g,b}), d = mx-mn;
    if (d <= 1e-12) return 0.0;
    double h = mx == r ? 60.0 * std::fmod((g-b)/d,6.0) :
        mx == g ? 60.0 * ((b-r)/d+2.0) : 60.0 * ((r-g)/d+4.0);
    return h < 0.0 ? h + 360.0 : h;
}
inline std::array<double,3> RotateHue(double r,double g,double b,double degrees) noexcept {
    const double mx=(std::max)({r,g,b}), mn=(std::min)({r,g,b}), d=mx-mn;
    const double h=HueDegrees(r,g,b)+degrees, s=mx<=1e-12?0.0:d/mx, v=mx;
    const double sector=std::fmod((h+3600.0),360.0)/60.0;
    const int i=static_cast<int>(sector); const double f=sector-i;
    const double p=v*(1-s), q=v*(1-s*f), t=v*(1-s*(1-f));
    switch(i){case 0:return {v,t,p};case 1:return {q,v,p};case 2:return {p,v,t};case 3:return {p,q,v};case 4:return {t,p,v};default:return {v,p,q};}
}
}

inline std::shared_ptr<const CubeLut> ResolveCubeLut(const std::string& reference) {
    if (reference.empty()) return {};
    struct Entry { std::filesystem::file_time_type modified{}; std::shared_ptr<const CubeLut> lut; };
    static std::mutex mutex;
    static std::unordered_map<std::string, Entry> cache;
    std::error_code ec;
    const auto modified = std::filesystem::last_write_time(std::filesystem::path(reference), ec);
    if (ec) return {};
    std::lock_guard<std::mutex> lock(mutex);
    const auto found = cache.find(reference);
    if (found != cache.end() && found->second.modified == modified) return found->second.lut;
    std::ifstream file(reference);
    if (!file) { cache.erase(reference); return {}; }
    auto lut = std::make_shared<CubeLut>();
    if (!lut->Parse(file)) { cache.erase(reference); return {}; }
    cache[reference] = Entry{modified, lut};
    return lut;
}

inline bool ApplyColorGrading(const Media::DecodedSample& input,
    const ColorGradingParameters& p, Media::DecodedSample& output,
    const CubeLut* lut = nullptr, CubeInterpolation interpolation = CubeInterpolation::Tetrahedral,
    double lutIntensity = 1.0) noexcept {
    output = {};
    if (!ColorGradingDetail::Valid(p) || !std::isfinite(lutIntensity) ||
        lutIntensity < 0.0 || lutIntensity > 1.0 ||
        input.kind != Media::DecoderStreamKind::Video || input.width == 0 || input.height == 0 ||
        input.strideBytes <= 0 || static_cast<std::uint64_t>(input.strideBytes) <
            static_cast<std::uint64_t>(input.width)*4U ||
        static_cast<std::uint64_t>(input.strideBytes)*input.height > input.data.size()) return false;
    try {
        std::shared_ptr<const CubeLut> resolved;
        if (!p.lutReference.empty() && !lut) {
            resolved = ResolveCubeLut(p.lutReference);
            lut = resolved.get();
        }
        if (!p.lutReference.empty() && (!lut || !lut->IsValid())) return false;
        if (p.lutReference.empty()) lut = nullptr;
        lutIntensity = p.lutIntensity;
        interpolation = p.lutInterpolation;
        output = input;
        for (std::uint32_t y=0;y<input.height;++y) for(std::uint32_t x=0;x<input.width;++x) {
            const auto offset=static_cast<std::size_t>(y)*input.strideBytes+static_cast<std::size_t>(x)*4U;
            const auto* src=reinterpret_cast<const std::uint8_t*>(input.data.data()+offset);
            auto* dst=reinterpret_cast<std::uint8_t*>(output.data.data()+offset);
            std::array<double,3> rgb{ColorScience::SrgbToLinear(src[2]/255.0),
                ColorScience::SrgbToLinear(src[1]/255.0),ColorScience::SrgbToLinear(src[0]/255.0)};
            for(double& c:rgb)c=ColorGradingDetail::EvaluateCurve(p.master,c);
            rgb[0]=ColorGradingDetail::EvaluateCurve(p.red,rgb[0]);
            rgb[1]=ColorGradingDetail::EvaluateCurve(p.green,rgb[1]);
            rgb[2]=ColorGradingDetail::EvaluateCurve(p.blue,rgb[2]);
            const double luma=0.2126*rgb[0]+0.7152*rgb[1]+0.0722*rgb[2];
            const double shadow=std::pow((std::clamp)(1.0-luma,0.0,1.0),2.0);
            const double highlight=std::pow((std::clamp)(luma,0.0,1.0),2.0);
            const double mid=(std::max)(0.0,1.0-shadow-highlight);
            const std::array<double,3> weights{shadow,mid,highlight};
            const std::array<const ColorWheel*,3> wheels{&p.shadows,&p.midtones,&p.highlights};
            for(std::size_t w=0;w<3;++w) for(std::size_t c=0;c<3;++c)
                rgb[c]=(rgb[c]+wheels[w]->offset[c]*weights[w]*wheels[w]->strength);
            const double currentLuma=0.2126*rgb[0]+0.7152*rgb[1]+0.0722*rgb[2];
            const double curvedLuma=ColorGradingDetail::EvaluateCurve(p.luma,(std::clamp)(currentLuma,0.0,1.0));
            if(currentLuma>1e-9) for(double& c:rgb)c*=curvedLuma/currentLuma;
            const double hue=ColorGradingDetail::HueDegrees(rgb[0],rgb[1],rgb[2]);
            double total=0.0, hueShift=0.0, satScale=1.0, lumaScale=1.0;
            for(const auto& band:p.hueBands) {
                double delta=std::abs(hue-band.centerDegrees); delta=(std::min)(delta,360.0-delta);
                const double q=(std::max)(0.0,1.0-delta/band.widthDegrees);
                const double weight=q*q*(3.0-2.0*q);
                total+=weight; hueShift+=band.hueShiftDegrees*weight;
                satScale+=(band.saturation-1.0)*weight; lumaScale+=(band.luma-1.0)*weight;
            }
            if(total>1e-9) { hueShift/=total; satScale=1.0+(satScale-1.0)/total; lumaScale=1.0+(lumaScale-1.0)/total; }
            rgb=ColorGradingDetail::RotateHue(rgb[0],rgb[1],rgb[2],hueShift);
            const double gradedLuma=0.2126*rgb[0]+0.7152*rgb[1]+0.0722*rgb[2];
            for(double& c:rgb)c=(gradedLuma+(c-gradedLuma)*satScale)*lumaScale;
            if(lut && lut->IsValid() && lutIntensity>0.0) {
                const auto mapped=lut->Apply(rgb,interpolation);
                for(std::size_t c=0;c<3;++c)rgb[c]=rgb[c]*(1.0-lutIntensity)+mapped[c]*lutIntensity;
            }
            dst[2]=static_cast<std::uint8_t>(std::lround((std::clamp)(ColorScience::LinearToSrgb(rgb[0]),0.0,1.0)*255.0));
            dst[1]=static_cast<std::uint8_t>(std::lround((std::clamp)(ColorScience::LinearToSrgb(rgb[1]),0.0,1.0)*255.0));
            dst[0]=static_cast<std::uint8_t>(std::lround((std::clamp)(ColorScience::LinearToSrgb(rgb[2]),0.0,1.0)*255.0));
            dst[3]=src[3];
        }
        return true;
    } catch(...) { output={}; return false; }
}

} // namespace GPlatform::Timeline
