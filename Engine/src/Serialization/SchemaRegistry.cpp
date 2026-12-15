#include "Engine/Serialization/SchemaRegistry.hpp"
#include "Engine/Serialization/BinaryArchive.hpp"
#include <algorithm>
#include <exception>
#include <limits>
#include <mutex>
namespace Engine {
Result<void> SchemaRegistry::register_schema(std::string id,std::uint32_t latest){
    if(id.empty()||latest==0)return Result<void>::failure(ErrorCode::InvalidArgument,"Schema id and version are required");
    std::unique_lock lock(mutex_);
    if(schemas_.contains(id))return Result<void>::failure(ErrorCode::AlreadyExists,"Schema already registered",id);
    schemas_.emplace(std::move(id),Schema{latest,{}});
    return Result<void>::success();
}
Result<void> SchemaRegistry::register_migration(std::string_view id,std::uint32_t from,Migration migration){
    if(from==std::numeric_limits<std::uint32_t>::max())
        return Result<void>::failure(ErrorCode::InvalidArgument,"Adjacent migration version overflows");
    return register_migration(id,from,from+1,std::move(migration));
}
Result<void> SchemaRegistry::register_migration(std::string_view id,std::uint32_t from,std::uint32_t to,Migration migration){
    if(!migration||from==0||to<=from)
        return Result<void>::failure(ErrorCode::InvalidArgument,"Migration requires a callable and strictly increasing versions",std::string(id));
    std::unique_lock lock(mutex_);
    auto schema=schemas_.find(id);
    if(schema==schemas_.end())return Result<void>::failure(ErrorCode::NotFound,"Schema not registered",std::string(id));
    if(to>schema->second.latest||from>=schema->second.latest)
        return Result<void>::failure(ErrorCode::InvalidArgument,"Migration versions exceed the registered schema range",std::string(id));
    std::size_t edge_count=0;
    for(const auto& [source,targets]:schema->second.migrations){(void)source;edge_count+=targets.size();}
    if(edge_count>=4096)return Result<void>::failure(ErrorCode::InvalidState,"Schema migration graph exceeds 4096 edges",std::string(id));
    auto& edges=schema->second.migrations[from];
    if(edges.contains(to))return Result<void>::failure(ErrorCode::AlreadyExists,"Migration edge already registered",std::string(id));
    edges.emplace(to,std::move(migration));
    return Result<void>::success();
}
std::uint32_t SchemaRegistry::latest_version(std::string_view id)const{
    std::shared_lock lock(mutex_);auto i=schemas_.find(id);return i==schemas_.end()?0:i->second.latest;
}
bool SchemaRegistry::supports_version(std::string_view id,std::uint32_t version)const{
    std::shared_lock lock(mutex_);auto i=schemas_.find(id);return i!=schemas_.end()&&version>0&&version<=i->second.latest;
}
Result<std::vector<std::byte>> SchemaRegistry::migrate(std::string_view id,std::uint32_t from,
        std::span<const std::byte> data,std::size_t maximum)const{
    const auto latest=latest_version(id);
    if(latest==0)return Result<std::vector<std::byte>>::failure(ErrorCode::NotFound,"Unknown schema",std::string(id));
    return migrate(id,from,latest,data,maximum);
}
Result<std::vector<std::byte>> SchemaRegistry::migrate(std::string_view id,std::uint32_t from,std::uint32_t to,
        std::span<const std::byte> data,std::size_t maximum)const{
    if(data.size()>maximum)return Result<std::vector<std::byte>>::failure(ErrorCode::CorruptData,"Source payload exceeds migration byte limit",std::string(id));
    std::vector<Migration> path;
    {
        std::shared_lock lock(mutex_);
        auto schema=schemas_.find(id);
        if(schema==schemas_.end())return Result<std::vector<std::byte>>::failure(ErrorCode::NotFound,"Unknown schema",std::string(id));
        if(from==0||to==0||from>schema->second.latest||to>schema->second.latest)
            return Result<std::vector<std::byte>>::failure(ErrorCode::CorruptData,"Unsupported schema version",std::string(id));
        if(from==to)return Result<std::vector<std::byte>>::success(std::vector<std::byte>(data.begin(),data.end()));
        if(from>to)return Result<std::vector<std::byte>>::failure(ErrorCode::InvalidArgument,"Downgrade path is not registered; migrations are upgrade-only",std::string(id));

        // Edges are strictly increasing, so descending version order is a topological traversal.
        // Count routes (capped at two) iteratively to avoid recursion on attacker-sized registries.
        const auto& graph=schema->second.migrations;
        std::vector<std::uint32_t> nodes{from,to};
        for(const auto& [source_version,edges]:graph){
            if(source_version>=from&&source_version<=to)nodes.push_back(source_version);
            for(const auto& [target,fn]:edges){(void)fn;if(target>=from&&target<=to)nodes.push_back(target);}
        }
        std::sort(nodes.begin(),nodes.end(),std::greater<>());
        nodes.erase(std::unique(nodes.begin(),nodes.end()),nodes.end());
        std::map<std::uint32_t,unsigned> counts;
        std::map<std::uint32_t,std::uint32_t> next;
        for(const auto version:nodes){
            if(version==to){counts[version]=1;continue;}
            unsigned total=0;
            auto edges=graph.find(version);
            if(edges!=graph.end())for(const auto& [target,fn]:edges->second){
                (void)fn;if(target>to)continue;
                const auto child=counts.find(target);
                if(child==counts.end()||child->second==0)continue;
                if(total==0)next[version]=target;
                total=std::min(2u,total+child->second);
                if(total==2)break;
            }
            counts[version]=total;
        }
        const unsigned routes=counts[from];
        if(routes==0)return Result<std::vector<std::byte>>::failure(ErrorCode::NotFound,"No migration path reaches the requested schema version",std::string(id));
        if(routes>1)return Result<std::vector<std::byte>>::failure(ErrorCode::InvalidState,"Ambiguous schema migration paths; register a single canonical route",std::string(id));
        auto current=from;
        while(current!=to){
            if(path.size()>=256)return Result<std::vector<std::byte>>::failure(ErrorCode::InvalidState,"Migration path exceeds 256 steps",std::string(id));
            auto n=next.find(current);if(n==next.end())return Result<std::vector<std::byte>>::failure(ErrorCode::Internal,"Migration path reconstruction failed",std::string(id));
            auto edge=graph.find(current);
            if(edge==graph.end()||!edge->second.contains(n->second))return Result<std::vector<std::byte>>::failure(ErrorCode::Internal,"Migration edge disappeared",std::string(id));
            path.push_back(edge->second.at(n->second));current=n->second;
        }
    }
    std::vector<std::byte> current(data.begin(),data.end());
    for(const auto& migration:path){
        try{
            auto next=migration(current);
            if(!next)return Result<std::vector<std::byte>>::failure(next.error());
            if(next.value().size()>maximum)return Result<std::vector<std::byte>>::failure(ErrorCode::CorruptData,"Migration output exceeds configured byte limit",std::string(id));
            current=std::move(next.value());
        }catch(const std::exception& e){
            return Result<std::vector<std::byte>>::failure(ErrorCode::Internal,std::string("Migration callback threw: ")+e.what(),std::string(id));
        }catch(...){
            return Result<std::vector<std::byte>>::failure(ErrorCode::Internal,"Migration callback threw a non-standard exception",std::string(id));
        }
    }
    return Result<std::vector<std::byte>>::success(std::move(current));
}
std::vector<std::byte> VersionedArchive::encode(const VersionedPayload& p){
    BinaryWriter w;w.write<std::uint32_t>(0x454E474E);w.write_string(p.schema);w.write<std::uint32_t>(p.version);
    w.write<std::uint64_t>(p.payload.size());auto out=w.bytes();out.insert(out.end(),p.payload.begin(),p.payload.end());return out;
}
Result<VersionedPayload> VersionedArchive::decode(std::span<const std::byte> bytes,const SchemaRegistry& registry,std::size_t max){
    if(bytes.size()>max && bytes.size()-max>2048u)return Result<VersionedPayload>::failure(ErrorCode::CorruptData,"Versioned archive exceeds configured envelope limit");
    BinaryReader r(bytes);auto magic=r.read<std::uint32_t>();
    if(!magic||magic.value()!=0x454E474E)return Result<VersionedPayload>::failure(ErrorCode::CorruptData,"Invalid archive signature");
    auto schema=r.read_string(1024);if(!schema)return Result<VersionedPayload>::failure(schema.error());
    auto version=r.read<std::uint32_t>();if(!version)return Result<VersionedPayload>::failure(version.error());
    auto size=r.read<std::uint64_t>();if(!size||size.value()>max||size.value()!=r.remaining())
        return Result<VersionedPayload>::failure(ErrorCode::CorruptData,"Invalid payload length");
    const auto offset=bytes.size()-r.remaining();
    std::vector<std::byte> payload(bytes.begin()+static_cast<std::ptrdiff_t>(offset),bytes.end());
    auto latest=registry.latest_version(schema.value());
    if(latest==0)return Result<VersionedPayload>::failure(ErrorCode::NotFound,"Unknown schema",schema.value());
    auto migrated=registry.migrate(schema.value(),version.value(),latest,payload,max);
    if(!migrated)return Result<VersionedPayload>::failure(migrated.error());
    return Result<VersionedPayload>::success({schema.value(),latest,std::move(migrated.value())});
}
}
