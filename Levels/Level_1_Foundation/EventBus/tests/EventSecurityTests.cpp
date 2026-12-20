#include <GPlatform/Events/Events.hpp>
#include <cassert>
#include <memory>
#include <filesystem>
#include <mutex>
using namespace GPlatform::Events;
struct SecureEvent{int value=0;};
template<>struct GPlatform::Events::EventSchema<SecureEvent>{
 static constexpr std::uint32_t Version=1;
 static EventSchemaDescriptor Descriptor(){EventSchemaDescriptor d;d.name="security.secure";d.owner="Level1.Security";d.version=Version;d.durable=true;d.retentionDays=30;d.deletionPolicy=EventDeletionPolicy::DeleteOnRequest;return d;}
 static bool Validate(const SecureEvent&,std::string&){return true;}
};
class Policy final:public EventAccessController{public:bool Authenticate(EventPrincipal&p,std::string&e)const override{if(p.subject.empty()||p.credential.size()!=1||p.credential[0]!=std::byte{0x5a}){e="invalid credential";return false;}p.authenticated=true;return true;}bool Authorize(const EventAuthorizationRequest&r,std::string&e)const override{if(!r.principal.authenticated){e="authentication required";return false;}if(!r.context.tenantId.empty()&&!r.principal.tenantId.empty()&&r.context.tenantId!=r.principal.tenantId){e="tenant boundary violation";return false;}if(r.schemaOwner!="Level1.Security"){e="schema owner policy mismatch";return false;}observedOwner=r.schemaOwner;return true;}std::string observedOwner;};
class Audit final:public EventAuditSink{public:void Record(const EventAuditRecord&r)noexcept override{std::scoped_lock l(m);items.push_back(r);}std::mutex m;std::vector<EventAuditRecord>items;};
int main(){auto p=std::make_shared<Policy>();auto a=std::make_shared<Audit>();EventBusConfig c;c.accessController=p;c.auditSink=a;c.requireSource=true;c.requireAuthenticatedProducer=true;c.requireRegisteredSchemas=true;EventBus b(c);assert(b.Schemas().Register<SecureEvent>());int n=0;EventSubscriptionOptions o;o.tenantId="t1";o.principal={"sub","t1",{}, {std::byte{0x5a}},false};auto s=b.Subscribe<SecureEvent>([&](auto const&e){n+=e.value;},o);EventContext x;x.source="runtime";x.eventType="security.secure";x.tenantId="t1";EventPrincipal producer{"producer","t1",{}, {std::byte{0x5a}},false};assert(b.Publish(SecureEvent{2},x,producer).status==EventStatus::Delivered&&n==2);assert(p->observedOwner=="Level1.Security");
 auto deletionPath=std::filesystem::temp_directory_path()/"gplatform-authorized-delete.journal";std::error_code ec;std::filesystem::remove(deletionPath,ec);
 {EventOutbox outbox(deletionPath);OutboxEvent item;item.id={7788};item.type="security.secure";item.schemaVersion=1;item.tenantId="t1";item.source="runtime";assert(outbox.Append(item));std::string deleteError;assert(b.DeleteDurableEvent(outbox,item.id,producer,deleteError));assert(outbox.Size()==0);}
 std::filesystem::remove(deletionPath,ec);
 EventContext anon=x;assert(b.Publish(SecureEvent{1},anon,{}).status==EventStatus::Unauthorized);EventContext cross=x;cross.tenantId="t2";assert(b.Publish(SecureEvent{1},cross,producer).status==EventStatus::Unauthorized);{std::scoped_lock l(a->m);assert(a->items.size()>=3);}b.Shutdown();}