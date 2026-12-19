#include "GPlatform/Configuration/ConfigurationAuthenticator.hpp"
#include <filesystem>
#include <fstream>
#include <random>
#include <system_error>

namespace GPlatform::Configuration {

ConfigurationAuthenticator::ConfigurationAuthenticator(std::string path,
    std::shared_ptr<ConfigurationSecretProtector> protector)
    : protected_key_path_(std::move(path)), protector_(std::move(protector)) {}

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
    std::random_device random;
    std::string generated(32,'\\0');
    for(auto& byte:generated)byte=static_cast<char>(random()&0xffu);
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
