#pragma once
#include <optional>
#include <string>
#include <utility>
#include <vector>
namespace GPlatform::Subsystems {
enum class ErrorCode { InvalidArgument, AlreadyExists, NotFound, MissingDependency, VersionMismatch, PlatformMismatch, CycleDetected, InvalidState, CallbackFailed, Busy };
struct SubsystemError { ErrorCode code{ErrorCode::InvalidArgument};std::string message,subsystem;std::vector<std::string> recovery_failures; };
template<class T> class Result { std::optional<T> value_;std::optional<SubsystemError> error_;public:static Result Success(T value){Result r;r.value_=std::move(value);return r;}static Result Failure(SubsystemError error){Result r;r.error_=std::move(error);return r;}explicit operator bool()const{return value_.has_value();}T& Value(){return value_.value();}const T& Value()const{return value_.value();}const SubsystemError& Error()const{return error_.value();} };
template<> class Result<void> { bool ok_{true};std::optional<SubsystemError> error_;public:static Result Success(){return{};}static Result Failure(SubsystemError error){Result r;r.ok_=false;r.error_=std::move(error);return r;}explicit operator bool()const{return ok_;}const SubsystemError& Error()const{return error_.value();} };
}