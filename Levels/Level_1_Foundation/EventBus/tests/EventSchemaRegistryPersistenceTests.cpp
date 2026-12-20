#include <GPlatform/Events/EventSchemaRegistry.hpp>
#include <cassert>
#include <filesystem>
#include <vector>
using namespace GPlatform::Events;
struct CatalogEvent{int id=0;};
template<>struct GPlatform::Events::EventSchema<CatalogEvent>{
 static constexpr std::uint32_t Version=2;
 static bool Validate(const CatalogEvent&,std::string&){return true;}
 static bool Validate(const CatalogEvent&,std::uint32_t version,std::string&error){if(version==1){error="legacy catalog event is rejected by this test validator";return false;}return version==2;}
};
static EventSchemaField Field(std::string name,std::string type,bool required,bool hasDefault=false){EventSchemaField f;f.name=std::move(name);f.type=std::move(type);f.required=required;f.hasDefault=hasDefault;return f;}
static EventSchemaDescriptor V1(){EventSchemaDescriptor d;d.name="catalog.event";d.owner="EventBusTests";d.version=1;d.classification=DataClassification::Confidential;d.fields={Field("id","int",true),Field("label","string",false)};d.fields[1].classification=DataClassification::Confidential;d.fields[1].retentionDays=7;d.durable=true;d.retentionDays=30;d.deletionPolicy=EventDeletionPolicy::DeleteAfterRetention;d.allowedConsumers={"consumer-a"};d.maxContextBytes=512;return d;}
static EventSchemaDescriptor V2(){auto d=V1();d.version=2;d.compatibility=SchemaCompatibility::Backward;d.fields.push_back(Field("origin","string",false,true));return d;}
int main(){
 auto underclassified=V1();underclassified.classification=DataClassification::Internal;assert(!underclassified.Valid());auto malformed=V1();malformed.fields[0].name.push_back(static_cast<char>(0));assert(!malformed.Valid());
 const auto path=std::filesystem::temp_directory_path()/"gplatform-schema-catalog.journal";std::error_code ec;std::filesystem::remove(path,ec);
 {
  EventSchemaRegistry registry;assert(registry.Register<CatalogEvent>(V1()));std::string error;assert(registry.EnablePersistence(path,error));
  assert(registry.Register<CatalogEvent>(V2()));assert(registry.Compatible<CatalogEvent>(1,2));std::string validationError;assert(!registry.Validate(CatalogEvent{},1,validationError));assert(registry.Validate(CatalogEvent{},2,validationError));
  auto all=registry.SnapshotAll();assert(all.size()==2);std::string maintenanceError;const auto backup=path.string()+".backup";std::filesystem::remove(backup,ec);assert(registry.CompactPersistence(backup,maintenanceError));assert(std::filesystem::exists(backup));{EventSchemaRegistry compacted;std::string compactError;assert(compacted.EnablePersistence(path,compactError));assert(compacted.SnapshotAll().size()==2);}assert(registry.StorageMetrics().fileBytes>0);assert(registry.RestorePersistenceBackup(backup,maintenanceError));std::filesystem::remove(backup,ec);auto latest=registry.Find("catalog.event");assert(latest->version==2&&latest->owner=="EventBusTests"&&latest->maxContextBytes==512&&latest->allowedConsumers==std::vector<std::string>{"consumer-a"}&&latest->deletionPolicy==EventDeletionPolicy::DeleteAfterRetention&&latest->fields[1].classification==DataClassification::Confidential&&latest->fields[1].retentionDays==7);assert(registry.ConsumerAllowed<CatalogEvent>(2,"consumer-a"));assert(!registry.ConsumerAllowed<CatalogEvent>(2,"consumer-b"));
 }
 {
  EventSchemaRegistry recovered;std::string error;assert(recovered.EnablePersistence(path,error));
  auto recoveredLatest=recovered.Find("catalog.event");assert(recoveredLatest->version==2&&recoveredLatest->maxContextBytes==512&&recoveredLatest->allowedConsumers==std::vector<std::string>{"consumer-a"}&&recoveredLatest->deletionPolicy==EventDeletionPolicy::DeleteAfterRetention&&recoveredLatest->fields[1].classification==DataClassification::Confidential&&recoveredLatest->fields[1].retentionDays==7);assert(recovered.SnapshotAll().size()==2);
  assert(recovered.Register<CatalogEvent>(V1()));assert(recovered.Register<CatalogEvent>(V2()));assert(recovered.Compatible<CatalogEvent>(1,2));std::string validationError;assert(!recovered.Validate(CatalogEvent{},1,validationError));assert(recovered.Validate(CatalogEvent{},2,validationError));
  auto bad=V2();bad.version=3;bad.compatibility=SchemaCompatibility::Backward;bad.fields.push_back(Field("mandatory","bytes",true));
  assert(!recovered.Register<CatalogEvent>(bad));
 }
 std::filesystem::remove(path,ec);
 // Forward compatibility means an old consumer can read the new producer's
 // payload; the reverse direction must not be inferred from the same label.
 {EventSchemaRegistry forward;auto one=V1();assert(forward.Register<CatalogEvent>(one));auto two=V1();two.version=2;two.compatibility=SchemaCompatibility::Forward;two.fields.push_back(Field("extra","string",false));assert(forward.Register<CatalogEvent>(two));assert(forward.Compatible<CatalogEvent>(2,1));assert(!forward.Compatible<CatalogEvent>(1,2));auto classified=two;classified.version=3;classified.compatibility=SchemaCompatibility::Forward;classified.classification=DataClassification::Restricted;classified.fields[1].classification=DataClassification::Restricted;assert(!forward.Register<CatalogEvent>(classified));}
}
