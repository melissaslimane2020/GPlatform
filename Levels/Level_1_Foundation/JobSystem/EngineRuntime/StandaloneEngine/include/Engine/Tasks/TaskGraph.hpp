#pragma once
#include "Engine/Core/Error.hpp"
#include "Engine/Threading/ThreadPool.hpp"
#include <chrono>
#include <functional>
#include <map>
#include <string>
#include <vector>
namespace Engine {
struct TaskGraphOptions{int priority{};unsigned max_retries{};std::chrono::milliseconds timeout{0};};
enum class TaskStatus{Succeeded,Failed,DependencyFailed,DeadlineExceeded};
struct TaskOutcome{TaskStatus status{TaskStatus::Failed};unsigned attempts{};Error error{};};
class TaskGraph{struct Node{std::string id;std::vector<std::string> dependencies;std::function<Result<void>()> work;TaskGraphOptions options;};std::map<std::string,Node,std::less<>> nodes_;
public:Result<void> add(std::string id,std::vector<std::string> deps,std::function<Result<void>()> work,TaskGraphOptions options={});Result<std::map<std::string,TaskOutcome,std::less<>>> execute(ThreadPool& pool)const;void clear(){nodes_.clear();}std::size_t size()const noexcept{return nodes_.size();}};
}
