#pragma once
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace GPlatform::Editor {
enum class TranslationReviewState { Pending, Approved, Rejected };
struct TranslationProposal { std::string key,sourceLocale{"en"},targetLocale,sourceText,proposedText,reviewerNote; TranslationReviewState state{TranslationReviewState::Pending}; };
class ITranslationProvider {
public:
 virtual ~ITranslationProvider()=default;
 [[nodiscard]] virtual std::optional<std::string> Translate(std::string_view sourceText,std::string_view sourceLocale,std::string_view targetLocale)=0;
};
class LocalizationReviewWorkflow final {
public:
 bool AddProposal(TranslationProposal p){
  if(p.key.empty()||p.sourceText.empty()||p.proposedText.empty()||p.targetLocale.empty()||p.sourceLocale.empty()||p.sourceLocale==p.targetLocale)return false;
  p.state=TranslationReviewState::Pending;proposals_.insert_or_assign(Identity(p.key,p.targetLocale),std::move(p));return true;
 }
 bool RequestMachineProposal(ITranslationProvider& provider,std::string key,std::string source,std::string target,std::string sourceLocale="en"){
  if(key.empty()||source.empty()||target.empty()||sourceLocale==target)return false;
  auto translated=provider.Translate(source,sourceLocale,target);if(!translated||translated->empty())return false;
  return AddProposal({std::move(key),std::move(sourceLocale),std::move(target),std::move(source),std::move(*translated),{},TranslationReviewState::Pending});
 }
 bool Approve(std::string_view key,std::string_view locale){return SetState(key,locale,TranslationReviewState::Approved);}
 bool Reject(std::string_view key,std::string_view locale,std::string note={}){
  const auto it=proposals_.find(Identity(key,locale));if(it==proposals_.end())return false;
  it->second.reviewerNote=std::move(note);it->second.state=TranslationReviewState::Rejected;return true;
 }
 [[nodiscard]] std::vector<TranslationProposal> Pending()const{return Filter(TranslationReviewState::Pending);}
 [[nodiscard]] std::vector<TranslationProposal> Approved()const{return Filter(TranslationReviewState::Approved);}
private:
 static std::string Identity(std::string_view key,std::string_view locale){return std::string(locale)+"\n"+std::string(key);}
 bool SetState(std::string_view key,std::string_view locale,TranslationReviewState state){
  const auto it=proposals_.find(Identity(key,locale));if(it==proposals_.end())return false;it->second.state=state;return true;
 }
 std::vector<TranslationProposal> Filter(TranslationReviewState state)const{
  std::vector<TranslationProposal> out;for(const auto& [identity,p]:proposals_){(void)identity;if(p.state==state)out.push_back(p);}return out;
 }
 std::map<std::string,TranslationProposal,std::less<>> proposals_;
};
} // namespace GPlatform::Editor
