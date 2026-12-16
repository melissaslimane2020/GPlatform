#include <GPlatform/Events/EventDeadLetterStore.hpp>
#include <cassert>
#include <filesystem>
using namespace GPlatform::Events;
int main(){const auto p=std::filesystem::temp_directory_path()/"gplatform-deadletters.bin";std::error_code ec;std::filesystem::remove(p,ec);const auto id=NextEventId();{EventDeadLetterStore s(p);assert(s.Put(DeadLetter{id,"CombatEvent","listener crashed",4}));assert(s.Size()==1);}{EventDeadLetterStore s(p);auto v=s.Snapshot();assert(v.size()==1&&v[0].id==id&&v[0].attempts==4&&v[0].reason=="listener crashed");assert(s.Erase(id));assert(s.Size()==0);}{EventDeadLetterStore s(p);assert(s.Size()==0);}std::filesystem::remove(p,ec);}
