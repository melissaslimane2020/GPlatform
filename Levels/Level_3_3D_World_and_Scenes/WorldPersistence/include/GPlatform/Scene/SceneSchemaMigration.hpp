#pragma once
#include <cstdint>
#include <functional>
#include <iomanip>
#include <limits>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>
namespace GPlatform::Scene {
class SceneSchemaMigrationRegistry final {
public:
 static constexpr std::uint32_t CurrentVersion=9;
 using Records=std::vector<std::string>;
 using Migration=std::function<bool(Records&,std::string*)>;
 bool Register(std::uint32_t from,Migration fn,std::string* error=nullptr) {
  if(from==0||from>=CurrentVersion||!fn){SetError(error,"Invalid migration registration.");return false;}
  if(!steps.emplace(from,std::move(fn)).second){SetError(error,"Duplicate migration step.");return false;} return true;
 }
 bool Migrate(Records& records,std::uint32_t from,std::uint32_t target=CurrentVersion,std::string* error=nullptr) const {
  if(from==0||target==0||from>target||target>CurrentVersion){SetError(error,"Unsupported scene schema version range.");return false;}
  // Transfer ownership of the record buffer instead of copying every string.
  // Failed migration callbacks must leave their input unchanged; built-in steps stage output before swapping.
  Records candidate;
  candidate.swap(records);
  for(auto v=from;v<target;++v){
   auto it=steps.find(v);
   if(it==steps.end()){
    records.swap(candidate);
    SetError(error,"Missing migration step from version "+std::to_string(v));
    return false;
   }
   std::string detail;
   if(!it->second(candidate,&detail)){
    records.swap(candidate);
    SetError(error,detail.empty()?"Scene migration failed at version "+std::to_string(v):detail);
    return false;
   }
  }
  records.swap(candidate);
  return true;
 }
 static SceneSchemaMigrationRegistry CreateDefault(){
  SceneSchemaMigrationRegistry r;
  for(std::uint32_t v=1;v<=4;++v)(void)r.Register(v,[](Records&,std::string*){return true;});
  (void)r.Register(5,[](Records& rows,std::string* error){
   Records out;out.reserve(rows.size());
   for(const auto& line:rows){if(line.compare(0,12,"AUDIO_SOURCE ")!=0){out.push_back(line);continue;}
    std::istringstream in(line);std::string cmd,sid,asset,bus;std::uint64_t id=0;float vol=0,pitch=0,p[3]{},minD=0,maxD=0;int loop=0,stream=0,spatial=0;
    if(!(in>>cmd>>id>>std::quoted(sid)>>std::quoted(asset)>>std::quoted(bus)>>vol>>pitch>>loop>>stream>>spatial>>p[0]>>p[1]>>p[2]>>minD>>maxD)){SetError(error,"Malformed v5 AUDIO_SOURCE record.");return false;}
    in>>std::ws;if(!in.eof()){SetError(error,"Unexpected v5 AUDIO_SOURCE fields.");return false;}
    std::ostringstream o;o<<std::setprecision(std::numeric_limits<float>::max_digits10)<<"AUDIO_SOURCE "<<id<<' '<<std::quoted(sid)<<' '<<std::quoted(asset)<<' '<<std::quoted(bus)<<' '<<vol<<' '<<pitch<<' '<<loop<<' '<<stream<<' '<<spatial<<' '<<p[0]<<' '<<p[1]<<' '<<p[2]<<' '<<minD<<' '<<maxD<<' '<<std::quoted(std::string{})<<' '<<1.0f<<' '<<1.0f<<' '<<1;out.push_back(o.str());
   }rows.swap(out);return true;
  });
  (void)r.Register(6,[](Records& rows,std::string* error){
   Records out;out.reserve(rows.size());
   for(const auto& line:rows){if(line.compare(0,12,"AUDIO_SOURCE ")!=0){out.push_back(line);continue;}
    std::istringstream in(line);std::string cmd,sid,asset,bus,display;std::uint64_t id=0;float vol=0,pitch=0,p[3]{},minD=0,maxD=0,doppler=1,priority=.5f;int loop=0,stream=0,spatial=0,play=1;
    if(!(in>>cmd>>id>>std::quoted(sid)>>std::quoted(asset)>>std::quoted(bus)>>vol>>pitch>>loop>>stream>>spatial>>p[0]>>p[1]>>p[2]>>minD>>maxD>>std::quoted(display)>>doppler>>priority>>play)){SetError(error,"Malformed v6 AUDIO_SOURCE record.");return false;}
    in>>std::ws;if(!in.eof()){SetError(error,"Unexpected v6 AUDIO_SOURCE fields.");return false;}
    std::ostringstream o;o<<std::setprecision(std::numeric_limits<float>::max_digits10)<<"AUDIO_SOURCE "<<id<<' '<<std::quoted(sid)<<' '<<std::quoted(asset)<<' '<<std::quoted(bus)<<' '<<vol<<' '<<pitch<<' '<<loop<<' '<<stream<<' '<<spatial<<' '<<p[0]<<' '<<p[1]<<' '<<p[2]<<' '<<minD<<' '<<maxD<<' '<<std::quoted(display)<<' '<<doppler<<' '<<priority<<' '<<play<<' '<<(spatial?1.0f:0.0f);out.push_back(o.str());
   }rows.swap(out);return true;
  });
  (void)r.Register(7,[](Records&,std::string*){return true;});
  (void)r.Register(8,[](Records&,std::string*){return true;});return r;
 }
private:
 static void SetError(std::string* e,std::string s){if(e)*e=std::move(s);}
 std::map<std::uint32_t,Migration> steps;
};
}
