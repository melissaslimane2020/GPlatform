#include <GPlatform/Editor/LocalizationReviewWorkflow.hpp>
#include <cassert>
#include <optional>
using namespace GPlatform::Editor;
class FakeProvider final:public ITranslationProvider{
public:std::optional<std::string> Translate(std::string_view source,std::string_view,std::string_view)override{return std::string("FR:")+std::string(source);}
};
int main(){
 LocalizationReviewWorkflow workflow;FakeProvider provider;
 assert(workflow.RequestMachineProposal(provider,"menu.play","Play","fr"));
 assert(workflow.Pending().size()==1);assert(workflow.Approved().empty());
 assert(workflow.Approve("menu.play","fr"));assert(workflow.Pending().empty());assert(workflow.Approved().size()==1);
 assert(workflow.Reject("menu.play","fr","rejected after review"));assert(workflow.Approved().empty());
 assert(!workflow.AddProposal({"","","","source","target"}));
}
