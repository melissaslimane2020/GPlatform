#pragma once
#include <chrono>
#include <cstddef>
#include <span>
#include <stop_token>
#include <string>
#include <vector>
namespace GPlatform::Events::Distributed {
class Transport {
public:
 virtual ~Transport()=default;
 virtual bool Send(std::span<const std::byte>,std::string&)=0;
 // Implementations should interrupt an in-flight send when stop is requested and
 // enforce the absolute steady-clock deadline. The fallback preserves compatibility
 // but can only check cancellation before and after a legacy blocking Send.
 virtual bool Send(std::span<const std::byte> frame,std::string&error,std::stop_token stop,
                   std::chrono::steady_clock::time_point deadline){
  if(stop.stop_requested()){error="Transport send cancelled";return false;}
  if(std::chrono::steady_clock::now()>=deadline){error="Transport send deadline expired";return false;}
  const bool sent=Send(frame,error);
  if(stop.stop_requested()||std::chrono::steady_clock::now()>deadline){error="Transport send cancelled or exceeded its deadline";return false;}
  return sent;
 }
 virtual bool Receive(std::vector<std::byte>&,std::string&)=0;
 virtual void Close()noexcept=0;
};
}
