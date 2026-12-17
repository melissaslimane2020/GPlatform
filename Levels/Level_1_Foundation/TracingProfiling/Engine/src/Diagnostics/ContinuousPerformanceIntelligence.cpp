#include "Engine/Diagnostics/ContinuousPerformanceIntelligence.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <limits>
#include <sstream>

namespace Engine {
double ContinuousPerformanceIntelligence::median(std::vector<double> v) {
    const auto mid=v.size()/2;
    std::nth_element(v.begin(),v.begin()+static_cast<std::ptrdiff_t>(mid),v.end());
    const double upper=v[mid];
    if(v.size()%2) return upper;
    std::nth_element(v.begin(),v.begin()+static_cast<std::ptrdiff_t>(mid-1),v.begin()+static_cast<std::ptrdiff_t>(mid));
    return v[mid-1]*0.5 + upper*0.5;
}
std::uint64_t ContinuousPerformanceIntelligence::now_ns() noexcept {
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}
ContinuousPerformanceIntelligence::ContinuousPerformanceIntelligence(PerformancePolicy p):policy_(p) {
    if(policy_.minimum_current_samples==0) policy_.minimum_current_samples=1;
    policy_.minimum_current_samples=(std::min)(policy_.minimum_current_samples,std::size_t{65536});
    if(policy_.current_window_capacity<policy_.minimum_current_samples) policy_.current_window_capacity=policy_.minimum_current_samples;
    if(policy_.history_capacity==0) policy_.history_capacity=1;
    policy_.history_capacity=(std::min)(policy_.history_capacity,std::size_t{1000000});
    if(policy_.maximum_baselines==0) policy_.maximum_baselines=1;
    policy_.maximum_baselines=(std::min)(policy_.maximum_baselines,std::size_t{4096});
    policy_.current_window_capacity=(std::min)(policy_.current_window_capacity,std::size_t{65536});
    if(!std::isfinite(policy_.regression_threshold)||policy_.regression_threshold<0) policy_.regression_threshold=0.05;
    if(!std::isfinite(policy_.noise_multiplier)||policy_.noise_multiplier<0) policy_.noise_multiplier=3.0;
}
Result<void> ContinuousPerformanceIntelligence::establish_baseline(std::string_view metric,std::string_view env,
 const std::vector<double>& samples,PerformanceDirection direction) {
    if(metric.empty()||env.empty()||samples.size()<3||samples.size()>65536) return Result<void>::failure(ErrorCode::InvalidArgument,"Baseline requires a metric, environment, and 3..65536 samples");
    if(metric.size()>128||env.size()>1024) return Result<void>::failure(ErrorCode::InvalidArgument,"Baseline key exceeds size limit");
    for(double x:samples) if(!std::isfinite(x)||x<0) return Result<void>::failure(ErrorCode::InvalidArgument,"Baseline samples must be finite and non-negative");
    const double center=median(samples); std::vector<double> deviations; deviations.reserve(samples.size());
    for(double x:samples) deviations.push_back(std::abs(x-center));
    std::lock_guard lock(mutex_); Key key{std::string(metric),std::string(env)};
    if(baselines_.find(key)==baselines_.end() && baselines_.size()>=policy_.maximum_baselines)
        return Result<void>::failure(ErrorCode::InvalidArgument,"Baseline cardinality limit reached");
    baselines_[key]=Baseline{center,median(std::move(deviations)),direction,samples.size()};
    windows_.erase(key); return Result<void>::success();
}
Result<PerformanceAssessment> ContinuousPerformanceIntelligence::observe(const PerformanceObservation& o) {
    if(o.metric.empty()||o.environment.empty()||o.metric.size()>128||o.environment.size()>1024||
       !std::isfinite(o.value)||o.value<0)
        return Result<PerformanceAssessment>::failure(ErrorCode::InvalidArgument,"Invalid performance observation");
    std::lock_guard lock(mutex_); Key key{o.metric,o.environment};
    auto base=baselines_.find(key);
    if(base==baselines_.end()) return Result<PerformanceAssessment>::failure(ErrorCode::NotFound,"No baseline for metric and environment");
    auto& window=windows_[key]; window.push_back(o.value);
    if(window.size()>policy_.current_window_capacity) window.erase(window.begin());
    PerformanceAssessment a; a.metric=o.metric;a.environment=o.environment;a.baseline_median=base->second.median;
    a.baseline_mad=base->second.mad;a.current_samples=window.size();a.timestamp_ns=o.timestamp_ns?o.timestamp_ns:now_ns();
    if(window.size()>=policy_.minimum_current_samples) {
        a.current_median=median(window);
        const double floor=std::max(std::abs(a.baseline_median)*policy_.regression_threshold,
                                    policy_.noise_multiplier*1.4826*a.baseline_mad);
        const double delta=a.current_median-a.baseline_median;
        // A zero baseline uses absolute delta so exported values remain finite.
        a.change_ratio=a.baseline_median==0?delta:delta/a.baseline_median;
        if(!std::isfinite(a.change_ratio)) a.change_ratio=delta;
        const bool reg=base->second.direction==PerformanceDirection::HigherIsWorse?delta>floor:delta< -floor;
        a.status=reg?PerformanceStatus::Regression:PerformanceStatus::Healthy;
    }
    if(history_.size()==policy_.history_capacity){history_.erase(history_.begin());++dropped_history_;}
    history_.push_back(a); return Result<PerformanceAssessment>::success(std::move(a));
}
std::vector<PerformanceAssessment> ContinuousPerformanceIntelligence::snapshot() const {std::lock_guard lock(mutex_);return history_;}
std::uint64_t ContinuousPerformanceIntelligence::dropped_history() const {std::lock_guard lock(mutex_);return dropped_history_;}
std::string ContinuousPerformanceIntelligence::export_csv() const {
    const auto rows = snapshot();
    const auto csv = [](std::string_view value) {
        std::string escaped;
        escaped.reserve(value.size() + 2);
        escaped.push_back('"');
        for (char ch : value) {
            if (ch == '"') escaped.push_back('"');
            escaped.push_back(ch);
        }
        escaped.push_back('"');
        return escaped;
    };
    std::ostringstream out;
    out << "# schema_version=1\n";
    out << "metric,environment,status,baseline_median,current_median,baseline_mad,change_ratio,current_samples,timestamp_ns\n";
    for (const auto& assessment : rows) {
        out << csv(assessment.metric) << ',' << csv(assessment.environment) << ','
            << (assessment.status == PerformanceStatus::Regression ? "regression" :
                assessment.status == PerformanceStatus::Healthy ? "healthy" : "insufficient")
            << ',' << std::setprecision(17) << assessment.baseline_median
            << ',' << assessment.current_median
            << ',' << assessment.baseline_mad
            << ',' << assessment.change_ratio
            << ',' << assessment.current_samples
            << ',' << assessment.timestamp_ns << '\n';
    }
    return out.str();
}
void ContinuousPerformanceIntelligence::reset_observations(){std::lock_guard lock(mutex_);windows_.clear();history_.clear();dropped_history_=0;}
}
