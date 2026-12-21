#pragma once
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace GPlatform::Localization {
enum class TextDirection { LeftToRight, RightToLeft };
struct CatalogLoadResult { bool success{false}; std::vector<std::string> errors; explicit operator bool() const noexcept { return success; } };
class LocalizationRuntime final {
public:
 CatalogLoadResult LoadCatalog(std::string_view locale, const std::filesystem::path& file);
 CatalogLoadResult LoadCatalogJson(std::string_view locale, std::string_view json);
 void ClearCatalogs();
 bool SetLocale(std::string_view locale);
 void SetFallbackLocale(std::string_view locale);
 [[nodiscard]] std::string GetLocale() const;
 [[nodiscard]] std::string GetFallbackLocale() const;
 [[nodiscard]] TextDirection GetTextDirection() const;
 [[nodiscard]] std::string Translate(std::string_view key, const std::map<std::string,std::string,std::less<>>& parameters = {}, std::optional<double> count = std::nullopt) const;
 [[nodiscard]] bool HasTranslation(std::string_view key) const;
 [[nodiscard]] std::vector<std::string> GetMissingKeys(std::string_view locale) const;
private:
 struct Catalog { std::string locale; TextDirection direction{TextDirection::LeftToRight}; std::map<std::string,std::string,std::less<>> strings; std::map<std::string,std::map<std::string,std::string,std::less<>>,std::less<>> plurals; };
 [[nodiscard]] const Catalog* FindCatalog(std::string_view locale) const;
 [[nodiscard]] static std::string PluralCategory(std::string_view locale,double count);
 [[nodiscard]] static std::string Interpolate(std::string value,const std::map<std::string,std::string,std::less<>>& parameters,std::optional<double> count);
 std::map<std::string,Catalog,std::less<>> catalogs_;
 std::string locale_{"en"}, fallbackLocale_{"en"};
};
} // namespace GPlatform::Localization
