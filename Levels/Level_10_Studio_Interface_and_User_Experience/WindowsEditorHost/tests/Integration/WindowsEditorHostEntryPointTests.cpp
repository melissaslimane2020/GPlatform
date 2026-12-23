#include "GPlatform/Editor/WindowsEditorHost.hpp"

#include <objbase.h>

#include <cstdint>

namespace
{
    constexpr int ExpectedHostResult = 37;
    HINSTANCE observedInstance = nullptr;
    int observedShowCommand = 0;
    int hostInvocationCount = 0;
    bool hostObservedSta = false;
}

namespace GPlatform::Editor
{
    int RunWindowsEditorHost(HINSTANCE instance, int showCommand)
    {
        APTTYPE apartmentType{};
        APTTYPEQUALIFIER apartmentQualifier{};
        hostObservedSta =
            SUCCEEDED(CoGetApartmentType(&apartmentType, &apartmentQualifier)) &&
            apartmentType == APTTYPE_STA;
        observedInstance = instance;
        observedShowCommand = showCommand;
        ++hostInvocationCount;
        return ExpectedHostResult;
    }
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previousInstance,
    PWSTR commandLine, int showCommand);

int main()
{
    (void)previousInstance;
    (void)commandLine;
    const auto expectedInstance = reinterpret_cast<HINSTANCE>(
        static_cast<std::uintptr_t>(0x1234));
    constexpr int expectedShowCommand = SW_SHOW;

    const int result = wWinMain(expectedInstance, nullptr, nullptr, expectedShowCommand);

    if (result != ExpectedHostResult ||
        hostInvocationCount != 1 ||
        observedInstance != expectedInstance ||
        observedShowCommand != expectedShowCommand ||
        !hostObservedSta)
    {
        return 1;
    }

    APTTYPE apartmentType{};
    APTTYPEQUALIFIER apartmentQualifier{};
    if (CoGetApartmentType(&apartmentType, &apartmentQualifier) != CO_E_NOTINITIALIZED)
        return 2;

    return 0;
}
