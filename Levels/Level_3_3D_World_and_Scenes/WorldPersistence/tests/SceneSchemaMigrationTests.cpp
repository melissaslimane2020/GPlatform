#include "GPlatform/Scene/SceneSchemaMigration.hpp"
#include <cstdlib>
int main(){
 using namespace GPlatform::Scene;
 auto r=SceneSchemaMigrationRegistry::CreateDefault();
 SceneSchemaMigrationRegistry::Records rows{
  "ENTITY 7 1 \"Audio entity\"",
  "AUDIO_SOURCE 7 \"engine\" \"asset-42\" \"Master\" 0.8 1.0 1 0 1 1 2 3 0.5 25"
 };
 std::string error;
 if(!r.Migrate(rows,5,8,&error)||rows.size()!=2)return EXIT_FAILURE;
 if(rows[0]!="ENTITY 7 1 \"Audio entity\"")return EXIT_FAILURE;
 if(rows[1].find("\"\" 1 ")==std::string::npos||rows[1].find("1 1 1 1")==std::string::npos)return EXIT_FAILURE;
 const auto current=rows;
 if(!r.Migrate(rows,8,8,&error)||rows!=current)return EXIT_FAILURE;
 SceneSchemaMigrationRegistry::Records v8References{
  "ENTITY 9 1 \\"Durable references remain opaque until their typed records are read\\""
 };
 const auto v8Before=v8References;
 if(!r.Migrate(v8References,8,9,&error)||v8References!=v8Before)return EXIT_FAILURE;

 // Large-scene regression: keep every record intact across migration.
 // The migration implementation transfers the vector buffer instead of
 // copying the full record set before running migration steps.
 SceneSchemaMigrationRegistry::Records large;
 large.reserve(100000);
 for(std::size_t i=0;i<100000;++i)
  large.push_back("ENTITY "+std::to_string(i+1)+" 1 \"Large scene entity\"");
 const auto largeSize=large.size();
 const auto firstRecord=large.front();
 const auto lastRecord=large.back();
 if(!r.Migrate(large,7,8,&error)||large.size()!=largeSize||
    large.front()!=firstRecord||large.back()!=lastRecord)return EXIT_FAILURE;
 auto malformed=SceneSchemaMigrationRegistry::Records{"AUDIO_SOURCE 7 \"engine\""};
 const auto before=malformed;
 if(r.Migrate(malformed,5,8,&error)||malformed!=before||error.empty())return EXIT_FAILURE;
 if(r.Migrate(malformed,0,8,&error)||r.Migrate(malformed,9,9,&error))return EXIT_FAILURE;
 SceneSchemaMigrationRegistry incomplete;
 if(!incomplete.Register(1,[](auto&,auto*){return true;}))return EXIT_FAILURE;
 auto untouched=SceneSchemaMigrationRegistry::Records{"ENTITY 1 1 \"Safe\""};
 const auto original=untouched;
 if(incomplete.Migrate(untouched,1,2,&error)||untouched!=original)return EXIT_FAILURE;
 return EXIT_SUCCESS;
}
