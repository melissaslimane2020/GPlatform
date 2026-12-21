#pragma once
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>
namespace GPlatform::Events::Distributed {class SecurityProvider{public:virtual~SecurityProvider()=default;virtual bool Authenticate(std::string_view,std::span<const std::byte>)=0;virtual bool Authorize(std::string_view,std::string_view)=0;virtual bool ProvidesEmbeddedAuthentication()const noexcept{return false;}virtual bool ProtectFrame(std::string_view,std::string_view,std::span<const std::byte>,std::span<const std::byte>,std::vector<std::byte>&,std::string&e){e="Frame protection is not implemented";return false;}virtual bool VerifyFrame(std::string_view,std::string_view,std::span<const std::byte>,std::span<const std::byte>,std::string&e){e="Frame authentication is not implemented";return false;}virtual bool UnprotectFrame(std::string_view peer,std::string_view topic,std::span<const std::byte>proof,std::span<const std::byte>protectedFrame,std::vector<std::byte>&frame,std::string&e){if(!VerifyFrame(peer,topic,proof,protectedFrame,e))return false;frame.assign(protectedFrame.begin(),protectedFrame.end());return true;}};}