#include "GPlatform/Modeling/Geometry/MeshSerializer.hpp"
#include <array>
#include <cstdint>
#include <fstream>
#include <limits>

namespace GPlatform::Modeling
{
    namespace
    {
        constexpr std::array<char,8> Magic{'G','P','M','E','S','H','1','\0'};
        constexpr std::uint32_t Version=1, MaxElements=10'000'000;
        template<class T> bool Write(std::ostream& s,const T& v){s.write(reinterpret_cast<const char*>(&v),sizeof(T));return s.good();}
        template<class T> bool Read(std::istream& s,T& v){s.read(reinterpret_cast<char*>(&v),sizeof(T));return s.good();}
        void SetError(std::string* e,const char* value){if(e)*e=value;}
    }
    bool MeshSerializer::Save(const Mesh& mesh,const std::filesystem::path& path,std::string* error)
    {
        if(!mesh.Validate()){SetError(error,"Mesh topology is invalid");return false;}
        if(mesh.name.size()>4096 || mesh.vertices.size()>MaxElements || mesh.faces.size()>MaxElements)
        {SetError(error,"Mesh exceeds format limits");return false;}
        std::ofstream out(path,std::ios::binary|std::ios::trunc);
        if(!out){SetError(error,"Could not open mesh file for writing");return false;}
        out.write(Magic.data(),Magic.size());
        const auto version=Version, nameSize=static_cast<std::uint32_t>(mesh.name.size());
        const auto vertexCount=static_cast<std::uint32_t>(mesh.vertices.size());
        const auto faceCount=static_cast<std::uint32_t>(mesh.faces.size());
        if(!Write(out,version)||!Write(out,nameSize)){SetError(error,"Failed writing mesh header");return false;}
        out.write(mesh.name.data(),nameSize);
        if(!Write(out,vertexCount)||!Write(out,faceCount))return false;
        for(const auto& v:mesh.vertices)
            for(float f:{v.position.x,v.position.y,v.position.z,v.normal.x,v.normal.y,v.normal.z})
                if(!Write(out,f))return false;
        for(const auto& face:mesh.faces)
        {
            const auto count=static_cast<std::uint32_t>(face.vertices.size());
            if(count>65536 || !Write(out,count))return false;
            for(auto index:face.vertices)if(!Write(out,index))return false;
        }
        if(error)error->clear(); return out.good();
    }
    bool MeshSerializer::Load(Mesh& mesh,const std::filesystem::path& path,std::string* error)
    {
        std::ifstream in(path,std::ios::binary);
        if(!in){SetError(error,"Could not open mesh file");return false;}
        std::array<char,8> magic{};in.read(magic.data(),magic.size());
        std::uint32_t version=0,nameSize=0,vertexCount=0,faceCount=0;
        if(!in.good()||magic!=Magic||!Read(in,version)||version!=Version||!Read(in,nameSize)||nameSize>4096)
        {SetError(error,"Invalid or unsupported GPlatform mesh header");return false;}
        Mesh loaded;loaded.name.resize(nameSize);in.read(loaded.name.data(),nameSize);
        if(!Read(in,vertexCount)||!Read(in,faceCount)||vertexCount>MaxElements||faceCount>MaxElements)
        {SetError(error,"Invalid mesh element counts");return false;}
        loaded.vertices.resize(vertexCount);
        for(auto& v:loaded.vertices)
            if(!Read(in,v.position.x)||!Read(in,v.position.y)||!Read(in,v.position.z)||
               !Read(in,v.normal.x)||!Read(in,v.normal.y)||!Read(in,v.normal.z))
            {SetError(error,"Truncated vertex data");return false;}
        loaded.faces.reserve(faceCount);
        for(std::uint32_t i=0;i<faceCount;++i)
        {
            std::uint32_t count=0;if(!Read(in,count)||count<3||count>65536)
            {SetError(error,"Invalid face size");return false;}
            MeshFace face;face.vertices.resize(count);
            for(auto& index:face.vertices)if(!Read(in,index)){SetError(error,"Truncated face data");return false;}
            for(const auto index:face.vertices)
                if(index>=loaded.vertices.size()){SetError(error,"Face references an invalid vertex");return false;}
            loaded.faces.push_back(std::move(face));
        }
        loaded.RebuildTopology();
        if(!loaded.Validate()){SetError(error,"Loaded mesh topology is invalid");return false;}
        mesh=std::move(loaded);if(error)error->clear();return true;
    }
}
