#include "GPlatform/Configuration/Configuration.hpp"
#include <iostream>
int main(){using namespace GPlatform::Configuration;ConfigurationService config;auto path=ConfigurationPath::Parse("audio.master_volume");if(!path)return 1;if(!config.Set(path.Value(),0.8))return 2;std::cout<<config.Get(path.Value())->ToString()<<'\n';}

