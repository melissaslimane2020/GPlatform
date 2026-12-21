#include <GPlatform/Localization/LocalizationRuntime.hpp>
#include <cassert>
#include <iostream>
using namespace GPlatform::Localization;
int main(){
 LocalizationRuntime r;
 assert(r.LoadCatalogJson("en",R"({"locale":"en","entries":{"menu.play":"Play","hello":"Hello, {name}!","items":{"one":"{count} item","other":"{count} items"}}})").success);
 assert(r.LoadCatalogJson("ar",R"({"locale":"ar","direction":"rtl","entries":{"menu.play":"العب","items":{"zero":"لا عناصر","one":"عنصر واحد","two":"عنصران","few":"{count} عناصر","many":"{count} عنصرًا","other":"{count} عنصر"}}})").success);
 r.SetFallbackLocale("en");assert(r.SetLocale("ar"));assert(r.GetTextDirection()==TextDirection::RightToLeft);
 assert(r.Translate("menu.play")=="العب");assert(r.Translate("hello",{{"name","Ada"}})=="Hello, Ada!");
 assert(r.Translate("items",{},3).find("3")!=std::string::npos);assert(r.Translate("missing.key")=="missing.key");
 assert(r.GetMissingKeys("ar").size()==1);
 assert(!r.LoadCatalogJson("fr",R"({"locale":"de","entries":{}})").success);
 assert(!r.LoadCatalogJson("fr",R"({"locale":"fr","direction":"sideways","entries":{}})").success);
 assert(r.LoadCatalogJson("fr",R"({"locale":"fr","entries":{"ok":"Oui"}})").success);
 assert(r.SetLocale("fr"));assert(r.Translate("ok")=="Oui");assert(r.Translate("menu.play")=="Play");
 std::cout<<"Localization runtime tests passed.\n";
}
