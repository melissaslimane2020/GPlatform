#include "GPlatform/Renderer/GLESSceneRenderer.hpp"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>

#include <array>
#include <cstdint>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace
{
    struct MeshFixture
    {
        struct Vertex { float position[3]{}; float normal[3]{}; float texcoord[2]{}; };
        struct Range { std::uint32_t firstIndex=0; std::uint32_t indexCount=0; std::string materialName; };
        std::vector<Vertex> vertices;
        std::vector<std::uint32_t> indices;
        std::vector<Range> materialRanges;
    };
    struct TextureFixture
    {
        std::uint32_t width=1,height=1;
        std::vector<std::uint8_t> rgba8{255,255,255,255};
    };
    struct MaterialFixture
    {
        std::array<float,3> diffuseColor{1,1,1};
        float opacity=1.0f;
        std::string diffuseTextureAssetId;
        std::shared_ptr<TextureFixture> embeddedDiffuseTexture;
    };

    bool CreateGlesContext(EGLDisplay& display,EGLSurface& surface,EGLContext& context)
    {
        display=eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if(display==EGL_NO_DISPLAY) return false;
        EGLint major=0,minor=0;
        if(eglInitialize(display,&major,&minor)!=EGL_TRUE) return false;
        if(eglBindAPI(EGL_OPENGL_ES_API)!=EGL_TRUE) return false;

        const EGLint configAttributes[]{
            EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,
            EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT_KHR,
            EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,
            EGL_DEPTH_SIZE,24,EGL_NONE
        };
        EGLConfig config= nullptr;
        EGLint configCount=0;
        if(eglChooseConfig(display,configAttributes,&config,1,&configCount)!=EGL_TRUE||configCount==0)
            return false;
        const EGLint surfaceAttributes[]{EGL_WIDTH,64,EGL_HEIGHT,64,EGL_NONE};
        surface=eglCreatePbufferSurface(display,config,surfaceAttributes);
        if(surface==EGL_NO_SURFACE) return false;
        const EGLint contextAttributes[]{EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};
        context=eglCreateContext(display,config,EGL_NO_CONTEXT,contextAttributes);
        if(context==EGL_NO_CONTEXT) return false;
        return eglMakeCurrent(display,surface,surface,context)==EGL_TRUE;
    }

    void DestroyGlesContext(EGLDisplay display,EGLSurface surface,EGLContext context)
    {
        if(display==EGL_NO_DISPLAY) return;
        eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
        if(context!=EGL_NO_CONTEXT) eglDestroyContext(display,context);
        if(surface!=EGL_NO_SURFACE) eglDestroySurface(display,surface);
        eglTerminate(display);
    }
}

int main()
{
    using namespace GPlatform::Renderer;
    EGLDisplay display=EGL_NO_DISPLAY;
    EGLSurface surface=EGL_NO_SURFACE;
    EGLContext context=EGL_NO_CONTEXT;
    if(!CreateGlesContext(display,surface,context)) {
        std::cerr << "Could not create an EGL OpenGL ES 3 pbuffer context.\n";
        DestroyGlesContext(display,surface,context);
        return 1;
    }

    int result=0;
    {
        GLESSceneRenderer renderer;
        if(!renderer.Initialize()) {
            std::cerr << "GLES renderer initialization failed: " << renderer.LastError() << "\n";
            result=2;
        } else {
            auto mesh=std::make_shared<MeshFixture>();
            mesh->vertices={
                {{-0.8f,-0.8f,0.0f},{0.0f,0.0f,1.0f},{0.0f,0.0f}},
                {{ 0.8f,-0.8f,0.0f},{0.0f,0.0f,1.0f},{1.0f,0.0f}},
                {{ 0.0f, 0.8f,0.0f},{0.0f,0.0f,1.0f},{0.5f,1.0f}}
            };
            mesh->indices={0,1,2};
            auto texture=std::make_shared<TextureFixture>();
            auto red=std::make_shared<MaterialFixture>();
            red->diffuseColor={1.0f,0.0f,0.0f};
            red->diffuseTextureAssetId="white";
            auto blue=std::make_shared<MaterialFixture>();
            blue->diffuseColor={0.0f,0.0f,1.0f};
            blue->diffuseTextureAssetId="white";

            if(!renderer.SetMeshAsset("triangle",mesh)||
               !renderer.SetTextureAsset("white",texture)||
               !renderer.SetMaterialAsset("red",red)||
               !renderer.SetMaterialAsset("blue",blue)) {
                std::cerr << "GLES mesh/texture/material registration failed: " << renderer.LastError() << "\n";
                result=3;
            } else {
                const std::array<float,16> identity{
                    1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1
                };
                RenderItem farRed;
                farRed.meshAssetGuid="triangle";
                farRed.materialAssetGuid="red";
                farRed.worldMatrix[11]=0.5f;
                RenderItem nearBlue;
                nearBlue.meshAssetGuid="triangle";
                nearBlue.materialAssetGuid="blue";
                nearBlue.worldMatrix[11]=-0.5f;

                RenderItemBatch batch;
                batch.frame=1;
                batch.items={farRed,nearBlue};
                if(!renderer.RenderBatch(batch,identity,identity,64,64,true,true)) {
                    std::cerr << "GLES scene submission failed: " << renderer.LastError() << "\n";
                    result=4;
                } else {
                    glFinish();
                    std::uint8_t pixel[4]{};
                    glReadPixels(32,32,1,1,GL_RGBA,GL_UNSIGNED_BYTE,pixel);
                    if(glGetError()!=GL_NO_ERROR||pixel[2]<24||pixel[2]<=pixel[0]) {
                        std::cerr << "Depth-tested draw did not leave the nearer blue mesh visible. Pixel: "
                                  << static_cast<int>(pixel[0]) << ","
                                  << static_cast<int>(pixel[1]) << ","
                                  << static_cast<int>(pixel[2]) << "\n";
                        result=5;
                    }
                }
            }
        }
        renderer.Shutdown();
    }
    DestroyGlesContext(display,surface,context);
    if(result==0) std::cout << "OpenGL ES mesh/texture/material/depth integration test passed.\n";
    return result;
}
