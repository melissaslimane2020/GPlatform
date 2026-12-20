#pragma once
#include <string>

namespace GPlatform::DependencyGraph {
enum class SourceTrust { Unspecified, Unverified, Verified, Trusted, Revoked };
enum class SourceStatus { Active, Stale, Invalidated };
struct SourceReference {
 std::string system;
 std::string record_id;
 std::string revision;
 std::string fingerprint;
 std::string captured_at_utc;
 std::string entity_uri;
 SourceTrust trust{SourceTrust::Unverified};
 SourceStatus status{SourceStatus::Active};
 bool Empty()const noexcept{return system.empty()&&record_id.empty()&&revision.empty()&&fingerprint.empty()&&captured_at_utc.empty()&&entity_uri.empty()&&trust==SourceTrust::Unverified&&status==SourceStatus::Active;}
 bool CompleteIdentity()const noexcept{return !system.empty()&&!record_id.empty();}
 bool HasFetchableReference()const noexcept{return entity_uri.find("://")!=std::string::npos&&entity_uri.find(' ')==std::string::npos;}
 bool Verifiable()const noexcept{return CompleteIdentity()&&!fingerprint.empty()&&!revision.empty()&&!captured_at_utc.empty()&&HasFetchableReference()&&trust>=SourceTrust::Verified&&trust!=SourceTrust::Revoked&&status==SourceStatus::Active;}
};
}