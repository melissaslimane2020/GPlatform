#pragma once
#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>

namespace GPlatform::DependencyGraph {
enum class SourceTrust { Unspecified, Unverified, Verified, Trusted, Revoked };
enum class SourceStatus { Active, Stale, Invalidated };
struct SourceReference {
 std::string system;
 std::string record_id;
 std::string revision;
 std::string fingerprint;
 std::string captured_at_utc;
 std::string entity_uri;
 SourceTrust trust{SourceTrust::Unverified};
 SourceStatus status{SourceStatus::Active};

 bool Empty()const noexcept{return system.empty()&&record_id.empty()&&revision.empty()&&fingerprint.empty()&&captured_at_utc.empty()&&entity_uri.empty()&&trust==SourceTrust::Unverified&&status==SourceStatus::Active;}
 bool CompleteIdentity()const noexcept{return !system.empty()&&!record_id.empty();}
 static bool CanonicalText(const std::string& value,std::size_t maximum=2048)noexcept{
  if(value.size()>maximum||(!value.empty()&&(std::isspace(static_cast<unsigned char>(value.front()))||std::isspace(static_cast<unsigned char>(value.back())))))return false;
  return std::none_of(value.begin(),value.end(),[](unsigned char ch){return std::iscntrl(ch)!=0;});
 }
 static bool CanonicalToken(const std::string& value,std::size_t maximum)noexcept{return CanonicalText(value,maximum)&&std::none_of(value.begin(),value.end(),[](unsigned char ch){return std::isspace(ch)!=0;});}
 bool CanonicalIdentity()const noexcept{return !system.empty()&&!record_id.empty()&&CanonicalToken(system,128)&&CanonicalToken(record_id,256)&&CanonicalToken(revision,128)&&CanonicalToken(fingerprint,71)&&CanonicalToken(captured_at_utc,20)&&CanonicalText(entity_uri,2048);}
 bool HasValidFingerprint()const noexcept{
  constexpr std::string_view prefix="sha256:";
  return fingerprint.size()==prefix.size()+64&&fingerprint.compare(0,prefix.size(),prefix.data(),prefix.size())==0&&
   std::all_of(fingerprint.begin()+prefix.size(),fingerprint.end(),[](unsigned char ch){return std::isxdigit(ch)!=0;});
 }
 bool HasValidCaptureTime()const noexcept{
  if(captured_at_utc.size()!=20)return false;
  constexpr std::size_t digits[]={0,1,2,3,5,6,8,9,11,12,14,15,17,18};
  for(const auto index:digits)if(!std::isdigit(static_cast<unsigned char>(captured_at_utc[index])))return false;
  if(captured_at_utc[4]!='-'||captured_at_utc[7]!='-'||captured_at_utc[10]!='T'||captured_at_utc[13]!=':'||captured_at_utc[16]!=':'||captured_at_utc[19]!='Z')return false;
  const auto number=[&](std::size_t at){return (captured_at_utc[at]-'0')*10+(captured_at_utc[at+1]-'0');};
  const int year=(captured_at_utc[0]-'0')*1000+(captured_at_utc[1]-'0')*100+(captured_at_utc[2]-'0')*10+(captured_at_utc[3]-'0');
  const int month=number(5),day=number(8),hour=number(11),minute=number(14),second=number(17);
  if(month<1||month>12||hour>23||minute>59||second>59)return false;
  constexpr int monthDays[]={31,28,31,30,31,30,31,31,30,31,30,31};
  const bool leap=(year%4==0&&year%100!=0)||year%400==0;
  const int maximumDay=monthDays[month-1]+(month==2&&leap?1:0);
  return day>=1&&day<=maximumDay;
 }
 bool HasFetchableReference()const noexcept{
  const auto separator=entity_uri.find("://");
  if(separator==std::string::npos||separator==0||separator+3>=entity_uri.size())return false;
  if(!std::isalpha(static_cast<unsigned char>(entity_uri.front())))return false;
  for(std::size_t i=1;i<separator;++i){const auto ch=static_cast<unsigned char>(entity_uri[i]);if(!std::isalnum(ch)&&ch!='+'&&ch!='-'&&ch!='.')return false;}
  const auto authorityEnd=entity_uri.find_first_of("/?#",separator+3);
  const auto authority=entity_uri.substr(separator+3,authorityEnd==std::string::npos?std::string::npos:authorityEnd-(separator+3));
  if(authority.empty())return false;
  return std::none_of(entity_uri.begin(),entity_uri.end(),[](unsigned char ch){return std::isspace(ch)||std::iscntrl(ch)||ch=='\\';});
 }
 bool Verifiable()const noexcept{
  return CompleteIdentity()&&!revision.empty()&&HasValidFingerprint()&&HasValidCaptureTime()&&HasFetchableReference()&&
   (trust==SourceTrust::Verified||trust==SourceTrust::Trusted)&&status==SourceStatus::Active;
 }
 bool Valid()const noexcept{
  if(Empty())return true;
  if(!CanonicalIdentity()||!CompleteIdentity()||static_cast<unsigned>(trust)>static_cast<unsigned>(SourceTrust::Revoked)||static_cast<unsigned>(status)>static_cast<unsigned>(SourceStatus::Invalidated)||trust==SourceTrust::Unspecified||trust==SourceTrust::Revoked||status==SourceStatus::Invalidated)return false;
  if(!fingerprint.empty()&&!HasValidFingerprint())return false;
  if(!captured_at_utc.empty()&&!HasValidCaptureTime())return false;
  if(!entity_uri.empty()&&!HasFetchableReference())return false;
  if(trust==SourceTrust::Verified||trust==SourceTrust::Trusted)return Verifiable();
  return true;
 }
};
}
