#include "GPlatform/Diagnostics/Diagnostics.hpp"
int main(){using namespace GPlatform::Diagnostics;DiagnosticsRuntime runtime;if(!runtime.Start())return 1;DiagnosticsService::Instance().Logs().Log(DiagnosticSeverity::Info,"example","diagnostics online");return runtime.Stop()?0:2;}
