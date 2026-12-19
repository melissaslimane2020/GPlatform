#include "GPlatform/Configuration/ConfigurationAuthenticator.hpp"
#include <filesystem>
#include <fstream>
#include <iterator>
#include <cerrno>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#else
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#endif
#include <system_error>
#include "GPlatform/Configuration/PlatformPaths.hpp"

namespace GPlatform::Configuration {
namespace {
bool FillCryptographicRandom(std::string& bytes) {
#if defined(_WIN32)
    return BCryptGenRandom(nullptr,reinterpret_cast<PUCHAR>(bytes.data()),
        static_cast<ULONG>(bytes.size()),BCRYPT_USE_SYSTEM_PREFERRED_RNG)==0;
#else
    const int fd=::open("/dev/urandom",O_RDONLY|O_CLOEXEC);
    if(fd<0)return false;
    std::size_t offset=0;
    while(offset<bytes.size()){
        const auto count=::read(fd,bytes.data()+offset,bytes.size()-offset);
        if(count<0&&errno==EINTR)continue;
        if(count<=0){::close(fd);return false;}
        offset+=static_cast<std::size_t>(count);
    }
    ::close(fd);return true;
#endif
}
bool FlushProtectedKeyFile(const std::string& path) {
#if defined(_WIN32)
    HANDLE file=::CreateFileW(std::filesystem::path(path).c_str(),GENERIC_READ|GENERIC_WRITE,
        0,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file==INVALID_HANDLE_VALUE)return false;
    FILE_ATTRIBUTE_TAG_INFO info{};
    const bool safe=::GetFileInformationByHandleEx(file,FileAttributeTagInfo,&info,sizeof(info))&&
        (info.FileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))==0;
    const bool flushed=safe&&::FlushFileBuffers(file)!=FALSE;::CloseHandle(file);return flushed;
#else
    const int fd=::open(path.c_str(),O_RDWR|O_CLOEXEC|O_NOFOLLOW);
    if(fd<0)return false;
    struct stat info{};const bool safe=::fstat(fd,&info)==0&&S_ISREG(info.st_mode)&&info.st_uid==::geteuid();
    const bool flushed=safe&&::fchmod(fd,0600)==0&&::fsync(fd)==0;::close(fd);return flushed;
#endif
}
}

ConfigurationAuthenticator::ConfigurationAuthenticator(std::string path,
    std::shared_ptr<ConfigurationSecretProtector> protector)
    : protected_key_path_(std::move(path)), protector_(std::move(protector)) {}

bool ConfigurationAuthenticator::IsInitialized() const noexcept {
    std::lock_guard lock(mutex_);
    return initialized_;
}

ConfigurationAuthenticator::~ConfigurationAuthenticator() { Wipe(key_); }

void ConfigurationAuthenticator::Wipe(std::string& value) noexcept {
    volatile unsigned char* bytes=value.empty()?nullptr:reinterpret_cast<volatile unsigned char*>(value.data());
    for(std::size_t i=0;i<value.size();++i)bytes[i]=0;
    value.clear();
}

ConfigurationResult<void> ConfigurationAuthenticator::Initialize() {
    std::lock_guard lock(mutex_);
    if(initialized_)return {};
    if(protected_key_path_.empty()||!protector_)
        return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,
            "Authenticator requires a key path and platform secret protector");
    const auto parent=std::filesystem::path(protected_key_path_).parent_path();
    if(parent.empty())return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,
        "Protected integrity key must be stored inside an explicit private directory");
    auto privateDirectory=Platform::PreparePrivateDirectory(parent);
    if(!privateDirectory)return privateDirectory;
    std::error_code ec;
    if(std::filesystem::exists(protected_key_path_,ec)) {
        if(ec)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Io,"Cannot inspect protected integrity key file");
        std::ifstream input(protected_key_path_,std::ios::binary);
        if(!input)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Io,"Cannot read protected integrity key file");
        std::string ciphertext((std::istreambuf_iterator<char>(input)),std::istreambuf_iterator<char>());
        if(input.bad()||ciphertext.empty())return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Corrupt,"Protected integrity key file is empty or unreadable");
        auto unwrapped=protector_->Unprotect(ciphertext);
        if(!unwrapped)return unwrapped.Error();
        if(unwrapped.Value().size()!=32)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Corrupt,"Unwrapped integrity key has an invalid length");
        key_=std::move(unwrapped.Value());initialized_=true;return {};
    }
    if(ec)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Io,"Cannot inspect protected integrity key path");
    std::string generated(32,'\0');
    if(!FillCryptographicRandom(generated)) {
        Wipe(generated);
        return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Security,
            "Operating system cryptographic random source is unavailable");
    }
    auto wrapped=protector_->Protect(generated);
    if(!wrapped){Wipe(generated);return wrapped.Error();}
    const auto temporary=protected_key_path_+".tmp";
    {
        std::ofstream output(temporary,std::ios::binary|std::ios::trunc);
        if(!output){Wipe(generated);return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Io,"Cannot create protected integrity key file");}
        output.write(wrapped.Value().data(),static_cast<std::streamsize>(wrapped.Value().size()));
        output.flush();
        if(!output){Wipe(generated);return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Io,"Cannot persist protected integrity key file");}
    }
    if(!FlushProtectedKeyFile(temporary)) {
        std::filesystem::remove(temporary);
        Wipe(generated);
        return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Io,
            "Cannot flush protected integrity key file to storage");
    }
    std::filesystem::rename(temporary,protected_key_path_,ec);
    if(ec){std::filesystem::remove(temporary);Wipe(generated);return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Io,"Cannot publish protected integrity key file");}
    key_=std::move(generated);initialized_=true;return {};
}

std::string ConfigurationAuthenticator::CanonicalMessage(std::uint32_t version,
    std::string_view metadata,std::string_view payload) const {
    std::string message="GPlatform.Configuration.AuthenticatedEnvelope.v1\n";
    message+="format_version="+std::to_string(version)+"\n";
    message+="metadata_length="+std::to_string(metadata.size())+"\n";
    message.append(metadata.data(),metadata.size());
    message+="\npayload_length="+std::to_string(payload.size())+"\n";
    message.append(payload.data(),payload.size());
    return message;
}

ConfigurationResult<std::string> ConfigurationAuthenticator::Sign(std::uint32_t version,
    std::string_view metadata,std::string_view payload) const {
    std::lock_guard lock(mutex_);
    if(!initialized_||key_.size()!=32)return ConfigurationResult<std::string>::Failure(
        ConfigurationErrorCode::Security,"Authenticator is not initialized");
    return Integrity::HmacSha256Hex(key_,CanonicalMessage(version,metadata,payload));
}

ConfigurationResult<void> ConfigurationAuthenticator::Verify(std::uint32_t version,
    std::string_view metadata,std::string_view payload,std::string_view tag) const {
    auto expected=Sign(version,metadata,payload);
    if(!expected)return expected.Error();
    if(!Integrity::ConstantTimeHexEqual(expected.Value(),tag))
        return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Security,
            "Configuration authentication tag is invalid");
    return {};
}

} // namespace GPlatform::Configuration
