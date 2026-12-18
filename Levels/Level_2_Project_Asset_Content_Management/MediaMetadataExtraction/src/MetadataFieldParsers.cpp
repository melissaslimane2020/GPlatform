#include "GPlatform/Project/MetadataFieldParsers.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <sstream>
namespace GPlatform::Project::MetadataFields { namespace {
std::string Lower(std::string_view s){std::string o(s);for(auto& c:o)if(c>='A'&&c<='Z')c=static_cast<char>(c+32);return o;}
std::string Trim(std::string_view s){auto a=s.find_first_not_of(" \t\r\n");if(a==s.npos)return {};return std::string(s.substr(a,s.find_last_not_of(" \t\r\n")-a+1));}
std::string Collapse(std::string_view s){std::string o;bool space=false;for(unsigned char c:s){if(c==' '||c=='\t'||c=='\r'||c=='\n'){space=!o.empty();continue;}if(space)o+=' ';o+=static_cast<char>(c);space=false;}return o;}
bool Digits(std::string_view s){return !s.empty()&&std::all_of(s.begin(),s.end(),[](unsigned char c){return c>='0'&&c<='9';});}
bool ValidCalendarDate(std::string_view s){
 if(s.size()!=10||s[4]!='-'||s[7]!='-')return false;
 for(std::size_t i=0;i<s.size();++i)if(i!=4&&i!=7&&(s[i]<'0'||s[i]>'9'))return false;
 auto n=[&](int p,int z){return std::stoi(std::string(s.substr(p,z)));};
 int y=n(0,4),m=n(5,2),d=n(8,2);
 static constexpr int days[]={0,31,28,31,30,31,30,31,31,30,31,30,31};
 bool leap=y%4==0&&(y%100!=0||y%400==0);
 return y>0&&m>=1&&m<=12&&d>=1&&d<=days[m]+(m==2&&leap);
}
bool ValidDate(std::string_view s){
 if(s.size()<19||s[4]!='-'||s[7]!='-'||s[10]!='T'||s[13]!=':'||s[16]!=':'||!ValidCalendarDate(s.substr(0,10)))return false;
 for(std::size_t i=11;i<19;++i)if(i!=13&&i!=16&&(s[i]<'0'||s[i]>'9'))return false;
 int h=std::stoi(std::string(s.substr(11,2))),mi=std::stoi(std::string(s.substr(14,2))),se=std::stoi(std::string(s.substr(17,2)));
 if(h>23||mi>59||se>60)return false;
 auto suffix=s.substr(19);
 if(suffix.empty()||suffix=="Z")return true;
 if(suffix.size()==6&&(suffix[0]=='+'||suffix[0]=='-')&&suffix[3]==':'&&
    Digits(suffix.substr(1,2))&&Digits(suffix.substr(4,2)))
 {int zh=std::stoi(std::string(suffix.substr(1,2))),zm=std::stoi(std::string(suffix.substr(4,2)));return zh<=23&&zm<=59;}
 if(suffix[0]=='.'){
   std::size_t n=1;while(n<suffix.size()&&suffix[n]>='0'&&suffix[n]<='9')++n;
   if(n==1)return false;
   auto rest=suffix.substr(n);
   if(rest.empty()||rest=="Z")return true;
   if(rest.size()==6&&(rest[0]=='+'||rest[0]=='-')&&rest[3]==':'&&Digits(rest.substr(1,2))&&Digits(rest.substr(4,2)))
   {int zh=std::stoi(std::string(rest.substr(1,2))),zm=std::stoi(std::string(rest.substr(4,2)));return zh<=23&&zm<=59;}
 }
 return false;
}
std::optional<std::string> Date(std::string v){
 v=Trim(v);
 if(v.size()==19&&v[4]==':'&&v[7]==':'&&v[10]==' '){v[4]='-';v[7]='-';v[10]='T';}
 else if(v.size()==8&&Digits(v))v=v.substr(0,4)+"-"+v.substr(4,2)+"-"+v.substr(6,2);
 if(v.size()==10&&ValidCalendarDate(v))return v;
 if(ValidDate(v))return v;
 return std::nullopt;
}
std::uint32_t U32(const std::vector<std::uint8_t>& b,std::size_t p){return (std::uint32_t(b[p])<<24)|(std::uint32_t(b[p+1])<<16)|(std::uint32_t(b[p+2])<<8)|b[p+3];}
std::string Sig(const std::vector<std::uint8_t>& b,std::size_t p){return std::string(reinterpret_cast<const char*>(b.data()+p),4);}
}
std::optional<double> ParseRational(std::string_view raw){auto s=Trim(raw);auto p=s.find('/');if(p==s.npos)return {};try{std::size_t a=0,b=0;double n=std::stod(s.substr(0,p),&a),d=std::stod(s.substr(p+1),&b);if(a!=p||b!=s.size()-p-1||!std::isfinite(n)||!std::isfinite(d)||d==0)return {};double v=n/d;if(!std::isfinite(v))return {};return v;}catch(...){return {};}}
std::optional<std::uint64_t> ParseBitrate(std::string_view raw){auto s=Trim(raw);std::uint64_t v=0;auto r=std::from_chars(s.data(),s.data()+s.size(),v);if(s.empty()||r.ec!=std::errc{}||r.ptr!=s.data()+s.size()||!v)return {};return v;}
std::optional<std::string> NormalizeExifTag(std::string_view key,std::string_view raw){return NormalizeTag("Exif",key,raw);}
std::optional<std::string> NormalizeIptcTag(std::string_view key,std::string_view raw){return NormalizeTag("IPTC",key,raw);}
std::optional<std::string> NormalizeXmpTag(std::string_view key,std::string_view raw){return NormalizeTag("XMP",key,raw);}
std::optional<std::string> NormalizeTag(std::string_view ns0,std::string_view key0,std::string_view raw){
 auto ns=Lower(ns0),k=Lower(key0),v=Trim(raw);if(v.empty())return {};
 auto field=ns+"/"+k;
 if(k.find("orientation")!=k.npos||field.find("{ushort=274}")!=field.npos||field.find("{uint=274}")!=field.npos){unsigned n=0;auto r=std::from_chars(v.data(),v.data()+v.size(),n);static constexpr const char* names[]={"","Normal","MirrorHorizontal","Rotate180","MirrorVertical","Transpose","Rotate90CW","Transverse","Rotate270CW"};if(r.ec!=std::errc{}||r.ptr!=v.data()+v.size()||n<1||n>8)return {};return names[n];}
 if(k.find("datetime")!=k.npos||k.find("datecreated")!=k.npos||k.find("datetaken")!=k.npos||k=="date"||k.find("createdate")!=k.npos||field.find("{ushort=306}")!=field.npos||field.find("{ushort=36867}")!=field.npos||field.find("{ushort=36868}")!=field.npos)return Date(v);
 if(k.find("exposuretime")!=k.npos||k.find("fnumber")!=k.npos||k.find("focallength")!=k.npos||k.find("gpslatitude")!=k.npos||k.find("gpslongitude")!=k.npos||field.find("{ushort=33434}")!=field.npos||field.find("{ushort=33437}")!=field.npos||field.find("{ushort=37386}")!=field.npos){auto r=ParseRational(v);if(!r)return {};std::ostringstream o;o<<std::setprecision(12)<<*r;return o.str();}
 if(k.find("bitrate")!=k.npos){auto b=ParseBitrate(v);if(!b)return {};return std::to_string(*b);}
 if(k.find("keywords")!=k.npos||k.find("subject")!=k.npos||k.find("description")!=k.npos||k.find("caption")!=k.npos||k.find("title")!=k.npos||k.find("headline")!=k.npos||k.find("creator")!=k.npos||k.find("artist")!=k.npos)return Collapse(v);
 if(ns.find("exif")!=ns.npos||ns.find("iptc")!=ns.npos||ns.find("xmp")!=ns.npos)return v;
 return {};
}
std::optional<IccHeader> ParseIccHeader(const std::vector<std::uint8_t>& b){
 if(b.size()<128||Sig(b,36)!="acsp")return {};auto size=U32(b,0),intent=U32(b,64);if(size<128||size>b.size()||intent>3)return {};
 static constexpr const char* names[]={"Perceptual","MediaRelativeColorimetric","Saturation","AbsoluteColorimetric"};
 IccHeader h;h.declaredBytes=size;h.deviceClass=Sig(b,12);h.colorSpace=Sig(b,16);h.connectionSpace=Sig(b,20);h.version=std::to_string(b[8])+"."+std::to_string(b[9]>>4)+"."+std::to_string(b[9]&15);h.renderingIntent=names[intent];return h;
}
std::string DescribeHdrTransfer(std::uint32_t value,bool pq,bool hlg){if(pq)return "PQ";if(hlg)return "HLG";return value?"SDR":"";}
std::string DescribeChannelLayout(std::uint32_t mask,std::uint32_t channels){
 struct S{std::uint32_t bit;const char* name;};static constexpr S a[]={{1,"FL"},{2,"FR"},{4,"FC"},{8,"LFE"},{16,"BL"},{32,"BR"},{64,"FLC"},{128,"FRC"},{256,"BC"},{512,"SL"},{1024,"SR"},{2048,"TC"},{4096,"TFL"},{8192,"TFC"},{16384,"TFR"},{32768,"TBL"},{65536,"TBC"},{131072,"TBR"}};
 if(!mask)return channels?"Unspecified ("+std::to_string(channels)+" channels)":"";std::string o;std::uint32_t known=0,count=0;
 for(auto s:a)if(mask&s.bit){if(!o.empty())o+='+';o+=s.name;known|=s.bit;++count;}
 auto unknown=mask&~known;if(unknown){std::ostringstream x;x<<"Unknown(0x"<<std::hex<<unknown<<")";if(!o.empty())o+='+';o+=x.str();}
 if(channels&&count!=channels)o+=" [reported "+std::to_string(channels)+" channels]";return o;
}
std::string FormatBitrate(std::uint64_t v){return v?std::to_string(v)+" bit/s":"";}
}
