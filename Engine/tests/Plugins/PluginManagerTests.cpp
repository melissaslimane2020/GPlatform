#include "Engine/Plugins/PluginManager.hpp"
#include <cassert>
int main(int argc,char** argv){assert(argc==2);Engine::PluginManager manager;auto loaded=manager.load(argv[1]);assert(loaded);assert(manager.find("dynamic-test"));assert(manager.size()==1);assert(manager.unload("dynamic-test"));assert(manager.size()==0);}
