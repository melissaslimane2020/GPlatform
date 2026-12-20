#pragma once
#include "SourceReference.hpp"
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
namespace GPlatform::DependencyGraph {
enum class GraphPermission { Read, Ingest, Modify, Approve, Export };
struct GraphPrincipal {
 std::string id;
 std::set<GraphPermission> permissions;
 bool Has(GraphPermission permission)const{return permissions.contains(permission);}
 // The callback must delegate to the platform authenticated identity/authorization authority.
 static GraphPrincipal FromPermissionAuthority(std::string principalId,const std::function<bool(std::string_view,GraphPermission)>& authorize){
  GraphPrincipal principal;principal.id=std::move(principalId);if(!authorize)return principal;
  for(const auto permission:{GraphPermission::Read,GraphPermission::Ingest,GraphPermission::Modify,GraphPermission::Approve,GraphPermission::Export})if(authorize(principal.id,permission))principal.permissions.insert(permission);
  return principal;
 }
 static GraphPrincipal LocalSystem(){return {"local-system",{GraphPermission::Read,GraphPermission::Ingest,GraphPermission::Modify,GraphPermission::Approve,GraphPermission::Export}};}
};
class SourceTrustPolicy final {
 std::map<std::string,SourceTrust> minimum_by_system_;
 static int Rank(SourceTrust trust){switch(trust){case SourceTrust::Unspecified:return 0;case SourceTrust::Unverified:return 1;case SourceTrust::Verified:return 2;case SourceTrust::Trusted:return 3;case SourceTrust::Revoked:return -1;}return -1;}
 bool MeetsMinimum(const SourceReference& source)const{auto found=minimum_by_system_.find(source.system);return found==minimum_by_system_.end()||Rank(source.trust)>=Rank(found->second);}
public:
 bool allow_unverified_ingestion{true};
 bool require_verifiable_approval{true};
 bool allow_stale_read{true};
 void SetMinimumTrust(std::string sourceSystem,SourceTrust trust){minimum_by_system_[std::move(sourceSystem)]=trust;}
 bool CanRead(const SourceReference& source,const GraphPrincipal& principal)const{return principal.Has(GraphPermission::Read)&&source.Valid()&&source.trust!=SourceTrust::Revoked&&(allow_stale_read||source.status==SourceStatus::Active)&&MeetsMinimum(source);}
 bool CanIngest(const SourceReference& source,const GraphPrincipal& principal)const{return principal.Has(GraphPermission::Read)&&principal.Has(GraphPermission::Ingest)&&source.Valid()&&source.trust!=SourceTrust::Revoked&&(allow_unverified_ingestion||source.trust==SourceTrust::Verified||source.trust==SourceTrust::Trusted)&&MeetsMinimum(source);}
 bool CanModify(const SourceReference& source,const GraphPrincipal& principal)const{return principal.Has(GraphPermission::Read)&&principal.Has(GraphPermission::Modify)&&source.Valid()&&source.trust!=SourceTrust::Revoked&&source.status==SourceStatus::Active&&MeetsMinimum(source);}
 bool CanApprove(const SourceReference& source,const GraphPrincipal& principal)const{return principal.Has(GraphPermission::Read)&&principal.Has(GraphPermission::Approve)&&source.Valid()&&source.trust!=SourceTrust::Revoked&&MeetsMinimum(source)&&(!require_verifiable_approval||source.Verifiable());}
 bool CanExport(const SourceReference& source,const GraphPrincipal& principal)const{return principal.Has(GraphPermission::Read)&&principal.Has(GraphPermission::Export)&&source.Valid()&&source.trust!=SourceTrust::Revoked&&MeetsMinimum(source);}
};
}