#pragma once
#include "GPlatform/Diagnostics/Export.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <exception>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <queue>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <variant>
#include <utility>
#include <cstddef>
#include <vector>
namespace GPlatform::Diagnostics {
enum class DiagnosticSeverity:std::uint8_t{Trace,Debug,Info,Warning,Error,Critical,Off};
using LogLevel=DiagnosticSeverity;
enum class DiagnosticError{None,InvalidArgument,NotRunning,IoFailure,Unsupported,AlreadyInitialized,Internal};
template<class T>class DiagnosticResult{public:DiagnosticResult(T v):value_(std::move(v)){}DiagnosticResult(DiagnosticError e,std::string m):error_(e),message_(std::move(m)){}explicit operator bool()const{return value_.has_value();}T&Value(){return value_.value();}const T&Value()const{return value_.value();}DiagnosticError Error()const{return error_;}const std::string&Message()const{return message_;}private:std::optional<T>value_;DiagnosticError error_{DiagnosticError::None};std::string message_;};
template<>class DiagnosticResult<void>{public:DiagnosticResult()=default;DiagnosticResult(DiagnosticError e,std::string m):error_(e),message_(std::move(m)){}explicit operator bool()const{return error_==DiagnosticError::None;}DiagnosticError Error()const{return error_;}const std::string&Message()const{return message_;}private:DiagnosticError error_{DiagnosticError::None};std::string message_;};
using FieldValue=std::variant<std::string,std::int64_t,double,bool>;
struct LogField{std::string key;FieldValue value;};
struct DiagnosticContext{std::string traceId,spanId,component;std::map<std::string,std::string>attributes;};
struct LogRecord{std::chrono::system_clock::time_point timestamp{std::chrono::system_clock::now()};DiagnosticSeverity severity{DiagnosticSeverity::Info};std::string category,message,file,function;std::uint32_t line{};std::uint64_t sequence{};DiagnosticContext context;std::vector<LogField>fields;};
struct DiagnosticRecord{DiagnosticSeverity severity;std::string source,message;};
struct LogFilter{DiagnosticSeverity minimum{DiagnosticSeverity::Trace};std::set<std::string>categories;bool Accepts(const LogRecord&r)const{return r.severity>=minimum&&(categories.empty()||categories.contains(r.category));}};
struct DiagnosticsConfig{std::size_t queueCapacity{8192};DiagnosticSeverity minimumSeverity{DiagnosticSeverity::Trace};bool redactSecrets{true};bool blockOnOverflow{false};};
struct LogStatistics{std::uint64_t accepted{},written{},dropped{},filtered{},writeErrors{};std::size_t queued{};};
struct LogRotationPolicy{std::uintmax_t maxBytes{10*1024*1024};std::size_t maxFiles{5};};
struct LogRetentionPolicy{std::chrono::hours maxAge{24*30};std::uintmax_t maxTotalBytes{256*1024*1024};};
class ILogSink{public:virtual~ILogSink()=default;virtual DiagnosticResult<void>Write(const LogRecord&)=0;virtual DiagnosticResult<void>Flush()=0;};
class LogRedactor{public:static std::string Redact(std::string_view);static void Redact(LogRecord&);};
class ConsoleSink:public ILogSink{public:DiagnosticResult<void>Write(const LogRecord&)override;DiagnosticResult<void>Flush()override;};
class FileSink:public ILogSink{public:explicit FileSink(std::filesystem::path);DiagnosticResult<void>Write(const LogRecord&)override;DiagnosticResult<void>Flush()override;protected:std::filesystem::path path_;std::mutex mutex_;std::ofstream stream_;};
class RotatingFileSink:public FileSink{public:RotatingFileSink(std::filesystem::path,LogRotationPolicy={});DiagnosticResult<void>Write(const LogRecord&)override;private:LogRotationPolicy policy_;};
class DebuggerSink:public ILogSink{public:DiagnosticResult<void>Write(const LogRecord&)override;DiagnosticResult<void>Flush()override;};
class MemorySink:public ILogSink{public:explicit MemorySink(std::size_t capacity=4096):capacity_(std::max<std::size_t>(1,capacity)){}DiagnosticResult<void>Write(const LogRecord&)override;DiagnosticResult<void>Flush()override{return{};}std::vector<LogRecord>Snapshot()const;void Clear();private:std::size_t capacity_;mutable std::mutex mutex_;std::vector<LogRecord>records_;};
class Logger{public:explicit Logger(DiagnosticsConfig={});~Logger();Logger(const Logger&)=delete;DiagnosticResult<void>AddSink(std::shared_ptr<ILogSink>);DiagnosticResult<void>Start();DiagnosticResult<void>Stop();DiagnosticResult<void>Flush();bool Log(LogRecord);bool Log(DiagnosticSeverity,std::string,std::string);LogStatistics Statistics()const;void SetFilter(LogFilter);private:void Worker();DiagnosticsConfig config_;mutable std::mutex mutex_;std::condition_variable ready_,space_;std::queue<LogRecord>queue_;std::vector<std::shared_ptr<ILogSink>>sinks_;LogFilter filter_;std::thread worker_;bool running_{},stopping_{};std::uint64_t sequence_{};std::atomic<std::uint64_t>accepted_{},written_{},dropped_{},filtered_{},writeErrors_{};};
using LogQueue=Logger;
class Counter{public:void Increment(std::uint64_t n=1){value_.fetch_add(n);}std::uint64_t Value()const{return value_.load();}private:std::atomic<std::uint64_t>value_{};};
class Gauge{public:void Set(double v){value_.store(v);}void Add(double v){value_.fetch_add(v);}double Value()const{return value_.load();}private:std::atomic<double>value_{};};
struct HistogramSnapshot{std::uint64_t count{};double sum{},minimum{},maximum{};std::vector<double>samples;};
class Histogram{public:explicit Histogram(std::size_t capacity=4096):capacity_(capacity){}void Observe(double);HistogramSnapshot Snapshot()const;private:std::size_t capacity_;mutable std::mutex mutex_;HistogramSnapshot data_;};
class Timer{public:using Clock=std::chrono::steady_clock;Timer():start_(Clock::now()){}double ElapsedMilliseconds()const{return std::chrono::duration<double,std::milli>(Clock::now()-start_).count();}private:Clock::time_point start_;};
struct MetricSnapshot{std::map<std::string,double>values;};
class MetricRegistry{public:std::shared_ptr<Counter>GetCounter(const std::string&);std::shared_ptr<Gauge>GetGauge(const std::string&);std::shared_ptr<Histogram>GetHistogram(const std::string&);MetricSnapshot Snapshot()const;private:mutable std::mutex mutex_;std::unordered_map<std::string,std::shared_ptr<Counter>>counters_;std::unordered_map<std::string,std::shared_ptr<Gauge>>gauges_;std::unordered_map<std::string,std::shared_ptr<Histogram>>histograms_;};
struct TraceId{std::string value;static TraceId Generate();bool Empty()const{return value.empty();}};
struct TraceContext{TraceId traceId;std::string spanId,parentSpanId;};
struct Span{TraceContext context;std::string name;std::chrono::steady_clock::time_point start,end;bool ended{};};
class Tracer{public:explicit Tracer(std::size_t capacity=100000):capacity_(std::max<std::size_t>(1,capacity)){}std::shared_ptr<Span>StartSpan(std::string,const TraceContext*parent=nullptr);void EndSpan(const std::shared_ptr<Span>&);std::vector<Span>Snapshot()const;void Clear();private:std::size_t capacity_;mutable std::mutex mutex_;std::vector<Span>spans_;};
class SpanScope{public:SpanScope(Tracer&t,std::string n,const TraceContext*p=nullptr):t_(t),s_(t.StartSpan(std::move(n),p)){}SpanScope(const SpanScope&)=delete;SpanScope&operator=(const SpanScope&)=delete;~SpanScope(){t_.EndSpan(s_);}std::shared_ptr<Span>Get()const{return s_;}private:Tracer&t_;std::shared_ptr<Span>s_;};
struct ProfileEntry{std::uint64_t calls{};double totalMs{},minMs{},maxMs{};};
struct ProfileSnapshot{std::map<std::string,ProfileEntry>entries;};
class Profiler{public:void Record(std::string,double);ProfileSnapshot Snapshot()const;void Reset();private:mutable std::mutex mutex_;ProfileSnapshot data_;};
class ProfileScope{public:ProfileScope(Profiler&p,std::string n):p_(p),n_(std::move(n)){}ProfileScope(const ProfileScope&)=delete;ProfileScope&operator=(const ProfileScope&)=delete;~ProfileScope(){p_.Record(n_,timer_.ElapsedMilliseconds());}private:Profiler&p_;std::string n_;Timer timer_;};
struct CrashReport{std::string application,reason,platform;std::vector<std::string>breadcrumbs;};
class MinidumpWriter{public:static DiagnosticResult<void>Write(const std::filesystem::path&);};
class CrashReporter{public:explicit CrashReporter(std::filesystem::path p):directory_(std::move(p)){}~CrashReporter();CrashReporter(const CrashReporter&)=delete;CrashReporter&operator=(const CrashReporter&)=delete;DiagnosticResult<std::filesystem::path>Write(const CrashReport&);DiagnosticResult<void>InstallTerminateHandler();private:static void TerminateHandler()noexcept;std::filesystem::path directory_;static std::atomic<CrashReporter*>active_;static std::terminate_handler previousHandler_;};
class CrashHandler{public:static DiagnosticResult<void>Install(CrashReporter& reporter){return reporter.InstallTerminateHandler();}};
struct HealthCheck{std::string name;std::function<DiagnosticResult<void>()>check;};
struct DiagnosticAlert{std::string check,message;DiagnosticSeverity severity{DiagnosticSeverity::Warning};};
struct HealthSnapshot{std::vector<DiagnosticAlert>alerts;std::size_t checksRun{},checksPassed{};};
struct AlertPolicy{DiagnosticSeverity failureSeverity{DiagnosticSeverity::Error};bool includeExceptionText{true};};
class HealthMonitor{public:void Register(HealthCheck);HealthSnapshot Evaluate(const AlertPolicy& policy={})const;private:mutable std::mutex mutex_;std::vector<HealthCheck>checks_;};
class DiagnosticsService{public:static DiagnosticsService&Instance();DiagnosticResult<void>Initialize(DiagnosticsConfig={});DiagnosticResult<void>Shutdown();bool IsInitialized()const;Logger&Logs();MetricRegistry&Metrics(){return metrics_;}Tracer&Tracing(){return tracer_;}Profiler&Profiling(){return profiler_;}HealthMonitor&Health(){return health_;}private:DiagnosticsService()=default;mutable std::mutex mutex_;bool initialized_{};std::unique_ptr<Logger>logger_;MetricRegistry metrics_;Tracer tracer_;Profiler profiler_;HealthMonitor health_;};
class DiagnosticsRuntime{public:DiagnosticResult<void>Start(DiagnosticsConfig c={}){return DiagnosticsService::Instance().Initialize(c);}DiagnosticResult<void>Stop(){return DiagnosticsService::Instance().Shutdown();}};
class DiagnosticStorage{public:explicit DiagnosticStorage(std::filesystem::path p):root_(std::move(p)){}DiagnosticResult<void>Ensure();const std::filesystem::path&Root()const{return root_;}private:std::filesystem::path root_;};
class LogArchiveManager{public:static std::vector<std::filesystem::path>FindArchives(const std::filesystem::path&,std::string_view);};
class LogRetentionManager{public:static DiagnosticResult<std::size_t>Apply(const std::filesystem::path&,std::string_view,const LogRetentionPolicy&);};
class MetricExporter{public:static std::string ToPrometheus(const MetricSnapshot&);};
class JsonExporter{public:static std::string LogRecords(const std::vector<LogRecord>&);static std::string Metrics(const MetricSnapshot&);};
class CsvExporter{public:static std::string LogRecords(const std::vector<LogRecord>&);};
class TraceExporter{public:static std::string ToChromeTrace(const std::vector<Span>&);};
class ChromeTraceExporter{public:static std::string Export(const std::vector<Span>& spans){return TraceExporter::ToChromeTrace(spans);}};
class PlatformDiagnostics{public:static std::string Name();static std::uint64_t ProcessId();static std::size_t HardwareConcurrency();};
class PlatformCrashHandler{public:static bool SupportsNativeMinidump();};
}
