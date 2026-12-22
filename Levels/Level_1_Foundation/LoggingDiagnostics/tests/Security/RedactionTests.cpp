#include "GPlatform/Diagnostics/Diagnostics.hpp"
#include <cassert>
using namespace GPlatform::Diagnostics;
int main(){auto s=LogRedactor::Redact("password=hunter token=abc secret=xyz");assert(s.find("hunter")==std::string::npos);assert(s.find("abc")==std::string::npos);assert(s.find("xyz")==std::string::npos);LogRecord record;record.fields.push_back({"password",std::int64_t{12345}});LogRedactor::Redact(record);assert(std::get<std::string>(record.fields.front().value)=="[REDACTED]");}
