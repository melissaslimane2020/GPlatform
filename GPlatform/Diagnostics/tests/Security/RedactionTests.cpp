#include "GPlatform/Diagnostics/Diagnostics.hpp"
#include <cassert>
using namespace GPlatform::Diagnostics;
int main(){auto s=LogRedactor::Redact("password=hunter token=abc secret=xyz");assert(s.find("hunter")==std::string::npos);assert(s.find("abc")==std::string::npos);assert(s.find("xyz")==std::string::npos);}
