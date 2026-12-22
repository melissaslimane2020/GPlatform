#include "GPlatform/Diagnostics/Diagnostics.hpp"
#include <cassert>
int main(){using namespace GPlatform::Diagnostics;assert(!PlatformDiagnostics::Name().empty());assert(PlatformDiagnostics::HardwareConcurrency()>0);assert(PlatformDiagnostics::ProcessId()>0);}
