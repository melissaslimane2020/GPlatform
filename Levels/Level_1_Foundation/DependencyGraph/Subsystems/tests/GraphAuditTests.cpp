#include "GPlatform/DependencyGraph/DependencyGraph.hpp"
#include <cassert>
using namespace GPlatform::DependencyGraph;
static SourceReference VerifiedSource(const std::string& id){SourceReference s;s.system="verified-catalog";s.record_id=id;s.revision="7";s.fingerprint="sha256:"+std::string(64,'a');s.captured_at_utc="2026-12-20T08:00:00Z";s.entity_uri="https://example.invalid/catalog/"+id;s.trust=SourceTrust::Verified;return s;}
int main(){
 GraphPrincipal reader{"reader",{GraphPermission::Read}};SourceTrustPolicy policy;SourceReference unverified{"external-feed","record","1"};assert(policy.CanIngest(unverified,GraphPrincipal::LocalSystem()));assert(!policy.CanApprove(unverified,GraphPrincipal{"reviewer",{GraphPermission::Approve}}));assert(!policy.CanExport(unverified,reader));
 SnapshotStore store;auto tx=store.BeginTransaction();Node node;node.id="unverified";node.kind="asset";node.source=unverified;assert(tx.AddNode(node));assert(tx.SetActor("importer"));auto committed=tx.Commit();assert(committed);
 auto audit=store.AuditTrail();assert(audit);auto entries=audit->Entries();assert(entries.size()==1&&entries[0].actor=="importer"&&!entries[0].approved&&entries[0].source_systems.size()==1&&entries[0].source_systems[0]=="external-feed");assert(audit->Verify());
 auto approved=store.BeginTransaction();Node trusted;trusted.id="trusted";trusted.kind="asset";trusted.source=VerifiedSource("trusted");assert(approved.AddNode(trusted));GraphPrincipal reviewer{"reviewer",{GraphPermission::Approve}};assert(approved.RequestApproval(reviewer,policy));auto approvedSnapshot=approved.Commit();assert(approvedSnapshot);entries=audit->Entries();assert(entries.size()==2&&entries[1].approved&&entries[1].actor=="reviewer"&&audit->Verify());
 auto denied=store.BeginTransaction();Node invalid;invalid.id="revoked";invalid.kind="asset";invalid.source=unverified;invalid.source.trust=SourceTrust::Revoked;assert(denied.AddNode(invalid));auto rejected=denied.Commit();assert(!rejected&&rejected.Failure().code==ErrorCode::InvalidArgument);
 return 0;
}