#include "GPlatform/Configuration/ConfigurationAudit.hpp"
#include "GPlatform/Configuration/PlatformPaths.hpp"
#include <cassert>
#include <filesystem>
#include <string>
using namespace GPlatform::Configuration;
int main(){
 const auto directory=std::filesystem::temp_directory_path()/"gplatform-configuration-audit-test";assert(Platform::PreparePrivateDirectory(directory));
 const auto path=directory/"gplatform_configuration_audit_test.log";
 std::error_code ec;std::filesystem::remove(path,ec);
 auto store=CreateFileConfigurationAuditStore(path.string());assert(store);
 ConfigurationAuditEvent denied;denied.timestamp_unix_ms=100;denied.principal="user/alpha";denied.action="write";denied.resource="renderer.backend";denied.result=ConfigurationAuditResult::Denied;denied.reason="policy_denied";denied.correlation_id="req-1";denied.revision=7;
 std::string error;assert(store->Append(denied,error));ConfigurationAuditEvent allowed=denied;allowed.timestamp_unix_ms=200;allowed.result=ConfigurationAuditResult::Succeeded;allowed.reason="committed";allowed.revision=8;assert(store->Append(allowed,error));
 auto events=store->Query(0,0,0,error);assert(error.empty());assert(events.size()==2);assert(events[0].principal=="user/alpha");assert(events[0].result==ConfigurationAuditResult::Denied);assert(events[1].revision==8);
 std::string exported;assert(store->Export(150,250,exported,error));assert(exported.find("committed")!=std::string::npos);assert(exported.find("user/alpha")!=std::string::npos);
 assert(store->PruneBefore(150,error));auto retained=store->Query(0,0,0,error);assert(error.empty());assert(retained.size()==1&&retained.front().timestamp_unix_ms==200);
 std::filesystem::remove(path,ec);return 0;
}
