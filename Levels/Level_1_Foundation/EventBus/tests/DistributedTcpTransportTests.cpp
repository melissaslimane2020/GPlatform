#include <GPlatform/Events/Distributed/TcpTransport.hpp>
#include <array>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <thread>
#include <vector>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using namespace GPlatform::Events::Distributed;
namespace {
bool ReceiveExact(int socket,char*data,std::size_t size){std::size_t offset=0;while(offset<size){const auto n=recv(socket,data+offset,size-offset,0);if(n<=0)return false;offset+=static_cast<std::size_t>(n);}return true;}
bool SendExact(int socket,const char*data,std::size_t size){std::size_t offset=0;while(offset<size){const auto n=send(socket,data+offset,size-offset,0);if(n<=0)return false;offset+=static_cast<std::size_t>(n);}return true;}
}
int main(){
 const int listener=socket(AF_INET,SOCK_STREAM,0);assert(listener>=0);int reuse=1;setsockopt(listener,SOL_SOCKET,SO_REUSEADDR,&reuse,sizeof(reuse));
 sockaddr_in address{};address.sin_family=AF_INET;address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);address.sin_port=0;
 assert(bind(listener,reinterpret_cast<sockaddr*>(&address),sizeof(address))==0);socklen_t addressSize=sizeof(address);assert(getsockname(listener,reinterpret_cast<sockaddr*>(&address),&addressSize)==0);assert(listen(listener,2)==0);
 std::thread server([&]{
  for(int connection=0;connection<2;++connection){
   const int client=accept(listener,nullptr,nullptr);assert(client>=0);std::array<unsigned char,4>prefix{};
   assert(ReceiveExact(client,reinterpret_cast<char*>(prefix.data()),prefix.size()));
   const std::uint32_t length=(static_cast<std::uint32_t>(prefix[0])<<24)|(static_cast<std::uint32_t>(prefix[1])<<16)|(static_cast<std::uint32_t>(prefix[2])<<8)|prefix[3];assert(length==3);
   std::array<char,3>payload{};assert(ReceiveExact(client,payload.data(),payload.size()));
   assert(SendExact(client,reinterpret_cast<const char*>(prefix.data()),prefix.size()));assert(SendExact(client,payload.data(),payload.size()));
   linger reset{1,0};setsockopt(client,SOL_SOCKET,SO_LINGER,&reset,sizeof(reset));close(client);
  }
 });
 TcpTransportConfig config;config.host="127.0.0.1";config.port=ntohs(address.sin_port);config.ioTimeout=std::chrono::seconds(2);config.keepAliveIdleSeconds=2;config.keepAliveIntervalSeconds=1;
 TcpTransport transport(config);const std::array<std::byte,3>payload{std::byte{1},std::byte{2},std::byte{3}};std::string error;
 for(int i=0;i<2;++i){assert(transport.Send(payload,error));std::vector<std::byte>received;assert(transport.Receive(received,error));assert(received.size()==payload.size()&&received[0]==payload[0]&&received[2]==payload[2]);}
 transport.Close();server.join();close(listener);
}
