#include "GPlatform/Scene/CommandParameterExtractor.hpp"
#include "GPlatform/Scene/SceneCommandProcessor.hpp"

#include <cassert>
#include <cmath>

using namespace GPlatform::Scene;

int main()
{
    {
        const auto parsed = CommandParameterExtractor::Extract(
            L"height=180cm noseWidth=12mm rotation=90deg scale=1.25 strength=15% enabled=true label=\"Guard Alpha\" tint=#AABBCC");
        assert(parsed.Succeeded());
        assert(parsed.parameters.size() == 8);
        assert(parsed.Find(L"height")->type == CommandParameterType::Length);
        assert(std::abs(parsed.Find(L"height")->numericValue - 1.8) < 0.000001);
        assert(std::abs(parsed.Find(L"noseWidth")->numericValue - 0.012) < 0.000001);
        assert(std::abs(parsed.Find(L"rotation")->numericValue - 1.57079632679) < 0.000001);
        assert(parsed.Find(L"strength")->type == CommandParameterType::Percentage);
        assert(parsed.Find(L"enabled")->booleanValue);
        assert(parsed.Find(L"label")->rawValue == L"Guard Alpha");
        assert(parsed.Find(L"tint")->type == CommandParameterType::Color);
    }
    {
        const auto parsed = CommandParameterExtractor::Extract(L"x=1 x=2");
        assert(!parsed.Succeeded());
        assert(parsed.parameters.size() == 1);
    }
    {
        const auto parsed = CommandParameterExtractor::Extract(L"height=nan");
        assert(parsed.Succeeded());
        assert(parsed.Find(L"height")->type == CommandParameterType::String);
    }
    {
        const auto parsed = CommandParameterExtractor::Extract(L"height=180cm invalid=12qq");
        assert(parsed.Succeeded());
        assert(parsed.Find(L"invalid")->type == CommandParameterType::String);
    }
    {
        const auto parsed = CommandParameterExtractor::Extract(L"color=#12XZ89");
        assert(!parsed.Succeeded());
    }
    {
        const auto parsed = CommandParameterExtractor::Extract(L"name=\"unterminated");
        assert(!parsed.Succeeded());
    }
    return 0;
}
