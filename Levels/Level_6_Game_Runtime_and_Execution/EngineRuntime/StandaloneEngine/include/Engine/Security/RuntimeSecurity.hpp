#pragma once
#include "Engine/Core/Error.hpp"
#include <atomic>
#include <cstdint>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <utility>
namespace Engine {
enum class SecurityCapability : std::uint8_t { PluginLoad,PluginReload,PluginUnload,PluginInspect,RuntimeControl,FileRead,FileWrite,NetworkListen,NetworkConnect,ResourceAllocate,ConfigurationWrite,DiagnosticsRead,NativeCodeExecution };
class RuntimeSecurityAuthority;
class RuntimeSecurityContext final {
 friend class RuntimeSecurityAuthority;
 std::uint64_t authority_id_{};std::string principal_;
 RuntimeSecurityContext(std::uint64_t id,std::string p):authority_id_(id),principal_(std::move(p)){}
public:
 RuntimeSecurityContext()=default;
 std::string_view principal()const noexcept{return principal_;}
 explicit operator bool()const noexcept{return authority_id_!=0&&!principal_.empty();}
};
class RuntimeSecurityAuthority final {
public:
 struct Statistics{std::uint64_t allowed{},denied{},principal_count{};};
 RuntimeSecurityAuthority():id_(next_id_.fetch_add(1,std::memory_order_relaxed)){}
 RuntimeSecurityAuthority(const RuntimeSecurityAuthority&)=delete;RuntimeSecurityAuthority& operator=(const RuntimeSecurityAuthority&)=delete;
 Result<void> register_principal(std::string n){if(n.empty()||n.size()>128)return Result<void>::failure(ErrorCode::InvalidArgument,"Principal name must contain 1..128 bytes");std::lock_guard l(mutex_);if(!principals_.emplace(std::move(n),std::set<SecurityCapability>{}).second)return Result<void>::failure(ErrorCode::AlreadyExists,"Principal already exists");return Result<void>::success();}
 Result<void> revoke_principal(std::string_view n){std::lock_guard l(mutex_);if(!principals_.erase(std::string(n)))return Result<void>::failure(ErrorCode::NotFound,"Principal not found");return Result<void>::success();}
 Result<void> grant(std::string_view n,SecurityCapability c){if(!valid(c))return Result<void>::failure(ErrorCode::InvalidArgument,"Unknown security capability");std::lock_guard l(mutex_);auto i=principals_.find(n);if(i==principals_.end())return Result<void>::failure(ErrorCode::NotFound,"Principal not found");i->second.insert(c);return Result<void>::success();}
 Result<void> revoke(std::string_view n,SecurityCapability c){std::lock_guard l(mutex_);auto i=principals_.find(n);if(i==principals_.end())return Result<void>::failure(ErrorCode::NotFound,"Principal not found");i->second.erase(c);return Result<void>::success();}
 Result<RuntimeSecurityContext> issue_context(std::string_view n)const{std::lock_guard l(mutex_);auto i=principals_.find(n);if(i==principals_.end())return Result<RuntimeSecurityContext>::failure(ErrorCode::NotFound,"Principal not found");return Result<RuntimeSecurityContext>::success(RuntimeSecurityContext(id_,i->first));}
 Result<void> authorize(const RuntimeSecurityContext& c,SecurityCapability cap)const{std::lock_guard l(mutex_);auto i=principals_.find(c.principal_);if(c.authority_id_==id_&&i!=principals_.end()&&valid(cap)&&i->second.contains(cap)){allowed_.fetch_add(1,std::memory_order_relaxed);return Result<void>::success();}denied_.fetch_add(1,std::memory_order_relaxed);return Result<void>::failure(ErrorCode::InvalidState,"Runtime security policy denied the operation");}
 Statistics statistics()const{std::lock_guard l(mutex_);return{allowed_.load(std::memory_order_relaxed),denied_.load(std::memory_order_relaxed),principals_.size()};}
private:
 const std::uint64_t id_;inline static std::atomic<std::uint64_t> next_id_{1};mutable std::mutex mutex_;std::map<std::string,std::set<SecurityCapability>,std::less<>> principals_;mutable std::atomic<std::uint64_t> allowed_{0},denied_{0};
 static bool valid(SecurityCapability c)noexcept{return static_cast<unsigned>(c)<=static_cast<unsigned>(SecurityCapability::NativeCodeExecution);}
};
} // namespace Engine
