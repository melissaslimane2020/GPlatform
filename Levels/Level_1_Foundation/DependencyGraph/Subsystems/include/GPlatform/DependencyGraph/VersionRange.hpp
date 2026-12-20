#pragma once
#include "Graph.hpp"
#include <algorithm>
#include <cctype>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace GPlatform::DependencyGraph {
class VersionRange final {
 enum class Op { Equal, Greater, GreaterEqual, Less, LessEqual };
 struct Comparator { Op op; std::string version; };
 std::vector<std::vector<Comparator>> alternatives_;
 static std::string Trim(std::string value){auto first=std::find_if_not(value.begin(),value.end(),[](unsigned char c){return std::isspace(c)!=0;});auto last=std::find_if_not(value.rbegin(),value.rend(),[](unsigned char c){return std::isspace(c)!=0;}).base();return first<last?std::string(first,last):std::string{};}
 static bool Valid(const std::string& v){return detail::Version(v).has_value();}
 static bool Match(const Comparator& c,const std::string& version){int cmp=detail::CompareVersion(version,c.version);if(cmp==2)return false;switch(c.op){case Op::Equal:return cmp==0;case Op::Greater:return cmp>0;case Op::GreaterEqual:return cmp>=0;case Op::Less:return cmp<0;case Op::LessEqual:return cmp<=0;}return false;}
 static bool AddToken(std::vector<Comparator>& out,std::string token){
  token=Trim(std::move(token));if(token.empty())return true;if(token=="*"||token=="x"||token=="X")return true;
  Op op=Op::Equal;std::size_t prefix=0;
  if(token.rfind(">=",0)==0){op=Op::GreaterEqual;prefix=2;}else if(token.rfind("<=",0)==0){op=Op::LessEqual;prefix=2;}else if(token.rfind(">",0)==0){op=Op::Greater;prefix=1;}else if(token.rfind("<",0)==0){op=Op::Less;prefix=1;}else if(token.rfind("=",0)==0){op=Op::Equal;prefix=1;}
  else if(token[0]=='^'||token[0]=='~'){
   const char kind=token[0];auto v=token.substr(1);if(!Valid(v))return false;out.push_back({Op::GreaterEqual,v});auto parsed=detail::Version(v);auto core=parsed->core;
   if(kind=='^'){if(core[0]){++core[0];core[1]=core[2]=0;}else if(core[1]){++core[1];core[2]=0;}else ++core[2];}
   else {++core[1];core[2]=0;}
   out.push_back({Op::Less,std::to_string(core[0])+"."+std::to_string(core[1])+"."+std::to_string(core[2])});return true;
  }
  auto v=token.substr(prefix);if(v.empty())return false;
  const bool hasWildcard=v.find_first_of("xX*")!=std::string::npos;
  if(hasWildcard||(v.find('-')==std::string::npos&&v.find('+')==std::string::npos&&std::count(v.begin(),v.end(),'.')<2)){
   if(op!=Op::Equal)return false;std::vector<std::string> parts;std::size_t at=0;while(at<=v.size()){auto end=v.find('.',at);parts.push_back(v.substr(at,end==std::string::npos?v.size()-at:end-at));if(end==std::string::npos)break;at=end+1;}
   if(parts.empty()||parts.size()>3)return false;if(parts.size()<3)parts.resize(3,"*");
   std::array<std::uint64_t,3> core{};std::size_t fixed=0;
   for(;fixed<parts.size()&&parts[fixed]!="x"&&parts[fixed]!="X"&&parts[fixed]!="*";++fixed){if(parts[fixed].empty()||(parts[fixed].size()>1&&parts[fixed].front()=='0'))return false;auto r=std::from_chars(parts[fixed].data(),parts[fixed].data()+parts[fixed].size(),core[fixed]);if(r.ec!=std::errc{}||r.ptr!=parts[fixed].data()+parts[fixed].size())return false;}
   for(std::size_t i=fixed;i<parts.size();++i)if(parts[i]!="x"&&parts[i]!="X"&&parts[i]!="*")return false;
   if(fixed==0)return true;
   out.push_back({Op::GreaterEqual,std::to_string(core[0])+"."+std::to_string(core[1])+"."+std::to_string(core[2])});
   if(fixed<3){const auto upperIndex=fixed-1;++core[upperIndex];for(std::size_t i=upperIndex+1;i<3;++i)core[i]=0;out.push_back({Op::Less,std::to_string(core[0])+"."+std::to_string(core[1])+"."+std::to_string(core[2])});}
   else out.back().op=Op::Equal;
   return true;
  }
  if(!Valid(v))return false;out.push_back({op,std::move(v)});return true;
 }
public:
 static std::optional<VersionRange> Parse(std::string_view expression){
  if(expression.empty())return{};VersionRange range;std::string input(expression);std::size_t start=0;
  for(;;){auto split=input.find("||",start);auto alternative=Trim(input.substr(start,split==std::string::npos?input.size()-start:split-start));if(alternative.empty())return{};
   std::vector<Comparator> comparators;std::string token;for(char ch:alternative){if(ch==','||std::isspace(static_cast<unsigned char>(ch))){if(!token.empty()){if(!AddToken(comparators,token))return{};token.clear();}}else token.push_back(ch);}if(!token.empty()&&!AddToken(comparators,token))return{};
   range.alternatives_.push_back(std::move(comparators));if(split==std::string::npos)break;start=split+2;
  }return range;
 }
 bool Contains(const std::string& version)const{
  auto parsedCandidate=detail::Version(version);if(!parsedCandidate)return false;
  for(const auto& alternative:alternatives_){
   if(!parsedCandidate->prerelease.empty()){
    bool explicitlyAllowsPrerelease=false;for(const auto& comparator:alternative){auto boundary=detail::Version(comparator.version);if(boundary&&!boundary->prerelease.empty()&&boundary->core==parsedCandidate->core){explicitlyAllowsPrerelease=true;break;}}
    if(!explicitlyAllowsPrerelease)continue;
   }
   if(std::all_of(alternative.begin(),alternative.end(),[&](const auto& comparator){return Match(comparator,version);}))return true;
  }return false;
 }
 bool Empty()const noexcept{return alternatives_.empty();}
};
}