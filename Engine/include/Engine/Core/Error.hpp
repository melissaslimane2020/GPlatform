#pragma once
#include <string>
#include <variant>
#include <utility>
namespace Engine {
enum class ErrorCode {None,InvalidArgument,InvalidState,NotFound,AlreadyExists,Io,Parse,CorruptData,Cancelled,Timeout,Internal};
struct Error {ErrorCode code{ErrorCode::None};std::string message,context;explicit operator bool()const noexcept{return code!=ErrorCode::None;}};
template<class T> class Result {
 std::variant<T,Error> data_; explicit Result(T v):data_(std::move(v)){} explicit Result(Error e):data_(std::move(e)){}
public:
 static Result success(T v){return Result(std::move(v));}
 static Result failure(Error e){return Result(std::move(e));}
 static Result failure(ErrorCode c,std::string m,std::string ctx={}){return Result(Error{c,std::move(m),std::move(ctx)});}
 bool has_value()const noexcept{return std::holds_alternative<T>(data_);}explicit operator bool()const noexcept{return has_value();}
 T& value()&{return std::get<T>(data_);}const T& value()const&{return std::get<T>(data_);}T&& value()&&{return std::get<T>(std::move(data_));}
 const Error& error()const{return std::get<Error>(data_);}
};
template<> class Result<void>{Error error_{};bool ok_{true};explicit Result(Error e):error_(std::move(e)),ok_(false){}
public:Result()=default;static Result success(){return Result();}static Result failure(Error e){return Result(std::move(e));}static Result failure(ErrorCode c,std::string m,std::string ctx={}){return Result(Error{c,std::move(m),std::move(ctx)});}bool has_value()const noexcept{return ok_;}explicit operator bool()const noexcept{return ok_;}const Error& error()const{return error_;}};
}
