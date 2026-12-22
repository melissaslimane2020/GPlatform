#include <algorithm>
#include <array>
#include <cmath>
#include <cctype>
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
bool ReadToken(std::istream& in, std::string& token) {
    token.clear();
    char ch{};
    while (in.get(ch)) {
        if (std::isspace(static_cast<unsigned char>(ch))) continue;
        if (ch == '#') {
            std::string ignored;
            std::getline(in, ignored);
            continue;
        }
        token.push_back(ch);
        break;
    }
    while (in.get(ch)) {
        if (std::isspace(static_cast<unsigned char>(ch))) break;
        if (ch == '#') {
            std::string ignored;
            std::getline(in, ignored);
            break;
        }
        token.push_back(ch);
    }
    return !token.empty();
}
bool ReadP3(const std::filesystem::path& path, Image& image) {
    std::ifstream in(path);
    if (!in) return false;
    std::string token;
    if (!ReadToken(in, token) || token != "P3" ||
        !ReadToken(in, token)) return false;
    try { image.width = static_cast<std::size_t>(std::stoul(token)); }
    catch (...) { return false; }
    if (!ReadToken(in, token)) return false;
    try { image.height = static_cast<std::size_t>(std::stoul(token)); }
    catch (...) { return false; }
    if (!ReadToken(in, token)) return false;
    int maxValue{};
    try { maxValue = std::stoi(token); } catch (...) { return false; }
    if (image.width == 0 || image.height == 0 || image.width > 4096 ||
        image.height > 4096 || maxValue != 255) return false;
    image.pixels.clear();
    image.pixels.reserve(image.width * image.height);
    for (std::size_t i = 0; i < image.width * image.height; ++i) {
        int channels[3]{};
        for (int& channel : channels) {
            if (!ReadToken(in, token)) return false;
            try { channel = std::stoi(token); } catch (...) { return false; }
            if (channel < 0 || channel > 255) return false;
        }
        image.pixels.push_back({SrgbToLinear(channels[0] / 255.0),
            SrgbToLinear(channels[1] / 255.0), SrgbToLinear(channels[2] / 255.0)});
    }
    return !ReadToken(in, token);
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
