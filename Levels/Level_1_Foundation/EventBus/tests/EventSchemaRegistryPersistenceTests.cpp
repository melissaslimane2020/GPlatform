#include <GPlatform/Events/EventSchemaRegistry.hpp>
#include <cassert>
#include <filesystem>
using namespace GPlatform::Events;
struct CatalogEvent{int id=0;};
static EventSchemaField Field(std::string name,std::string type,bool required,bool hasDefault=false){EventSchemaField f;f.name=std::move(name);f.type=std::move(type);f.required=required;f.hasDefault=hasDefault;return f;}
static EventSchemaDescriptor V1(){EventSchemaDescriptor d;d.name="catalog.event";d.owner="EventBusTests";d.version=1;d.fields={Field("id","int",true),Field("label","string",false)};return d;}
static EventSchemaDescriptor V2(){auto d=V1();d.version=2;d.compatibility=SchemaCompatibility::Backward;d.fields.push_back(Field("origin","string",false,true));return d;}
int main(){
 const auto path=std::filesystem::temp_directory_path()/"gplatform-schema-catalog.journal";std::error_code ec;std::filesystem::remove(path,ec);
 {
  EventSchemaRegistry registry;assert(registry.Register<CatalogEvent>(V1()));std::string error;assert(registry.EnablePersistence(path,error));
  assert(registry.Register<CatalogEvent>(V2()));assert(registry.Compatible<CatalogEvent>(1,2));
  auto all=registry.SnapshotAll();assert(all.size()==2);assert(registry.Find("catalog.event")->version==2);
 }
 {
  EventSchemaRegistry recovered;std::string error;assert(recovered.EnablePersistence(path,error));
  assert(recovered.Find("catalog.event")->version==2);assert(recovered.SnapshotAll().size()==2);
  assert(recovered.Register<CatalogEvent>(V2()));assert(recovered.Compatible<CatalogEvent>(1,2));
  auto bad=V2();bad.version=3;bad.compatibility=SchemaCompatibility::Backward;bad.fields.push_back(Field("mandatory","bytes",true));
  assert(!recovered.Register<CatalogEvent>(bad));
 }
 std::filesystem::remove(path,ec);
 // Forward compatibility means an old consumer can read the new producer's
 // payload; the reverse direction must not be inferred from the same label.
 {EventSchemaRegistry forward;auto one=V1();assert(forward.Register<CatalogEvent>(one));auto two=V1();two.version=2;two.compatibility=SchemaCompatibility::Forward;two.fields.push_back(Field("extra","string",false));assert(forward.Register<CatalogEvent>(two));assert(forward.Compatible<CatalogEvent>(2,1));assert(!forward.Compatible<CatalogEvent>(1,2));}
}
