#pragma once
#include "DistributedEventConfig.hpp"
#include "DistributedEventSecurity.hpp"
#include "DistributedEventTransport.hpp"
#include <memory>
#include <utility>
namespace GPlatform::Events::Distributed {
class Node final {
public:
 Node(Config c,std::shared_ptr<Transport>t,std::shared_ptr<SecurityProvider>s):config_(c),transport_(std::move(t)),security_(std::move(s)){}
 bool Valid()const noexcept{return config_.Valid()&&transport_&&(!config_.requireAuthentication||security_);}
 bool Send(std::string_view peer,std::string_view topic,std::span<const std::byte>proof,std::span<const std::byte>frame,std::string&error){
  if(!Valid()){error="Distributed node configuration is invalid";return false;}
  if(security_){if(config_.requireAuthentication&&!security_->Authenticate(peer,proof)){error="Peer authentication failed";return false;}if(!security_->Authorize(peer,topic)){error="Peer is not authorized for topic";return false;}}
  else if(config_.requireAuthentication){error="Authentication provider is required";return false;}
  if(frame.size()>config_.maxFrameBytes){error="Frame exceeds configured size limit";return false;}
  return transport_->Send(frame,error);
 }
 void Stop()noexcept{if(transport_)transport_->Close();}
private:Config config_;std::shared_ptr<Transport>transport_;std::shared_ptr<SecurityProvider>security_;
};
}
