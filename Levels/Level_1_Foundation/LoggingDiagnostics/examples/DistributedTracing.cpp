#include "GPlatform/Diagnostics/Diagnostics.hpp"
#include <iostream>
int main(){using namespace GPlatform::Diagnostics;Tracer tracer;{SpanScope request(tracer,"request");auto parent=request.Get()->context;{SpanScope database(tracer,"database",&parent);}}std::cout<<TraceExporter::ToChromeTrace(tracer.Snapshot());}
