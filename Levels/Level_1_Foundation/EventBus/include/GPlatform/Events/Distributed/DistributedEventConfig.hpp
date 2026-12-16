#pragma once
#include <chrono>
#include <cstddef>
namespace GPlatform::Events::Distributed {struct Config{std::size_t maxFrameBytes=1024*1024;std::chrono::milliseconds timeout{3000};bool requireAuthentication=true;bool Valid()const noexcept{return maxFrameBytes>=20&&maxFrameBytes<=16*1024*1024&&timeout.count()>0;}};}
