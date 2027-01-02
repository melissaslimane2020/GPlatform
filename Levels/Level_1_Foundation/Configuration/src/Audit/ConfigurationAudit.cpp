#include "GPlatform/Configuration/ConfigurationAudit.hpp"
#include "GPlatform/Configuration/PlatformPaths.hpp"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <sstream>
#include <filesystem>
#include <iomanip>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace GPlatform::Configuration {
namespace {
std::string Hex(const std::string& value) {
    static constexpr char digits[]="0123456789abcdef";
    std::string out; out.reserve(value.size()*2);
    for(unsigned char c:value){out.push_back(digits[c>>4]);out.push_back(digits[c&15]);}
    return out;
}
bool Unhex(const std::string& value,std::string& out) {
    if(value.size()%2)return false;
    auto digit=[](char c)->int{if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;return -1;};
    out.clear();out.reserve(value.size()/2);
    for(std::size_t i=0;i<value.size();i+=2){int a=digit(value[i]),b=digit(value[i+1]);if(a<0||b<0)return false;out.push_back(static_cast<char>((a<<4)|b));}
    return true;
}
std::string CsvField(const std::string& value) {
    if (value.find_first_of(",\"\\r\\n") == std::string::npos) return value;
    std::string escaped = "\"";
    for (const char c : value) {
        if (c == '"') escaped.push_back('"');
        escaped.push_back(c);
    }
    escaped.push_back('"');
    return escaped;
}
const char* ResultName(ConfigurationAuditResult r) {
    switch(r){case ConfigurationAuditResult::Allowed:return "allowed";case ConfigurationAuditResult::Denied:return "denied";case ConfigurationAuditResult::Succeeded:return "succeeded";case ConfigurationAuditResult::Failed:return "failed";}
    return "failed";
}
bool ParseResult(const std::string& s,ConfigurationAuditResult& r) {
    if(s=="allowed")r=ConfigurationAuditResult::Allowed;else if(s=="denied")r=ConfigurationAuditResult::Denied;
    else if(s=="succeeded")r=ConfigurationAuditResult::Succeeded;else if(s=="failed")r=ConfigurationAuditResult::Failed;else return false;return true;
}
std::string Encode(const ConfigurationAuditEvent& e) {
    std::ostringstream out;out<<e.timestamp_unix_ms<<'\t'<<Hex(e.principal)<<'\t'<<Hex(e.organization)<<'\t'<<Hex(e.tenant)<<'\t'<<Hex(e.action)<<'\t'
      <<Hex(e.resource)<<'\t'<<ResultName(e.result)<<'\t'<<Hex(e.reason)<<'\t'
      <<Hex(e.correlation_id)<<'\t'<<e.revision<<'\n';return out.str();
}
bool Decode(const std::string& line,ConfigurationAuditEvent& e) {
    std::istringstream in(line);std::string ts,p,org,tenant,a,r,res,reason,corr,rev;
    if(!std::getline(in,ts,'\t')||!std::getline(in,p,'\t')||!std::getline(in,org,'\t')||!std::getline(in,tenant,'\t')||
       !std::getline(in,a,'\t')||!std::getline(in,r,'\t')||!std::getline(in,res,'\t')||!std::getline(in,reason,'\t')||
       !std::getline(in,corr,'\t')||!std::getline(in,rev))return false;
    try{e.timestamp_unix_ms=std::stoull(ts);e.revision=std::stoull(rev);}catch(...){return false;}
    return Unhex(p,e.principal)&&Unhex(org,e.organization)&&Unhex(tenant,e.tenant)&&Unhex(a,e.action)&&Unhex(r,e.resource)&&ParseResult(res,e.result)&&
      Unhex(reason,e.reason)&&Unhex(corr,e.correlation_id);
}
class FileAuditStore final:public ConfigurationAuditStore {
public:
 explicit FileAuditStore(std::string path):path_(std::move(path)){}
 bool IsDurable() const noexcept override { return true; }
 bool Append(const ConfigurationAuditEvent& event,std::string& error) override {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto privateDirectory=Platform::PreparePrivateDirectory(std::filesystem::path(path_).parent_path());
    if(!privateDirectory){error="audit_directory_not_private";return false;}
    const auto line=Encode(event);
#if defined(_WIN32)
    HANDLE file=::CreateFileW(std::filesystem::path(path_).c_str(),FILE_APPEND_DATA|FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file==INVALID_HANDLE_VALUE){error="audit_open_failed";return false;}
    FILE_ATTRIBUTE_TAG_INFO info{};
    const bool safe=::GetFileInformationByHandleEx(file,FileAttributeTagInfo,&info,sizeof(info))&&
        (info.FileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))==0;
    if(!safe){error="audit_file_reparse_or_directory";::CloseHandle(file);return false;}
    std::size_t offset=0;
    while(offset<line.size()){
        const auto chunk=static_cast<DWORD>(std::min<std::size_t>(line.size()-offset,MAXDWORD));
        DWORD written=0;
        if(!::WriteFile(file,line.data()+offset,chunk,&written,nullptr)||written==0){
            error="audit_write_failed";::CloseHandle(file);return false;
        }
        offset+=written;
    }
    const bool ok=::FlushFileBuffers(file)!=FALSE;::CloseHandle(file);
    if(!ok)error="audit_flush_failed";return ok;
#else
    const int fd=::open(path_.c_str(),O_WRONLY|O_CREAT|O_APPEND|O_CLOEXEC|O_NOFOLLOW,0600);
    if(fd<0){error="audit_open_failed";return false;}
    struct stat info{};
    if(::fstat(fd,&info)!=0||!S_ISREG(info.st_mode)||info.st_uid!=::geteuid()||::fchmod(fd,0600)!=0){
        error="audit_file_permissions_invalid";::close(fd);return false;
    }
    std::size_t offset=0;while(offset<line.size()){const auto n=::write(fd,line.data()+offset,line.size()-offset);if(n<=0){error="audit_write_failed";::close(fd);return false;}offset+=static_cast<std::size_t>(n);}
    const bool ok=::fsync(fd)==0;::close(fd);if(!ok)error="audit_flush_failed";return ok;
#endif
 }
 std::vector<ConfigurationAuditEvent> Query(std::uint64_t from,std::uint64_t to,std::size_t limit,std::string& error) const override {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto privateDirectory=Platform::PreparePrivateDirectory(std::filesystem::path(path_).parent_path());
    if(!privateDirectory){error="audit_directory_not_private";return {};}
    std::vector<ConfigurationAuditEvent> events;std::ifstream input(path_,std::ios::binary);
    if(!input){if(!std::filesystem::exists(path_))return events;error="audit_read_failed";return events;}
    std::string line;while(std::getline(input,line)){ConfigurationAuditEvent event;if(!Decode(line,event)){error="audit_record_corrupt";return {};}
      if(event.timestamp_unix_ms>=from&&(to==0||event.timestamp_unix_ms<=to)){events.push_back(std::move(event));if(limit&&events.size()>=limit)break;}}
    return events;
 }
 bool PruneBefore(std::uint64_t cutoff,std::string& error) override {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto privateDirectory=Platform::PreparePrivateDirectory(std::filesystem::path(path_).parent_path());
    if(!privateDirectory){error="audit_directory_not_private";return false;}std::string readError;auto events=Query(0,0,0,readError);if(!readError.empty()){error=readError;return false;}
    const auto temp=path_+".retention.tmp";{std::ofstream out(temp,std::ios::binary|std::ios::trunc);if(!out){error="audit_retention_open_failed";return false;}
      for(const auto&e:events)if(e.timestamp_unix_ms>=cutoff)out<<Encode(e);out.flush();if(!out){error="audit_retention_write_failed";return false;}}
    std::error_code ec;std::filesystem::rename(temp,path_,ec);if(ec){std::filesystem::remove(path_,ec);ec.clear();std::filesystem::rename(temp,path_,ec);}
    if(ec){error="audit_retention_publish_failed";return false;}return true;
 }
 bool Export(std::uint64_t from,std::uint64_t to,std::string& output,std::string& error) const override {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto events=Query(from,to,0,error);
    if(!error.empty())return false;
    std::ostringstream out;
    out << "timestamp_unix_ms,principal,organization,tenant,action,resource,result,reason,correlation_id,revision\\n";
    for (const auto& event : events) {
        out << event.timestamp_unix_ms << ','
            << CsvField(event.principal) << ','
            << CsvField(event.organization) << ','
            << CsvField(event.tenant) << ','
            << CsvField(event.action) << ','
            << CsvField(event.resource) << ','
            << ResultName(event.result) << ','
            << CsvField(event.reason) << ','
            << CsvField(event.correlation_id) << ','
            << event.revision << '\\n';
    }
    output=out.str();
    return true;
 }
private:
 std::string path_;mutable std::recursive_mutex mutex_;
};
}
std::shared_ptr<ConfigurationAuditStore> CreateFileConfigurationAuditStore(std::string path) {
 if(path.empty())return {};return std::make_shared<FileAuditStore>(std::move(path));
}
} // namespace GPlatform::Configuration
