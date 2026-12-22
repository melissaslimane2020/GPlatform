#include "GPlatform/Diagnostics/Diagnostics.hpp"
#include <cassert>
using namespace GPlatform::Diagnostics;
int main(){DiagnosticsRuntime runtime;assert(runtime.Start());assert(DiagnosticsService::Instance().IsInitialized());DiagnosticsService::Instance().Metrics().GetCounter("integration.started")->Increment();assert(runtime.Stop());assert(!DiagnosticsService::Instance().IsInitialized());}
