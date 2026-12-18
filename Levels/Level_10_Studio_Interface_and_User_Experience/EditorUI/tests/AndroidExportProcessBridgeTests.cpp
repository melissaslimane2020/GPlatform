#include "GPlatform/Editor/AndroidExportProcessBridge.hpp"

#include <iostream>
#include <string>

namespace
{
    int failures = 0;
    void Check(bool condition, const char* expression, int line)
    {
        if (!condition)
        {
            std::cerr << "FAIL line " << line << ": " << expression << '\n';
            ++failures;
        }
    }
}
#define CHECK(expression) Check((expression), #expression, __LINE__)

int main()
{
    using GPlatform::Editor::AndroidExportProcess;
    CHECK(AndroidExportProcess::QuoteWindowsArgument(L"plain") == L"plain");
    CHECK(AndroidExportProcess::QuoteWindowsArgument(L"two words") == L"\"two words\"");
    CHECK(AndroidExportProcess::QuoteWindowsArgument(L"") == L"\"\"");
    CHECK(AndroidExportProcess::QuoteWindowsArgument(L"quoted\"argument") == L"\"quoted\\\"argument\"");
    CHECK(AndroidExportProcess::QuoteWindowsArgument(L"C:\\folder with space\\") == L"\"C:\\folder with space\\\\\"");

    AndroidExportProcess process;
    CHECK(process.Poll() == GPlatform::Editor::AndroidExportProcessState::NotStarted);
    CHECK(process.Cancel());
    std::wstring error;
    GPlatform::Editor::AndroidExportRequest invalid{};
    CHECK(!process.StartOpenExistingProject(invalid, &error));
    CHECK(!error.empty());
    error.clear();
    CHECK(!process.StartScriptCommand({}, {}, {}, {}, {}, &error));
    CHECK(!error.empty());

    if (failures != 0)
    {
        std::cerr << failures << " Android export process bridge test(s) failed.\n";
        return 1;
    }
    std::cout << "All Android export process bridge tests passed.\n";
    return 0;
}
