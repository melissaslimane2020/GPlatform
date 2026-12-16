#include "Engine/Configuration/LayeredConfig.hpp"
#include <string>
namespace Engine {
void LayeredConfig::push_layer(ConfigStore s){layers_.push_back(std::move(s));}
bool LayeredConfig::contains(std::string_view k)const{for(auto i=layers_.rbegin();i!=layers_.rend();++i)if(i->contains(k))return true;return false;}
Result<std::string> LayeredConfig::get_string(std::string_view k)const{for(auto i=layers_.rbegin();i!=layers_.rend();++i)if(i->contains(k))return i->get_string(k);return Result<std::string>::failure(ErrorCode::NotFound,"Configuration key not found",std::string(k));}
Result<long long> LayeredConfig::get_integer(std::string_view k)const{auto v=get_string(k);if(!v)return Result<long long>::failure(v.error());auto c=ConfigStore::parse(std::string(k)+"="+v.value());if(!c)return Result<long long>::failure(c.error());return c.value().get_integer(k);}
Result<bool> LayeredConfig::get_boolean(std::string_view k)const{auto v=get_string(k);if(!v)return Result<bool>::failure(v.error());auto c=ConfigStore::parse(std::string(k)+"="+v.value());if(!c)return Result<bool>::failure(c.error());return c.value().get_boolean(k);}
Result<void> LayeredConfig::set_runtime(std::string k,std::string v){if(layers_.empty())layers_.emplace_back();auto r=layers_.back().set(k,std::move(v));if(r&&change_callback_)change_callback_(k);return r;}
Result<void> LayeredConfig::save_user(IFileSystem& fs,const std::filesystem::path& p)const{if(layers_.empty())return Result<void>::success();auto s=layers_.back().serialize();return fs.write_all(p,std::as_bytes(std::span(s.data(),s.size())));}
Result<void> LayeredConfig::load_user(IFileSystem& fs,const std::filesystem::path& p){auto b=fs.read_all(p);if(!b)return Result<void>::failure(b.error());std::string s(reinterpret_cast<const char*>(b.value().data()),b.value().size());auto c=ConfigStore::parse(s);if(!c)return Result<void>::failure(c.error());if(layers_.empty())layers_.push_back(std::move(c.value()));else layers_.back()=std::move(c.value());return Result<void>::success();}
}
