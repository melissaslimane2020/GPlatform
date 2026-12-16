#include "Engine/Recovery/CrashRecoveryStore.hpp"
#include <algorithm>
#include <array>
#include <fstream>
#include <limits>
#include <span>
#include <system_error>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace Engine {
namespace {
constexpr std::array<std::byte,4> Magic{std::byte{'G'},std::byte{'C'},std::byte{'R'},std::byte{'1'}};
constexpr std::size_t HeaderSize=20;
void put32(std::vector<std::byte>& b,std::uint32_t v){for(unsigned i=0;i<4;++i)b.push_back(std::byte((v>>(i*8))&0xff));}
void put64(std::vector<std::byte>& b,std::uint64_t v){for(unsigned i=0;i<8;++i)b.push_back(std::byte((v>>(i*8))&0xff));}
std::uint32_t get32(const std::byte* p){std::uint32_t v=0;for(unsigned i=0;i<4;++i)v|=std::uint32_t(std::to_integer<unsigned char>(p[i]))<<(i*8);return v;}
std::uint64_t get64(const std::byte* p){std::uint64_t v=0;for(unsigned i=0;i<8;++i)v|=std::uint64_t(std::to_integer<unsigned char>(p[i]))<<(i*8);return v;}
Result<void> durable_sync(const std::filesystem::path& p){
#ifdef _WIN32
 HANDLE h=CreateFileW(p.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
 if(h==INVALID_HANDLE_VALUE)return Result<void>::failure(ErrorCode::Io,"Cannot open recovery journal for durable flush",p.string());
 const BOOL ok=FlushFileBuffers(h);CloseHandle(h);
 if(!ok)return Result<void>::failure(ErrorCode::Io,"FlushFileBuffers failed",p.string());
#else
 int fd=::open(p.c_str(),O_RDWR);
 if(fd<0)return Result<void>::failure(ErrorCode::Io,"Cannot open recovery journal for fsync",p.string());
 int rc;do{rc=::fsync(fd);}while(rc<0&&errno==EINTR);const int saved=errno;::close(fd);
 if(rc<0)return Result<void>::failure(ErrorCode::Io,"fsync failed: "+std::to_string(saved),p.string());
#endif
 return Result<void>::success();
}
Result<void> durable_sync_directory(const std::filesystem::path& p){
#ifdef _WIN32
 (void)p; return Result<void>::success();
#else
 auto dir=p.parent_path().empty()?std::filesystem::path("."):p.parent_path();
 int fd=::open(dir.c_str(),O_RDONLY|O_DIRECTORY);
 if(fd<0)return Result<void>::failure(ErrorCode::Io,"Cannot open journal directory for fsync",dir.string());
 int rc;do{rc=::fsync(fd);}while(rc<0&&errno==EINTR);const int saved=errno;::close(fd);
 if(rc<0)return Result<void>::failure(ErrorCode::Io,"Directory fsync failed: "+std::to_string(saved),dir.string());
 return Result<void>::success();
#endif
}
}
std::uint32_t CrashRecoveryStore::checksum(std::span<const std::byte> data) noexcept {
 std::uint32_t c=0xffffffffu;
 for(auto b:data){c^=std::to_integer<std::uint8_t>(b);for(int i=0;i<8;++i)c=(c>>1)^(0xedb88320u&static_cast<std::uint32_t>(-static_cast<std::int32_t>(c&1u)));}
 return ~c;
}
CrashRecoveryStore::CrashRecoveryStore(std::filesystem::path p,CrashRecoveryOptions o):path_(std::move(p)),options_(o){if(options_.maximum_record_bytes<HeaderSize+9)options_.maximum_record_bytes=HeaderSize+9;if(options_.maximum_key_bytes==0)options_.maximum_key_bytes=1;}
Result<void> CrashRecoveryStore::append_record(std::uint8_t op,std::string_view key,std::span<const std::byte> value){
 if(sequence_==std::numeric_limits<std::uint64_t>::max())return Result<void>::failure(ErrorCode::InvalidState,"Journal sequence exhausted; reopen or rotate the journal");
 if(key.empty()||key.size()>options_.maximum_key_bytes||value.size()>options_.maximum_value_bytes)
  return Result<void>::failure(ErrorCode::InvalidArgument,"Recovery key or value exceeds configured limits");
 if(key.size()>std::numeric_limits<std::uint32_t>::max()||value.size()>std::numeric_limits<std::uint32_t>::max())
  return Result<void>::failure(ErrorCode::InvalidArgument,"Recovery record field is too large");
 std::vector<std::byte> payload;payload.reserve(9+key.size()+value.size());payload.push_back(std::byte{op});put32(payload,static_cast<std::uint32_t>(key.size()));put32(payload,static_cast<std::uint32_t>(value.size()));
 auto kp=reinterpret_cast<const std::byte*>(key.data());payload.insert(payload.end(),kp,kp+key.size());payload.insert(payload.end(),value.begin(),value.end());
 if(payload.size()+HeaderSize>options_.maximum_record_bytes)return Result<void>::failure(ErrorCode::InvalidArgument,"Recovery record exceeds maximum frame size");
 std::vector<std::byte> frame;frame.reserve(HeaderSize+payload.size());frame.insert(frame.end(),Magic.begin(),Magic.end());put32(frame,static_cast<std::uint32_t>(payload.size()));put32(frame,checksum(payload));put64(frame,sequence_+1);frame.insert(frame.end(),payload.begin(),payload.end());
 std::error_code ec;if(!path_.parent_path().empty())std::filesystem::create_directories(path_.parent_path(),ec);
 if(ec)return Result<void>::failure(ErrorCode::Io,ec.message(),path_.string());
 const bool existed=std::filesystem::exists(path_,ec);
 if(ec)return Result<void>::failure(ErrorCode::Io,ec.message(),path_.string());
 std::uintmax_t original_size=0;
 if(existed){original_size=std::filesystem::file_size(path_,ec);if(ec)return Result<void>::failure(ErrorCode::Io,"Cannot size recovery journal before append: "+ec.message(),path_.string());}
 if(original_size>options_.maximum_journal_bytes || frame.size()>options_.maximum_journal_bytes-static_cast<std::size_t>(original_size))
  return Result<void>::failure(ErrorCode::InvalidArgument,"Append would exceed maximum journal file size",path_.string());
 auto rollback_append=[&]()->bool{
  std::error_code rollback_error;
  if(!existed){std::filesystem::remove(path_,rollback_error);return !rollback_error;}
  std::filesystem::resize_file(path_,original_size,rollback_error);
  if(rollback_error)return false;
  return static_cast<bool>(durable_sync(path_));
 };
 Result<void> write_result=Result<void>::success();
 if(options_.append_override)write_result=options_.append_override(path_,frame);
 else {std::ofstream f(path_,std::ios::binary|std::ios::app);if(!f)write_result=Result<void>::failure(ErrorCode::Io,"Cannot open recovery journal",path_.string());else{f.write(reinterpret_cast<const char*>(frame.data()),static_cast<std::streamsize>(frame.size()));f.flush();if(!f)write_result=Result<void>::failure(ErrorCode::Io,"Journal append failed",path_.string());}}
 if(!write_result){opened_=false;if(!rollback_append())return Result<void>::failure(ErrorCode::Io,"Journal write failed and append rollback could not be confirmed",path_.string());return write_result;}
 auto sync=options_.sync_override?options_.sync_override(path_):durable_sync(path_);
 if(!sync){opened_=false;if(!rollback_append())return Result<void>::failure(ErrorCode::Io,"Journal sync failed and append rollback could not be confirmed",path_.string());return sync;}
 if(!existed){auto ds=durable_sync_directory(path_);if(!ds){opened_=false;if(!rollback_append())return Result<void>::failure(ErrorCode::Io,"Directory sync failed and append rollback could not be confirmed",path_.string());return ds;}}
 ++sequence_;
 if(op==1)state_[std::string(key)]=std::vector<std::byte>(value.begin(),value.end());else state_.erase(std::string(key));
 return Result<void>::success();
}
Result<CrashRecoveryReport> CrashRecoveryStore::recover(){
 std::lock_guard lock(mutex_);state_.clear();sequence_=0;opened_=false;CrashRecoveryReport report;std::error_code ec;
 if(!std::filesystem::exists(path_,ec)){if(ec)return Result<CrashRecoveryReport>::failure(ErrorCode::Io,ec.message(),path_.string());opened_=true;return Result<CrashRecoveryReport>::success(report);}
 const auto size=std::filesystem::file_size(path_,ec);
 if(ec)return Result<CrashRecoveryReport>::failure(ErrorCode::Io,"Cannot size recovery journal: "+ec.message(),path_.string());
 if(size>options_.maximum_journal_bytes)return Result<CrashRecoveryReport>::failure(ErrorCode::CorruptData,"Journal exceeds configured maximum file size",path_.string());
 if(size>static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max())||size>static_cast<std::uintmax_t>(std::numeric_limits<std::streamsize>::max()))return Result<CrashRecoveryReport>::failure(ErrorCode::CorruptData,"Journal exceeds addressable read size",path_.string());
 std::ifstream f(path_,std::ios::binary);if(!f)return Result<CrashRecoveryReport>::failure(ErrorCode::Io,"Cannot open recovery journal",path_.string());
 std::vector<std::byte> bytes(static_cast<std::size_t>(size));if(!bytes.empty()&&!f.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(bytes.size())))return Result<CrashRecoveryReport>::failure(ErrorCode::Io,"Journal read failed",path_.string());
 std::map<std::string,std::vector<std::byte>,std::less<>> candidate;std::uint64_t candidate_sequence=0,expected=1;std::size_t off=0,last_good=0;
 while(off<bytes.size()){
  const auto remaining=bytes.size()-off;if(remaining<HeaderSize){report.repaired_tail=true;break;}
  if(!std::equal(Magic.begin(),Magic.end(),bytes.begin()+static_cast<std::ptrdiff_t>(off)))return Result<CrashRecoveryReport>::failure(ErrorCode::CorruptData,"Invalid journal magic before end of log",path_.string());
  const auto len=get32(bytes.data()+off+4),crc=get32(bytes.data()+off+8);const auto seq=get64(bytes.data()+off+12);
  if(len>options_.maximum_record_bytes-HeaderSize)return Result<CrashRecoveryReport>::failure(ErrorCode::CorruptData,"Journal frame exceeds configured limit",path_.string());
  if(remaining-HeaderSize<len){report.repaired_tail=true;break;}
  const auto payload=std::span<const std::byte>(bytes.data()+off+HeaderSize,len);
  if(checksum(payload)!=crc)return Result<CrashRecoveryReport>::failure(ErrorCode::CorruptData,"Journal checksum mismatch; refusing unsafe replay",path_.string());
  if(seq!=expected)return Result<CrashRecoveryReport>::failure(ErrorCode::CorruptData,"Journal sequence discontinuity",path_.string());
  if(payload.size()<9)return Result<CrashRecoveryReport>::failure(ErrorCode::CorruptData,"Journal payload header truncated",path_.string());
  const auto op=std::to_integer<std::uint8_t>(payload[0]);const auto kl=get32(payload.data()+1),vl=get32(payload.data()+5);
  if((op!=1&&op!=2)||kl==0||kl>options_.maximum_key_bytes||vl>options_.maximum_value_bytes||std::uint64_t(9)+kl+vl!=payload.size()||(op==2&&vl!=0))return Result<CrashRecoveryReport>::failure(ErrorCode::CorruptData,"Invalid journal operation payload",path_.string());
  std::string key(reinterpret_cast<const char*>(payload.data()+9),kl);if(key.find('\0')!=std::string::npos)return Result<CrashRecoveryReport>::failure(ErrorCode::CorruptData,"NUL byte in journal key",path_.string());
  if(op==1)candidate[std::move(key)]=std::vector<std::byte>(payload.begin()+9+kl,payload.end());else candidate.erase(key);
  ++report.recovered_records;candidate_sequence=seq;expected=seq+1;off+=HeaderSize+len;last_good=off;
 }
 if(report.repaired_tail){report.discarded_incomplete_bytes=bytes.size()-last_good;std::filesystem::resize_file(path_,last_good,ec);if(ec)return Result<CrashRecoveryReport>::failure(ErrorCode::Io,"Cannot truncate incomplete journal tail: "+ec.message(),path_.string());auto synced=durable_sync(path_);if(!synced)return Result<CrashRecoveryReport>::failure(synced.error());}
 report.last_sequence=candidate_sequence;state_=std::move(candidate);sequence_=candidate_sequence;opened_=true;return Result<CrashRecoveryReport>::success(report);
}
Result<void> CrashRecoveryStore::put(std::string_view k,std::span<const std::byte> v){std::lock_guard lock(mutex_);if(!opened_)return Result<void>::failure(ErrorCode::InvalidState,"Call recover() before writing");return append_record(1,k,v);}
Result<void> CrashRecoveryStore::erase(std::string_view k){std::lock_guard lock(mutex_);if(!opened_)return Result<void>::failure(ErrorCode::InvalidState,"Call recover() before writing");return append_record(2,k,{});}
Result<std::optional<std::vector<std::byte>>> CrashRecoveryStore::get(std::string_view k)const{std::lock_guard lock(mutex_);if(!opened_)return Result<std::optional<std::vector<std::byte>>>::failure(ErrorCode::InvalidState,"Store has not recovered");auto i=state_.find(k);if(i==state_.end())return Result<std::optional<std::vector<std::byte>>>::success(std::nullopt);return Result<std::optional<std::vector<std::byte>>>::success(i->second);}
std::map<std::string,std::vector<std::byte>,std::less<>> CrashRecoveryStore::snapshot()const{std::lock_guard lock(mutex_);return state_;}
std::uint64_t CrashRecoveryStore::last_sequence()const{std::lock_guard lock(mutex_);return sequence_;}
bool CrashRecoveryStore::is_open()const{std::lock_guard lock(mutex_);return opened_;}
}
