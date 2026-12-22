#include <GPlatform/Diagnostics/Diagnostics.hpp>
int main(){GPlatform::Diagnostics::MetricRegistry registry;registry.GetCounter("package.consumer")->Increment();return registry.GetCounter("package.consumer")->Value()==1?0:1;}
