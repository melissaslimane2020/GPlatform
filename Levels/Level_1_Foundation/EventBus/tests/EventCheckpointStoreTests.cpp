#include <GPlatform/Events/EventCheckpointStore.hpp>
#include <cassert>
#include <filesystem>
using namespace GPlatform::Events;
int main(){auto p=std::filesystem::temp_directory_path()/"gplatform-checkpoint.bin";std::error_code ec;std::filesystem::remove(p,ec);{EventCheckpointStore s(p);assert(s.Commit("runtime.events",10));assert(s.Commit("runtime.events",10));assert(!s.Commit("runtime.events",9));assert(s.Commit("runtime.events",12));assert(s.Get("runtime.events")==12);}{EventCheckpointStore s(p);assert(s.Get("runtime.events")==12&&!s.Get("unknown"));}std::filesystem::remove(p,ec);}