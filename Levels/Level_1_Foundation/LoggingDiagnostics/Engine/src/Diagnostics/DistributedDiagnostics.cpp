#include "Engine/Diagnostics/DistributedDiagnostics.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <random>
namespace Engine { namespace {
thread_local TraceContext tls_context{};
bool hex_string(std::string_view s){return std::all_of(s.begin(),s.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});}
bool nonzero(std::string_view s){return std::any_of(s.begin(),s.end(),[](char c){return c!='0';});}
std::string random_hex(std::size_t bytes){std::random_device rd;static constexpr char digits[]="0123456789abcdef";std::string out;out.reserve(bytes*2);for(std::size_t i=0;i<bytes;++i){const auto v=static_cast<unsigned>(rd())&255u;out.push_back(digits[v>>4]);out.push_back(digits[v&15]);}return out;}
void put16(std::vector<std::uint8_t>& b,std::uint16_t v){b.push_back(static_cast<std::uint8_t>(v>>8));b.push_back(static_cast<std::uint8_t>(v));}
void put64(std::vector<std::uint8_t>& b,std::uint64_t v){for(int i=7;i>=0;--i)b.push_back(static_cast<std::uint8_t>(v>>(i*8)));}
bool get16(std::span<const std::uint8_t> b,std::size_t& p,std::uint16_t& v){if(p+2>b.size())return false;v=static_cast<std::uint16_t>((b[p]<<8)|b[p+1]);p+=2;return true;}
bool get64(std::span<const std::uint8_t> b,std::size_t& p,std::uint64_t& v){if(p+8>b.size())return false;v=0;for(int i=0;i<8;++i)v=(v<<8)|b[p++];return true;}
void put_string(std::vector<std::uint8_t>& b,const std::string& s){put16(b,static_cast<std::uint16_t>(s.size()));b.insert(b.end(),s.begin(),s.end());}
bool get_string(std::span<const std::uint8_t> b,std::size_t& p,std::string& s,std::size_t max){std::uint16_t n{};if(!get16(b,p,n)||n>max||p+n>b.size())return false;s.assign(reinterpret_cast<const char*>(b.data()+p),n);p+=n;return s.find('\0')==std::string::npos;}
}
bool TraceContext::valid()const noexcept{return trace_id.size()==32&&span_id.size()==16&&hex_string(trace_id)&&hex_string(span_id)&&nonzero(trace_id)&&nonzero(span_id)&&(parent_span_id.empty()||(parent_span_id.size()==16&&hex_string(parent_span_id)&&nonzero(parent_span_id)));}
Result<TraceContext> TraceContext::create_root(){try{TraceContext c{random_hex(16),random_hex(8),{},true};if(!c.valid())return Result<TraceContext>::failure(ErrorCode::Internal,"Generated invalid trace identifiers");return Result<TraceContext>::success(std::move(c));}catch(...){return Result<TraceContext>::failure(ErrorCode::Internal,"Secure random source unavailable");}}
Result<TraceContext> TraceContext::create_child(const TraceContext& p){if(!p.valid())return Result<TraceContext>::failure(ErrorCode::InvalidArgument,"Invalid parent trace context");try{TraceContext c{p.trace_id,random_hex(8),p.span_id,p.sampled};return Result<TraceContext>::success(std::move(c));}catch(...){return Result<TraceContext>::failure(ErrorCode::Internal,"Secure random source unavailable");}}
std::string TraceContext::traceparent()const{if(!valid())return {};return std::string("00-")+trace_id+"-"+span_id+(sampled?"-01":"-00");}
Result<TraceContext> TraceContext::parse_traceparent(std::string_view v){if(v.size()!=55||v.substr(0,3)!="00-"||v[35]!='-'||v[52]!='-'||(v.substr(53)!="00"&&v.substr(53)!="01"))return Result<TraceContext>::failure(ErrorCode::Parse,"Invalid W3C traceparent format");TraceContext c{std::string(v.substr(3,32)),std::string(v.substr(36,16)),{},v.substr(53)=="01"};if(!c.valid())return Result<TraceContext>::failure(ErrorCode::Parse,"Invalid or zero trace identifier");return Result<TraceContext>::success(std::move(c));}
TraceContextScope::TraceContextScope(TraceContext c):previous_(tls_context),had_previous_(tls_context.valid()){if(c.valid())tls_context=std::move(c);}
TraceContextScope::~TraceContextScope(){tls_context=had_previous_?previous_:TraceContext{};}
TraceContext TraceContextScope::current(){return tls_context;}
DistributedDiagnostics::DistributedDiagnostics(DistributedEventNode& n,std::string topic,std::size_t cap):node_(n),topic_(std::move(topic)),state_(std::make_shared<State>()){state_->capacity=std::clamp<std::size_t>(cap,1,1000000);}
Result<std::vector<std::uint8_t>> DistributedDiagnostics::encode(const DistributedDiagnosticRecord& r){
 if(r.source_node.empty()||r.source_node.size()>128||r.subsystem.empty()||r.subsystem.size()>256||r.message.size()>4096||r.traceparent.size()>55||static_cast<unsigned>(r.severity)>static_cast<unsigned>(DiagnosticSeverity::Critical))return Result<std::vector<std::uint8_t>>::failure(ErrorCode::InvalidArgument,"Diagnostic field outside permitted bounds");
 if(!r.traceparent.empty()&&!TraceContext::parse_traceparent(r.traceparent))return Result<std::vector<std::uint8_t>>::failure(ErrorCode::InvalidArgument,"Invalid diagnostic trace context");
 std::vector<std::uint8_t> b{'G','P','D','G',1,static_cast<std::uint8_t>(r.severity)};put64(b,r.timestamp_ns);put_string(b,r.source_node);put_string(b,r.subsystem);put_string(b,r.message);put_string(b,r.traceparent);return Result<std::vector<std::uint8_t>>::success(std::move(b));
}
Result<DistributedDiagnosticRecord> DistributedDiagnostics::decode(std::span<const std::uint8_t> b){
 if(b.size()>4608||b.size()<16||std::string_view(reinterpret_cast<const char*>(b.data()),4)!="GPDG"||b[4]!=1||b[5]>static_cast<std::uint8_t>(DiagnosticSeverity::Critical))return Result<DistributedDiagnosticRecord>::failure(ErrorCode::CorruptData,"Invalid diagnostic frame");
 std::size_t p=6;DistributedDiagnosticRecord r;r.severity=static_cast<DiagnosticSeverity>(b[5]);if(!get64(b,p,r.timestamp_ns)||!get_string(b,p,r.source_node,128)||!get_string(b,p,r.subsystem,256)||!get_string(b,p,r.message,4096)||!get_string(b,p,r.traceparent,55)||p!=b.size()||r.source_node.empty()||r.subsystem.empty())return Result<DistributedDiagnosticRecord>::failure(ErrorCode::CorruptData,"Malformed diagnostic record");
 if(!r.traceparent.empty()&&!TraceContext::parse_traceparent(r.traceparent))return Result<DistributedDiagnosticRecord>::failure(ErrorCode::CorruptData,"Malformed trace context");
 return Result<DistributedDiagnosticRecord>::success(std::move(r));
}
Result<void> DistributedDiagnostics::subscribe(){auto state=state_;const bool ok=node_.subscribe(topic_,[state](const std::vector<std::uint8_t>& bytes){auto decoded=decode(bytes);if(!decoded)return;std::lock_guard lock(state->mutex);if(state->records.size()==state->capacity){state->records.pop_front();++state->dropped;}state->records.push_back(std::move(decoded.value()));});return ok?Result<void>::success():Result<void>::failure(ErrorCode::AlreadyExists,"Could not subscribe to diagnostic topic",topic_);}
Result<void> DistributedDiagnostics::publish(const std::string& host,std::uint16_t port,DistributedDiagnosticRecord r,std::uint64_t id){
 if(!node_.running())return Result<void>::failure(ErrorCode::InvalidState,"Distributed event node is not running");
 if(r.traceparent.empty()){auto c=TraceContextScope::current();r.traceparent=c.traceparent();}
 if(r.timestamp_ns==0)r.timestamp_ns=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
 auto encoded=encode(r);if(!encoded)return Result<void>::failure(encoded.error());
 return node_.publish_with_id(host,port,topic_,encoded.value(),id)?Result<void>::success():Result<void>::failure(ErrorCode::Io,"Diagnostic transport publish failed",host);
}
std::vector<DistributedDiagnosticRecord> DistributedDiagnostics::snapshot()const{std::lock_guard lock(state_->mutex);return {state_->records.begin(),state_->records.end()};}
std::vector<DistributedDiagnosticRecord> DistributedDiagnostics::find_trace(std::string_view id)const{std::lock_guard lock(state_->mutex);std::vector<DistributedDiagnosticRecord> out;for(const auto& r:state_->records){auto c=TraceContext::parse_traceparent(r.traceparent);if(c&&c.value().trace_id==id)out.push_back(r);}return out;}
std::uint64_t DistributedDiagnostics::dropped_records()const{std::lock_guard lock(state_->mutex);return state_->dropped;}
}
