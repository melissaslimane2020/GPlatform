#include <GPlatform/Localization/LocalizationRuntime.hpp>
#include <nlohmann/json.hpp>
#include <cmath>
#include <fstream>
#include <sstream>
namespace GPlatform::Localization {
namespace {
using Json=nlohmann::json;
std::string NormalizeLocale(std::string_view locale){std::string r(locale);for(char& c:r){if(c=='_')c='-';else if(c>='A'&&c<='Z')c=static_cast<char>(c-'A'+'a');}return r;}
std::string LanguageOf(std::string_view locale){const auto n=NormalizeLocale(locale);return n.substr(0,n.find('-'));}
}
CatalogLoadResult LocalizationRuntime::LoadCatalog(std::string_view locale,const std::filesystem::path& file){
 std::ifstream stream(file,std::ios::binary);if(!stream)return{false,{"Unable to open localization catalog: "+file.string()}};
 std::ostringstream contents;contents<<stream.rdbuf();if(!stream.good()&&!stream.eof())return{false,{"Unable to read localization catalog: "+file.string()}};
 return LoadCatalogJson(locale,contents.str());
}
CatalogLoadResult LocalizationRuntime::LoadCatalogJson(std::string_view locale,std::string_view json){
 const auto normalized=NormalizeLocale(locale);if(normalized.empty())return{false,{"Locale identifier must not be empty."}};
 try{
  const Json root=Json::parse(json);if(!root.is_object())return{false,{"Catalog root must be an object."}};
  if(!root.contains("locale")||!root["locale"].is_string())return{false,{"Catalog requires a string locale field."}};
  if(NormalizeLocale(root["locale"].get<std::string>())!=normalized)return{false,{"Catalog locale mismatch."}};
  if(!root.contains("entries")||!root["entries"].is_object())return{false,{"Catalog requires an entries object."}};
  Catalog candidate;candidate.locale=normalized;const auto direction=root.value("direction",std::string("ltr"));
  if(direction=="rtl")candidate.direction=TextDirection::RightToLeft;else if(direction!="ltr")return{false,{"Direction must be ltr or rtl."}};
  for(auto it=root["entries"].begin();it!=root["entries"].end();++it){
   if(it.key().empty())return{false,{"Translation keys must not be empty."}};
   if(it.value().is_string())candidate.strings.emplace(it.key(),it.value().get<std::string>());
   else if(it.value().is_object()){
    std::map<std::string,std::string,std::less<>> forms;
    for(auto form=it.value().begin();form!=it.value().end();++form){if(!form.value().is_string())return{false,{"Plural forms must be strings."}};forms.emplace(form.key(),form.value().get<std::string>());}
    if(forms.empty()||!forms.contains("other"))return{false,{"Plural entries require an other form."}};
    candidate.plurals.emplace(it.key(),std::move(forms));
   }else return{false,{"Entries must be strings or plural-form objects."}};
  }
  catalogs_.insert_or_assign(normalized,std::move(candidate));return{true,{}};
 }catch(const Json::exception& e){return{false,{std::string("Invalid localization JSON: ")+e.what()}};}
}
void LocalizationRuntime::ClearCatalogs(){catalogs_.clear();}
bool LocalizationRuntime::SetLocale(std::string_view locale){const auto n=NormalizeLocale(locale);if(!FindCatalog(n))return false;locale_=n;return true;}
void LocalizationRuntime::SetFallbackLocale(std::string_view locale){fallbackLocale_=NormalizeLocale(locale);}
std::string LocalizationRuntime::GetLocale()const{return locale_;}
std::string LocalizationRuntime::GetFallbackLocale()const{return fallbackLocale_;}
TextDirection LocalizationRuntime::GetTextDirection()const{const auto* c=FindCatalog(locale_);return c?c->direction:TextDirection::LeftToRight;}
const LocalizationRuntime::Catalog* LocalizationRuntime::FindCatalog(std::string_view locale)const{const auto it=catalogs_.find(NormalizeLocale(locale));return it==catalogs_.end()?nullptr:&it->second;}
std::string LocalizationRuntime::PluralCategory(std::string_view locale,double count){
 const auto lang=LanguageOf(locale);const bool integer=std::floor(count)==count;
 if(lang=="ar"&&integer){if(count==0)return"zero";if(count==1)return"one";if(count==2)return"two";const auto n=static_cast<long long>(std::fmod(std::abs(count),100.0));if(n>=3&&n<=10)return"few";if(n>=11&&n<=99)return"many";}
 if(lang=="ru"||lang=="uk"){if(!integer)return"other";const auto n=static_cast<long long>(std::abs(count)),a=n%10,b=n%100;if(a==1&&b!=11)return"one";if(a>=2&&a<=4&&(b<12||b>14))return"few";if(a==0||(a>=5&&a<=9)||(b>=11&&b<=14))return"many";}
 return count==1.0?"one":"other";
}
std::string LocalizationRuntime::Interpolate(std::string value,const std::map<std::string,std::string,std::less<>>& parameters,std::optional<double> count){
 if(count){const auto p=value.find("{count}");if(p!=std::string::npos)value.replace(p,7,std::to_string(*count));}
 for(const auto& [key,replacement]:parameters){const std::string marker="{"+key+"}";std::size_t p=0;while((p=value.find(marker,p))!=std::string::npos){value.replace(p,marker.size(),replacement);p+=replacement.size();}}
 return value;
}
std::string LocalizationRuntime::Translate(std::string_view key,const std::map<std::string,std::string,std::less<>>& parameters,std::optional<double> count)const{
 auto resolve=[&](const Catalog* c)->std::optional<std::string>{if(!c)return std::nullopt;if(count){const auto p=c->plurals.find(key);if(p!=c->plurals.end()){const auto f=p->second.find(PluralCategory(c->locale,*count));if(f!=p->second.end())return f->second;const auto other=p->second.find("other");if(other!=p->second.end())return other->second;}}const auto e=c->strings.find(key);if(e!=c->strings.end())return e->second;return std::nullopt;};
 auto value=resolve(FindCatalog(locale_));if(!value&&locale_!=fallbackLocale_)value=resolve(FindCatalog(fallbackLocale_));return Interpolate(value.value_or(std::string(key)),parameters,count);
}
bool LocalizationRuntime::HasTranslation(std::string_view key)const{const auto* c=FindCatalog(locale_);return c&&(c->strings.contains(key)||c->plurals.contains(key));}
std::vector<std::string> LocalizationRuntime::GetMissingKeys(std::string_view locale)const{
 std::vector<std::string> missing;const auto* source=FindCatalog(fallbackLocale_);const auto* target=FindCatalog(locale);if(!source)return missing;
 for(const auto& [key,value]:source->strings){(void)value;if(!target||(!target->strings.contains(key)&&!target->plurals.contains(key)))missing.push_back(key);}
 for(const auto& [key,value]:source->plurals){(void)value;if(!target||(!target->strings.contains(key)&&!target->plurals.contains(key)))missing.push_back(key);}return missing;
}
} // namespace GPlatform::Localization
