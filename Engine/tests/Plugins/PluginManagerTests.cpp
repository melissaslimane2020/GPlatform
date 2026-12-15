#include "Engine/Plugins/PluginManager.hpp"
#include <cassert>
#include <filesystem>
int main(int argc,char**argv){assert(argc==2);auto path=std::filesystem::canonical(argv[1]);Engine::PluginSecurityPolicy policy;policy.allow_in_process_execution=true;policy.trusted_roots.insert(path.parent_path());auto hash=Engine::sha256_file(path);assert(hash);policy.trusted_sha256.insert(hash.value());policy.granted_capabilities.insert("logging");Engine::PluginManager manager(policy);assert(manager.load(path));assert(manager.find("dynamic-test"));assert(manager.size()==1);assert(manager.unload("dynamic-test"));assert(manager.size()==0);}
