#pragma once
#include "EventContext.hpp"
#include <chrono>
#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>
namespace GPlatform::Events {
enum class EventOperation {Publish,Subscribe,Deliver,Replay,Delete,Manage};
struct EventPrincipal {std::string subject,tenantId,workspaceId;std::vector<std::byte> credential;bool authenticated=false;};
struct EventAuthorizationRequest {EventOperation operation=EventOperation::Publish;EventPrincipal principal;std::string eventType,channel;EventContext context;std::string schemaOwner;};
class EventAccessController {public:virtual ~EventAccessController()=default;virtual bool Authenticate(EventPrincipal&,std::string& reason)const=0;virtual bool Authorize(const EventAuthorizationRequest&,std::string& reason)const=0;};
struct EventAuditRecord {EventOperation operation=EventOperation::Publish;EventId eventId{};std::string eventType,subject,source,tenantId,workspaceId,channel,outcome,reason;std::chrono::system_clock::time_point at=std::chrono::system_clock::now();DataClassification classification=DataClassification::Internal;std::uint64_t cursor=0;};
class EventAuditSink {public:virtual ~EventAuditSink()=default;virtual void Record(const EventAuditRecord&)noexcept=0;};
}