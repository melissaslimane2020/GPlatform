#include "GPlatform/Diagnostics/Diagnostics.hpp"
#include <iostream>
int main(){GPlatform::Diagnostics::MetricRegistry registry;registry.GetCounter("jobs_completed")->Increment(17);std::cout<<GPlatform::Diagnostics::MetricExporter::ToPrometheus(registry.Snapshot());}
