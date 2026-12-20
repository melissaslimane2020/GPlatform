#pragma once
#include "LifecycleOrchestrator.hpp"
namespace GPlatform::Subsystems {
class SubsystemConfiguration{std::map<std::string,std::string>values_;public:void Set(std::string,std::string);std::optional<std::string>Get(std::string_view)const;const auto&Values()const{return values_;}};
class SubsystemQuery{public:static std::vector<SubsystemDescriptor>ByPlatform(const SubsystemRegistry&,std::string_view,const std::set<std::string>&capabilities={});};
class SubsystemFactory{public:using Creator=std::function<Result<SubsystemDescriptor>()>;Result<void>Register(std::string,Creator);Result<SubsystemDescriptor>Create(std::string_view)const;private:std::map<std::string,Creator>creators_;};
class SubsystemHandle{SubsystemId id_;const SubsystemRegistry*registry_{};public:SubsystemHandle()=default;SubsystemHandle(SubsystemId i,const SubsystemRegistry&r):id_(std::move(i)),registry_(&r){}bool Valid()const;std::optional<SubsystemDescriptor>Get()const;const SubsystemId&Id()const{return id_;}};
using SubsystemErrors=std::vector<SubsystemError>;
}
