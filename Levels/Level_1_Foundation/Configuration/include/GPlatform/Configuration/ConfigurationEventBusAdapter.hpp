#pragma once
#include "ConfigurationEvents.hpp"
#include "ConfigurationService.hpp"
#include "GPlatform/Events/EventSchema.hpp"
#include <memory>
#include <utility>
namespace GPlatform::Events {
template<>struct EventSchema<GPlatform::Configuration::ConfigurationChangedEvent>{
 static constexpr std::uint32_t Version=1;
 static EventSchemaDescriptor Descriptor(){return{"gplatform.configuration.changed","GPlatform.Configuration",Version,SchemaCompatibility::Backward,DataClassification::Internal,1024*1024,true,30};}
 static bool Validate(const GPlatform::Configuration::ConfigurationChangedEvent& event,std::string& error){
  using namespace GPlatform::Configuration;
  if(event.key.empty()||event.key.size()>1024){error="configuration event key is missing or exceeds 1024 bytes";return false;}
  if(event.revision==0){error="configuration event revision must be positive";return false;}
  if(static_cast<unsigned>(event.operation)>static_cast<unsigned>(ConfigurationChangeOperation::Erase)){error="configuration event operation is invalid";return false;}
  if(static_cast<unsigned>(event.application_state)>static_cast<unsigned>(ConfigurationApplyState::TimedOut)){error="configuration application state is invalid";return false;}
  if(event.application_results.size()>256){error="configuration event contains too many apply results";return false;}
  for(const auto& result:event.application_results)if(result.consumer_id.empty()||result.consumer_id.size()>256||result.reason.size()>1024||static_cast<unsigned>(result.state)>static_cast<unsigned>(ConfigurationApplyState::TimedOut)){error="configuration apply result is invalid";return false;}
  return true;
 }
};
}
#include "GPlatform/Events/EventBus.hpp"
namespace GPlatform::Configuration::Adapters {
inline ConfigurationResult<void> AttachEventBus(ConfigurationService& service,
    std::shared_ptr<GPlatform::Events::EventBus> bus,
    GPlatform::Events::EventPrincipal principal={}) {
 using namespace GPlatform::Events;
 if(!bus)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,"A live EventBus is required");
 constexpr const char* name="gplatform.configuration.changed";
 auto schema=bus->Schemas().Find<ConfigurationChangedEvent>();
 if(!schema&&!bus->Schemas().Register<ConfigurationChangedEvent>())
  return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,"Could not register the configuration event schema");
 schema=bus->Schemas().Find<ConfigurationChangedEvent>();
 if(!schema||schema->name!=name||schema->owner!="GPlatform.Configuration")
  return ConfigurationResult<void>::Failure(ConfigurationErrorCode::InvalidArgument,"The EventBus already contains an incompatible configuration event schema");
 return service.SetEventPublisher([bus=std::move(bus),principal=std::move(principal)](const ConfigurationChangedEvent& event)mutable{
  EventContext context;context.eventType="gplatform.configuration.changed";context.source="GPlatform.ConfigurationService";context.channel="configuration";
  context.sequence=event.revision;context.producerId=principal.subject;context.tenantId=principal.tenantId;context.workspaceId=principal.workspaceId;
  context.schemaVersion=1;context.classification=DataClassification::Internal;
  const auto result=bus->Publish(event,std::move(context),principal);
  return result.status==EventStatus::Delivered||result.status==EventStatus::NoSubscribers;
 });
}
}
