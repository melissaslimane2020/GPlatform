#include "GPlatform/Project/AssetCooker.hpp"

#include <iostream>
#include <string>

int wmain(const int argc, wchar_t** argv)
{
    if (argc != 4)
    {
        std::wcerr << L"Usage:\n  GPlatformCooker cook <project.gproj> <output.gpack>\n"
                      L"  GPlatformCooker extract <input.gpack> <output-directory>\n";
        return 2;
    }

    std::string error;
    bool success = false;
    const std::wstring command(argv[1]);
    if (command == L"cook")
        success = GPlatform::Project::AssetCooker::CookProject(argv[2], argv[3], &error);
    else if (command == L"extract")
        success = GPlatform::Project::AssetCooker::ExtractPackage(argv[2], argv[3], &error);
    else
    {
        std::wcerr << L"Unknown command. Use 'cook' or 'extract'.\n";
        return 2;
    }

    if (!success)
    {
        std::cerr << "GPlatformCooker: " << error << '\n';
        return 1;
    }
    std::wcout << L"GPlatform package operation completed successfully.\n";
    return 0;
}
