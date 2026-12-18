#include "GPlatform/Modeling/Geometry/Mesh.hpp"
#include "GPlatform/Modeling/Geometry/MeshSerializer.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

namespace
{
using namespace GPlatform::Modeling;
void Require(bool value){if(!value)std::abort();}
void AppendNative(std::vector<std::uint8_t>& b,const void* p,std::size_t n)
{const auto* first=static_cast<const std::uint8_t*>(p);b.insert(b.end(),first,first+n);}
void AppendNativeU32(std::vector<std::uint8_t>& b,std::uint32_t v){AppendNative(b,&v,4);}
void AppendFloatNative(std::vector<std::uint8_t>& b,float v){AppendNative(b,&v,4);}
std::uint32_t Crc32(const std::uint8_t* data,std::size_t size)
{
    std::uint32_t crc=0xffffffffu;
    for(std::size_t i=0;i<size;++i){crc^=data[i];for(unsigned bit=0;bit<8;++bit)crc=(crc>>1)^(0xedb88320u&(0u-(crc&1u)));}
    return ~crc;
}
std::uint32_t ReadU32(const std::vector<std::uint8_t>& b,std::size_t p)
{
    Require(p+4<=b.size());
    return static_cast<std::uint32_t>(b[p])|(static_cast<std::uint32_t>(b[p+1])<<8)|
        (static_cast<std::uint32_t>(b[p+2])<<16)|(static_cast<std::uint32_t>(b[p+3])<<24);
}
void WriteU32(std::vector<std::uint8_t>& b,std::size_t p,std::uint32_t v)
{
    Require(p+4<=b.size());for(unsigned s=0;s<32;s+=8)b[p+s/8]=static_cast<std::uint8_t>(v>>s);
}
void WriteU64(std::vector<std::uint8_t>& b,std::size_t p,std::uint64_t v)
{
    Require(p+8<=b.size());for(unsigned s=0;s<64;s+=8)b[p+s/8]=static_cast<std::uint8_t>(v>>s);
}
void RefreshChecksum(std::vector<std::uint8_t>& b)
{
    Require(b.size()>=24);const auto payload=b.size()-24;WriteU64(b,12,payload);
    WriteU32(b,b.size()-4,Crc32(b.data()+20,payload));
}
void WriteFile(const std::filesystem::path& p,const std::vector<std::uint8_t>& b)
{
    std::ofstream out(p,std::ios::binary|std::ios::trunc);Require(static_cast<bool>(out));
    out.write(reinterpret_cast<const char*>(b.data()),static_cast<std::streamsize>(b.size()));out.close();Require(static_cast<bool>(out));
}
std::vector<std::uint8_t> ReadFile(const std::filesystem::path& p)
{
    std::ifstream in(p,std::ios::binary|std::ios::ate);Require(static_cast<bool>(in));
    const auto end=in.tellg();Require(end>=0);std::vector<std::uint8_t> b(static_cast<std::size_t>(end));
    in.seekg(0);in.read(reinterpret_cast<char*>(b.data()),static_cast<std::streamsize>(b.size()));Require(static_cast<bool>(in));return b;
}
std::vector<std::uint8_t> BuildV1(const Mesh& mesh)
{
    std::vector<std::uint8_t> b{'G','P','M','E','S','H','1',0};
    AppendNativeU32(b,1);AppendNativeU32(b,static_cast<std::uint32_t>(mesh.name.size()));
    b.insert(b.end(),mesh.name.begin(),mesh.name.end());
    AppendNativeU32(b,static_cast<std::uint32_t>(mesh.vertices.size()));
    AppendNativeU32(b,static_cast<std::uint32_t>(mesh.faces.size()));
    for(const auto& v:mesh.vertices)
    {
        AppendFloatNative(b,v.position.x);AppendFloatNative(b,v.position.y);AppendFloatNative(b,v.position.z);
        AppendFloatNative(b,v.normal.x);AppendFloatNative(b,v.normal.y);AppendFloatNative(b,v.normal.z);
    }
    for(const auto& f:mesh.faces){AppendNativeU32(b,static_cast<std::uint32_t>(f.vertices.size()));for(auto i:f.vertices)AppendNativeU32(b,i);}
    return b;
}
void RequireFailurePreserves(const std::filesystem::path& path)
{
    Mesh target=PrimitiveFactory::Cube(3.0f);target.name="unchanged target";
    const auto name=target.name;const auto vertices=target.vertices;const auto faces=target.faces;
    std::string error;Require(!MeshSerializer::Load(target,path,&error));Require(!error.empty());
    Require(target.name==name&&target.vertices.size()==vertices.size()&&target.faces.size()==faces.size());
    for(std::size_t i=0;i<vertices.size();++i)
    {
        Require(target.vertices[i].position.x==vertices[i].position.x);
        Require(target.vertices[i].position.y==vertices[i].position.y);
        Require(target.vertices[i].position.z==vertices[i].position.z);
    }
    Require(target.Validate());
}
}

int main()
{
    using namespace GPlatform::Modeling;
    const auto token=std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const auto dir=std::filesystem::temp_directory_path()/("gplatform-mesh-serialization-"+token);
    std::filesystem::create_directories(dir);
    const auto meshPath=dir/"mesh.gpmesh",badPath=dir/"bad.gpmesh",legacyPath=dir/"legacy.gpmesh",migratedPath=dir/"migrated.gpmesh";
    std::string error;
    Mesh source=PrimitiveFactory::Cube(2.0f);source.name="System 41 compatibility and corruption";
    source.vertices.front().normal={0.25f,0.5f,0.75f};
    Require(source.Validate());Require(MeshSerializer::Save(source,meshPath,&error));Require(error.empty());

    const auto bytes=ReadFile(meshPath);
    const std::array<std::uint8_t,8> magic{'G','P','M','E','S','H','2',0};
    Require(bytes.size()>=24&&std::equal(magic.begin(),magic.end(),bytes.begin())&&ReadU32(bytes,8)==2);
    Mesh restored;Require(MeshSerializer::Load(restored,meshPath,&error));
    Require(restored.name==source.name&&restored.vertices.size()==source.vertices.size());
    Require(restored.faces.size()==source.faces.size()&&restored.edges.size()==source.edges.size());
    Require(restored.indices.size()==source.indices.size()&&restored.Validate());
    for(std::size_t i=0;i<source.vertices.size();++i)
    {
        Require(restored.vertices[i].position.x==source.vertices[i].position.x);
        Require(restored.vertices[i].position.y==source.vertices[i].position.y);
        Require(restored.vertices[i].position.z==source.vertices[i].position.z);
        Require(restored.vertices[i].normal.x==source.vertices[i].normal.x);
        Require(restored.vertices[i].normal.y==source.vertices[i].normal.y);
        Require(restored.vertices[i].normal.z==source.vertices[i].normal.z);
    }

    if constexpr(std::endian::native==std::endian::little)
    {
        const auto old=BuildV1(source);WriteFile(legacyPath,old);
        Mesh migrated;Require(MeshSerializer::Load(migrated,legacyPath,&error));
        Require(migrated.name==source.name&&migrated.vertices.size()==source.vertices.size()&&migrated.Validate());
        Require(MeshSerializer::Save(migrated,migratedPath,&error));
        const auto newBytes=ReadFile(migratedPath);
        Require(std::equal(magic.begin(),magic.end(),newBytes.begin()));
        Mesh reload;Require(MeshSerializer::Load(reload,migratedPath,&error));
        Require(reload.name==source.name&&reload.faces.size()==source.faces.size()&&reload.Validate());
        Require(ReadFile(legacyPath)==old); // Load/Save migration never rewrites the legacy source.
        auto truncated=old;truncated.resize(10);WriteFile(badPath,truncated);RequireFailurePreserves(badPath);
    }

    auto version=bytes;WriteU32(version,8,99);WriteFile(badPath,version);RequireFailurePreserves(badPath);
    auto checksum=bytes;checksum[20]^=0x40u;WriteFile(badPath,checksum);RequireFailurePreserves(badPath);

    auto hostile=bytes;
    const auto nameSize=ReadU32(hostile,20);
    const auto vertexOffset=static_cast<std::size_t>(24+nameSize);
    WriteU32(hostile,vertexOffset,std::numeric_limits<std::uint32_t>::max());
    RefreshChecksum(hostile);WriteFile(badPath,hostile);RequireFailurePreserves(badPath);

    // Non-finite geometry is rejected even when the attacker recomputes the checksum.
    auto nonFinite=bytes;
    const auto vertexDataOffset=vertexOffset+8;
    WriteU32(nonFinite,vertexDataOffset,0x7fc00000u); // quiet NaN, IEEE-754 binary32
    RefreshChecksum(nonFinite);WriteFile(badPath,nonFinite);RequireFailurePreserves(badPath);

    auto badIndex=bytes;
    const auto vertexCount=ReadU32(badIndex,vertexOffset);
    const auto facesOffset=vertexOffset+4;
    const auto faceCount=ReadU32(badIndex,facesOffset);Require(vertexCount&&faceCount);
    const auto firstFaceCount=facesOffset+4+static_cast<std::size_t>(vertexCount)*24;
    WriteU32(badIndex,firstFaceCount+4,std::numeric_limits<std::uint32_t>::max());
    RefreshChecksum(badIndex);WriteFile(badPath,badIndex);RequireFailurePreserves(badPath);

    const std::array<std::size_t,8> cuts{0,1,7,8,11,19,20,bytes.size()-1};
    for(const auto cut:cuts){auto truncated=bytes;truncated.resize(cut);WriteFile(badPath,truncated);RequireFailurePreserves(badPath);}

    auto trailing=bytes;trailing.insert(trailing.end()-4,0xa5u);RefreshChecksum(trailing);
    WriteFile(badPath,trailing);RequireFailurePreserves(badPath);

    auto invalid=source;invalid.vertices.front().position.x=std::numeric_limits<float>::quiet_NaN();
    const auto before=ReadFile(meshPath);
    Require(!MeshSerializer::Save(invalid,meshPath,&error)&&!error.empty());
    Require(ReadFile(meshPath)==before);

    std::error_code ignored;std::filesystem::remove_all(dir,ignored);
    return 0;
}
