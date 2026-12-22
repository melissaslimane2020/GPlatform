#include "GPlatform/Renderer/GLESSceneRenderer.hpp"
#include <GLES3/gl3.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <mutex>
#include <new>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace GPlatform::Renderer
{
namespace
{
constexpr std::size_t kMaxUploadBytes = 256u * 1024u * 1024u;
constexpr std::uint32_t kMaxTextureDimension = 16384u;
constexpr char kVs[] = R"GLSL(#version 300 es
precision highp float;
layout(location=0) in vec3 aPosition;
layout(location=1) in vec3 aNormal;
layout(location=2) in vec2 aTexCoord;
uniform mat4 uModel;
uniform mat4 uMvp;
out vec3 vNormal;
out vec2 vUv;
void main() {
    gl_Position = uMvp * vec4(aPosition, 1.0);
    vNormal = mat3(transpose(inverse(uModel))) * aNormal;
    vUv = aTexCoord;
})GLSL";
constexpr char kFs[] = R"GLSL(#version 300 es
precision highp float;
in vec3 vNormal;
in vec2 vUv;
uniform vec4 uColor;
uniform sampler2D uTexture;
uniform int uHasTexture;
out vec4 outColor;
void main() {
    vec4 texel = uHasTexture != 0 ? texture(uTexture, vUv) : vec4(1.0);
    float diffuse = max(dot(normalize(vNormal), normalize(vec3(-0.45,0.80,-0.35))), 0.0);
    outColor = vec4((uColor * texel).rgb * (0.22 + 0.78 * diffuse),
                    (uColor * texel).a);
})GLSL";

bool Finite(const std::array<float,16>& m) noexcept {
    return std::all_of(m.begin(),m.end(),[](float v){return std::isfinite(v);});
}
void Multiply(const float* a,const float* b,float* out) noexcept {
    float r[16]{};
    for(int c=0;c<4;++c) for(int row=0;row<4;++row)
        for(int k=0;k<4;++k) r[c*4+row]+=a[k*4+row]*b[c*4+k];
    std::memcpy(out,r,sizeof(r));
}
void ToColumnMajor(const std::array<float,16>& source,float* destination) noexcept {
    for(int row=0;row<4;++row)
        for(int column=0;column<4;++column)
            destination[column*4+row]=source[row*4+column];
}
GLuint Compile(GLenum type,const char* source) noexcept {
    GLuint s=glCreateShader(type); if(!s) return 0;
    glShaderSource(s,1,&source,nullptr); glCompileShader(s);
    GLint ok=GL_FALSE; glGetShaderiv(s,GL_COMPILE_STATUS,&ok);
    if(ok==GL_TRUE) return s; glDeleteShader(s); return 0;
}
bool TextureSize(std::uint32_t w,std::uint32_t h,std::size_t& bytes) noexcept {
    if(!w||!h||w>kMaxTextureDimension||h>kMaxTextureDimension) return false;
    const std::size_t sw=w,sh=h;
    if(sw>std::numeric_limits<std::size_t>::max()/sh) return false;
    const auto pixels=sw*sh;
    if(pixels>std::numeric_limits<std::size_t>::max()/4u) return false;
    bytes=pixels*4u; return bytes<=kMaxUploadBytes;
}
}

struct GLESSceneRenderer::Impl final
{
    struct MeshCpu { std::vector<GLESVertex> vertices; std::vector<std::uint32_t> indices; std::vector<GLESSubmeshRange> ranges; };
    struct TextureCpu { std::uint32_t width=0,height=0; std::vector<std::uint8_t> rgba8; };
    struct MaterialCpu { std::array<float,4> color{1,1,1,1}; std::string textureGuid; bool transparent=false; };
    struct MeshGpu { GLuint vbo=0,ibo=0; GLsizei indexCount=0; std::vector<GLESSubmeshRange> ranges; };
    struct MaterialGpu {
        std::array<float,4> color{1,1,1,1};
        std::string textureGuid;
        bool transparent=false;
    };
    mutable std::mutex mutex;
    bool initialized=false;
    GLuint program=0;
    GLuint vao=0;
    GLint modelLoc=-1,mvpLoc=-1,colorLoc=-1,textureLoc=-1,hasTextureLoc=-1;
    std::unordered_map<std::string,MeshGpu> meshes;
    std::unordered_map<std::string,GLuint> textures;
    std::unordered_map<std::string,MaterialGpu> materials;
    std::unordered_map<std::string,MeshCpu> meshAssets;
    std::unordered_map<std::string,TextureCpu> textureAssets;
    std::unordered_map<std::string,MaterialCpu> materialAssets;
    std::string error;

    void Fail(const char* s) noexcept { try { error=s; } catch(...) {} }
    void DeleteMesh(MeshGpu& m) noexcept {
        if(m.vbo) glDeleteBuffers(1,&m.vbo);
        if(m.ibo) glDeleteBuffers(1,&m.ibo);
        m={};
    }
    void DeleteTexture(GLuint& t) noexcept { if(t) glDeleteTextures(1,&t); t=0; }

    bool UploadTexture(const TextureCpu& src,GLuint& out) noexcept {
        out=0; std::size_t bytes=0;
        if(!TextureSize(src.width,src.height,bytes)||src.rgba8.size()!=bytes) {
            Fail("Texture dimensions or RGBA8 payload are invalid."); return false;
        }
        GLint oldActive=GL_TEXTURE0,oldBinding=0,oldAlignment=4;
        glGetIntegerv(GL_ACTIVE_TEXTURE,&oldActive);
        glActiveTexture(GL_TEXTURE0);
        glGetIntegerv(GL_TEXTURE_BINDING_2D,&oldBinding);
        glGetIntegerv(GL_UNPACK_ALIGNMENT,&oldAlignment);
        GLuint t=0; glGenTextures(1,&t);
        if(!t) { glActiveTexture(static_cast<GLenum>(oldActive)); Fail("Could not allocate GLES texture."); return false; }
        glBindTexture(GL_TEXTURE_2D,t); glPixelStorei(GL_UNPACK_ALIGNMENT,1);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,static_cast<GLsizei>(src.width),
            static_cast<GLsizei>(src.height),0,GL_RGBA,GL_UNSIGNED_BYTE,src.rgba8.data());
        glGenerateMipmap(GL_TEXTURE_2D);
        GLenum e=glGetError();
        glPixelStorei(GL_UNPACK_ALIGNMENT,oldAlignment);
        glBindTexture(GL_TEXTURE_2D,static_cast<GLuint>(oldBinding));
        glActiveTexture(static_cast<GLenum>(oldActive));
        if(e!=GL_NO_ERROR) { glDeleteTextures(1,&t); Fail("GLES texture upload failed."); return false; }
        out=t; return true;
    }
    bool UploadMesh(const MeshCpu& src,MeshGpu& out) noexcept {
        out={};
        if(src.vertices.empty()||src.indices.empty()||
           src.vertices.size()>kMaxUploadBytes/sizeof(GLESVertex)||
           src.indices.size()>kMaxUploadBytes/sizeof(std::uint32_t)||
           src.indices.size()>static_cast<std::size_t>(std::numeric_limits<GLsizei>::max())) {
            Fail("Mesh is empty or exceeds GLES upload limits."); return false;
        }
        for(auto i:src.indices) if(i>=src.vertices.size()) {
            Fail("Mesh index is outside its vertex array."); return false;
        }
        for(const auto& v:src.vertices) {
            for(float x:v.position) if(!std::isfinite(x)) return false;
            for(float x:v.normal) if(!std::isfinite(x)) return false;
            for(float x:v.texcoord) if(!std::isfinite(x)) return false;
        }
        for(const auto& r:src.materialRanges)
            if(!r.indexCount||r.firstIndex>src.indices.size()||
               r.indexCount>src.indices.size()-r.firstIndex) {
                Fail("Mesh material range exceeds the index array."); return false;
            }
        GLint oldVao=0,oldArray=0;
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&oldVao);
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING,&oldArray);
        glBindVertexArray(vao);
        GLuint ids[2]{}; glGenBuffers(2,ids);
        if(!ids[0]||!ids[1]) {
            if(ids[0]||ids[1]) glDeleteBuffers(2,ids);
            glBindVertexArray(static_cast<GLuint>(oldVao));
            glBindBuffer(GL_ARRAY_BUFFER,static_cast<GLuint>(oldArray));
            Fail("Could not allocate GLES mesh buffers."); return false;
        }
        glBindBuffer(GL_ARRAY_BUFFER,ids[0]);
        glBufferData(GL_ARRAY_BUFFER,static_cast<GLsizeiptr>(src.vertices.size()*sizeof(GLESVertex)),src.vertices.data(),GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,ids[1]);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,static_cast<GLsizeiptr>(src.indices.size()*sizeof(std::uint32_t)),src.indices.data(),GL_STATIC_DRAW);
        GLenum e=glGetError();
        glBindVertexArray(static_cast<GLuint>(oldVao));
        glBindBuffer(GL_ARRAY_BUFFER,static_cast<GLuint>(oldArray));
        if(e!=GL_NO_ERROR) { glDeleteBuffers(2,ids); Fail("GLES mesh buffer upload failed."); return false; }
        out.vbo=ids[0]; out.ibo=ids[1]; out.indexCount=static_cast<GLsizei>(src.indices.size());
        try { out.ranges=src.materialRanges; } catch(...) { DeleteMesh(out); return false; }
        return true;
    }
    bool BuildMaterial(const MaterialCpu& src,MaterialGpu& out) noexcept {
        if(!std::all_of(src.color.begin(),src.color.end(),
              [](float v){return std::isfinite(v)&&v>=0.0f&&v<=1.0f;})) {
            Fail("Material contains invalid color or opacity values."); return false;
        }
        out.color=src.color;
        out.textureGuid=src.textureGuid;
        out.transparent=src.transparent;
        return true;
    }
    void ReleaseGpu() noexcept {
        for(auto& x:meshes) DeleteMesh(x.second); meshes.clear();
        for(auto& x:textures) DeleteTexture(x.second); textures.clear();
        materials.clear();
        if(vao) glDeleteVertexArrays(1,&vao); vao=0;
        if(program) glDeleteProgram(program); program=0; initialized=false;
    }
};

GLESSceneRenderer::GLESSceneRenderer() noexcept : m_impl(new(std::nothrow) Impl) {}
GLESSceneRenderer::~GLESSceneRenderer() { Shutdown(); }

bool GLESSceneRenderer::Initialize() noexcept {
    if(!m_impl) return false;
    std::lock_guard lock(m_impl->mutex);
    if(glGetString(GL_VERSION)==nullptr) { m_impl->Fail("A current OpenGL ES 3 context is required."); return false; }
    if(m_impl->initialized) return true;
    GLuint vs=Compile(GL_VERTEX_SHADER,kVs),fs=Compile(GL_FRAGMENT_SHADER,kFs);
    if(!vs||!fs) {
        if(vs) glDeleteShader(vs); if(fs) glDeleteShader(fs);
        m_impl->Fail("GLES scene shader compilation failed."); return false;
    }
    GLuint p=glCreateProgram();
    if(!p) { glDeleteShader(vs); glDeleteShader(fs); return false; }
    glAttachShader(p,vs); glAttachShader(p,fs); glLinkProgram(p);
    glDeleteShader(vs); glDeleteShader(fs);
    GLint linked=GL_FALSE; glGetProgramiv(p,GL_LINK_STATUS,&linked);
    if(linked!=GL_TRUE) { glDeleteProgram(p); m_impl->Fail("GLES scene shader link failed."); return false; }
    m_impl->program=p;
    m_impl->modelLoc=glGetUniformLocation(p,"uModel");
    m_impl->mvpLoc=glGetUniformLocation(p,"uMvp");
    m_impl->colorLoc=glGetUniformLocation(p,"uColor");
    m_impl->textureLoc=glGetUniformLocation(p,"uTexture");
    m_impl->hasTextureLoc=glGetUniformLocation(p,"uHasTexture");
    if(m_impl->modelLoc<0||m_impl->mvpLoc<0||m_impl->colorLoc<0||
       m_impl->textureLoc<0||m_impl->hasTextureLoc<0) {
        m_impl->ReleaseGpu(); m_impl->Fail("GLES shader is missing a required uniform."); return false;
    }
    glGenVertexArrays(1,&m_impl->vao);
    if(!m_impl->vao) { m_impl->ReleaseGpu(); m_impl->Fail("Could not allocate GLES vertex array."); return false; }

    // Upload assets registered before a context/program became available. Keep
    // CPU assets intact if a GPU upload fails so Initialize can be retried.
    try {
        for(const auto& [id,asset]:m_impl->textureAssets) {
            GLuint t=0; if(!asset||!m_impl->UploadTexture(*asset,t)) { m_impl->ReleaseGpu(); return false; }
            m_impl->textures.emplace(id,t);
        }
        for(const auto& [id,asset]:m_impl->meshAssets) {
            Impl::MeshGpu mesh; if(!asset||!m_impl->UploadMesh(*asset,mesh)) { m_impl->ReleaseGpu(); return false; }
            m_impl->meshes.emplace(id,std::move(mesh));
        }
        m_impl->initialized=true;
        for(const auto& [id,asset]:m_impl->materialAssets) {
            Impl::MaterialGpu material;
            if(!asset||!m_impl->BuildMaterial(*asset,material)) { m_impl->ReleaseGpu(); return false; }
            m_impl->materials.emplace(id,std::move(material));
        }
    } catch(...) { m_impl->ReleaseGpu(); m_impl->Fail("GLES asset cache allocation failed."); return false; }
    m_impl->error.clear(); return true;
}
bool GLESSceneRenderer::IsInitialized() const noexcept {
    if(!m_impl) return false; std::lock_guard lock(m_impl->mutex); return m_impl->initialized;
}

bool GLESSceneRenderer::SetMeshData(const std::string& id,
    std::vector<GLESVertex> vertices,std::vector<std::uint32_t> indices,
    std::vector<GLESSubmeshRange> ranges) noexcept {
    if(!m_impl||id.empty()) return false;
    std::lock_guard lock(m_impl->mutex);
    try {
        Impl::MeshCpu cpu{std::move(vertices),std::move(indices),std::move(ranges)};
        if(cpu.vertices.empty()||cpu.indices.empty()||
           cpu.vertices.size()>kMaxUploadBytes/sizeof(GLESVertex)||
           cpu.indices.size()>kMaxUploadBytes/sizeof(std::uint32_t)||
           cpu.indices.size()>static_cast<std::size_t>(std::numeric_limits<GLsizei>::max())) {
            m_impl->Fail("Mesh is empty or exceeds GLES upload limits."); return false;
        }
        for(const auto& vertex:cpu.vertices) {
            for(float value:vertex.position) if(!std::isfinite(value)) return false;
            for(float value:vertex.normal) if(!std::isfinite(value)) return false;
            for(float value:vertex.texcoord) if(!std::isfinite(value)) return false;
        }
        for(const auto index:cpu.indices) if(index>=cpu.vertices.size()) {
            m_impl->Fail("Mesh index is outside its vertex array."); return false;
        }
        for(const auto& range:cpu.ranges)
            if(!range.indexCount||range.firstIndex>cpu.indices.size()||
               range.indexCount>cpu.indices.size()-range.firstIndex) {
                m_impl->Fail("Mesh material range exceeds the index array."); return false;
            }
        if(!m_impl->initialized) { m_impl->meshAssets.insert_or_assign(id,std::move(cpu)); return true; }
        Impl::MeshGpu gpu; if(!m_impl->UploadMesh(cpu,gpu)) return false;
        m_impl->meshAssets.insert_or_assign(id,std::move(cpu));
        auto it=m_impl->meshes.find(id);
        if(it==m_impl->meshes.end()) m_impl->meshes.emplace(id,std::move(gpu));
        else { m_impl->DeleteMesh(it->second); it->second=std::move(gpu); }
        return true;
    } catch(...) { m_impl->Fail("Mesh registration allocation failed."); return false; }
}
bool GLESSceneRenderer::SetTextureData(const std::string& id,std::uint32_t width,
    std::uint32_t height,const std::vector<std::uint8_t>& rgba8) noexcept {
    if(!m_impl||id.empty()) return false;
    std::lock_guard lock(m_impl->mutex);
    try {
        std::size_t requiredBytes=0;
        if(!TextureSize(width,height,requiredBytes)||rgba8.size()!=requiredBytes) {
            m_impl->Fail("Texture dimensions or RGBA8 payload are invalid."); return false;
        }
        Impl::TextureCpu cpu{width,height,rgba8};
        if(!m_impl->initialized) { m_impl->textureAssets.insert_or_assign(id,std::move(cpu)); return true; }
        GLuint gpu=0; if(!m_impl->UploadTexture(cpu,gpu)) return false;
        m_impl->textureAssets.insert_or_assign(id,std::move(cpu));
        auto it=m_impl->textures.find(id);
        if(it==m_impl->textures.end()) m_impl->textures.emplace(id,gpu);
        else { m_impl->DeleteTexture(it->second); it->second=gpu; }
        return true;
    } catch(...) { m_impl->Fail("Texture registration allocation failed."); return false; }
}
bool GLESSceneRenderer::SetMaterialData(const std::string& id,
    std::array<float,4> color,std::string textureGuid) noexcept {
    if(!m_impl||id.empty()||!std::all_of(color.begin(),color.end(),
       [](float v){return std::isfinite(v)&&v>=0.0f&&v<=1.0f;})) return false;
    std::lock_guard lock(m_impl->mutex);
    try {
        Impl::MaterialCpu cpu{color,std::move(textureGuid),color[3]<0.999f};
        Impl::MaterialGpu gpu;
        if(!m_impl->BuildMaterial(cpu,gpu)) return false;
        m_impl->materialAssets.insert_or_assign(id,cpu);
        if(m_impl->initialized) m_impl->materials.insert_or_assign(id,std::move(gpu));
        return true;
    } catch(...) { m_impl->Fail("Material registration allocation failed."); return false; }
}

void GLESSceneRenderer::RemoveMeshAsset(const std::string& id) noexcept {
    if(!m_impl)return; std::lock_guard lock(m_impl->mutex);
    auto it=m_impl->meshes.find(id); if(it!=m_impl->meshes.end()){m_impl->DeleteMesh(it->second);m_impl->meshes.erase(it);}
    m_impl->meshAssets.erase(id);
}
void GLESSceneRenderer::RemoveMaterialAsset(const std::string& id) noexcept {
    if(!m_impl)return; std::lock_guard lock(m_impl->mutex);
    auto it=m_impl->materials.find(id); if(it!=m_impl->materials.end())m_impl->materials.erase(it);
    const auto cpu=m_impl->materialAssets.find(id);
    if(cpu!=m_impl->materialAssets.end()&&cpu->second.textureGuid==id+".__embedded_diffuse") {
        auto texture=m_impl->textures.find(cpu->second.textureGuid);
        if(texture!=m_impl->textures.end()){m_impl->DeleteTexture(texture->second);m_impl->textures.erase(texture);}
        m_impl->textureAssets.erase(cpu->second.textureGuid);
    }
    m_impl->materialAssets.erase(id);
}
void GLESSceneRenderer::RemoveTextureAsset(const std::string& id) noexcept {
    if(!m_impl)return; std::lock_guard lock(m_impl->mutex);
    auto it=m_impl->textures.find(id); if(it!=m_impl->textures.end()){m_impl->DeleteTexture(it->second);m_impl->textures.erase(it);}
    m_impl->textureAssets.erase(id);
}
void GLESSceneRenderer::ClearAssets() noexcept {
    if(!m_impl)return; std::lock_guard lock(m_impl->mutex);
    for(auto& x:m_impl->meshes)m_impl->DeleteMesh(x.second); m_impl->meshes.clear();
    for(auto& x:m_impl->textures)m_impl->DeleteTexture(x.second); m_impl->textures.clear();
    m_impl->materials.clear();
    m_impl->meshAssets.clear();m_impl->textureAssets.clear();m_impl->materialAssets.clear();
}

bool GLESSceneRenderer::RenderBatch(const RenderItemBatch& batch,
    const std::array<float,16>& view,const std::array<float,16>& projection,
    std::uint32_t width,std::uint32_t height,bool clearColor,bool clearDepth) noexcept {
    if(!m_impl||!width||!height||width>static_cast<std::uint32_t>(std::numeric_limits<GLsizei>::max())||
       height>static_cast<std::uint32_t>(std::numeric_limits<GLsizei>::max())||!Finite(view)||!Finite(projection)) return false;
    std::lock_guard lock(m_impl->mutex);
    if(!m_impl->initialized){m_impl->Fail("Initialize must succeed before rendering.");return false;}
    struct Entry{std::size_t index;float depth;bool blend;};
    std::vector<Entry> opaque,transparent;
    try {
        opaque.reserve(batch.items.size());transparent.reserve(batch.items.size());
        for(std::size_t i=0;i<batch.items.size();++i) {
            const auto& item=batch.items[i];
            if(!Finite(item.worldMatrix)) { m_impl->Fail("Render item contains a non-finite world matrix."); return false; }
            if(item.meshAssetGuid.empty()||!m_impl->meshes.contains(item.meshAssetGuid))continue;
            auto mat=m_impl->materials.find(item.materialAssetGuid);
            bool blend=mat!=m_impl->materials.end()&&mat->second.transparent;
            const float x=item.worldMatrix[3],y=item.worldMatrix[7],z=item.worldMatrix[11];
            const float vz=view[8]*x+view[9]*y+view[10]*z+view[11];
            Entry e{i,std::isfinite(vz)?std::abs(vz):0.0f,blend};
            (blend?transparent:opaque).push_back(e);
        }
        std::stable_sort(opaque.begin(),opaque.end(),[](const Entry&a,const Entry&b){return a.depth<b.depth;});
        std::stable_sort(transparent.begin(),transparent.end(),[](const Entry&a,const Entry&b){return a.depth>b.depth;});
    } catch(...) {m_impl->Fail("Could not construct GLES draw queues.");return false;}

    GLint oldViewport[4]{},oldProgram=0,oldVao=0,oldArray=0,oldActive=GL_TEXTURE0,oldTexture0=0,oldDepthFunc=GL_LESS;
    GLint oldBlendSrcRgb=GL_ONE,oldBlendDstRgb=GL_ZERO,oldBlendSrcAlpha=GL_ONE,oldBlendDstAlpha=GL_ZERO;
    GLfloat oldClearDepth=1.0f;
    GLboolean oldDepth=glIsEnabled(GL_DEPTH_TEST),oldBlend=glIsEnabled(GL_BLEND),oldDepthMask=GL_TRUE;
    glGetIntegerv(GL_VIEWPORT,oldViewport);glGetIntegerv(GL_CURRENT_PROGRAM,&oldProgram);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&oldVao);glGetIntegerv(GL_ARRAY_BUFFER_BINDING,&oldArray);
    glGetIntegerv(GL_ACTIVE_TEXTURE,&oldActive);glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D,&oldTexture0);
    glGetIntegerv(GL_DEPTH_FUNC,&oldDepthFunc);
    glGetIntegerv(GL_BLEND_SRC_RGB,&oldBlendSrcRgb);glGetIntegerv(GL_BLEND_DST_RGB,&oldBlendDstRgb);
    glGetIntegerv(GL_BLEND_SRC_ALPHA,&oldBlendSrcAlpha);glGetIntegerv(GL_BLEND_DST_ALPHA,&oldBlendDstAlpha);
    glGetFloatv(GL_DEPTH_CLEAR_VALUE,&oldClearDepth);
    glGetBooleanv(GL_DEPTH_WRITEMASK,&oldDepthMask);
    glBindVertexArray(m_impl->vao);
    glViewport(0,0,static_cast<GLsizei>(width),static_cast<GLsizei>(height));
    glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LESS);glDepthMask(GL_TRUE);
    glClearDepthf(1.0f);
    GLbitfield clear=clearDepth?GL_DEPTH_BUFFER_BIT:0;if(clearColor)clear|=GL_COLOR_BUFFER_BIT;if(clear)glClear(clear);
    glUseProgram(m_impl->program);glUniform1i(m_impl->textureLoc,0);

    auto submit=[&](const Entry& e) noexcept {
        const auto& item=batch.items[e.index];auto mi=m_impl->meshes.find(item.meshAssetGuid);
        if(mi==m_impl->meshes.end())return;
        Impl::MaterialGpu fallback;auto mat=m_impl->materials.find(item.materialAssetGuid);
        const auto& material=mat==m_impl->materials.end()?fallback:mat->second;
        float world[16]{},v[16]{},p[16]{},vp[16]{},mvp[16]{};
        ToColumnMajor(item.worldMatrix,world);
        ToColumnMajor(view,v);ToColumnMajor(projection,p);
        Multiply(p,v,vp);Multiply(vp,world,mvp);
        glUniformMatrix4fv(m_impl->modelLoc,1,GL_FALSE,world);
        glUniformMatrix4fv(m_impl->mvpLoc,1,GL_FALSE,mvp);
        glUniform4fv(m_impl->colorLoc,1,material.color.data());
        GLuint tex=0;
        if(!tex&&!material.textureGuid.empty()){auto ti=m_impl->textures.find(material.textureGuid);if(ti!=m_impl->textures.end())tex=ti->second;}
        glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,tex);glUniform1i(m_impl->hasTextureLoc,tex?1:0);
        const auto& mesh=mi->second;
        glBindBuffer(GL_ARRAY_BUFFER,mesh.vbo);glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,mesh.ibo);
        glEnableVertexAttribArray(0);glEnableVertexAttribArray(1);glEnableVertexAttribArray(2);
        glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(GLESVertex),reinterpret_cast<const void*>(offsetof(GLESVertex,position)));
        glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,sizeof(GLESVertex),reinterpret_cast<const void*>(offsetof(GLESVertex,normal)));
        glVertexAttribPointer(2,2,GL_FLOAT,GL_FALSE,sizeof(GLESVertex),reinterpret_cast<const void*>(offsetof(GLESVertex,texcoord)));
        if(mesh.ranges.empty())glDrawElements(GL_TRIANGLES,mesh.indexCount,GL_UNSIGNED_INT,nullptr);
        else for(const auto& range:mesh.ranges) {
            auto offset=static_cast<std::uintptr_t>(range.firstIndex)*sizeof(std::uint32_t);
            glDrawElements(GL_TRIANGLES,static_cast<GLsizei>(range.indexCount),GL_UNSIGNED_INT,reinterpret_cast<const void*>(offset));
        }
    };
    for(const auto& e:opaque)submit(e);
    if(!transparent.empty()){glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glDepthMask(GL_FALSE);for(const auto&e:transparent)submit(e);}
    GLenum error=glGetError();
    glDepthMask(oldDepthMask);glDepthFunc(static_cast<GLenum>(oldDepthFunc));glClearDepthf(oldClearDepth);
    if(oldDepth)glEnable(GL_DEPTH_TEST);else glDisable(GL_DEPTH_TEST);
    glBlendFuncSeparate(static_cast<GLenum>(oldBlendSrcRgb),static_cast<GLenum>(oldBlendDstRgb),
        static_cast<GLenum>(oldBlendSrcAlpha),static_cast<GLenum>(oldBlendDstAlpha));
    if(oldBlend)glEnable(GL_BLEND);else glDisable(GL_BLEND);
    glViewport(oldViewport[0],oldViewport[1],oldViewport[2],oldViewport[3]);
    glUseProgram(static_cast<GLuint>(oldProgram));glBindVertexArray(static_cast<GLuint>(oldVao));
    glBindBuffer(GL_ARRAY_BUFFER,static_cast<GLuint>(oldArray));
    glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,static_cast<GLuint>(oldTexture0));
    glActiveTexture(static_cast<GLenum>(oldActive));
    if(error!=GL_NO_ERROR){m_impl->Fail("GLES reported an error while rendering the batch.");return false;}
    m_impl->error.clear();return true;
}
void GLESSceneRenderer::Shutdown() noexcept {
    if(!m_impl)return;std::lock_guard lock(m_impl->mutex);m_impl->ReleaseGpu();
    m_impl->meshAssets.clear();m_impl->textureAssets.clear();m_impl->materialAssets.clear();
}
std::string GLESSceneRenderer::LastError() const {
    if(!m_impl)return "Renderer allocation failed.";std::lock_guard lock(m_impl->mutex);return m_impl->error;
}
}
