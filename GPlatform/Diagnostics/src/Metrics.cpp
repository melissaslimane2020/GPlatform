
#include <sstream>
#include "GPlatform/Diagnostics/Core/DiagnosticsApi.hpp"
#include <cmath>
#include <cctype>
namespace GPlatform::Diagnostics {
void Histogram::Observe(double v){if(!std::isfinite(v))return;std::lock_guard l(mutex_);if(data_.count==0)data_.minimum=data_.maximum=v;else{data_.minimum=std::min(data_.minimum,v);data_.maximum=std::max(data_.maximum,v);}data_.sum+=v;++data_.count;if(capacity_){if(data_.samples.size()<capacity_)data_.samples.push_back(v);else data_.samples[data_.count%capacity_]=v;}}
HistogramSnapshot Histogram::Snapshot()const{std::lock_guard l(mutex_);return data_;}
std::shared_ptr<Counter>MetricRegistry::GetCounter(const std::string&n){std::lock_guard l(mutex_);auto&v=counters_[n];if(!v)v=std::make_shared<Counter>();return v;}
std::shared_ptr<Gauge>MetricRegistry::GetGauge(const std::string&n){std::lock_guard l(mutex_);auto&v=gauges_[n];if(!v)v=std::make_shared<Gauge>();return v;}
std::shared_ptr<Histogram>MetricRegistry::GetHistogram(const std::string&n){std::lock_guard l(mutex_);auto&v=histograms_[n];if(!v)v=std::make_shared<Histogram>();return v;}
MetricSnapshot MetricRegistry::Snapshot()const{MetricSnapshot s;std::lock_guard l(mutex_);for(auto&[n,v]:counters_)s.values[n]=static_cast<double>(v->Value());for(auto&[n,v]:gauges_)s.values[n]=v->Value();for(auto&[n,v]:histograms_){auto h=v->Snapshot();s.values[n+".count"]=static_cast<double>(h.count);s.values[n+".sum"]=h.sum;}return s;}
std::string MetricExporter::ToPrometheus(const MetricSnapshot&s){std::ostringstream o;for(auto&[n,v]:s.values){auto k=n;for(char&c:k)if(!std::isalnum(static_cast<unsigned char>(c))&&c!='_')c='_';o<<k<<' '<<v<<'\n';}return o.str();}
void Profiler::Record(std::string n,double ms){std::lock_guard l(mutex_);auto&e=data_.entries[n];if(e.calls++==0)e.minMs=e.maxMs=ms;else{e.minMs=std::min(e.minMs,ms);e.maxMs=std::max(e.maxMs,ms);}e.totalMs+=ms;}
ProfileSnapshot Profiler::Snapshot()const{std::lock_guard l(mutex_);return data_;}void Profiler::Reset(){std::lock_guard l(mutex_);data_={};}
}
