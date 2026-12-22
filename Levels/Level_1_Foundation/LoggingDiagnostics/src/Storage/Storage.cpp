#include "GPlatform/Diagnostics/Core/DiagnosticsApi.hpp"
#include <sstream>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <unistd.h>
#endif
namespace GPlatform::Diagnostics {
DiagnosticResult<void> DiagnosticStorage::Ensure(){std::error_code ec;std::filesystem::create_directories(root_,ec);return ec?DiagnosticResult<void>{DiagnosticError::IoFailure,ec.message()}:DiagnosticResult<void>{};}
std::vector<std::filesystem::path> LogArchiveManager::FindArchives(const std::filesystem::path& directory,std::string_view prefix){
 std::vector<std::filesystem::path> result;std::error_code ec;if(!std::filesystem::exists(directory,ec))return result;
 for(const auto& entry:std::filesystem::directory_iterator(directory,ec)){if(ec)break;if(entry.is_regular_file()&&entry.path().filename().string().rfind(prefix,0)==0)result.push_back(entry.path());}
 std::sort(result.begin(),result.end());return result;
}
DiagnosticResult<std::size_t> LogRetentionManager::Apply(const std::filesystem::path& directory,std::string_view prefix,const LogRetentionPolicy& policy){
 auto files=LogArchiveManager::FindArchives(directory,prefix);
 std::sort(files.begin(),files.end(),[](const auto&a,const auto&b){std::error_code ea,eb;return std::filesystem::last_write_time(a,ea)>std::filesystem::last_write_time(b,eb);});
 std::uintmax_t retainedBytes=0;std::size_t removed=0;const auto now=std::filesystem::file_time_type::clock::now();
 for(const auto& file:files){std::error_code ec;const auto size=std::filesystem::file_size(file,ec);if(ec)continue;const bool expired=(now-std::filesystem::last_write_time(file,ec))>policy.maxAge;if(expired||retainedBytes+size>policy.maxTotalBytes){std::filesystem::remove(file,ec);if(!ec)++removed;}else retainedBytes+=size;}
 return removed;
}
}
