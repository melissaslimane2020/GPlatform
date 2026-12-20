#include "GPlatform/DependencyGraph/VersionRange.hpp"
#include <cassert>
using namespace GPlatform::DependencyGraph;
int main(){
 auto stable=VersionRange::Parse(">=1.2.0 <2.0.0");assert(stable&&stable->Contains("1.2.0")&&stable->Contains("1.9.9")&&!stable->Contains("2.0.0"));
 auto alternatives=VersionRange::Parse("^1.4.0 || ~2.3.0");assert(alternatives&&alternatives->Contains("1.9.0")&&alternatives->Contains("2.3.8")&&!alternatives->Contains("2.4.0"));
 auto wildcard=VersionRange::Parse("1.5.x");assert(wildcard&&wildcard->Contains("1.5.0")&&wildcard->Contains("1.5.99")&&!wildcard->Contains("1.6.0"));
 auto majorWildcard=VersionRange::Parse("1.x");assert(majorWildcard&&majorWildcard->Contains("1.0.0")&&majorWildcard->Contains("1.99.99")&&!majorWildcard->Contains("2.0.0"));
 auto majorShorthand=VersionRange::Parse("1");assert(majorShorthand&&majorShorthand->Contains("1.0.0")&&majorShorthand->Contains("1.8.4")&&!majorShorthand->Contains("2.0.0"));
 auto minorShorthand=VersionRange::Parse("1.2");assert(minorShorthand&&minorShorthand->Contains("1.2.0")&&minorShorthand->Contains("1.2.99")&&!minorShorthand->Contains("1.3.0"));
 auto minorWildcard=VersionRange::Parse("1.2.*");assert(minorWildcard&&minorWildcard->Contains("1.2.0")&&minorWildcard->Contains("1.2.99")&&!minorWildcard->Contains("1.3.0"));
 auto prerelease=VersionRange::Parse(">=1.0.0-alpha <1.0.0");assert(prerelease&&prerelease->Contains("1.0.0-alpha.2")&&!prerelease->Contains("1.0.0"));auto stableOnly=VersionRange::Parse(">=1.0.0 <2.0.0");assert(stableOnly&&!stableOnly->Contains("1.1.0-alpha"));
 assert(detail::CompareVersion("1.0.0-alpha","1.0.0")<0);assert(detail::CompareVersion("1.0.0+build.1","1.0.0+build.2")==0);
 assert(!VersionRange::Parse(">=1.2"));assert(!VersionRange::Parse("^"));assert(!VersionRange::Parse("1.x.3"));assert(!detail::Version("01.2.3"));assert(!detail::Version("1.2.3-01"));assert(!detail::Version("1.2.3+foo..bar"));assert(!detail::Version("1.2.3+foo+bar"));assert(detail::CompareVersion("1.0.0-999999999999999999999999","1.0.0-1000000000000000000000000")<0);
 return 0;
}