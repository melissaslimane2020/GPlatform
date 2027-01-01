#include "GPlatform/Events/EventJournal.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <chrono>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <memory>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#include <cerrno>
#endif
namespace GPlatform::Events {
class EventJournalProcessLock final {
public:
 explicit EventJournalProcessLock(const std::filesystem::path& journalPath) {
  auto lockPath=journalPath;
  lockPath += ".lock";
#ifdef _WIN32
  HANDLE handle=CreateFileW(lockPath.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
  if(handle==INVALID_HANDLE_VALUE) {
   const auto code=GetLastError();
   throw std::runtime_error("Event journal is already owned by another process or its lock cannot be acquired (Windows error "+std::to_string(code)+")");
  }
  handle_=handle;
#else
  int openFlags=O_CREAT|O_RDWR;
#ifdef O_CLOEXEC
  // Do not leak the parent's lock descriptor into fork/exec test helpers or
  // child processes; the lock must be owned only by this process instance.
  openFlags|=O_CLOEXEC;
#endif
  fd_=::open(lockPath.c_str(),openFlags,0600);
  if(fd_<0) throw std::runtime_error("Cannot open event journal process-lock file: "+std::string(std::strerror(errno)));
  if(::flock(fd_,LOCK_EX|LOCK_NB)!=0) {
   const auto reason=std::string(std::strerror(errno));
   ::close(fd_);fd_=-1;
   throw std::runtime_error("Event journal is already owned by another process: "+reason);
  }
#endif
 }
 ~EventJournalProcessLock() {
#ifdef _WIN32
  if(handle_&&handle_!=INVALID_HANDLE_VALUE) CloseHandle(static_cast<HANDLE>(handle_));
#else
  if(fd_>=0) { ::flock(fd_,LOCK_UN);::close(fd_); }
#endif
 }
 EventJournalProcessLock(const EventJournalProcessLock&)=delete;
 EventJournalProcessLock& operator=(const EventJournalProcessLock&)=delete;
private:
#ifdef _WIN32
 HANDLE handle_=nullptr;
#else
 int fd_=-1;
#endif
};
namespace {
constexpr std::uint32_t Magic=0x4A455047;
constexpr std::uint16_t Version=1;
constexpr std::size_t HeaderBytes=24;
void Put(std::ostream& out,std::uint64_t value,unsigned bytes){for(unsigned i=0;i<bytes;++i)out.put(static_cast<char>((value>>(i*8))&0xff));}
std::uint64_t ReadLE(const std::array<unsigned char,HeaderBytes>& b,std::size_t p,unsigned n){std::uint64_t v=0;for(unsigned i=0;i<n;++i)v|=static_cast<std::uint64_t>(b[p+i])<<(i*8);return v;}
std::uint32_t Crc32Update(std::uint32_t crc,std::span<const std::byte> data){for(auto b:data){crc^=std::to_integer<std::uint8_t>(b);for(int i=0;i<8;++i)crc=(crc>>1)^(0xedb88320u&static_cast<std::uint32_t>(-(static_cast<int>(crc&1))));}return crc;}
std::uint32_t Crc32(std::span<const std::byte> data){return ~Crc32Update(0xffffffffu,data);}
std::vector<std::byte> ChecksumInput(std::uint64_t seq,std::string_view type,std::span<const std::byte> payload){std::vector<std::byte> v;v.reserve(8+type.size()+payload.size());for(unsigned i=0;i<8;++i)v.push_back(static_cast<std::byte>((seq>>(i*8))&0xff));for(unsigned char c:type)v.push_back(static_cast<std::byte>(c));v.insert(v.end(),payload.begin(),payload.end());return v;}
struct ScanResult{bool valid=true,incompleteTail=false;std::uint64_t lastSequence=0,lastGoodOffset=0;std::size_t peakBufferedBytes=0;std::string error;};
ScanResult Scan(const std::filesystem::path& path,const std::function<bool(const JournalRecord&)>& visitor){
 ScanResult r;std::error_code sizeError;const auto fileBytes=std::filesystem::file_size(path,sizeError);
 if(sizeError){if(!std::filesystem::exists(path))return r;r.valid=false;r.error="Unable to determine journal file size: "+sizeError.message();return r;}
 if(fileBytes>EventJournal::MaxFileBytes){r.valid=false;r.error="Journal exceeds configured maximum file size";return r;}
 std::ifstream in(path,std::ios::binary);if(!in){r.valid=false;r.error="Unable to open journal";return r;}
 std::uint64_t offset=0,expected=1;
 while(offset<fileBytes){
  const auto remaining=fileBytes-offset;
  if(remaining<HeaderBytes){r.incompleteTail=true;r.error="Incomplete final journal header";break;}
  std::array<unsigned char,HeaderBytes> header{};
  in.read(reinterpret_cast<char*>(header.data()),static_cast<std::streamsize>(header.size()));
  if(in.gcount()!=static_cast<std::streamsize>(header.size())){r.valid=false;r.error="Journal changed or became unreadable while reading header";return r;}
  const auto magic=ReadLE(header,0,4),version=ReadLE(header,4,2),typeLen=ReadLE(header,6,2),payloadLen=ReadLE(header,8,4),seq=ReadLE(header,12,8),storedCrc=ReadLE(header,20,4);
  if(magic!=Magic||version!=Version||typeLen==0||payloadLen>EventJournal::MaxRecordPayloadBytes){r.valid=false;r.error="Invalid journal header or record exceeds configured size limit";return r;}
  if(seq!=expected){r.valid=false;r.error="Non-contiguous journal sequence";return r;}
  const std::uint64_t total=HeaderBytes+typeLen+payloadLen;
  if(total>remaining){r.incompleteTail=true;r.error="Incomplete final journal record";break;}
  JournalRecord record;record.sequence=seq;record.type.resize(static_cast<std::size_t>(typeLen));record.payload.resize(static_cast<std::size_t>(payloadLen));
  in.read(record.type.data(),static_cast<std::streamsize>(record.type.size()));
  if(in.gcount()!=static_cast<std::streamsize>(record.type.size())){r.valid=false;r.error="Journal changed or became unreadable while reading record type";return r;}
  if(payloadLen){in.read(reinterpret_cast<char*>(record.payload.data()),static_cast<std::streamsize>(payloadLen));if(in.gcount()!=static_cast<std::streamsize>(payloadLen)){r.valid=false;r.error="Journal changed or became unreadable while reading payload";return r;}}
  const auto buffered=record.type.size()+record.payload.size();r.peakBufferedBytes=std::max(r.peakBufferedBytes,buffered);
  std::array<std::byte,8> sequenceBytes{};for(unsigned i=0;i<sequenceBytes.size();++i)sequenceBytes[i]=static_cast<std::byte>((record.sequence>>(i*8))&0xff);
  auto crc=Crc32Update(0xffffffffu,sequenceBytes);
  crc=Crc32Update(crc,std::as_bytes(std::span(record.type.data(),record.type.size())));
  crc=Crc32Update(crc,record.payload);crc=~crc;
  if(crc!=storedCrc){r.valid=false;r.error="Journal checksum mismatch (corruption is not auto-repaired)";return r;}
  offset+=total;r.lastGoodOffset=offset;r.lastSequence=seq;++expected;
  if(visitor&&!visitor(record))break;
 }
 return r;
}
}
EventJournal::EventJournal(std::filesystem::path file,FaultInjector faultInjector):file_(std::move(file)),faultInjector_(std::move(faultInjector)){
 if(file_.empty())throw std::invalid_argument("Journal path cannot be empty");
 // Acquire the OS-level lease before recovery, scanning, or any other file access.
 // The sidecar inode remains stable across Rewrite/Restore atomic replacements.
 processLock_=std::make_unique<EventJournalProcessLock>(file_);
 // A newly opened journal is a valid empty journal. Materialize its backing
 // file while holding the process lease so Replay observes the same empty
 // state that the constructor accepted, rather than treating it as missing.
 {
  std::ofstream ensureFile(file_,std::ios::binary|std::ios::app);
  if(!ensureFile)throw std::runtime_error("Cannot create or open event journal backing file");
  ensureFile.flush();
  if(!ensureFile)throw std::runtime_error("Cannot initialize empty event journal backing file");
  ensureFile.close();
  if(!ensureFile)throw std::runtime_error("Cannot close initialized event journal backing file");
 }
 recoveryReport_=RecoverIncompleteTail();
 std::string error;
 auto scan=Scan(file_,[this](const JournalRecord& record){lastSequence_=record.sequence;return true;});
 if(!scan.valid||scan.incompleteTail)throw std::runtime_error("Cannot open/replay event journal: "+(scan.error.empty()?error:scan.error));
}
EventJournal::~EventJournal()=default;
JournalRecoveryReport EventJournal::RecoverIncompleteTail(){
 JournalRecoveryReport report;
 if(!std::filesystem::exists(file_))return report;
 report.originalBytes=std::filesystem::file_size(file_);
 auto scan=Scan(file_,{});
 report.lastValidSequence=scan.lastSequence;
 if(!scan.valid)throw std::runtime_error("Journal recovery refused: "+scan.error);
 if(!scan.incompleteTail){report.recoveredBytes=report.originalBytes;return report;}
 auto backup=file_;backup+=std::string(".tail-backup.")+std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
 std::error_code ec;std::filesystem::copy_file(file_,backup,std::filesystem::copy_options::none,ec);
 if(ec)throw std::runtime_error("Cannot back up journal before tail repair: "+ec.message());
#ifdef _WIN32
 HANDLE backupHandle=CreateFileW(backup.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
 if(backupHandle==INVALID_HANDLE_VALUE)throw std::runtime_error("Cannot open journal backup for durable flush");
 const BOOL backupFlushed=FlushFileBuffers(backupHandle);CloseHandle(backupHandle);if(!backupFlushed)throw std::runtime_error("Cannot durably flush journal backup");
#else
 const int backupFd=::open(backup.c_str(),O_RDWR);if(backupFd<0)throw std::runtime_error("Cannot open journal backup for durable flush");
 const int backupFlushed=::fsync(backupFd);::close(backupFd);if(backupFlushed!=0)throw std::runtime_error("Cannot durably flush journal backup");
 auto backupParent=file_.parent_path();if(backupParent.empty())backupParent=".";int backupDir=::open(backupParent.c_str(),O_RDONLY
#ifdef O_DIRECTORY
 |O_DIRECTORY
#endif
 );if(backupDir<0)throw std::runtime_error("Cannot open journal directory for durable backup");const int backupDirFlushed=::fsync(backupDir);::close(backupDir);if(backupDirFlushed!=0)throw std::runtime_error("Cannot durably record journal backup directory entry");
#endif
 std::filesystem::resize_file(file_,scan.lastGoodOffset,ec);
 if(ec)throw std::runtime_error("Cannot truncate incomplete journal tail: "+ec.message());
#ifdef _WIN32
 HANDLE repairedHandle=CreateFileW(file_.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
 if(repairedHandle==INVALID_HANDLE_VALUE)throw std::runtime_error("Cannot open repaired journal for durable flush");
 const BOOL repairFlushed=FlushFileBuffers(repairedHandle);CloseHandle(repairedHandle);
 if(!repairFlushed)throw std::runtime_error("Cannot durably flush repaired journal tail");
#else
 const int repairFd=::open(file_.c_str(),O_RDWR);if(repairFd<0)throw std::runtime_error("Cannot open repaired journal for durable flush");
 const int repairFlushed=::fsync(repairFd);::close(repairFd);if(repairFlushed!=0)throw std::runtime_error("Cannot durably flush repaired journal tail");
#endif
 report.repaired=true;report.backupPath=backup;report.recoveredBytes=scan.lastGoodOffset;report.detail=scan.error;
 return report;
}
bool EventJournal::Append(std::string type,std::span<const std::byte> payload,std::uint64_t* sequence){return AppendDetailed(std::move(type),payload,sequence)==JournalAppendStatus::Committed;}
JournalAppendStatus EventJournal::AppendDetailed(std::string type,std::span<const std::byte> payload,std::uint64_t* sequence){
 std::scoped_lock lock(mutex_);
 if(type.empty()||type.size()>std::numeric_limits<std::uint16_t>::max()||payload.size()>MaxRecordPayloadBytes)return lastAppendStatus_=JournalAppendStatus::NotCommitted;
 if(!healthy_||lastSequence_==std::numeric_limits<std::uint64_t>::max())return lastAppendStatus_=JournalAppendStatus::DurabilityUncertain;
 if(faultInjector_){try{if(faultInjector_(JournalFaultPoint::BeforeWrite))return lastAppendStatus_=JournalAppendStatus::NotCommitted;}catch(...){return lastAppendStatus_=JournalAppendStatus::NotCommitted;}}
 std::error_code ec;
 const auto pathStatus=std::filesystem::status(file_,ec);
 if(!ec&&std::filesystem::exists(pathStatus)&&!std::filesystem::is_regular_file(pathStatus)){
  // A directory or other non-regular object is not a journal backing file.
  // Reject it before querying its size: some platforms report a directory
  // size as zero, which must not be confused with a lost/truncated journal.
  return lastAppendStatus_=JournalAppendStatus::NotCommitted;
 }
 if(ec&&ec!=std::errc::no_such_file_or_directory)return lastAppendStatus_=JournalAppendStatus::NotCommitted;
 ec.clear();
 const bool existed=std::filesystem::exists(file_,ec);
 if(ec)return lastAppendStatus_=JournalAppendStatus::NotCommitted;
 const auto oldSize=existed?std::filesystem::file_size(file_,ec):0;
 if(ec)return lastAppendStatus_=JournalAppendStatus::NotCommitted;
  // Never append a new sequence into a backing file that disappeared or was
  // externally truncated after this instance committed earlier records.
  // Doing so would report success while producing a non-contiguous journal
  // that cannot be reopened. Require explicit recovery/reopen instead.
  if(lastSequence_!=0&&(!existed||oldSize==0)){healthy_=false;return lastAppendStatus_=JournalAppendStatus::DurabilityUncertain;}
 // Detect external truncation, extension, or corruption before appending. A
 // non-empty file alone is not proof that it still contains this instance's
 // committed sequence; appending after a damaged suffix would create a journal
 // that reports success but cannot be reopened or replayed.
 if(lastSequence_!=0){
  const auto backing=Scan(file_,{});
  if(!backing.valid||backing.incompleteTail||backing.lastSequence!=lastSequence_||backing.lastGoodOffset!=oldSize){
   healthy_=false;
   return lastAppendStatus_=JournalAppendStatus::DurabilityUncertain;
  }
 }
 const auto recordBytes=static_cast<std::uint64_t>(HeaderBytes)+type.size()+payload.size();if(oldSize>MaxFileBytes||recordBytes>MaxFileBytes-oldSize)return lastAppendStatus_=JournalAppendStatus::NotCommitted;
 const auto seq=lastSequence_+1;const auto check=ChecksumInput(seq,type,payload);const auto crc=Crc32(check);
 std::ofstream out(file_,std::ios::binary|std::ios::app);if(!out)return lastAppendStatus_=JournalAppendStatus::NotCommitted;
 Put(out,Magic,4);Put(out,Version,2);Put(out,type.size(),2);Put(out,payload.size(),4);Put(out,seq,8);Put(out,crc,4);
 out.write(type.data(),static_cast<std::streamsize>(type.size()));if(!payload.empty())out.write(reinterpret_cast<const char*>(payload.data()),static_cast<std::streamsize>(payload.size()));
 out.flush();const bool writeOk=static_cast<bool>(out);out.close();const bool closeOk=static_cast<bool>(out);
 if(!writeOk||!closeOk){
  std::filesystem::resize_file(file_,oldSize,ec);
  if(!ec){
#ifdef _WIN32
   HANDLE rollbackHandle=CreateFileW(file_.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
   if(rollbackHandle!=INVALID_HANDLE_VALUE){const BOOL rollbackFlushed=FlushFileBuffers(rollbackHandle);CloseHandle(rollbackHandle);if(rollbackFlushed)return lastAppendStatus_=JournalAppendStatus::NotCommitted;}
#else
   const int rollbackFd=::open(file_.c_str(),O_RDWR);if(rollbackFd>=0){const int rollbackFlushed=::fsync(rollbackFd);::close(rollbackFd);if(rollbackFlushed==0)return lastAppendStatus_=JournalAppendStatus::NotCommitted;}
#endif
  }
  healthy_=false;return lastAppendStatus_=JournalAppendStatus::DurabilityUncertain;
 }
 bool durable=true;if(faultInjector_){try{durable=!faultInjector_(JournalFaultPoint::AfterWriteBeforeFlush);}catch(...){durable=false;}}
if(durable){
#ifdef _WIN32
 HANDLE handle=CreateFileW(file_.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
 if(handle==INVALID_HANDLE_VALUE)durable=false;else{durable=FlushFileBuffers(handle)!=0;CloseHandle(handle);}
#else
 const int fd=::open(file_.c_str(),O_RDWR);if(fd<0)durable=false;else{durable=::fsync(fd)==0;::close(fd);}
 if(durable&&!existed){auto parent=file_.parent_path();if(parent.empty())parent=".";int dir=::open(parent.c_str(),O_RDONLY
#ifdef O_DIRECTORY
 |O_DIRECTORY
#endif
 );if(dir<0)durable=false;else{durable=::fsync(dir)==0;::close(dir);}}
#endif
 }
 if(!durable){auto scan=Scan(file_,{});if(scan.valid&&!scan.incompleteTail&&scan.lastSequence==seq){lastSequence_=seq;healthy_=false;return lastAppendStatus_=JournalAppendStatus::DurabilityUncertain;}healthy_=false;return lastAppendStatus_=JournalAppendStatus::DurabilityUncertain;}
 lastSequence_=seq;if(sequence)*sequence=seq;return lastAppendStatus_=JournalAppendStatus::Committed;
}
JournalAppendStatus EventJournal::LastAppendStatus()const noexcept{std::scoped_lock lock(mutex_);return lastAppendStatus_;}
JournalRecoveryReport EventJournal::LastRecoveryReport()const{std::scoped_lock lock(mutex_);return recoveryReport_;}
bool EventJournal::Replay(const std::function<bool(const JournalRecord&)>& visitor,std::string& error)const{
 lastReplayPeakBufferedBytes_.store(0,std::memory_order_relaxed);
 error.clear();
 if(!visitor){error="Replay visitor is empty";return false;}
 std::scoped_lock lock(mutex_);
 std::error_code existenceError;
 const bool fileExists=std::filesystem::exists(file_,existenceError);
 if(existenceError){error="Unable to inspect journal before replay: "+existenceError.message();return false;}
 if(!fileExists){error="Journal file disappeared after opening";return false;}
 auto scan=Scan(file_,visitor);
 lastReplayPeakBufferedBytes_.store(scan.peakBufferedBytes,std::memory_order_relaxed);
 if(!scan.valid||scan.incompleteTail){error=scan.error;return false;}
 return true;
}

bool EventJournal::Rewrite(const std::vector<JournalRecord>&records,std::string&error){
 error.clear();std::scoped_lock lock(mutex_);if(!healthy_){error="Journal is not healthy; reopen it before rewrite";return false;}
 static std::atomic<std::uint64_t>rewriteId{0};
 auto temporary=file_;temporary+=std::string(".rewrite.")+std::to_string(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count())+"."+std::to_string(rewriteId.fetch_add(1));
 std::uint64_t sequence=0,totalBytes=0;
 try{
  {
   std::ofstream out(temporary,std::ios::binary|std::ios::trunc);if(!out){error="Could not create compacted journal staging file";return false;}
   for(const auto&record:records){
    if(record.type.empty()||record.type.size()>std::numeric_limits<std::uint16_t>::max()||record.payload.size()>MaxRecordPayloadBytes||sequence==std::numeric_limits<std::uint64_t>::max()){error="Compacted journal contains an invalid or oversized record";out.close();std::error_code ignored;std::filesystem::remove(temporary,ignored);return false;}
    const auto recordBytes=HeaderBytes+record.type.size()+record.payload.size();if(totalBytes>MaxFileBytes||recordBytes>MaxFileBytes-totalBytes){error="Compacted journal exceeds configured maximum file size";out.close();std::error_code ignored;std::filesystem::remove(temporary,ignored);return false;}
    const auto next=++sequence;const auto check=ChecksumInput(next,record.type,record.payload);const auto crc=Crc32(check);
    Put(out,Magic,4);Put(out,Version,2);Put(out,record.type.size(),2);Put(out,record.payload.size(),4);Put(out,next,8);Put(out,crc,4);
    out.write(record.type.data(),static_cast<std::streamsize>(record.type.size()));
    if(!record.payload.empty())out.write(reinterpret_cast<const char*>(record.payload.data()),static_cast<std::streamsize>(record.payload.size()));
    if(!out){error="Could not write compacted journal staging record";out.close();std::error_code ignored;std::filesystem::remove(temporary,ignored);return false;}
    totalBytes+=recordBytes;
   }
   out.flush();if(!out){error="Could not flush compacted journal staging file";out.close();std::error_code ignored;std::filesystem::remove(temporary,ignored);return false;}out.close();if(!out){error="Could not close compacted journal staging file";std::error_code ignored;std::filesystem::remove(temporary,ignored);return false;}
  }
#ifdef _WIN32
  HANDLE staged=CreateFileW(temporary.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
  if(staged==INVALID_HANDLE_VALUE){error="Could not open compacted journal staging file for durable flush";std::error_code ignored;std::filesystem::remove(temporary,ignored);return false;}
  const BOOL flushed=FlushFileBuffers(staged);CloseHandle(staged);if(!flushed){error="Could not durably flush compacted journal staging file";std::error_code ignored;std::filesystem::remove(temporary,ignored);return false;}
  if(!MoveFileExW(temporary.c_str(),file_.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){error="Atomic journal replacement failed: "+std::to_string(GetLastError());std::error_code ignored;std::filesystem::remove(temporary,ignored);return false;}
  lastSequence_=sequence;return true;
#else
  const int fd=::open(temporary.c_str(),O_RDWR);if(fd<0){error="Could not open compacted journal staging file for durable flush";std::error_code ignored;std::filesystem::remove(temporary,ignored);return false;}
  const int flushed=::fsync(fd);::close(fd);if(flushed!=0){error="Could not durably flush compacted journal staging file";std::error_code ignored;std::filesystem::remove(temporary,ignored);return false;}
  if(::rename(temporary.c_str(),file_.c_str())!=0){error="Atomic journal replacement failed";std::error_code ignored;std::filesystem::remove(temporary,ignored);return false;}
  lastSequence_=sequence;
  auto parent=file_.parent_path();if(parent.empty())parent=".";
  const int dir=::open(parent.c_str(),O_RDONLY
#ifdef O_DIRECTORY
   |O_DIRECTORY
#endif
  );
  if(dir<0){healthy_=false;error="Journal replaced but directory could not be opened for durability sync";return false;}
  const int synced=::fsync(dir);::close(dir);if(synced!=0){healthy_=false;error="Journal replaced but directory durability is uncertain";return false;}
  return true;
#endif
 }catch(const std::exception&e){error=e.what();std::error_code ignored;std::filesystem::remove(temporary,ignored);return false;}
}
bool EventJournal::BackupTo(const std::filesystem::path& backupPath,std::string& error)const{
 error.clear();std::scoped_lock lock(mutex_);
 if(backupPath.empty()||backupPath==file_){error="Backup path must be non-empty and different from the journal";return false;}
 std::error_code ec;const bool sourceExists=std::filesystem::exists(file_,ec);if(ec){error="Cannot inspect journal before backup: "+ec.message();return false;}
 if(sourceExists){auto validation=Scan(file_,{});if(!validation.valid||validation.incompleteTail){error="Cannot back up an invalid journal: "+validation.error;return false;}}
 if(std::filesystem::exists(backupPath,ec)){error="Backup destination already exists";return false;}
 auto temporary=backupPath;temporary+=std::string(".staging.")+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
 if(sourceExists){if(!std::filesystem::copy_file(file_,temporary,std::filesystem::copy_options::none,ec)||ec){error="Journal backup staging failed: "+ec.message();return false;}}else{std::ofstream empty(temporary,std::ios::binary|std::ios::trunc);empty.flush();if(!empty){error="Could not stage empty journal backup";return false;}empty.close();}
#ifdef _WIN32
 HANDLE handle=CreateFileW(temporary.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
 if(handle==INVALID_HANDLE_VALUE){std::filesystem::remove(temporary,ec);error="Cannot open staged journal backup for durable flush";return false;}const BOOL flushed=FlushFileBuffers(handle);CloseHandle(handle);if(!flushed){std::filesystem::remove(temporary,ec);error="Cannot durably flush staged journal backup";return false;}
 if(!MoveFileExW(temporary.c_str(),backupPath.c_str(),MOVEFILE_WRITE_THROUGH)){std::filesystem::remove(temporary,ec);error="Atomic journal backup publication failed: "+std::to_string(GetLastError());return false;}
#else
 const int fd=::open(temporary.c_str(),O_RDWR);if(fd<0){std::filesystem::remove(temporary,ec);error="Cannot open staged journal backup for durable flush";return false;}const int flushed=::fsync(fd);::close(fd);if(flushed!=0){std::filesystem::remove(temporary,ec);error="Cannot durably flush staged journal backup";return false;}
 if(std::filesystem::exists(backupPath,ec)||::rename(temporary.c_str(),backupPath.c_str())!=0){std::filesystem::remove(temporary,ec);error="Atomic journal backup publication failed";return false;}
 auto parent=backupPath.parent_path();if(parent.empty())parent=".";const int dir=::open(parent.c_str(),O_RDONLY
#ifdef O_DIRECTORY
 |O_DIRECTORY
#endif
 );if(dir<0){error="Backup published but directory could not be opened for durability sync";return false;}const int dirFlushed=::fsync(dir);::close(dir);if(dirFlushed!=0){error="Backup published but directory durability is uncertain";return false;}
#endif
 return true;
}
bool EventJournal::RestoreFrom(const std::filesystem::path& backupPath,std::string& error){
 error.clear();std::scoped_lock lock(mutex_);
 if(backupPath.empty()||backupPath==file_){error="Restore source must be a separate backup file";return false;}
 auto scan=Scan(backupPath,{});if(!scan.valid||scan.incompleteTail){error="Backup journal validation failed: "+scan.error;return false;}
 auto temporary=file_;temporary+=std::string(".restore.")+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
 std::error_code ec;std::filesystem::copy_file(backupPath,temporary,std::filesystem::copy_options::none,ec);if(ec){error="Cannot stage journal restore: "+ec.message();return false;}
#ifdef _WIN32
 HANDLE staged=CreateFileW(temporary.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
 if(staged==INVALID_HANDLE_VALUE){std::filesystem::remove(temporary,ec);error="Cannot open staged journal restore";return false;}const BOOL flushed=FlushFileBuffers(staged);CloseHandle(staged);if(!flushed){std::filesystem::remove(temporary,ec);error="Cannot flush staged journal restore";return false;}
 if(!MoveFileExW(temporary.c_str(),file_.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){std::filesystem::remove(temporary,ec);error="Atomic journal restore failed: "+std::to_string(GetLastError());return false;}
#else
 const int fd=::open(temporary.c_str(),O_RDWR);if(fd<0){std::filesystem::remove(temporary,ec);error="Cannot open staged journal restore";return false;}const int flushed=::fsync(fd);::close(fd);if(flushed!=0){std::filesystem::remove(temporary,ec);error="Cannot flush staged journal restore";return false;}
 if(::rename(temporary.c_str(),file_.c_str())!=0){std::filesystem::remove(temporary,ec);error="Atomic journal restore failed";return false;}
 auto parent=file_.parent_path();if(parent.empty())parent=".";const int dir=::open(parent.c_str(),O_RDONLY
#ifdef O_DIRECTORY
 |O_DIRECTORY
#endif
 );if(dir<0){healthy_=false;error="Journal restored but directory could not be opened for durability sync";return false;}const int dirFlushed=::fsync(dir);::close(dir);if(dirFlushed!=0){healthy_=false;error="Journal restored but directory durability is uncertain";return false;}
#endif
 lastSequence_=scan.lastSequence;healthy_=true;return true;
}
JournalStorageMetrics EventJournal::StorageMetrics()const noexcept{
 std::scoped_lock lock(mutex_);JournalStorageMetrics metrics;std::error_code ec;metrics.fileBytes=std::filesystem::file_size(file_,ec);if(ec)metrics.fileBytes=0;
 const auto modified=std::filesystem::last_write_time(file_,ec);if(!ec){const auto systemTime=std::chrono::time_point_cast<std::chrono::milliseconds>(modified-std::filesystem::file_time_type::clock::now()+std::chrono::system_clock::now());metrics.fileModifiedAtUnixMs=systemTime.time_since_epoch().count();}
 return metrics;
}
std::uint64_t EventJournal::LastSequence()const noexcept{std::scoped_lock lock(mutex_);return lastSequence_;}
} // namespace GPlatform::Events
