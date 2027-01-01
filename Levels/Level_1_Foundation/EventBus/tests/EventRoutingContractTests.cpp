#include <GPlatform/Events/Events.hpp>
#include <cassert>
#include <chrono>
#include <string>
#include <stdexcept>
#include <memory>
using namespace GPlatform::Events;
struct RoutedContractEvent{int value=0;};
struct UnregisteredRouteEvent{};
struct RoutingAccessController final:EventAccessController{
 bool Authenticate(EventPrincipal&p,std::string&reason)const override{if(p.subject.empty()||p.tenantId.empty()){reason="missing principal identity";return false;}p.authenticated=true;return true;}
 bool Authorize(const EventAuthorizationRequest&q,std::string&reason)const override{if(!q.principal.authenticated||q.context.tenantId!="tenant-a"||q.schemaOwner!="Level1.Foundation"){reason="owner or tenant policy denied";return false;}return true;}
};
template<>struct GPlatform::Events::EventSchema<RoutedContractEvent>{
 static constexpr std::uint32_t Version=3;
 static EventSchemaDescriptor Descriptor(){EventSchemaDescriptor d;d.name="foundation.routed-contract";d.owner="Level1.Foundation";d.version=Version;d.compatibility=SchemaCompatibility::Backward;d.classification=DataClassification::Confidential;d.maxPayloadBytes=4096;d.durable=true;d.retentionDays=30;d.deletionPolicy=EventDeletionPolicy::DeleteAfterRetention;EventSchemaField field;field.name="value";field.type="int";field.classification=DataClassification::Confidential;d.fields.push_back(field);d.allowedConsumers={"consumer-a"};d.maxContextBytes=128;return d;}
 static bool Validate(const RoutedContractEvent&e,std::string&error){if(e.value<0){error="value must be non-negative";return false;}return true;}
};
int main(){
 EventSchemaDescriptor oversizedSchema;oversizedSchema.name="tests.oversized";oversizedSchema.owner="Level1.Tests";EventSchemaField oversizedField;oversizedField.name="payload";oversizedField.type="string";oversizedField.enumValues.resize(4097,"x");oversizedSchema.fields.push_back(std::move(oversizedField));assert(!oversizedSchema.Valid());EventSchemaDescriptor aggregateSchema;aggregateSchema.name="tests.aggregate";aggregateSchema.owner="Level1.Tests";for(int i=0;i<70;++i){EventSchemaField field;field.name="field-"+std::to_string(i);field.type="string";field.defaultValue.assign(65535,'x');aggregateSchema.fields.push_back(std::move(field));}assert(!aggregateSchema.Valid());
 EventRouter boundedRoutes;EventRouteRule hugeRule;hugeRule.version=1;hugeRule.channel="events";hugeRule.allowedFields.resize(4097,"field");assert(!boundedRoutes.AddRule(typeid(UnregisteredRouteEvent),std::move(hugeRule)));
 EventRouter defaultDeny;assert(!defaultDeny.Explain(typeid(UnregisteredRouteEvent),EventContext{}).allowed);EventRouter channelOnly;channelOnly.Add(typeid(UnregisteredRouteEvent),"events");EventContext channelContext;channelContext.channel="events";assert(channelOnly.Explain(typeid(UnregisteredRouteEvent),channelContext).allowed);assert(!channelOnly.Explain(typeid(UnregisteredRouteEvent),channelContext,true).allowed);defaultDeny.SetAllowUnregisteredLocal(true);assert(defaultDeny.Explain(typeid(UnregisteredRouteEvent),EventContext{}).allowed);assert(!defaultDeny.Explain(typeid(UnregisteredRouteEvent),EventContext{},true).allowed);EventContext confidentialRoute;confidentialRoute.classification=DataClassification::Confidential;assert(!defaultDeny.Explain(typeid(UnregisteredRouteEvent),confidentialRoute).allowed);assert(!defaultDeny.AllowsFields(typeid(UnregisteredRouteEvent),confidentialRoute,{"public"}));EventRouter versioned;EventRouteRule v1;v1.version=1;v1.channel="events";v1.tenantId="tenant-a";assert(versioned.AddRule(typeid(RoutedContractEvent),v1));
 EventContext routeContext;routeContext.channel="events";routeContext.tenantId="tenant-a";assert(versioned.Allows(typeid(RoutedContractEvent),routeContext,true));assert(!versioned.Allows(typeid(RoutedContractEvent),"events"));
 EventRouteRule v2=v1;v2.version=2;v2.tenantId="tenant-b";assert(versioned.AddRule(typeid(RoutedContractEvent),v2));
 assert(!versioned.Allows(typeid(RoutedContractEvent),routeContext,true));auto deniedRoute=versioned.Explain(typeid(RoutedContractEvent),routeContext,true);assert(!deniedRoute.allowed&&deniedRoute.ruleVersion==2&&!deniedRoute.reason.empty());routeContext.tenantId="tenant-b";assert(versioned.Allows(typeid(RoutedContractEvent),routeContext,true));auto allowedRoute=versioned.Explain(typeid(RoutedContractEvent),routeContext,true);assert(allowedRoute.allowed&&allowedRoute.ruleVersion==2);
 assert(!versioned.AddRule(typeid(RoutedContractEvent),v1));assert(versioned.RemoveRule(typeid(RoutedContractEvent),2));routeContext.tenantId="tenant-a";assert(!versioned.Explain(typeid(RoutedContractEvent),routeContext,true).allowed);
 EventRouter specificity;EventRouteRule tenantWide;tenantWide.version=7;tenantWide.channel="events";tenantWide.tenantId="tenant-a";tenantWide.allowedFields={"secret"};assert(specificity.AddRule(typeid(RoutedContractEvent),tenantWide));EventRouteRule projectScoped=tenantWide;projectScoped.projectId="project-9";projectScoped.allowedFields={"public"};assert(specificity.AddRule(typeid(RoutedContractEvent),projectScoped));EventContext scopedContext;scopedContext.channel="events";scopedContext.tenantId="tenant-a";scopedContext.projectId="project-9";auto specificityDenied=specificity.Explain(typeid(RoutedContractEvent),scopedContext,true,{"secret"},true);assert(!specificityDenied.allowed&&specificityDenied.reason.find("most-specific")!=std::string::npos);
 EventRouteRule conflictingTie=projectScoped;conflictingTie.allowedFields={"secret"};assert(specificity.AddRule(typeid(RoutedContractEvent),conflictingTie));auto specificityTie=specificity.Explain(typeid(RoutedContractEvent),scopedContext,true,{"secret"},true);assert(!specificityTie.allowed&&specificityTie.reason.find("most-specific")!=std::string::npos);

 routeContext.tenantId="tenant-b";EventRouter fieldRouter;EventRouteRule noFieldRule;noFieldRule.version=1;noFieldRule.channel="events";noFieldRule.tenantId="tenant-b";assert(fieldRouter.AddRule(typeid(RoutedContractEvent),noFieldRule));assert(!fieldRouter.Explain(typeid(RoutedContractEvent),routeContext,true,{"secret"},true).allowed);EventRouteRule fieldRule;fieldRule.version=1;fieldRule.channel="events";fieldRule.tenantId="tenant-b";fieldRule.allowedFields={"permitted"};assert(fieldRouter.AddRule(typeid(RoutedContractEvent),fieldRule));auto fieldDenied=fieldRouter.Explain(typeid(RoutedContractEvent),routeContext,true,{"secret"},true);assert(!fieldDenied.allowed&&fieldDenied.reason.find("schema fields")!=std::string::npos);assert(fieldRouter.Explain(typeid(RoutedContractEvent),routeContext,true,{},true).allowed);
 EventBus localOptIn;auto localSub=localOptIn.Subscribe<UnregisteredRouteEvent>([](const auto&){});(void)localSub;assert(localOptIn.Publish(UnregisteredRouteEvent{}).status==EventStatus::Rejected);localOptIn.Router().SetAllowUnregisteredLocal(true);assert(localOptIn.Publish(UnregisteredRouteEvent{}).status==EventStatus::Delivered);localOptIn.Shutdown();EventBus strictLocal;assert(strictLocal.Schemas().Register<RoutedContractEvent>());EventContext unconfigured;unconfigured.channel="workspace.events";unconfigured.schemaVersion=3;unconfigured.classification=DataClassification::Confidential;assert(strictLocal.Publish(RoutedContractEvent{1},unconfigured).status==EventStatus::Rejected);strictLocal.Shutdown();EventBus noOwnerAuth;assert(noOwnerAuth.Schemas().Register<RoutedContractEvent>());EventRouteRule ownerRoute;ownerRoute.version=1;ownerRoute.channel="workspace.events";ownerRoute.tenantId="tenant-a";ownerRoute.allowedFields={"value"};assert(noOwnerAuth.Router().AddRule(typeid(RoutedContractEvent),ownerRoute));EventContext ownerContext;ownerContext.channel="workspace.events";ownerContext.tenantId="tenant-a";ownerContext.classification=DataClassification::Confidential;ownerContext.schemaVersion=3;assert(noOwnerAuth.Publish(RoutedContractEvent{1},ownerContext).status==EventStatus::Unauthorized);bool ownerSubscriptionDenied=false;try{auto denied=noOwnerAuth.Subscribe<RoutedContractEvent>([](const auto&){},EventSubscriptionOptions{.consumerId="consumer-a",.channel="workspace.events",.tenantId="tenant-a"});(void)denied;}catch(const std::invalid_argument&){ownerSubscriptionDenied=true;}assert(ownerSubscriptionDenied);noOwnerAuth.Shutdown();
 EventBusConfig config;config.accessController=std::make_shared<RoutingAccessController>();config.requireAuthenticatedProducer=true;config.requireAuthenticatedSubscribers=true;EventBus bus(config);assert(bus.Schemas().Register<RoutedContractEvent>());
 auto descriptor=bus.Schemas().Find<RoutedContractEvent>();assert(descriptor&&descriptor->version==3&&descriptor->durable);
 std::string error;assert(!bus.Schemas().Validate(RoutedContractEvent{1},2,error));assert(error=="Event schema version mismatch");
 bus.Router().Add(typeid(RoutedContractEvent),"workspace.events");
 EventRouteRule scoped;scoped.version=1;scoped.channel="workspace.events";scoped.tenantId="tenant-a";scoped.workspaceId="project-7";scoped.projectId="project-9";scoped.partitionPrefix="partition-";scoped.minSchemaVersion=3;scoped.maxSchemaVersion=3;scoped.allowedFields={"value"};assert(bus.Router().AddRule(typeid(RoutedContractEvent),scoped));
 assert(!bus.Router().Allows(typeid(UnregisteredRouteEvent),EventContext{},true));
 int received=0;EventSubscriptionOptions options;options.channel="workspace.events";options.tenantId="tenant-a";options.workspaceId="project-7";options.projectId="project-9";options.consumerId="consumer-a";options.principal={"consumer-a","tenant-a",{}, {std::byte{0x41}},false};
 auto subscription=bus.Subscribe<RoutedContractEvent>([&](const auto&e){received+=e.value;},options);auto unauthorizedOptions=options;unauthorizedOptions.consumerId="consumer-b";bool consumerDenied=false;try{auto unauthorized=bus.Subscribe<RoutedContractEvent>([](const auto&){},unauthorizedOptions);(void)unauthorized;}catch(const std::invalid_argument&){consumerDenied=true;}assert(consumerDenied);
 EventPrincipal publisher{"publisher","tenant-a",{}, {std::byte{0x42}},false};EventContext context;context.channel="workspace.events";context.tenantId="tenant-a";context.schemaVersion=3;context.workspaceId="project-7";context.projectId="project-9";context.partitionKey="partition-42";context.classification=DataClassification::Confidential;assert(context.id);
 assert(bus.Publish(RoutedContractEvent{4},context,publisher).delivered==1);assert(received==4);auto downgraded=context;downgraded.classification=DataClassification::Internal;assert(bus.Publish(RoutedContractEvent{1},downgraded,publisher).status==EventStatus::Unauthorized);auto oversized=context;oversized.source=std::string(200,'x');assert(bus.Publish(RoutedContractEvent{1},oversized,publisher).status==EventStatus::ValidationFailed);
 auto history=bus.History();assert(!history.empty()&&history.front().redacted);assert(history.front().context.source.empty()&&history.front().context.idempotencyKey.empty()&&history.front().context.traceIdHex.empty()&&history.front().reason=="redacted by event classification policy");
 auto restricted=context;restricted.classification=DataClassification::Restricted;restricted.source="private-source";restricted.producerId="private-producer";restricted.tenantId="tenant-a";assert(bus.Publish(RoutedContractEvent{1},restricted,publisher).delivered==1);assert(received==5);auto restrictedHistory=bus.History();assert(!restrictedHistory.empty()&&restrictedHistory.front().redacted&&restrictedHistory.front().context.tenantId.empty()&&restrictedHistory.front().context.workspaceId.empty()&&restrictedHistory.front().context.projectId.empty());
 auto wrongTenant=context;wrongTenant.tenantId="tenant-b";assert(bus.Publish(RoutedContractEvent{8},wrongTenant,publisher).status==EventStatus::Rejected);assert(received==5);
 auto wrongRoute=context;wrongRoute.channel="diagnostics";assert(bus.Publish(RoutedContractEvent{2},wrongRoute,publisher).status==EventStatus::Rejected);assert(received==5);
 assert(bus.Router().Remove(typeid(RoutedContractEvent),"workspace.events"));assert(bus.Router().RemoveRule(typeid(RoutedContractEvent),1));assert(!bus.Router().HasRoutes(typeid(RoutedContractEvent)));bus.Router().SetAllowUnregisteredLocal(false);assert(bus.Publish(RoutedContractEvent{1},context,publisher).status==EventStatus::Rejected);
 EventContext durableContext;durableContext.channel="durable.events";durableContext.tenantId="tenant-a";durableContext.classification=DataClassification::Confidential;
 // Durable route-policy bootstrap, monotonic versions, explicit rollback and restart recovery.
 const auto policyPath=std::filesystem::temp_directory_path()/"gplatform-event-route-policy-tests.journal";
 {
  EventRouter recoveredAfterRollback;std::string policyError;assert(recoveredAfterRollback.EnablePersistence(policyPath,policyError));
  assert(recoveredAfterRollback.BindPersistentPolicy(typeid(RoutedContractEvent),"foundation.routed-contract",4,policyError));
  auto restoredV4=recoveredAfterRollback.Explain(typeid(RoutedContractEvent),durableContext,true,{"value"},true);
  assert(restoredV4.allowed&&restoredV4.ruleVersion==4);
 }
 std::filesystem::remove(policyPath);std::filesystem::remove(policyPath.string()+".lock");
 {
  EventRouter durable;std::string policyError;assert(durable.EnablePersistence(policyPath,policyError));
  EventRouteRule durableV4;durableV4.version=4;durableV4.channel="durable.events";durableV4.tenantId="tenant-a";durableV4.allowedFields={"value"};
  assert(durable.CommitPolicy(typeid(RoutedContractEvent),"foundation.routed-contract",4,{durableV4},policyError));
  auto decision4=durable.Explain(typeid(RoutedContractEvent),durableContext,true,{"value"},true);assert(decision4.allowed&&decision4.ruleVersion==4);
  EventRouteRule durableV5=durableV4;durableV5.version=5;durableV5.tenantId="tenant-b";
  assert(durable.CommitPolicy(typeid(RoutedContractEvent),"foundation.routed-contract",5,{durableV5},policyError));
  assert(!durable.AddRule(typeid(RoutedContractEvent),durableV4));
  assert(!durable.CommitPolicy(typeid(RoutedContractEvent),"foundation.routed-contract",4,{durableV4},policyError));
  assert(durable.RollbackPolicy(typeid(RoutedContractEvent),"foundation.routed-contract",4,5,policyError));
  assert(durable.PolicyAudit().size()==2);
 }
 {
  EventRouter recovered;std::string policyError;assert(recovered.EnablePersistence(policyPath,policyError));
  assert(!recovered.BindPersistentPolicy(typeid(RoutedContractEvent),"foundation.routed-contract",4,policyError));
  assert(recovered.BindPersistentPolicy(typeid(RoutedContractEvent),"foundation.routed-contract",5,policyError));
  EventContext tenantB=durableContext;tenantB.tenantId="tenant-b";
  auto restored=recovered.Explain(typeid(RoutedContractEvent),tenantB,true,{"value"},true);
  assert(restored.allowed&&restored.ruleVersion==5);
  assert(!recovered.Explain(typeid(RoutedContractEvent),durableContext,true,{"value"},true).allowed);
  assert(recovered.RollbackPolicy(typeid(RoutedContractEvent),"foundation.routed-contract",4,5,policyError));
  assert(recovered.PolicyAudit().size()==3);
  assert(recovered.PolicyAudit()[1].previousVersion==4&&recovered.PolicyAudit()[1].activeVersion==5);
  assert(recovered.PolicyAudit()[2].previousVersion==5&&recovered.PolicyAudit()[2].activeVersion==4);
  assert(!recovered.Explain(typeid(UnregisteredRouteEvent),durableContext,true).allowed);
 }
 std::filesystem::remove(policyPath);std::filesystem::remove(policyPath.string()+".lock");
 // EventBus must finish durable policy bootstrap before creating dispatch workers.
 const auto busPolicyPath=std::filesystem::temp_directory_path()/"gplatform-event-bus-route-policy-tests.journal";
 std::filesystem::remove(busPolicyPath);std::filesystem::remove(busPolicyPath.string()+".lock");
 {
  EventRouter seed;std::string bootstrapError;assert(seed.EnablePersistence(busPolicyPath,bootstrapError));
  EventRouteRule startupRule;startupRule.version=1;startupRule.channel="startup.events";startupRule.tenantId="tenant-a";
  assert(seed.CommitPolicy(typeid(RoutedContractEvent),"foundation.routed-contract",1,{startupRule},bootstrapError));
 }
 {
  EventBusConfig secureConfig;secureConfig.requirePersistentRoutePolicies=true;secureConfig.accessController=std::make_shared<RoutingAccessController>();
  secureConfig.routePolicyBootstrap=[&](EventRouter&router,std::string&error){
   return router.EnablePersistence(busPolicyPath,error)&&router.BindPersistentPolicy(typeid(RoutedContractEvent),"foundation.routed-contract",1,error);
  };
  EventBus secureBus(secureConfig);
  assert(secureBus.Schemas().Register<RoutedContractEvent>());EventContext startupContext;startupContext.channel="startup.events";startupContext.tenantId="tenant-a";startupContext.classification=DataClassification::Confidential;startupContext.schemaVersion=3;
  auto startupDecision=secureBus.Router().Explain(typeid(RoutedContractEvent),startupContext,true);
  assert(startupDecision.allowed&&startupDecision.ruleVersion==1);
  EventContext asyncDenied=startupContext;asyncDenied.tenantId="tenant-b";
  assert(secureBus.PublishAsync(RoutedContractEvent{1},asyncDenied).status==EventStatus::Rejected);
  secureBus.Shutdown(true);
  EventBusConfig missingBootstrap;missingBootstrap.requirePersistentRoutePolicies=true;bool bootstrapRequired=false;
  try{EventBus invalidBus(missingBootstrap);}catch(const std::invalid_argument&){bootstrapRequired=true;}
  assert(bootstrapRequired);
  EventBusConfig mismatchConfig;mismatchConfig.requirePersistentRoutePolicies=true;
  mismatchConfig.routePolicyBootstrap=[&](EventRouter&router,std::string&error){
   return router.EnablePersistence(busPolicyPath,error)&&router.BindPersistentPolicy(typeid(RoutedContractEvent),"foundation.routed-contract",2,error);
  };
  bool versionMismatchRejected=false;try{EventBus invalidVersion(mismatchConfig);}catch(const std::invalid_argument&){versionMismatchRejected=true;}
  assert(versionMismatchRejected);
 }
 std::filesystem::remove(busPolicyPath);std::filesystem::remove(busPolicyPath.string()+".lock");
 EventRetryPolicy retry;retry.initialDelay=std::chrono::milliseconds{100};retry.maxDelay=std::chrono::milliseconds{500};retry.jitterRatio=0.25;assert(retry.Valid());
 auto jittered=retry.DelayForJittered(2,42);assert(jittered.count()>=0&&jittered<=retry.maxDelay);assert(retry.DelayForJittered(2,42)==jittered);
 bus.Shutdown(true);
}
