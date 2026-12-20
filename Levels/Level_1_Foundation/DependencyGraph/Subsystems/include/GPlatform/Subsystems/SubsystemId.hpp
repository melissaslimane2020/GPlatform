#pragma once
#include <string>
#include <utility>
namespace GPlatform::Subsystems { struct SubsystemId { std::string value; explicit SubsystemId(std::string v={}):value(std::move(v)){} bool valid()const noexcept{return !value.empty()&&value.size()<=128;} friend bool operator==(const SubsystemId&,const SubsystemId&)=default; friend bool operator<(const SubsystemId&a,const SubsystemId&b){return a.value<b.value;} }; }