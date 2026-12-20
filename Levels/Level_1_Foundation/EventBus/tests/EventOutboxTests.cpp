#include <GPlatform/Events/EventOutbox.hpp>
#include <cassert>
#include <filesystem>
using namespace GPlatform::Events;
int main(){auto p=std::filesystem::temp_directory_path()/"gplatform-outbox.bin";std::error_code ec;std::filesystem::remove(p,ec);auto id=NextEventId();OutboxEvent e;e.id=id;e.type="asset.imported";e.schemaVersion=2;e.source="pipeline";e.payload={std::byte{1},std::byte{2}};{EventOutbox o(p);assert(o.Append(e)&&o.Append(e)&&o.Size()==1);auto x=e;x.payload.push_back(std::byte{3});assert(!o.Append(x));}{EventOutbox o(p);auto v=o.Pending();assert(v.size()==1&&v[0].id==id&&v[0].payload.size()==2);assert(o.Acknowledge(id)&&!o.Acknowledge(id)&&!o.Append(e));}{EventOutbox o(p);assert(o.Size()==0);}std::filesystem::remove(p,ec);}