#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

namespace {
struct Pixel { double r{}, g{}, b{}; };
struct Image { std::size_t width{}, height{}; std::vector<Pixel> pixels; };
struct Tolerance { double maxChannelLinear; double meanAbsoluteLinear; };

enum class Backend { D3D11, D3D12, Vulkan, GLES };

Tolerance ToleranceFor(Backend backend) {
    // Tolerances are measured after sRGB EOTF, in linear-light RGB.
    switch (backend) {
        case Backend::D3D11: return {0.0040, 0.0010};
        case Backend::D3D12: return {0.0040, 0.0010};
        case Backend::Vulkan: return {0.0080, 0.0020};
        case Backend::GLES: return {0.0120, 0.0030};
    }
    return {};
}
double SrgbToLinear(double value) {
    value = std::clamp(value, 0.0, 1.0);
    return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
}
bool ReadP3(const std::filesystem::path& path, Image& image) {
    std::ifstream in(path);
    if (!in) return false;
    std::string magic;
    int maxValue{};
    if (!(in >> magic >> image.width >> image.height >> maxValue) ||
        magic != "P3" || image.width == 0 || image.height == 0 ||
        image.width > 4096 || image.height > 4096 || maxValue != 255) return false;
    image.pixels.clear();
    image.pixels.reserve(image.width * image.height);
    for (std::size_t i = 0; i < image.width * image.height; ++i) {
        int r{}, g{}, b{};
        if (!(in >> r >> g >> b) || r < 0 || r > 255 || g < 0 || g > 255 || b < 0 || b > 255)
            return false;
        image.pixels.push_back({SrgbToLinear(r / 255.0), SrgbToLinear(g / 255.0), SrgbToLinear(b / 255.0)});
    }
    std::string extra;
    return !(in >> extra);
}
struct Report { bool passed{}; double maxError{}; double meanError{}; std::size_t overLimit{}; };
Report Compare(const Image& reference, const Image& candidate, Tolerance tolerance) {
    Report report{};
    if (reference.width != candidate.width || reference.height != candidate.height ||
        reference.pixels.size() != candidate.pixels.size() || reference.pixels.empty()) return report;
    double total{};
    for (std::size_t i = 0; i < reference.pixels.size(); ++i) {
        const auto& a = reference.pixels[i];
        const auto& b = candidate.pixels[i];
        const std::array<double,3> errors{std::abs(a.r-b.r), std::abs(a.g-b.g), std::abs(a.b-b.b)};
        for (double error : errors) {
            report.maxError = std::max(report.maxError, error);
            total += error;
            if (error > tolerance.maxChannelLinear) ++report.overLimit;
        }
    }
    report.meanError = total / (reference.pixels.size() * 3.0);
    report.passed = report.overLimit == 0 && report.meanError <= tolerance.meanAbsoluteLinear;
    return report;
}
Image Solid(std::size_t w, std::size_t h, Pixel p) {
    return {w,h,std::vector<Pixel>(w*h,p)};
}
bool Check(bool condition, const char* message) {
    if (!condition) std::cerr << "FAIL: " << message << '\n';
    return condition;
}
bool Run() {
    bool ok = true;
    const auto root = std::filesystem::path(GPLATFORM_BACKEND_PARITY_FIXTURE_DIR);
    const std::array<const char*,3> scenes{"color_ramp.ppm","checkerboard.ppm","occlusion_bands.ppm"};
    for (const char* scene : scenes) {
        Image golden;
        ok &= Check(ReadP3(root / scene, golden), scene);
        if (golden.pixels.empty()) continue;
        for (Backend backend : {Backend::D3D11,Backend::D3D12,Backend::Vulkan,Backend::GLES}) {
            const auto exact = Compare(golden,golden,ToleranceFor(backend));
            ok &= Check(exact.passed, "identical golden image must pass every backend profile");
            Image smallNoise = golden;
            for (auto& p : smallNoise.pixels) p.r = std::min(1.0,p.r + 0.001);
            ok &= Check(Compare(golden,smallNoise,ToleranceFor(backend)).passed,
                "small linear-light quantization noise must pass");
            Image regression = golden;
            for (auto& p : regression.pixels) p = {1.0,0.0,1.0};
            ok &= Check(!Compare(golden,regression,ToleranceFor(backend)).passed,
                "large color regression must fail");
        }
    }
    const auto d3d = ToleranceFor(Backend::D3D11);
    const auto gles = ToleranceFor(Backend::GLES);
    ok &= Check(d3d.maxChannelLinear < gles.maxChannelLinear,
        "backend tolerances must explicitly model GLES precision separately");
    Image a=Solid(2,2,{0,0,0}), b=Solid(1,4,{0,0,0});
    ok &= Check(!Compare(a,b,d3d).passed,"dimension mismatch must fail");
    return ok;
}
}
int main() { return Run() ? 0 : 1; }
