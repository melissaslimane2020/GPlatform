#include "GPlatform/Modeling/Geometry/MeshSerializer.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>
#include <new>
#include <system_error>
#include <utility>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace GPlatform::Modeling
{
namespace
{
constexpr std::array<std::uint8_t,8> MagicV1{'G','P','M','E','S','H','1',0};
constexpr std::array<std::uint8_t,8> MagicV2{'G','P','M','E','S','H','2',0};
constexpr std::uint32_t MaxElements=10'000'000, MaxFaceVertices=65'536, MaxNameBytes=4'096;
constexpr std::uint64_t MaxFileBytes=512ull*1024*1024, MaxDecodedBytes=512ull*1024*1024;
static_assert(sizeof(float)==4 && std::numeric_limits<float>::is_iec559,
    "GPMESH v2 requires IEEE-754 binary32 floats");

void SetError(std::string* error,const char* message){if(error)*error=message;}
bool AddWithinLimit(std::uint64_t& total,std::uint64_t amount,std::uint64_t limit) noexcept
{
    if(amount>limit||total>limit-amount)return false;
    total+=amount;return true;
}
void AppendU32(std::vector<std::uint8_t>& out,std::uint32_t value)
{
    for(unsigned shift=0;shift<32;shift+=8)out.push_back(static_cast<std::uint8_t>(value>>shift));
}
void AppendU64(std::vector<std::uint8_t>& out,std::uint64_t value)
{
    for(unsigned shift=0;shift<64;shift+=8)out.push_back(static_cast<std::uint8_t>(value>>shift));
}
void AppendFloat(std::vector<std::uint8_t>& out,float value){AppendU32(out,std::bit_cast<std::uint32_t>(value));}
std::uint32_t Crc32(const std::uint8_t* data,std::size_t size) noexcept
{
    std::uint32_t crc=0xffffffffu;
    for(std::size_t i=0;i<size;++i)
    {
        crc^=data[i];
        for(unsigned bit=0;bit<8;++bit)crc=(crc>>1)^(0xedb88320u&(0u-(crc&1u)));
    }
    return ~crc;
}

class Reader final
{
public:
    Reader(const std::vector<std::uint8_t>& bytes,std::size_t limit) noexcept
        :bytes_(bytes),limit_(std::min(limit,bytes.size())){}
    void SetPosition(std::size_t position) noexcept{position_=position;}
    std::size_t Remaining() const noexcept{return position_<=limit_?limit_-position_:0;}
    bool ReadBytes(void* destination,std::size_t count) noexcept
    {
        if(count>Remaining())return false;
        if(count)std::memcpy(destination,bytes_.data()+position_,count);
        position_+=count;return true;
    }
    bool ReadU32LE(std::uint32_t& value) noexcept
    {
        std::array<std::uint8_t,4> b{};
        if(!ReadBytes(b.data(),b.size()))return false;
        value=static_cast<std::uint32_t>(b[0])|(static_cast<std::uint32_t>(b[1])<<8)|
            (static_cast<std::uint32_t>(b[2])<<16)|(static_cast<std::uint32_t>(b[3])<<24);
        return true;
    }
    bool ReadU64LE(std::uint64_t& value) noexcept
    {
        std::array<std::uint8_t,8> b{};
        if(!ReadBytes(b.data(),b.size()))return false;
        value=0;for(unsigned i=0;i<8;++i)value|=static_cast<std::uint64_t>(b[i])<<(i*8);
        return true;
    }
    bool ReadNativeU32(std::uint32_t& value) noexcept{return ReadBytes(&value,sizeof(value));}
    bool ReadFloat(bool littleEndian,float& value) noexcept
    {
        if(!littleEndian)return ReadBytes(&value,sizeof(value));
        std::uint32_t bits=0;if(!ReadU32LE(bits))return false;
        value=std::bit_cast<float>(bits);return true;
    }
private:
    const std::vector<std::uint8_t>& bytes_;
    std::size_t limit_,position_=0;
};

bool EstimateBudget(std::uint64_t vertices,std::uint64_t faces,
    std::uint64_t polygonIndices,std::uint64_t triangleIndices) noexcept
{
    std::uint64_t total=0;
    return AddWithinLimit(total,vertices*(sizeof(MeshVertex)+sizeof(Vec3)),MaxDecodedBytes)&&
        AddWithinLimit(total,faces*sizeof(MeshFace),MaxDecodedBytes)&&
        AddWithinLimit(total,polygonIndices*sizeof(std::uint32_t),MaxDecodedBytes)&&
        AddWithinLimit(total,polygonIndices*(sizeof(MeshEdge)+sizeof(std::uint64_t)+32u),MaxDecodedBytes)&&
        AddWithinLimit(total,triangleIndices*sizeof(std::uint32_t),MaxDecodedBytes);
}

bool ReadPayload(Reader& reader,bool littleEndian,Mesh& mesh)
{
    std::uint32_t nameSize=0,vertexCount=0,faceCount=0;
    const auto readU32=[&](std::uint32_t& value)
    {return littleEndian?reader.ReadU32LE(value):reader.ReadNativeU32(value);};
    if(!readU32(nameSize)||nameSize>MaxNameBytes||nameSize>reader.Remaining())return false;
    mesh.name.resize(nameSize);
    if(!reader.ReadBytes(mesh.name.data(),nameSize)||!readU32(vertexCount)||!readU32(faceCount)||
        vertexCount>MaxElements||faceCount>MaxElements)return false;
    const std::uint64_t vertexBytes=static_cast<std::uint64_t>(vertexCount)*24ull;
    const std::uint64_t faceHeaders=static_cast<std::uint64_t>(faceCount)*4ull;
    if(vertexBytes>reader.Remaining()||faceHeaders>reader.Remaining()-vertexBytes||
        !EstimateBudget(vertexCount,faceCount,0,0))return false;

    mesh.vertices.resize(vertexCount);
    std::vector<Vec3> savedNormals;
    savedNormals.reserve(vertexCount);
    for(auto& vertex:mesh.vertices)
    {
        if(!reader.ReadFloat(littleEndian,vertex.position.x)||!reader.ReadFloat(littleEndian,vertex.position.y)||
            !reader.ReadFloat(littleEndian,vertex.position.z)||!reader.ReadFloat(littleEndian,vertex.normal.x)||
            !reader.ReadFloat(littleEndian,vertex.normal.y)||!reader.ReadFloat(littleEndian,vertex.normal.z))return false;
        savedNormals.push_back(vertex.normal);
    }

    mesh.faces.reserve(faceCount);
    std::uint64_t polygonIndices=0,triangleIndices=0;
    for(std::uint32_t i=0;i<faceCount;++i)
    {
        std::uint32_t count=0;
        if(!readU32(count)||count<3||count>MaxFaceVertices||
            static_cast<std::uint64_t>(count)*4ull>reader.Remaining())return false;
        if(!AddWithinLimit(polygonIndices,count,MaxElements)||
            !AddWithinLimit(triangleIndices,static_cast<std::uint64_t>(count-2)*3ull,
                static_cast<std::uint64_t>(MaxElements)*3ull)||
            !EstimateBudget(vertexCount,faceCount,polygonIndices,triangleIndices))return false;
        MeshFace face;face.vertices.resize(count);
        for(auto& index:face.vertices)if(!readU32(index)||index>=vertexCount)return false;
        mesh.faces.push_back(std::move(face));
    }
    if(reader.Remaining()!=0)return false;
    mesh.RebuildTopology();
    // RebuildTopology recalculates normals; restore the exact persisted vertex normals.
    for(std::size_t i=0;i<savedNormals.size();++i)mesh.vertices[i].normal=savedNormals[i];
    return mesh.Validate();
}

bool WriteAtomically(const std::filesystem::path& path,const std::vector<std::uint8_t>& bytes,
    std::string* error)
{
    static std::atomic<std::uint64_t> sequence{0};
    const auto stamp=static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
    auto temporary=path;
    temporary+=std::string(".tmp.")+std::to_string(stamp)+"."+
        std::to_string(sequence.fetch_add(1,std::memory_order_relaxed));
    {
        std::ofstream out(temporary,std::ios::binary|std::ios::trunc);
        if(!out){SetError(error,"Could not create temporary mesh file");return false;}
        out.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
        out.flush();
        if(!out.good())
        {
            out.close();std::error_code ignored;std::filesystem::remove(temporary,ignored);
            SetError(error,"Failed writing or flushing temporary mesh file");return false;
        }
        out.close();
        if(out.fail())
        {
            std::error_code ignored;std::filesystem::remove(temporary,ignored);
            SetError(error,"Failed closing temporary mesh file");return false;
        }
    }
#ifdef _WIN32
    if(!MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
    {
        std::error_code ignored;std::filesystem::remove(temporary,ignored);
        SetError(error,"Could not atomically replace destination mesh file");return false;
    }
#else
    std::error_code ec;std::filesystem::rename(temporary,path,ec);
    if(ec)
    {
        std::error_code ignored;std::filesystem::remove(temporary,ignored);
        SetError(error,"Could not atomically replace destination mesh file");return false;
    }
#endif
    return true;
}
}

bool MeshSerializer::Save(const Mesh& mesh,const std::filesystem::path& path,std::string* error)
{
    if(path.empty()){SetError(error,"Mesh destination path is empty");return false;}
    try
    {
        if(mesh.name.size()>MaxNameBytes||mesh.vertices.size()>MaxElements||mesh.faces.size()>MaxElements)
        {SetError(error,"Mesh exceeds GPMESH format limits");return false;}
        std::uint64_t polygonIndices=0,triangleIndices=0;
        for(const auto& face:mesh.faces)
            if(face.vertices.size()<3||face.vertices.size()>MaxFaceVertices||
                !AddWithinLimit(polygonIndices,face.vertices.size(),MaxElements)||
                !AddWithinLimit(triangleIndices,(face.vertices.size()-2)*3ull,
                    static_cast<std::uint64_t>(MaxElements)*3ull))
            {SetError(error,"Mesh face data exceeds GPMESH format limits");return false;}
        if(!EstimateBudget(mesh.vertices.size(),mesh.faces.size(),polygonIndices,triangleIndices))
        {SetError(error,"Mesh exceeds the decoded memory budget");return false;}
        // Bound the validation work before Mesh::Validate allocates its topology-checking sets and maps.
        if(!mesh.Validate()){SetError(error,"Mesh geometry or topology is invalid");return false;}

        const std::uint64_t payloadSize=12ull+mesh.name.size()+
            static_cast<std::uint64_t>(mesh.vertices.size())*24ull+
            static_cast<std::uint64_t>(mesh.faces.size())*4ull+polygonIndices*4ull;
        if(payloadSize+24ull>MaxFileBytes)
        {SetError(error,"Serialized mesh exceeds the maximum file size");return false;}
        std::vector<std::uint8_t> payload;payload.reserve(static_cast<std::size_t>(payloadSize));
        AppendU32(payload,static_cast<std::uint32_t>(mesh.name.size()));
        payload.insert(payload.end(),mesh.name.begin(),mesh.name.end());
        AppendU32(payload,static_cast<std::uint32_t>(mesh.vertices.size()));
        AppendU32(payload,static_cast<std::uint32_t>(mesh.faces.size()));
        for(const auto& v:mesh.vertices)
        {
            AppendFloat(payload,v.position.x);AppendFloat(payload,v.position.y);AppendFloat(payload,v.position.z);
            AppendFloat(payload,v.normal.x);AppendFloat(payload,v.normal.y);AppendFloat(payload,v.normal.z);
        }
        for(const auto& face:mesh.faces)
        {
            AppendU32(payload,static_cast<std::uint32_t>(face.vertices.size()));
            for(auto index:face.vertices)AppendU32(payload,index);
        }
        std::vector<std::uint8_t> file;file.reserve(payload.size()+24);
        file.insert(file.end(),MagicV2.begin(),MagicV2.end());
        AppendU32(file,2);AppendU64(file,payload.size());
        file.insert(file.end(),payload.begin(),payload.end());AppendU32(file,Crc32(payload.data(),payload.size()));
        if(!WriteAtomically(path,file,error))return false;
        if(error) error->clear();
        return true;
    }
    catch(const std::bad_alloc&){SetError(error,"Insufficient memory while serializing mesh");return false;}
    catch(const std::filesystem::filesystem_error&){SetError(error,"Filesystem error while saving mesh");return false;}
}

bool MeshSerializer::Load(Mesh& mesh,const std::filesystem::path& path,std::string* error)
{
    try
    {
        std::ifstream input(path,std::ios::binary|std::ios::ate);
        if(!input){SetError(error,"Could not open mesh file");return false;}
        const auto end=input.tellg();
        if(end<0||static_cast<std::uint64_t>(end)>MaxFileBytes)
        {SetError(error,"Mesh file is unreadable or exceeds the file size limit");return false;}
        const auto size=static_cast<std::size_t>(end);
        if(size<12){SetError(error,"Mesh file is truncated");return false;}
        std::vector<std::uint8_t> bytes(size);
        input.seekg(0);input.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(size));
        if(!input||static_cast<std::size_t>(input.gcount())!=size)
        {SetError(error,"Could not read complete mesh file");return false;}
        const bool v1=std::equal(MagicV1.begin(),MagicV1.end(),bytes.begin());
        const bool v2=std::equal(MagicV2.begin(),MagicV2.end(),bytes.begin());
        if(!v1&&!v2){SetError(error,"Invalid or unsupported GPlatform mesh signature");return false;}

        Mesh loaded;
        if(v2)
        {
            if(size<24){SetError(error,"GPMESH v2 header or checksum is truncated");return false;}
            Reader header(bytes,size-4);header.SetPosition(8);
            std::uint32_t version=0;std::uint64_t payloadSize=0;
            if(!header.ReadU32LE(version)||version!=2||!header.ReadU64LE(payloadSize)||
                payloadSize!=static_cast<std::uint64_t>(size-24))
            {SetError(error,"Invalid, unsupported, or inconsistent GPMESH v2 header");return false;}
            Reader checksum(bytes,size);checksum.SetPosition(size-4);
            std::uint32_t stored=0;
            if(!checksum.ReadU32LE(stored)||stored!=Crc32(bytes.data()+20,static_cast<std::size_t>(payloadSize)))
            {SetError(error,"GPMESH v2 checksum mismatch");return false;}
            Reader payload(bytes,size-4);payload.SetPosition(20);
            if(!ReadPayload(payload,true,loaded))
            {SetError(error,"GPMESH v2 payload is malformed or violates mesh invariants");return false;}
        }
        else
        {
            Reader legacy(bytes,size);legacy.SetPosition(8);
            std::uint32_t version=0;
            if(!legacy.ReadNativeU32(version)||version!=1)
            {SetError(error,"Unsupported legacy GPMESH version");return false;}
            if constexpr(std::endian::native!=std::endian::little)
            {SetError(error,"Legacy GPMESH v1 is host-endian and cannot be migrated on this byte order");return false;}
            if(!ReadPayload(legacy,false,loaded))
            {SetError(error,"Legacy GPMESH v1 payload is malformed or violates mesh invariants");return false;}
        }
        mesh=std::move(loaded);if(error)error->clear();return true;
    }
    catch(const std::bad_alloc&){SetError(error,"Insufficient memory while loading mesh");return false;}
    catch(const std::filesystem::filesystem_error&){SetError(error,"Filesystem error while loading mesh");return false;}
}

} // namespace GPlatform::Modeling
