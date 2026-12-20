#pragma once
#include <algorithm>
#include <chrono>
#include <compare>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <utility>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>
namespace GPlatform::Subsystems {
struct SubsystemId{std::string value;explicit SubsystemId(std::string v={}):value(std::move(v)){}bool valid()const noexcept{return !value.empty()&&value.size()<=128;}friend bool operator==(const SubsystemId&,const SubsystemId&)=default;friend bool operator<(const SubsystemId&a,const SubsystemId&b){return a.value<b.value;}};
struct SubsystemVersion{std::uint32_t major{},minor{},patch{};friend auto operator<=>(const SubsystemVersion&,const SubsystemVersion&)=default;static std::optional<SubsystemVersion> Parse(std::string_view);std::string ToString()const;};
enum class LifecycleState{Registered,Initialized,Running,Stopping,Stopped,Failed,Quarantined};
constexpr bool IsValidLifecycleTransition(LifecycleState from,LifecycleState to)noexcept{
 if(from==to)return true;
 switch(from){
  case LifecycleState::Registered:return to==LifecycleState::Initialized||to==LifecycleState::Failed||to==LifecycleState::Quarantined;
  case LifecycleState::Initialized:return to==LifecycleState::Running||to==LifecycleState::Stopping||to==LifecycleState::Stopped||to==LifecycleState::Failed||to==LifecycleState::Quarantined;
  case LifecycleState::Running:return to==LifecycleState::Stopping||to==LifecycleState::Failed;
  case LifecycleState::Stopping:return to==LifecycleState::Initialized||to==LifecycleState::Stopped||to==LifecycleState::Failed;
  case LifecycleState::Stopped:return to==LifecycleState::Registered||to==LifecycleState::Quarantined;
  case LifecycleState::Failed:return to==LifecycleState::Stopping||to==LifecycleState::Stopped||to==LifecycleState::Registered||to==LifecycleState::Quarantined;
  case LifecycleState::Quarantined:return to==LifecycleState::Registered;
 }
 return false;
}
enum class DependencyKind{Required,Optional};
enum class ErrorCode{InvalidArgument,AlreadyExists,NotFound,MissingDependency,VersionMismatch,PlatformMismatch,CycleDetected,InvalidState,CallbackFailed,Busy};
struct SubsystemError{ErrorCode code{ErrorCode::InvalidArgument};std::string message,subsystem;std::vector<std::string> recovery_failures;};
template<class T>class Result{std::optional<T>v_;std::optional<SubsystemError>e_;public:static Result Success(T v){Result r;r.v_=std::move(v);return r;}static Result Failure(SubsystemError e){Result r;r.e_=std::move(e);return r;}explicit operator bool()const{return v_.has_value();}T&Value(){return v_.value();}const T&Value()const{return v_.value();}const SubsystemError&Error()const{return e_.value();}};
template<>class Result<void>{bool ok_{true};std::optional<SubsystemError>e_;public:static Result Success(){return{};}static Result Failure(SubsystemError e){Result r;r.ok_=false;r.e_=std::move(e);return r;}explicit operator bool()const{return ok_;}const SubsystemError&Error()const{return e_.value();}};
struct SubsystemPlatformConstraints{std::set<std::string>allowed_platforms,required_capabilities;bool Allows(std::string_view,const std::set<std::string>&)const;};
struct SubsystemDependency{SubsystemId id;DependencyKind kind{DependencyKind::Required};std::optional<SubsystemVersion>minimum,maximum;};
struct LifecycleCallbacks{std::function<Result<void>()>initialize,start;std::function<void()>stop,shutdown;};
struct SubsystemDescriptor{SubsystemId id;SubsystemVersion version;std::string description;SubsystemPlatformConstraints platform;std::vector<SubsystemDependency>dependencies;LifecycleCallbacks lifecycle;};
struct DependencyStage{std::vector<SubsystemId>subsystems;};
struct DependencyPlan{std::vector<SubsystemId>startup_order,shutdown_order;std::vector<DependencyStage>stages;std::map<SubsystemId,std::vector<SubsystemId>>ordering_reasons,dependents;std::vector<std::string>diagnostics;std::uint64_t registry_revision{};};
struct SubsystemSnapshot{SubsystemId id;SubsystemVersion version;LifecycleState state{LifecycleState::Registered};};
struct SubsystemMetric{SubsystemId id;std::chrono::nanoseconds initialize_time{},start_time{},stop_time{},shutdown_time{};std::uint64_t failures{};};
struct SubsystemFailure{SubsystemId id;SubsystemError error;std::uint64_t sequence{};};
}
