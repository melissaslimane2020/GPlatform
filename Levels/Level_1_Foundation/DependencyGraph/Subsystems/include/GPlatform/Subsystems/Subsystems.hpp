#pragma once
#include <algorithm>
#include <chrono>
#include <compare>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <utility>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>
namespace GPlatform::Subsystems {
struct SubsystemId{std::string value;explicit SubsystemId(std::string v={}):value(std::move(v)){}bool valid()const noexcept{return !value.empty()&&value.size()<=128;}friend bool operator==(const SubsystemId&,const SubsystemId&)=default;friend bool operator<(const SubsystemId&a,const SubsystemId&b){return a.value<b.value;}};
struct SubsystemVersion{std::uint32_t major{},minor{},patch{};friend auto operator<=>(const SubsystemVersion&,const SubsystemVersion&)=default;static std::optional<SubsystemVersion> Parse(std::string_view);std::string ToString()const;};
enum class LifecycleState{Registered,Initialized,Running,Stopping,Stopped,Failed,Quarantined};
enum class DependencyKind{Required,Optional};
enum class ErrorCode{InvalidArgument,AlreadyExists,NotFound,MissingDependency,VersionMismatch,PlatformMismatch,CycleDetected,InvalidState,CallbackFailed,Busy};
struct SubsystemError{ErrorCode code{ErrorCode::InvalidArgument};std::string message,subsystem;std::vector<std::string> recovery_failures;};
template<class T>class Result{std::optional<T>v_;std::optional<SubsystemError>e_;public:static Result Success(T v){Result r;r.v_=std::move(v);return r;}static Result Failure(SubsystemError e){Result r;r.e_=std::move(e);return r;}explicit operator bool()const{return v_.has_value();}T&Value(){return v_.value();}const T&Value()const{return v_.value();}const SubsystemError&Error()const{return e_.value();}};
template<>class Result<void>{bool ok_{true};std::optional<SubsystemError>e_;public:static Result Success(){return{};}static Result Failure(SubsystemError e){Result r;r.ok_=false;r.e_=std::move(e);return r;}explicit operator bool()const{return ok_;}const SubsystemError&Error()const{return e_.value();}};
struct SubsystemPlatformConstraints{std::set<std::string>allowed_platforms,required_capabilities;bool Allows(std::string_view,const std::set<std::string>&)const;};
struct SubsystemDependency{SubsystemId id;DependencyKind kind{DependencyKind::Required};std::optional<SubsystemVersion>minimum,maximum;};
struct LifecycleCallbacks{std::function<Result<void>()>initialize,start;std::function<void()>stop,shutdown;};
struct SubsystemDescriptor{SubsystemId id;SubsystemVersion version;std::string description;SubsystemPlatformConstraints platform;std::vector<SubsystemDependency>dependencies;LifecycleCallbacks lifecycle;};
struct DependencyStage{std::vector<SubsystemId>subsystems;};
struct DependencyPlan{std::vector<SubsystemId>startup_order,shutdown_order;std::vector<DependencyStage>stages;std::map<SubsystemId,std::vector<SubsystemId>>ordering_reasons,dependents;std::vector<std::string>diagnostics;std::uint64_t registry_revision{};};
struct SubsystemSnapshot{SubsystemId id;SubsystemVersion version;LifecycleState state{LifecycleState::Registered};};
struct SubsystemMetric{SubsystemId id;std::chrono::nanoseconds initialize_time{},start_time{},stop_time{},shutdown_time{};std::uint64_t failures{};};
struct SubsystemFailure{SubsystemId id;SubsystemError error;std::uint64_t sequence{};};
class SubsystemRegistry{mutable std::mutex mutex_;std::map<SubsystemId,SubsystemDescriptor>entries_;std::uint64_t revision_{};std::size_t lifecycle_leases_{};friend class LifecycleOrchestrator;bool BeginLifecycle();void EndLifecycle()noexcept;public:Result<void>Register(SubsystemDescriptor);Result<void>Unregister(const SubsystemId&);std::optional<SubsystemDescriptor>Find(const SubsystemId&)const;std::vector<SubsystemDescriptor>Snapshot()const;std::pair<std::uint64_t,std::vector<SubsystemDescriptor>>SnapshotWithRevision()const;std::uint64_t Revision()const;std::size_t Size()const;Result<void>Clear();};
class SubsystemDependencyGraph{std::map<SubsystemId,std::set<SubsystemId>>edges_;public:Result<void>AddNode(const SubsystemId&);Result<void>AddDependency(const SubsystemId&,const SubsystemId&);Result<void>RemoveNode(const SubsystemId&);Result<DependencyPlan>BuildPlan()const;const auto&Edges()const{return edges_;}};
class DependencyGraphBuilder{public:static Result<SubsystemDependencyGraph>Build(const std::vector<SubsystemDescriptor>&);};
class DependencyValidator{public:static Result<void>Validate(const std::vector<SubsystemDescriptor>&,std::string_view,const std::set<std::string>&);};
class TopologicalSorter{public:static Result<std::vector<SubsystemId>>Sort(const SubsystemDependencyGraph&);};
class DependencyResolver{public:static Result<DependencyPlan>Resolve(const SubsystemRegistry&,std::string_view platform={},const std::set<std::string>&capabilities={});};
struct SubsystemObserverCallbacks {
 std::function<void(const SubsystemId&,LifecycleState,LifecycleState)> state_changed;
 std::function<void(const SubsystemFailure&)> failure;
};
struct ObserverSubscriptionState {
 mutable std::mutex mutex;
 std::map<std::uint64_t,SubsystemObserverCallbacks> callbacks;
 std::uint64_t next_id{1};
};
class ObserverSubscription {
 std::weak_ptr<ObserverSubscriptionState> state_;
 std::uint64_t id_{};
 ObserverSubscription(std::weak_ptr<ObserverSubscriptionState> s,std::uint64_t id):state_(std::move(s)),id_(id){}
 friend class LifecycleOrchestrator;
public:
 ObserverSubscription()=default;
 ObserverSubscription(const ObserverSubscription&)=delete;
 ObserverSubscription& operator=(const ObserverSubscription&)=delete;
 ObserverSubscription(ObserverSubscription&& other) noexcept:state_(std::move(other.state_)),id_(std::exchange(other.id_,0)){}
 ObserverSubscription& operator=(ObserverSubscription&& other) noexcept {if(this!=&other){Reset();state_=std::move(other.state_);id_=std::exchange(other.id_,0);}return *this;}
 ~ObserverSubscription(){Reset();}
 void Reset() noexcept {if(!id_)return;if(auto s=state_.lock()){std::lock_guard lock(s->mutex);s->callbacks.erase(id_);}id_=0;state_.reset();}
 explicit operator bool()const noexcept{return id_!=0&&!state_.expired();}
};
class SubsystemDiagnostics{mutable std::mutex mutex_;std::vector<SubsystemFailure>failures_;std::uint64_t sequence_{};public:void Record(const SubsystemId&,const SubsystemError&);std::vector<SubsystemFailure>Failures()const;void Clear();};
class SubsystemMetrics{mutable std::mutex mutex_;std::map<SubsystemId,SubsystemMetric>metrics_;public:void Add(const SubsystemId&,std::chrono::nanoseconds,std::chrono::nanoseconds,std::chrono::nanoseconds,std::chrono::nanoseconds,bool);std::vector<SubsystemMetric>Snapshot()const;};
class SubsystemSnapshotStore{public:static std::vector<SubsystemSnapshot>Capture(const SubsystemRegistry&,const std::map<SubsystemId,LifecycleState>&);};
class StartupTransaction{std::vector<SubsystemId>done_;public:void Commit(const SubsystemId&i){done_.push_back(i);}const auto&Completed()const{return done_;}};
class RollbackManager{public:static std::vector<SubsystemError> Rollback(const SubsystemRegistry&,const StartupTransaction&);};
class ShutdownCoordinator{public:static std::vector<SubsystemError> Shutdown(const SubsystemRegistry&,const std::vector<SubsystemId>&,std::map<SubsystemId,LifecycleState>&);};
class SubsystemRecovery{public:static Result<void>Quarantine(const SubsystemId&,std::map<SubsystemId,LifecycleState>&);static Result<void>Reset(const SubsystemId&,std::map<SubsystemId,LifecycleState>&);};
class LifecycleOrchestrator {
 SubsystemRegistry& registry_;
 mutable std::mutex mutex_;
 DependencyPlan plan_;
 std::map<SubsystemId,LifecycleState> states_;
 std::shared_ptr<ObserverSubscriptionState> observers_{std::make_shared<ObserverSubscriptionState>()};
 std::vector<std::function<void()>> pending_notifications_;
 SubsystemDiagnostics diagnostics_;
 SubsystemMetrics metrics_;
 bool initialized_{},running_{},registry_lease_{};
 void ChangeState(const SubsystemId&,LifecycleState);
 void QueueFailure(const SubsystemFailure&);
 void DispatchNotifications();
public:
 explicit LifecycleOrchestrator(SubsystemRegistry&r):registry_(r){}
 ~LifecycleOrchestrator() noexcept;
 Result<DependencyPlan> Initialize(std::string_view platform={},const std::set<std::string>&capabilities={});
 Result<void> Start();
 Result<void> Stop();
 Result<void> Shutdown();
 Result<void> Recover(const SubsystemId&);
 LifecycleState State(const SubsystemId&)const;
 std::vector<SubsystemSnapshot> Snapshot()const;
 const SubsystemDiagnostics& Diagnostics()const{return diagnostics_;}
 const SubsystemMetrics& Metrics()const{return metrics_;}
 ObserverSubscription Subscribe(SubsystemObserverCallbacks);
};
class SubsystemConfiguration{std::map<std::string,std::string>values_;public:void Set(std::string,std::string);std::optional<std::string>Get(std::string_view)const;const auto&Values()const{return values_;}};
class SubsystemQuery{public:static std::vector<SubsystemDescriptor>ByPlatform(const SubsystemRegistry&,std::string_view,const std::set<std::string>&capabilities={});};
class SubsystemFactory{public:using Creator=std::function<Result<SubsystemDescriptor>()>;Result<void>Register(std::string,Creator);Result<SubsystemDescriptor>Create(std::string_view)const;private:std::map<std::string,Creator>creators_;};
class SubsystemHandle{SubsystemId id_;const SubsystemRegistry*registry_{};public:SubsystemHandle()=default;SubsystemHandle(SubsystemId i,const SubsystemRegistry&r):id_(std::move(i)),registry_(&r){}bool Valid()const;std::optional<SubsystemDescriptor>Get()const;const SubsystemId&Id()const{return id_;}};
using SubsystemErrors=std::vector<SubsystemError>;
}
