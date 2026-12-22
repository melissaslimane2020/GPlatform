#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
struct Pixel { double r{}, g{}, b{}; };
struct Image { std::size_t width{}, height{}; std::vector<Pixel> pixels; };
struct Diff {
    bool dimensionsMatch{};
    double meanAbsoluteError{};
    double rootMeanSquareError{};
    double maximumChannelError{};
    double psnr{};
    std::size_t changedPixels{};
    std::size_t channelCount{};
};

constexpr double PixelThreshold = 0.02;
constexpr std::array<const char*, 5> SceneNames{
    "materials", "lighting", "shadows", "transparency", "depth"
};

double SrgbToLinear(double value) {
    value = std::clamp(value, 0.0, 1.0);
    return value <= 0.04045 ? value / 12.92
        : std::pow((value + 0.055) / 1.055, 2.4);
}
bool Token(std::istream& stream, std::string& token) {
    token.clear();
    char ch{};
    while (stream.get(ch)) {
        if (std::isspace(static_cast<unsigned char>(ch))) continue;
        if (ch == '#') {
            std::string comment;
            std::getline(stream, comment);
            continue;
        }
        token.push_back(ch);
        break;
    }
    while (stream.get(ch)) {
        if (std::isspace(static_cast<unsigned char>(ch))) break;
        if (ch == '#') {
            std::string comment;
            std::getline(stream, comment);
            break;
        }
        token.push_back(ch);
    }
    return !token.empty();
}
bool ReadPpm(const std::filesystem::path& path, Image& image, std::string& error) {
    std::ifstream stream(path);
    if (!stream) { error = "cannot open " + path.string(); return false; }
    std::string token;
    if (!Token(stream, token) || token != "P3") {
        error = "expected ASCII P3 PPM: " + path.string(); return false;
    }
    try {
        if (!Token(stream, token)) throw std::runtime_error("missing width");
        image.width = std::stoul(token);
        if (!Token(stream, token)) throw std::runtime_error("missing height");
        image.height = std::stoul(token);
        if (!Token(stream, token) || std::stoi(token) != 255)
            throw std::runtime_error("only 8-bit P3 PPM is supported");
    } catch (const std::exception& exception) {
        error = path.string() + ": " + exception.what(); return false;
    }
    if (image.width == 0 || image.height == 0 || image.width > 4096 ||
        image.height > 4096 || image.width > 16'777'216 / image.height) {
        error = "invalid or excessive image dimensions: " + path.string(); return false;
    }
    image.pixels.clear();
    image.pixels.reserve(image.width * image.height);
    for (std::size_t i = 0; i < image.width * image.height; ++i) {
        int channels[3]{};
        for (int& channel : channels) {
            if (!Token(stream, token)) { error = "truncated pixel data: " + path.string(); return false; }
            try { channel = std::stoi(token); }
            catch (...) { error = "invalid channel value: " + path.string(); return false; }
            if (channel < 0 || channel > 255) {
                error = "channel outside [0,255]: " + path.string(); return false;
            }
        }
        image.pixels.push_back({SrgbToLinear(channels[0] / 255.0),
            SrgbToLinear(channels[1] / 255.0), SrgbToLinear(channels[2] / 255.0)});
    }
    if (Token(stream, token)) { error = "unexpected trailing pixel data: " + path.string(); return false; }
    return true;
}
Diff Compare(const Image& reference, const Image& candidate) {
    Diff diff{};
    diff.dimensionsMatch = reference.width == candidate.width &&
        reference.height == candidate.height && reference.pixels.size() == candidate.pixels.size();
    if (!diff.dimensionsMatch || reference.pixels.empty()) return diff;
    double squaredError = 0.0;
    double absoluteError = 0.0;
    for (std::size_t i = 0; i < reference.pixels.size(); ++i) {
        const Pixel& a = reference.pixels[i];
        const Pixel& b = candidate.pixels[i];
        const std::array<double, 3> errors{
            std::abs(a.r - b.r), std::abs(a.g - b.g), std::abs(a.b - b.b)};
        bool changed = false;
        for (double error : errors) {
            absoluteError += error;
            squaredError += error * error;
            diff.maximumChannelError = std::max(diff.maximumChannelError, error);
            changed = changed || error > PixelThreshold;
            ++diff.channelCount;
        }
        if (changed) ++diff.changedPixels;
    }
    diff.meanAbsoluteError = absoluteError / static_cast<double>(diff.channelCount);
    diff.rootMeanSquareError = std::sqrt(squaredError / static_cast<double>(diff.channelCount));
    diff.psnr = squaredError == 0.0 ? std::numeric_limits<double>::infinity()
        : 10.0 * std::log10(1.0 / (squaredError / static_cast<double>(diff.channelCount)));
    return diff;
}
bool WriteDiffPpm(const std::filesystem::path& path, const Image& reference,
                  const Image& candidate, const Diff& diff) {
    std::ofstream stream(path);
    if (!stream) return false;
    stream << "P3\n" << reference.width << ' ' << reference.height << "\n255\n";
    if (!diff.dimensionsMatch) return false;
    for (std::size_t i = 0; i < reference.pixels.size(); ++i) {
        const Pixel& a = reference.pixels[i];
        const Pixel& b = candidate.pixels[i];
        const double error = std::max({std::abs(a.r-b.r), std::abs(a.g-b.g), std::abs(a.b-b.b)});
        const int intensity = static_cast<int>(std::lround(255.0 * std::clamp(error / 0.25, 0.0, 1.0)));
        stream << intensity << ' ' << 0 << ' ' << 0 << ((i + 1) % reference.width ? ' ' : '\n');
    }
    return static_cast<bool>(stream);
}
bool WriteReport(const std::filesystem::path& path, const std::string& scene,
                 const std::filesystem::path& referencePath,
                 const std::filesystem::path& candidatePath, const Diff& diff,
                 bool passed, const std::string& mode) {
    std::ofstream stream(path);
    if (!stream) return false;
    stream << std::setprecision(10)
        << "{\n"
        << "  \"schema\": \"gplatform.visual-regression.v1\",\n"
        << "  \"scene\": \"" << scene << "\",\n"
        << "  \"mode\": \"" << mode << "\",\n"
        << "  \"reference\": \"" << referencePath.generic_string() << "\",\n"
        << "  \"candidate\": \"" << candidatePath.generic_string() << "\",\n"
        << "  \"dimensions_match\": " << (diff.dimensionsMatch ? "true" : "false") << ",\n"
        << "  \"mean_absolute_error_linear\": " << diff.meanAbsoluteError << ",\n"
        << "  \"root_mean_square_error_linear\": " << diff.rootMeanSquareError << ",\n"
        << "  \"maximum_channel_error_linear\": " << diff.maximumChannelError << ",\n"
        << "  \"psnr_db\": ";
    if (std::isinf(diff.psnr)) stream << "\"infinity\"";
    else stream << diff.psnr;
    stream << ",\n"
        << "  \"changed_pixels\": " << diff.changedPixels << ",\n"
        << "  \"pixel_threshold_linear\": " << PixelThreshold << ",\n"
        << "  \"passed\": " << (passed ? "true" : "false") << "\n}\n";
    return static_cast<bool>(stream);
}
bool Check(bool condition, const std::string& message) {
    if (!condition) std::cerr << "FAIL: " << message << '\n';
    return condition;
}
bool Run(int argc, char** argv) {
    const std::filesystem::path fixtureDirectory = GPLATFORM_VISUAL_REGRESSION_FIXTURE_DIR;
    std::filesystem::path artifactDirectory = GPLATFORM_VISUAL_REGRESSION_ARTIFACT_DIR;
    std::filesystem::path candidateDirectory;
    bool externalCandidates = false;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--candidate-dir" && i + 1 < argc) {
            candidateDirectory = argv[++i];
            externalCandidates = true;
        } else if (argument == "--artifact-dir" && i + 1 < argc) {
            artifactDirectory = argv[++i];
        } else {
            std::cerr << "Usage: VisualRegressionTests [--candidate-dir DIR] [--artifact-dir DIR]\n";
            return false;
        }
    }
    std::error_code filesystemError;
    std::filesystem::create_directories(artifactDirectory, filesystemError);
    if (filesystemError) {
        std::cerr << "Cannot create artifact directory: " << filesystemError.message() << '\n';
        return false;
    }

    bool success = true;
    std::size_t passedScenes = 0;
    std::size_t failedScenes = 0;
    for (const char* scene : SceneNames) {
        const auto referencePath = fixtureDirectory / (std::string(scene) + ".ppm");
        const auto candidatePath = externalCandidates
            ? candidateDirectory / (std::string(scene) + ".ppm") : referencePath;
        Image reference, candidate;
        std::string error;
        const auto diffPath = artifactDirectory / (std::string(scene) + ".diff.ppm");
        const auto reportPath = artifactDirectory / (std::string(scene) + ".report.json");
        if (!ReadPpm(referencePath, reference, error)) {
            std::cerr << "ERROR: " << error << '\n';
            (void)WriteReport(reportPath, scene, referencePath, candidatePath, Diff{}, false,
                externalCandidates ? "renderer-capture" : "golden-self-check");
            success = false; ++failedScenes; continue;
        }
        if (!ReadPpm(candidatePath, candidate, error)) {
            std::cerr << "ERROR: " << error << '\n';
            (void)WriteReport(reportPath, scene, referencePath, candidatePath, Diff{}, false,
                externalCandidates ? "renderer-capture" : "golden-self-check");
            success = false; ++failedScenes; continue;
        }
        const Diff diff = Compare(reference, candidate);
        const bool passed = diff.dimensionsMatch && diff.maximumChannelError <= PixelThreshold &&
            diff.meanAbsoluteError <= 0.005;
        if (diff.dimensionsMatch && !WriteDiffPpm(diffPath, reference, candidate, diff)) {
            std::cerr << "ERROR: could not write diff image " << diffPath << '\n';
            success = false;
        }
        if (!WriteReport(reportPath, scene, referencePath, candidatePath, diff, passed,
                         externalCandidates ? "renderer-capture" : "golden-self-check")) {
            std::cerr << "ERROR: could not write report " << reportPath << '\n';
            success = false;
        }
        if (passed) {
            ++passedScenes;
        } else {
            ++failedScenes;
            success = false;
        }
        std::cout << scene << ": " << (passed ? "PASS" : "FAIL")
            << " MAE=" << diff.meanAbsoluteError
            << " max=" << diff.maximumChannelError
            << " changed=" << diff.changedPixels
            << " PSNR=" << diff.psnr << " dB\n";
    }

    // Prove the comparator rejects a real pixel regression, not merely malformed input.
    Image reference, corrupted;
    std::string error;
    if (ReadPpm(fixtureDirectory / "materials.ppm", reference, error)) {
        corrupted = reference;
        for (Pixel& pixel : corrupted.pixels) pixel = {1.0, 0.0, 1.0};
        const Diff regression = Compare(reference, corrupted);
        success &= Check(regression.maximumChannelError > PixelThreshold &&
            regression.changedPixels == reference.pixels.size(),
            "large material-color regression must be detected");
    } else {
        success &= Check(false, "material fixture must be readable for comparator self-test: " + error);
    }
    std::cout << "Visual regression summary: " << passedScenes << " passed, "
        << failedScenes << " failed; artifacts: " << artifactDirectory << '\n';
    return success;
}
}
int main(int argc, char** argv) { return Run(argc, argv) ? 0 : 1; }
