#include "Engine/Events/DistributedEventNode.hpp"
#include <algorithm>
#include <array>
#include <climits>
#include <cstring>
#include <limits>
#include <utility>
#include <chrono>
#include <random>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif
namespace Engine { namespace {
#ifdef _WIN32
using NativeSocket=SOCKET;constexpr NativeSocket invalid_socket=INVALID_SOCKET;
NativeSocket native(std::intptr_t s){return static_cast<NativeSocket>(s);}
#else
using NativeSocket=int;constexpr NativeSocket invalid_socket=-1;
NativeSocket native(std::intptr_t s){return static_cast<NativeSocket>(s);}
#endif
void close_native(NativeSocket s)noexcept{if(s==invalid_socket)return;
#ifdef _WIN32
 shutdown(s,SD_BOTH);closesocket(s);
#else
 shutdown(s,SHUT_RDWR);::close(s);
#endif
}
bool send_all(NativeSocket s,const std::uint8_t* data,std::size_t size){while(size){ 
#ifdef _WIN32
 int n=::send(s,reinterpret_cast<const char*>(data),static_cast<int>(std::min<std::size_t>(size,INT_MAX)),0);
#else
 ssize_t n=::send(s,data,size,
#ifdef MSG_NOSIGNAL
 MSG_NOSIGNAL
#else
 0
#endif
 );
#endif
 if(n<=0)return false;data+=n;size-=static_cast<std::size_t>(n);}return true;}
bool recv_all(NativeSocket s,std::uint8_t* data,std::size_t size){while(size){
#ifdef _WIN32
 int n=::recv(s,reinterpret_cast<char*>(data),static_cast<int>(std::min<std::size_t>(size,INT_MAX)),0);
#else
 ssize_t n=::recv(s,data,size,0);
#endif
 if(n<=0)return false;data+=n;size-=static_cast<std::size_t>(n);}return true;}
void set_no_sigpipe(NativeSocket s){
#ifndef _WIN32
#ifdef SO_NOSIGPIPE
 int one=1;setsockopt(s,SOL_SOCKET,SO_NOSIGPIPE,&one,sizeof(one));
#endif
#endif
}
void set_timeout(NativeSocket s,std::chrono::milliseconds timeout){
#ifdef _WIN32
 DWORD ms=static_cast<DWORD>(std::max<std::int64_t>(1,timeout.count()));setsockopt(s,SOL_SOCKET,SO_RCVTIMEO,reinterpret_cast<const char*>(&ms),sizeof(ms));setsockopt(s,SOL_SOCKET,SO_SNDTIMEO,reinterpret_cast<const char*>(&ms),sizeof(ms));
#else
 timeval tv{static_cast<time_t>(timeout.count()/1000),static_cast<suseconds_t>((timeout.count()%1000)*1000)};setsockopt(s,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof(tv));setsockopt(s,SOL_SOCKET,SO_SNDTIMEO,&tv,sizeof(tv));
#endif
}
void put16(std::vector<std::uint8_t>& b,std::uint16_t v){b.push_back(static_cast<std::uint8_t>(v>>8));b.push_back(static_cast<std::uint8_t>(v));}
void put32(std::vector<std::uint8_t>& b,std::uint32_t v){for(int i=3;i>=0;--i)b.push_back(static_cast<std::uint8_t>(v>>(i*8)));}
void put64(std::vector<std::uint8_t>& b,std::uint64_t v){for(int i=7;i>=0;--i)b.push_back(static_cast<std::uint8_t>(v>>(i*8)));}
std::uint16_t get16(const std::uint8_t* p){return static_cast<std::uint16_t>((p[0]<<8)|p[1]);}
std::uint32_t get32(const std::uint8_t* p){std::uint32_t v=0;for(int i=0;i<4;++i)v=(v<<8)|p[i];return v;}
std::uint64_t get64(const std::uint8_t* p){std::uint64_t v=0;for(int i=0;i<8;++i)v=(v<<8)|p[i];return v;}
std::uint32_t crc32(const std::uint8_t* data,std::size_t n){std::uint32_t c=0xFFFFFFFFu;for(std::size_t i=0;i<n;++i){c^=data[i];for(int k=0;k<8;++k)c=(c>>1)^(0xEDB88320u&static_cast<std::uint32_t>(-(static_cast<int>(c&1))));}return ~c;}
bool valid_text(const std::string& s,std::size_t max){return !s.empty()&&s.size()<=max&&s.find('\0')==std::string::npos;}
std::string event_key(const std::string& node,std::uint64_t seq){return node+"#"+std::to_string(seq);}
std::vector<std::uint8_t> make_frame(const std::string& cluster,const std::string& node,const std::string& topic,const std::vector<std::uint8_t>& payload,std::uint64_t seq){
 std::vector<std::uint8_t> body;body.reserve(cluster.size()+node.size()+topic.size()+payload.size());body.insert(body.end(),cluster.begin(),cluster.end());body.insert(body.end(),node.begin(),node.end());body.insert(body.end(),topic.begin(),topic.end());body.insert(body.end(),payload.begin(),payload.end());
 std::vector<std::uint8_t> frame;frame.reserve(27+body.size());frame.insert(frame.end(),{'G','P','E','V'});frame.push_back(1);put16(frame,static_cast<std::uint16_t>(cluster.size()));put16(frame,static_cast<std::uint16_t>(node.size()));put16(frame,static_cast<std::uint16_t>(topic.size()));put32(frame,static_cast<std::uint32_t>(payload.size()));put64(frame,seq);put32(frame,crc32(body.data(),body.size()));frame.insert(frame.end(),body.begin(),body.end());return frame;
}
void send_ack(NativeSocket s,bool ok){const std::uint8_t ack[5]={'G','P','A','K',static_cast<std::uint8_t>(ok?1:0)};send_all(s,ack,sizeof(ack));}
}
void DistributedEventNode::close_socket(Socket s)noexcept{close_native(native(s));}
DistributedEventNode::DistributedEventNode(DistributedEventConfig c):config_(std::move(c)){}
DistributedEventNode::~DistributedEventNode(){stop();}
bool DistributedEventNode::start(){
 if(running_.load())return false;if(!valid_text(config_.node_id,80)||!valid_text(config_.cluster_id,128)||config_.worker_count==0||config_.max_connections==0||config_.max_connections>65535||config_.io_timeout.count()<=0||config_.retry_count>32||config_.max_payload_bytes==0||config_.max_payload_bytes>64u*1024u*1024u||config_.deduplication_capacity==0)return false;
#ifdef _WIN32
 WSADATA data{};if(WSAStartup(MAKEWORD(2,2),&data)!=0)return false;
#endif
 static std::atomic<std::uint64_t> session_counter{1};std::uint64_t entropy=0;try{std::random_device rd;entropy=(static_cast<std::uint64_t>(rd())<<32)^rd();}catch(...){entropy=static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());}session_node_id_=config_.node_id+"-"+std::to_string(entropy)+"-"+std::to_string(session_counter.fetch_add(1));
 addrinfo hints{};hints.ai_family=AF_UNSPEC;hints.ai_socktype=SOCK_STREAM;hints.ai_flags=AI_PASSIVE;addrinfo* result=nullptr;const auto service=std::to_string(config_.port);
 if(getaddrinfo(config_.bind_address.empty()?nullptr:config_.bind_address.c_str(),service.c_str(),&hints,&result)!=0){
#ifdef _WIN32
 WSACleanup();
#endif
 return false;}
 NativeSocket server=invalid_socket;
 for(auto* p=result;p;p=p->ai_next){server=::socket(p->ai_family,p->ai_socktype,p->ai_protocol);if(server==invalid_socket)continue;set_no_sigpipe(server);int yes=1;setsockopt(server,SOL_SOCKET,SO_REUSEADDR,reinterpret_cast<const char*>(&yes),sizeof(yes));if(::bind(server,p->ai_addr,static_cast<int>(p->ai_addrlen))==0&&::listen(server,static_cast<int>(config_.max_connections))==0)break;close_native(server);server=invalid_socket;}
 freeaddrinfo(result);if(server==invalid_socket){
#ifdef _WIN32
 WSACleanup();
#endif
 return false;}
 sockaddr_storage address{};
#ifdef _WIN32
 int address_len=sizeof(address);
#else
 socklen_t address_len=sizeof(address);
#endif
 if(getsockname(server,reinterpret_cast<sockaddr*>(&address),&address_len)!=0){close_native(server);
#ifdef _WIN32
 WSACleanup();
#endif
 return false;}
 bound_port_=address.ss_family==AF_INET?ntohs(reinterpret_cast<sockaddr_in*>(&address)->sin_port):ntohs(reinterpret_cast<sockaddr_in6*>(&address)->sin6_port);
 listener_=static_cast<Socket>(server);running_.store(true,std::memory_order_release);
 try{for(std::size_t i=0;i<config_.worker_count;++i)workers_.emplace_back([this]{worker_loop();});accept_thread_=std::thread([this]{accept_loop();});}
 catch(...){stop();return false;}return true;
}
void DistributedEventNode::accept_loop(){while(running_.load(std::memory_order_acquire)){sockaddr_storage peer{};
#ifdef _WIN32
 int len=sizeof(peer);
#else
 socklen_t len=sizeof(peer);
#endif
 NativeSocket s=::accept(native(listener_),reinterpret_cast<sockaddr*>(&peer),&len);if(s==invalid_socket){if(!running_.load())break;continue;}set_no_sigpipe(s);set_timeout(s,config_.io_timeout);
 {std::lock_guard lock(queue_mutex_);if(!running_.load()||accepted_.size()>=config_.max_connections){close_native(s);rejected_.fetch_add(1);continue;}accepted_.push_back({static_cast<Socket>(s)});}queue_ready_.notify_one();}}
void DistributedEventNode::worker_loop(){for(;;){Incoming item;{std::unique_lock lock(queue_mutex_);queue_ready_.wait(lock,[this]{return !running_.load()||!accepted_.empty();});if(accepted_.empty()){if(!running_.load())return;continue;}item=accepted_.front();accepted_.pop_front();active_connections_.fetch_add(1);}try{handle_connection(item.socket);}catch(...){failed_.fetch_add(1);close_socket(item.socket);}active_connections_.fetch_sub(1);}}
void DistributedEventNode::handle_connection(Socket socket){
 NativeSocket s=native(socket);std::array<std::uint8_t,27> h{};if(!recv_all(s,h.data(),h.size())){rejected_.fetch_add(1);close_native(s);return;}
 if(std::memcmp(h.data(),"GPEV",4)!=0||h[4]!=1){rejected_.fetch_add(1);send_ack(s,false);close_native(s);return;}
 const auto cl=get16(h.data()+5),nl=get16(h.data()+7),tl=get16(h.data()+9);const auto pl=get32(h.data()+11);const auto seq=get64(h.data()+15);const auto crc=get32(h.data()+23);
 if(cl==0||cl>128||nl==0||nl>128||tl==0||tl>512||pl>config_.max_payload_bytes||seq==0){rejected_.fetch_add(1);send_ack(s,false);close_native(s);return;}
 const std::size_t body_size=static_cast<std::size_t>(cl)+nl+tl+pl;if(body_size>config_.max_payload_bytes+768){rejected_.fetch_add(1);send_ack(s,false);close_native(s);return;}
 std::vector<std::uint8_t> body(body_size);if(!recv_all(s,body.data(),body.size())||crc32(body.data(),body.size())!=crc){rejected_.fetch_add(1);send_ack(s,false);close_native(s);return;}
 std::string cluster(body.begin(),body.begin()+cl),node(body.begin()+cl,body.begin()+cl+nl),topic(body.begin()+cl+nl,body.begin()+cl+nl+tl);
 if(cluster!=config_.cluster_id||node==session_node_id_||!valid_text(node,128)||!valid_text(topic,512)){rejected_.fetch_add(1);send_ack(s,false);close_native(s);return;}
 received_.fetch_add(1);const auto key=event_key(node,seq);
 {std::unique_lock lock(dedup_mutex_);dedup_ready_.wait(lock,[this,&key]{return !inflight_.contains(key);});if(seen_.contains(key)){duplicates_.fetch_add(1);send_ack(s,true);close_native(s);return;}inflight_.insert(key);}
 bool ok=true;
 try{std::vector<std::function<void(const std::vector<std::uint8_t>&)>> callbacks;{std::lock_guard lock(subscriber_mutex_);auto it=subscribers_.find(topic);if(it!=subscribers_.end())callbacks=it->second;}std::vector<std::uint8_t> payload(body.begin()+cl+nl+tl,body.end());for(auto& callback:callbacks)callback(payload);}catch(...){ok=false;failed_.fetch_add(1);}
 {std::lock_guard lock(dedup_mutex_);inflight_.erase(key);if(ok){seen_.insert(key);seen_order_.push_back(key);while(seen_order_.size()>config_.deduplication_capacity){seen_.erase(seen_order_.front());seen_order_.pop_front();}}}
 dedup_ready_.notify_all();if(ok){delivered_.fetch_add(1);send_ack(s,true);}else send_ack(s,false);close_native(s);
}
bool DistributedEventNode::subscribe(const std::string& topic,std::function<void(const std::vector<std::uint8_t>&)> handler){if(!valid_text(topic,512)||!handler)return false;std::lock_guard lock(subscriber_mutex_);subscribers_[topic].push_back(std::move(handler));return true;}
bool DistributedEventNode::publish(const std::string& host,std::uint16_t port,const std::string& topic,const std::vector<std::uint8_t>& payload){
 const auto sequence=next_sequence_.fetch_add(1);if(sequence==0||sequence>=(std::uint64_t{1}<<63))return false;
 return publish_with_id(host,port,topic,payload,(std::uint64_t{1}<<63)|sequence);
}
bool DistributedEventNode::publish_with_id(const std::string& host,std::uint16_t port,const std::string& topic,const std::vector<std::uint8_t>& payload,std::uint64_t id){
 if(!running()||!valid_text(host,255)||!valid_text(topic,512)||payload.size()>config_.max_payload_bytes||port==0||config_.cluster_id.size()>128||session_node_id_.size()>128||id==0||(id&(std::uint64_t{1}<<63)))return false;
 auto frame=make_frame(config_.cluster_id,session_node_id_,topic,payload,id);
 addrinfo hints{};hints.ai_family=AF_UNSPEC;hints.ai_socktype=SOCK_STREAM;addrinfo* result=nullptr;const auto service=std::to_string(port);if(getaddrinfo(host.c_str(),service.c_str(),&hints,&result)!=0)return false;
 bool success=false;
 for(std::uint32_t attempt=0;attempt<=config_.retry_count&&!success;++attempt){if(attempt)publish_retries_.fetch_add(1);
  for(auto* p=result;p&&!success;p=p->ai_next){NativeSocket s=::socket(p->ai_family,p->ai_socktype,p->ai_protocol);if(s==invalid_socket)continue;set_no_sigpipe(s);set_timeout(s,config_.io_timeout);if(::connect(s,p->ai_addr,static_cast<int>(p->ai_addrlen))==0&&send_all(s,frame.data(),frame.size())){std::uint8_t ack[5]{};if(recv_all(s,ack,sizeof(ack))&&std::memcmp(ack,"GPAK",4)==0&&ack[4]==1)success=true;}close_native(s);}
 }
 freeaddrinfo(result);if(success)published_.fetch_add(1);return success;
}
void DistributedEventNode::stop()noexcept{
 if(!running_.exchange(false))return;close_socket(listener_);if(accept_thread_.joinable())accept_thread_.join();listener_=-1;{std::lock_guard lock(queue_mutex_);for(auto& item:accepted_)close_socket(item.socket);accepted_.clear();}queue_ready_.notify_all();for(auto& w:workers_)if(w.joinable())w.join();workers_.clear();
#ifdef _WIN32
 WSACleanup();
#endif
}
DistributedEventStats DistributedEventNode::stats()const{DistributedEventStats s;s.received=received_.load();s.delivered=delivered_.load();s.duplicates=duplicates_.load();s.rejected=rejected_.load();s.failed=failed_.load();s.published=published_.load();s.publish_retries=publish_retries_.load();s.active_connections=active_connections_.load();{std::lock_guard lock(queue_mutex_);s.queued_connections=accepted_.size();}{std::lock_guard lock(subscriber_mutex_);for(const auto& [_,v]:subscribers_)s.subscribers+=v.size();}return s;}
}
