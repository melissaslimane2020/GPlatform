#include "GPlatform/DependencyGraph/DependencyGraph.hpp"
#include <cassert>
using namespace GPlatform::DependencyGraph;
int main(){
 SnapshotStore store;auto missingSource=store.BeginTransaction();Node unprovenanced;unprovenanced.id="no-source";unprovenanced.kind="asset";assert(missingSource.AddNode(unprovenanced));assert(!missingSource.Commit());auto invalid=store.BeginTransaction();Node partial;partial.id="partial";partial.kind="asset";partial.source.system="registry";assert(invalid.AddNode(partial));auto rejected=invalid.Commit();assert(!rejected);
 auto valid=store.BeginTransaction();Node trusted;trusted.id="trusted";trusted.kind="asset";trusted.source.system="registry";trusted.source.record_id="42";trusted.source.revision="r2";trusted.source.fingerprint="sha256:aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";trusted.source.captured_at_utc="2026-12-20T00:00:00Z";trusted.source.entity_uri="asset://asset-registry/asset-42";trusted.source.trust=SourceTrust::Trusted;assert(valid.AddNode(trusted));assert(valid.Commit());
 auto malformed=store.BeginTransaction();Node badDigest;badDigest.id="bad-digest";badDigest.kind="asset";badDigest.source=trusted.source;badDigest.source.record_id="43";badDigest.source.fingerprint="sha256:abc";assert(malformed.AddNode(badDigest));assert(!malformed.Commit());
 auto badTime=store.BeginTransaction();Node invalidTime;invalidTime.id="bad-time";invalidTime.kind="asset";invalidTime.source=trusted.source;invalidTime.source.record_id="44";invalidTime.source.captured_at_utc="2026-13-20T00:00:00Z";assert(badTime.AddNode(invalidTime));assert(!badTime.Commit());
 auto badUri=store.BeginTransaction();Node invalidUri;invalidUri.id="bad-uri";invalidUri.kind="asset";invalidUri.source=trusted.source;invalidUri.source.record_id="45";invalidUri.source.entity_uri="asset://";assert(badUri.AddNode(invalidUri));assert(!badUri.Commit());
 auto badCalendar=store.BeginTransaction();Node invalidCalendar;invalidCalendar.id="bad-calendar";invalidCalendar.kind="asset";invalidCalendar.source=trusted.source;invalidCalendar.source.record_id="46";invalidCalendar.source.captured_at_utc="2026-02-31T00:00:00Z";assert(badCalendar.AddNode(invalidCalendar));assert(!badCalendar.Commit());
 return 0;
}
