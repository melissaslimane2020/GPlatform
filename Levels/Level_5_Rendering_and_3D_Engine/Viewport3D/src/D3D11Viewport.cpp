#include "GPlatform/Renderer/D3D11Viewport.hpp"
#include "GPlatform/Scene/RayIntersection.hpp"
#include "GPlatform/Transform/TransformSystem.hpp"
#include "GPlatform/Runtime/GameplaySystems.hpp"

#include <windowsx.h>
#include <DirectXMath.h>
#include <algorithm>
#include <array>
#include <cstddef>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <limits>
#include <string>
#include <vector>
#include <utility>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")

namespace GPlatform::Renderer
{
    namespace
    {
        using Microsoft::WRL::ComPtr;
        using namespace DirectX;

        constexpr wchar_t ViewportClassName[] = L"GPlatform.D3D11.Viewport";

        struct Vertex
        {
            XMFLOAT3 position;
            XMFLOAT3 color;
            XMFLOAT2 texcoord;
        };

        struct MatrixConstants
        {
            XMMATRIX worldViewProjection;
        };

        std::vector<std::uint32_t> CollectSelectedVertices(const Modeling::Mesh& mesh)
        {
            std::vector<std::uint32_t> selected;
            const auto append = [&](const std::uint32_t index)
            {
                if (index < mesh.vertices.size()) selected.push_back(index);
            };
            switch (mesh.GetSelectionMode())
            {
            case Modeling::SelectionMode::Vertex:
                for (const auto index : mesh.selectedVertices) append(index);
                break;
            case Modeling::SelectionMode::Edge:
                for (const auto edgeIndex : mesh.selectedEdges)
                {
                    if (edgeIndex >= mesh.edges.size()) continue;
                    append(mesh.edges[edgeIndex].a);
                    append(mesh.edges[edgeIndex].b);
                }
                break;
            case Modeling::SelectionMode::Face:
                for (const auto faceIndex : mesh.selectedFaces)
                {
                    if (faceIndex >= mesh.faces.size()) continue;
                    for (const auto index : mesh.faces[faceIndex].vertices) append(index);
                }
                break;
            }
            std::sort(selected.begin(), selected.end());
            selected.erase(std::unique(selected.begin(), selected.end()), selected.end());
            return selected;
        }

    }

    LRESULT CALLBACK D3D11Viewport::WindowProcedure(HWND window, const UINT message, const WPARAM wParam, const LPARAM lParam)
    {
        auto* self = reinterpret_cast<D3D11Viewport*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (message == WM_NCCREATE)
        {
            const auto* creation = reinterpret_cast<const CREATESTRUCTW*>(lParam);
            self = static_cast<D3D11Viewport*>(creation->lpCreateParams);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        if (!self) return DefWindowProcW(window, message, wParam, lParam);

        switch (message)
        {
        case WM_LBUTTONDOWN:
            SetFocus(window);
            if (self->m_modelingMesh)
            {
                const int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
                // Test the three visible gizmo handles before attempting component picking.
                // A hit keeps the existing component selection and starts an axis-constrained drag.
                const auto gizmoSelection = CollectSelectedVertices(*self->m_modelingMesh);
                int hitAxis = -1;
                POINT axisStart{}, axisEnd{};
                if (!gizmoSelection.empty()) {
                    Modeling::Vec3 center{};
                    for (auto index : gizmoSelection) if (index < self->m_modelingMesh->vertices.size())
                        center = center + self->m_modelingMesh->vertices[index].position;
                    center = center * (1.0f / static_cast<float>(gizmoSelection.size()));
                    float cx=0, cy=0, depth=0;
                    if (self->ProjectModelPoint(center, cx, cy, depth)) {
                        axisStart = POINT{static_cast<LONG>(cx), static_cast<LONG>(cy)};
                        Modeling::Vec3 minimum{(std::numeric_limits<float>::max)(),(std::numeric_limits<float>::max)(),(std::numeric_limits<float>::max)()};
                        Modeling::Vec3 maximum{(std::numeric_limits<float>::lowest)(),(std::numeric_limits<float>::lowest)(),(std::numeric_limits<float>::lowest)()};
                        for (const auto& vertex : self->m_modelingMesh->vertices) {
                            minimum.x=(std::min)(minimum.x,vertex.position.x); minimum.y=(std::min)(minimum.y,vertex.position.y); minimum.z=(std::min)(minimum.z,vertex.position.z);
                            maximum.x=(std::max)(maximum.x,vertex.position.x); maximum.y=(std::max)(maximum.y,vertex.position.y); maximum.z=(std::max)(maximum.z,vertex.position.z);
                        }
                        const float gizmoAxisLength=0.36f*(std::max)({maximum.x-minimum.x,maximum.y-minimum.y,maximum.z-minimum.z});
                        const Modeling::Vec3 axes[3]{{1,0,0},{0,1,0},{0,0,1}};
                        float closest = 10.0f;
                        for (int axis=0; axis<3; ++axis) {
                            float ex=0, ey=0, ez=0;
                            if (!self->ProjectModelPoint(center + axes[axis] * gizmoAxisLength, ex, ey, ez)) continue;
                            const float vx=ex-cx, vy=ey-cy, length2=vx*vx+vy*vy;
                            if (length2 < 25.0f) continue;
                            const float t=(std::clamp)(((x-cx)*vx+(y-cy)*vy)/length2,0.0f,1.0f);
                            const float distance=std::sqrt((cx+t*vx-x)*(cx+t*vx-x)+(cy+t*vy-y)*(cy+t*vy-y));
                            if (t > 0.12f && distance < closest) {
                                closest=distance; hitAxis=axis;
                                axisEnd=POINT{static_cast<LONG>(ex),static_cast<LONG>(ey)};
                            }
                        }
                    }
                }
                if (hitAxis >= 0) {
                    self->m_modelDragging = true;
                    self->m_boxSelecting = false;
                    self->m_dragAxis = hitAxis;
                    self->m_dragAxisStart = axisStart;
                    self->m_dragAxisEnd = axisEnd;
                    self->m_dragBefore = *self->m_modelingMesh;
                    self->m_dragStart = POINT{x,y};
                    self->m_dragSelectionCenter = {};
                    for (auto index : gizmoSelection) if (index < self->m_modelingMesh->vertices.size())
                        self->m_dragSelectionCenter = self->m_dragSelectionCenter + self->m_modelingMesh->vertices[index].position;
                    self->m_dragSelectionCenter = self->m_dragSelectionCenter * (1.0f / static_cast<float>(gizmoSelection.size()));
                    SetCapture(window);
                }
                else if (self->PickModelElement(x, y, (GetKeyState(VK_SHIFT) & 0x8000) != 0))
                {
                    self->m_dragAxis = -1;
                    self->m_modelDragging = true;
                    self->m_dragBefore = *self->m_modelingMesh;
                    self->m_dragStart = POINT{x, y};
                    self->m_dragSelectionCenter = {};
                    const auto selected = CollectSelectedVertices(*self->m_modelingMesh);
                    for (const auto index : selected)
                        self->m_dragSelectionCenter = self->m_dragSelectionCenter + self->m_modelingMesh->vertices[index].position;
                    if (!selected.empty()) self->m_dragSelectionCenter = self->m_dragSelectionCenter * (1.0f / static_cast<float>(selected.size()));
                    SetCapture(window);
                }
                else
                {
                    self->m_modelDragging = false;
                    self->m_boxSelecting = true;
                    self->m_boxStart = POINT{x, y};
                    self->m_dragStart = self->m_boxStart;
                    SetCapture(window);
                }
            }
            else
            {
                const int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
                int axis = -1; POINT axisStart{}, axisEnd{};
                if (self->PickEntityGizmoAxis(x, y, axis, axisStart, axisEnd) &&
                    self->m_sceneForPicking && self->m_selectedSceneEntity)
                {
                    const auto* transform = self->m_sceneForPicking->world.GetComponent<Scene::TransformComponent>(self->m_selectedSceneEntity);
                    if (transform)
                    {
                        self->m_entityTransformBefore = *transform;
                        self->m_entityTransformAxis = axis;
                        self->m_entityTransformStart = axisStart;
                        self->m_entityTransformEnd = axisEnd;
                        self->m_entityTransformMouseStart = POINT{x, y};
                        self->m_entityTransformDragging = true;
                        SetCapture(window);
                    }
                }
                else
                {
                    const Scene::EntityId picked = self->PickSceneEntity(x, y);
                    if (self->m_entitySelectionCallback) self->m_entitySelectionCallback(picked);
                }
            }
            return 0;
        case WM_LBUTTONUP:
            self->m_orbitDragging = false;
            if (self->m_entityTransformDragging && self->m_sceneForPicking)
            {
                const auto* after = self->m_sceneForPicking->world.GetComponent<Scene::TransformComponent>(self->m_selectedSceneEntity);
                if (after && self->m_entityTransformChangedCallback &&
                    (after->position != self->m_entityTransformBefore.position ||
                     after->rotation != self->m_entityTransformBefore.rotation ||
                     after->scale != self->m_entityTransformBefore.scale))
                    self->m_entityTransformChangedCallback(self->m_selectedSceneEntity, self->m_entityTransformBefore, *after);
            }
            self->m_entityTransformDragging = false;
            self->m_entityTransformAxis = -1;
            self->m_dragAxis = -1;
            if (self->m_boxSelecting && self->m_modelingMesh)
            {
                const LONG endX = static_cast<LONG>(GET_X_LPARAM(lParam));
                const LONG endY = static_cast<LONG>(GET_Y_LPARAM(lParam));
                const int left = (std::min)(self->m_boxStart.x, endX), right = (std::max)(self->m_boxStart.x, endX);
                const int top = (std::min)(self->m_boxStart.y, endY), bottom = (std::max)(self->m_boxStart.y, endY);
                const bool additive = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                if (!additive) self->m_modelingMesh->ClearSelection();
                const auto mode = self->m_modelingMesh->GetSelectionMode();
                const auto inside = [&](const Modeling::Vec3& p) {
                    float sx=0, sy=0, depth=0;
                    return self->ProjectModelPoint(p,sx,sy,depth) && sx>=left && sx<=right && sy>=top && sy<=bottom;
                };
                if (mode == Modeling::SelectionMode::Vertex)
                {
                    for (std::uint32_t i=0;i<self->m_modelingMesh->vertices.size();++i)
                        if (inside(self->m_modelingMesh->vertices[i].position)) self->m_modelingMesh->SelectVertex(i,true);
                }
                else if (mode == Modeling::SelectionMode::Edge)
                {
                    for (std::uint32_t i=0;i<self->m_modelingMesh->edges.size();++i)
                    {
                        const auto& e=self->m_modelingMesh->edges[i];
                        if (e.a >= self->m_modelingMesh->vertices.size() || e.b >= self->m_modelingMesh->vertices.size()) continue;
                        if (inside(self->m_modelingMesh->vertices[e.a].position) && inside(self->m_modelingMesh->vertices[e.b].position))
                            self->m_modelingMesh->SelectEdge(i,true);
                    }
                }
                else
                {
                    struct ScreenVertex { float x=0, y=0, depth=1; };
                    const auto pointInTriangle = [](float px,float py,const ScreenVertex& a,const ScreenVertex& b,const ScreenVertex& c,float* outDepth) {
                        const float denominator=(b.y-c.y)*(a.x-c.x)+(c.x-b.x)*(a.y-c.y);
                        if(std::abs(denominator)<1.0e-6f)return false;
                        const float u=((b.y-c.y)*(px-c.x)+(c.x-b.x)*(py-c.y))/denominator;
                        const float v=((c.y-a.y)*(px-c.x)+(a.x-c.x)*(py-c.y))/denominator;
                        const float w=1.0f-u-v;
                        if(u < -1.0e-4f || v < -1.0e-4f || w < -1.0e-4f)return false;
                        if(outDepth)*outDepth=u*a.depth+v*b.depth+w*c.depth;
                        return true;
                    };
                    const auto segmentIntersection = [](float ax,float ay,float bx,float by,float cx,float cy,float dx,float dy,float& px,float& py) {
                        const float rx=bx-ax,ry=by-ay,sx=dx-cx,sy=dy-cy;
                        const float denominator=rx*sy-ry*sx;
                        if(std::abs(denominator)<1.0e-6f)return false;
                        const float t=((cx-ax)*sy-(cy-ay)*sx)/denominator;
                        const float u=((cx-ax)*ry-(cy-ay)*rx)/denominator;
                        if(t < -1.0e-4f || t > 1.0001f || u < -1.0e-4f || u > 1.0001f)return false;
                        px=ax+t*rx;py=ay+t*ry;return true;
                    };
                    const auto makeScreenTriangle = [&](const Modeling::MeshFace& face,std::size_t corner,ScreenVertex tri[3]) {
                        const std::uint32_t indices[3]{face.vertices[0],face.vertices[corner],face.vertices[corner+1]};
                        for(int k=0;k<3;++k) {
                            if(indices[k]>=self->m_modelingMesh->vertices.size() ||
                               !self->ProjectModelPoint(self->m_modelingMesh->vertices[indices[k]].position,tri[k].x,tri[k].y,tri[k].depth))return false;
                        }
                        return true;
                    };
                    const auto depthAt = [&](float px,float py) {
                        float nearest=(std::numeric_limits<float>::max)();
                        for(const auto& candidate:self->m_modelingMesh->faces) {
                            if(candidate.vertices.size()<3)continue;
                            for(std::size_t corner=1;corner+1<candidate.vertices.size();++corner) {
                                ScreenVertex tri[3];if(!makeScreenTriangle(candidate,corner,tri))continue;
                                float depth=0;
                                if(pointInTriangle(px,py,tri[0],tri[1],tri[2],&depth))nearest=(std::min)(nearest,depth);
                            }
                        }
                        return nearest;
                    };
                    const float rectX[4]{static_cast<float>(left),static_cast<float>(right),static_cast<float>(right),static_cast<float>(left)};
                    const float rectY[4]{static_cast<float>(top),static_cast<float>(top),static_cast<float>(bottom),static_cast<float>(bottom)};
                    for(std::uint32_t faceIndex=0;faceIndex<self->m_modelingMesh->faces.size();++faceIndex) {
                        const auto& face=self->m_modelingMesh->faces[faceIndex];
                        if(face.vertices.size()<3)continue;
                        bool visibleIntersection=false;
                        for(std::size_t corner=1;corner+1<face.vertices.size() && !visibleIntersection;++corner) {
                            ScreenVertex tri[3];if(!makeScreenTriangle(face,corner,tri))continue;
                            float samplesX[24]{},samplesY[24]{};int sampleCount=0;
                            const auto addSample=[&](float px,float py){if(sampleCount<24){samplesX[sampleCount]=px;samplesY[sampleCount]=py;++sampleCount;}};
                            for(const auto& v:tri)if(v.x>=left&&v.x<=right&&v.y>=top&&v.y<=bottom)addSample(v.x,v.y);
                            for(int k=0;k<4;++k)if(pointInTriangle(rectX[k],rectY[k],tri[0],tri[1],tri[2],nullptr))addSample(rectX[k],rectY[k]);
                            const float tx[3]{tri[0].x,tri[1].x,tri[2].x},ty[3]{tri[0].y,tri[1].y,tri[2].y};
                            for(int edge=0;edge<3;++edge)for(int side=0;side<4;++side) {
                                float px=0,py=0;
                                if(segmentIntersection(tx[edge],ty[edge],tx[(edge+1)%3],ty[(edge+1)%3],
                                    rectX[side],rectY[side],rectX[(side+1)%4],rectY[(side+1)%4],px,py))addSample(px,py);
                            }
                            const float centroidX=(tri[0].x+tri[1].x+tri[2].x)/3.0f;
                            const float centroidY=(tri[0].y+tri[1].y+tri[2].y)/3.0f;
                            if(centroidX>=left&&centroidX<=right&&centroidY>=top&&centroidY<=bottom)addSample(centroidX,centroidY);
                            for(int sample=0;sample<sampleCount;++sample) {
                                float faceDepth=0;
                                if(!pointInTriangle(samplesX[sample],samplesY[sample],tri[0],tri[1],tri[2],&faceDepth))continue;
                                const float nearest=depthAt(samplesX[sample],samplesY[sample]);
                                if(faceDepth<=nearest+1.0e-4f){visibleIntersection=true;break;}
                            }
                        }
                        if(visibleIntersection)self->m_modelingMesh->SelectFace(faceIndex,true);
                    }
                }
                self->m_boxSelecting = false;
            }
            if(self->m_modelDragging && self->m_modelingMesh)
                self->m_modelingUndo.Commit(self->m_dragBefore,*self->m_modelingMesh);
            self->m_modelDragging = false;
            if (GetCapture() == window) ReleaseCapture();
            return 0;
        case WM_RBUTTONDOWN:
            self->m_orbitDragging = true;
            self->m_rightClickCandidate = true;
            self->m_rightButtonDragged = false;
            self->m_rightButtonDown = POINT{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            self->m_lastMouse = self->m_rightButtonDown;
            SetCapture(window);
            return 0;
        case WM_RBUTTONUP:
        {
            self->m_orbitDragging = false;
            if (self->m_rightClickCandidate && !self->m_rightButtonDragged)
            {
                const int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
                const Scene::EntityId picked = self->PickSceneEntity(x, y);
                if (self->m_entitySelectionCallback) self->m_entitySelectionCallback(picked);
                if (picked && self->m_entityContextCallback)
                {
                    POINT screen{x, y}; ClientToScreen(window, &screen);
                    self->m_entityContextCallback(picked, screen);
                }
            }
            self->m_rightClickCandidate = false;
            self->m_rightButtonDragged = false;
            if (GetCapture() == window) ReleaseCapture();
            return 0;
        }
        case WM_CAPTURECHANGED:
            self->CancelActiveInteraction();
            return 0;
        case WM_MOUSEMOVE:
            if (self->m_orbitDragging)
            {
                const POINT current{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                if (self->m_rightClickCandidate)
                {
                    const int dx = current.x - self->m_rightButtonDown.x;
                    const int dy = current.y - self->m_rightButtonDown.y;
                    if (dx * dx + dy * dy > 16) self->m_rightButtonDragged = true;
                }
                self->m_cameraYaw += static_cast<float>(current.x - self->m_lastMouse.x) * 0.008f;
                self->m_cameraPitch += static_cast<float>(current.y - self->m_lastMouse.y) * 0.008f;
                self->m_cameraPitch = (std::clamp)(self->m_cameraPitch, -1.35f, 1.35f);
                self->m_lastMouse = current;
            }
            else if (self->m_entityTransformDragging && self->m_sceneForPicking)
            {
                auto* transform = self->m_sceneForPicking->world.GetComponent<Scene::TransformComponent>(self->m_selectedSceneEntity);
                if (transform && self->m_entityTransformAxis >= 0)
                {
                    *transform = self->m_entityTransformBefore;
                    const float sx = static_cast<float>(self->m_entityTransformEnd.x - self->m_entityTransformStart.x);
                    const float sy = static_cast<float>(self->m_entityTransformEnd.y - self->m_entityTransformStart.y);
                    const float screenLength = std::sqrt(sx * sx + sy * sy);
                    const float dx = static_cast<float>(GET_X_LPARAM(lParam) - self->m_entityTransformMouseStart.x);
                    const float dy = static_cast<float>(GET_Y_LPARAM(lParam) - self->m_entityTransformMouseStart.y);
                    const float projectedPixels = screenLength > 1.0f ? (dx * sx + dy * sy) / screenLength : dx - dy;
                    const int axis = self->m_entityTransformAxis;
                    if (self->m_transformTool == TransformTool::Translate)
                    {
                        const float worldPerPixel = self->m_cameraDistance * 0.828427f /
                            static_cast<float>((std::max)(1u, self->m_height)) * 0.5f;
                        transform->position[axis] += projectedPixels * worldPerPixel;
                    }
                    else if (self->m_transformTool == TransformTool::Rotate)
                        transform->rotation[axis] += projectedPixels * 0.01f;
                    else
                        transform->scale[axis] = (std::max)(0.001f,
                            self->m_entityTransformBefore.scale[axis] * std::exp(projectedPixels * 0.01f));
                    self->m_sceneForPicking->world.NotifyEntityChanged(self->m_selectedSceneEntity);
                    self->m_sceneForPicking->world.NotifyComponentChanged<Scene::TransformComponent>(self->m_selectedSceneEntity);
                }
            }
            else if (self->m_modelDragging && self->m_modelingMesh)
            {
                const int dx = GET_X_LPARAM(lParam) - self->m_dragStart.x;
                const int dy = GET_Y_LPARAM(lParam) - self->m_dragStart.y;
                *self->m_modelingMesh = self->m_dragBefore;
                const float extent = [&]() { float e=0.0f; for(const auto& v:self->m_dragBefore.vertices)
                    e=(std::max)(e,(std::max)({std::abs(v.position.x),std::abs(v.position.y),std::abs(v.position.z)})); return (std::max)(1.0f,e*2.0f); }();
                if (self->m_dragAxis >= 0 && self->m_dragAxis < 3)
                {
                    const float sx=static_cast<float>(self->m_dragAxisEnd.x-self->m_dragAxisStart.x);
                    const float sy=static_cast<float>(self->m_dragAxisEnd.y-self->m_dragAxisStart.y);
                    const float screenLength=std::sqrt(sx*sx+sy*sy);
                    const float projectedPixels=screenLength>1.0f?(dx*sx+dy*sy)/screenLength:0.0f;
                    Modeling::Vec3 boundsMin{(std::numeric_limits<float>::max)(),(std::numeric_limits<float>::max)(),(std::numeric_limits<float>::max)()};
                    Modeling::Vec3 boundsMax{(std::numeric_limits<float>::lowest)(),(std::numeric_limits<float>::lowest)(),(std::numeric_limits<float>::lowest)()};
                    for(const auto& vertex:self->m_dragBefore.vertices) {
                        boundsMin.x=(std::min)(boundsMin.x,vertex.position.x); boundsMin.y=(std::min)(boundsMin.y,vertex.position.y); boundsMin.z=(std::min)(boundsMin.z,vertex.position.z);
                        boundsMax.x=(std::max)(boundsMax.x,vertex.position.x); boundsMax.y=(std::max)(boundsMax.y,vertex.position.y); boundsMax.z=(std::max)(boundsMax.z,vertex.position.z);
                    }
                    const float meshExtent=(std::max)({boundsMax.x-boundsMin.x,boundsMax.y-boundsMin.y,boundsMax.z-boundsMin.z,1.0e-3f});
                    const float worldPerPixel=self->m_cameraDistance*0.828427f/static_cast<float>((std::max)(1u,self->m_height))*meshExtent*0.5f;
                    const float amount=projectedPixels*worldPerPixel;
                    const auto targets = CollectSelectedVertices(*self->m_modelingMesh);
                    const Modeling::Vec3 axis=self->m_dragAxis==0?Modeling::Vec3{1,0,0}:self->m_dragAxis==1?Modeling::Vec3{0,1,0}:Modeling::Vec3{0,0,1};
                    const float angle=projectedPixels*0.01f;
                    const float factor=(std::max)(0.01f,std::exp(projectedPixels*0.01f));
                    for(auto index:targets) if(index<self->m_modelingMesh->vertices.size()) {
                        auto& p=self->m_modelingMesh->vertices[index].position;
                        if(self->m_transformTool==TransformTool::Translate) p=p+axis*amount;
                        else {
                            Modeling::Vec3 q=p-self->m_dragSelectionCenter;
                            if(self->m_transformTool==TransformTool::Rotate) {
                                const float cs=std::cos(angle),sn=std::sin(angle);
                                if(self->m_dragAxis==0) q={q.x,q.y*cs-q.z*sn,q.y*sn+q.z*cs};
                                else if(self->m_dragAxis==1) q={q.x*cs+q.z*sn,q.y,-q.x*sn+q.z*cs};
                                else q={q.x*cs-q.y*sn,q.x*sn+q.y*cs,q.z};
                            } else {
                                if(self->m_dragAxis==0) q.x*=factor;
                                else if(self->m_dragAxis==1) q.y*=factor;
                                else q.z*=factor;
                            }
                            p=q+self->m_dragSelectionCenter;
                        }
                    }
                    self->m_modelingMesh->RecalculateNormals();
                }
                else if (self->m_transformTool == TransformTool::Translate)
                {
                    const float worldPerPixel = self->m_cameraDistance * 0.828427f / static_cast<float>((std::max)(1u,self->m_height)) * extent * 0.5f;
                    const Modeling::Vec3 right{std::cos(self->m_cameraYaw),0,std::sin(self->m_cameraYaw)};
                    const Modeling::Vec3 up{-std::sin(self->m_cameraYaw)*std::sin(self->m_cameraPitch),std::cos(self->m_cameraPitch),std::cos(self->m_cameraYaw)*std::sin(self->m_cameraPitch)};
                    const auto delta = right * (static_cast<float>(dx)*worldPerPixel) + up * (-static_cast<float>(dy)*worldPerPixel);
                    self->m_modelingMesh->TransformSelected(delta, {}, {1,1,1}, self->m_modelingMesh->GetSelectionMode());
                }
                else
                {
                    const auto targets = CollectSelectedVertices(*self->m_modelingMesh);
                    const float angle=static_cast<float>(dx)*0.01f;
                    const float factor=(std::max)(0.01f,std::exp(static_cast<float>(dx)*0.01f));
                    for(auto index:targets) if(index<self->m_modelingMesh->vertices.size()){
                        auto& p=self->m_modelingMesh->vertices[index].position;
                        p=p-self->m_dragSelectionCenter;
                        if(self->m_transformTool==TransformTool::Rotate){const float cs=std::cos(angle),sn=std::sin(angle);p={p.x*cs-p.z*sn,p.y,p.x*sn+p.z*cs};}
                        else p=p*factor;
                        p=p+self->m_dragSelectionCenter;
                    }
                    self->m_modelingMesh->RecalculateNormals();
                }
                self->m_editableMeshDirty = true;
            }
            return 0;
        case WM_MOUSEWHEEL:
            self->m_cameraDistance -= static_cast<float>(GET_WHEEL_DELTA_WPARAM(wParam)) / 120.0f *
                (std::max)(self->m_cameraDistance * 0.1f, 1.0e-3f);
            self->m_cameraDistance = (std::clamp)(self->m_cameraDistance, 1.0e-3f, 1.0e6f);
            return 0;
        case WM_KEYDOWN:
            if(self->m_modelingMesh && (GetKeyState(VK_CONTROL)&0x8000)!=0)
            {
                if(wParam=='Z' && self->m_modelingUndo.Undo(*self->m_modelingMesh))self->m_editableMeshDirty=true;
                else if(wParam=='Y' && self->m_modelingUndo.Redo(*self->m_modelingMesh))self->m_editableMeshDirty=true;
                return 0;
            }
            break;
        case WM_SIZE:
        {
            const UINT width = LOWORD(lParam);
            const UINT height = HIWORD(lParam);
            if (width == 0 || height == 0)
            {
                self->m_minimized = true;
                self->m_hasPickMatrices = false;
                self->m_sceneForPicking = nullptr;
                return 0;
            }
            self->m_minimized = false;
            self->Resize(static_cast<int>(width), static_cast<int>(height));
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        default:
            return DefWindowProcW(window, message, wParam, lParam);
        }
    }

    bool D3D11Viewport::Create(HWND parent, HINSTANCE instance)
    {
        if (m_window || !parent || !instance) return false;
        WNDCLASSEXW windowClass{};
        windowClass.cbSize = sizeof(windowClass);
        windowClass.style = CS_HREDRAW | CS_VREDRAW;
        windowClass.lpfnWndProc = D3D11Viewport::WindowProcedure;
        windowClass.hInstance = instance;
        windowClass.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        windowClass.hbrBackground = reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        windowClass.lpszClassName = ViewportClassName;
        if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
            return false;

        m_window = CreateWindowExW(WS_EX_CLIENTEDGE, ViewportClassName, L"",
            WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
            0, 0, 640, 480, parent, nullptr, instance, this);
        if (!m_window) return false;

        RECT client{};
        GetClientRect(m_window, &client);
        m_width = static_cast<UINT>((std::max)(1L, client.right - client.left));
        m_height = static_cast<UINT>((std::max)(1L, client.bottom - client.top));

        m_deviceResourceCallbackId = m_core.RegisterDeviceResourceCallbacks(
            [this]() noexcept
            {
                CancelActiveInteraction();
                m_editorOverlayConstantBuffer.Reset();
                m_hasPickMatrices = false;
                m_sceneForPicking = nullptr;
            },
            [this](ID3D11Device* device, std::uint64_t) noexcept
            {
                if (!device) return false;
                D3D11_BUFFER_DESC description{};
                description.ByteWidth = sizeof(MatrixConstants);
                description.Usage = D3D11_USAGE_DEFAULT;
                description.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
                return SUCCEEDED(device->CreateBuffer(&description, nullptr,
                    m_editorOverlayConstantBuffer.ReleaseAndGetAddressOf()));
            });
        if (m_deviceResourceCallbackId == 0 || !CreateDeviceAndSwapChain() ||
            !m_sceneRenderer.Initialize() || !m_videoPresenter.Initialize() ||
            !m_editorOverlayConstantBuffer)
        {
            Destroy();
            return false;
        }
        return true;
    }

    void D3D11Viewport::SetVideoPreviewFrame(std::shared_ptr<const Media::DecodedSample> frame) noexcept
    {
        std::scoped_lock lock(m_videoFrameMutex);
        m_pendingVideoFrame = std::move(frame);
    }

    void D3D11Viewport::SetModelingMesh(Modeling::Mesh* mesh) noexcept
    {
        m_modelingUndo.Clear();
        m_modelingMesh = mesh;
        m_editableMeshDirty = mesh != nullptr;
        if (mesh) m_previewCameraFit = false;
        else (void)SetPreviewMesh(nullptr);
    }

    void D3D11Viewport::SetSelectionMode(const Modeling::SelectionMode mode) noexcept
    {
        if (m_modelingMesh) m_modelingMesh->SetSelectionMode(mode);
    }

    void D3D11Viewport::UpdateEditableMeshPreview() noexcept
    {
        if (!m_modelingMesh || !m_core.Device()) return;
        try {
            auto asset=std::make_shared<Project::MeshAsset>();
            asset->vertices.reserve(m_modelingMesh->vertices.size());
            for(const auto& v:m_modelingMesh->vertices) {
                Project::MeshVertex out{};
                out.position[0]=v.position.x;out.position[1]=v.position.y;out.position[2]=v.position.z;
                out.normal[0]=v.normal.x;out.normal[1]=v.normal.y;out.normal[2]=v.normal.z;
                asset->vertices.push_back(out);
            }
            asset->indices=m_modelingMesh->indices;
            if (!m_previewCameraFit) UpdatePreviewCamera(asset.get());
            (void)m_sceneRenderer.SetPreviewMesh(std::move(asset));
            m_editableMeshDirty=false;
        } catch (...) {}
    }

    bool D3D11Viewport::ProjectModelPoint(const Modeling::Vec3& point,float& x,float& y,float& depth) const noexcept
    {
        if(!m_modelingMesh || m_width==0 || m_height==0)return false;
        const XMVECTOR focus = XMLoadFloat3(&m_cameraFocus);
        const XMVECTOR eyeOffset = XMVectorSet(
            std::sin(m_cameraYaw) * m_cameraDistance * std::cos(m_cameraPitch),
            std::sin(m_cameraPitch) * m_cameraDistance,
            -std::cos(m_cameraYaw) * m_cameraDistance * std::cos(m_cameraPitch), 0.0f);
        const auto view=XMMatrixLookAtLH(XMVectorAdd(focus, eyeOffset), focus, XMVectorSet(0,1,0,0));
        const float nearPlane = m_previewCameraFit
            ? (std::max)(0.001f, m_cameraDistance - m_previewCameraRadius * 1.5f) : 0.1f;
        const float farPlane = m_previewCameraFit
            ? (std::max)(nearPlane + 1.0f, m_cameraDistance + m_previewCameraRadius * 2.5f) : 100.0f;
        const auto projection=XMMatrixPerspectiveFovLH(XMConvertToRadians(45.0f),
            static_cast<float>(m_width)/static_cast<float>(m_height),nearPlane,farPlane);
        const XMVECTOR p=XMVectorSet(point.x,point.y,point.z,1.0f);
        XMFLOAT4 clip{};XMStoreFloat4(&clip,XMVector4Transform(p,view*projection));
        if(clip.w<=0.001f)return false;
        x=(clip.x/clip.w*0.5f+0.5f)*static_cast<float>(m_width);
        y=(-clip.y/clip.w*0.5f+0.5f)*static_cast<float>(m_height);
        depth=clip.z/clip.w;return depth>=0.0f&&depth<=1.0f;
    }

    bool D3D11Viewport::PickEntityGizmoAxis(const int x, const int y, int& axis, POINT& start, POINT& end) const noexcept
    {
        axis = -1;
        if (!m_sceneForPicking || !m_selectedSceneEntity || !m_hasPickMatrices || !m_sceneForPicking->world.FindEntity(m_selectedSceneEntity))
            return false;
        Transform::TransformSystem transformSystem(m_sceneForPicking->world);
        Transform::WorldTransform worldTransform{};
        try
        {
            if (!transformSystem.GetWorld(m_selectedSceneEntity, worldTransform)) return false;
        }
        catch (...) { return false; }
        const XMMATRIX world = XMMatrixSet(
            worldTransform.matrix[0], worldTransform.matrix[1], worldTransform.matrix[2], worldTransform.matrix[3],
            worldTransform.matrix[4], worldTransform.matrix[5], worldTransform.matrix[6], worldTransform.matrix[7],
            worldTransform.matrix[8], worldTransform.matrix[9], worldTransform.matrix[10], worldTransform.matrix[11],
            worldTransform.matrix[12], worldTransform.matrix[13], worldTransform.matrix[14], worldTransform.matrix[15]);
        const XMVECTOR center = XMVector3TransformCoord(XMVectorZero(), world);
        const float length = (std::clamp)(m_cameraDistance * 0.18f, 0.65f, 1.8f);
        const XMVECTOR directions[3]{
            XMVector3Normalize(XMVectorSet(worldTransform.matrix[0], worldTransform.matrix[4], worldTransform.matrix[8], 0.0f)),
            XMVector3Normalize(XMVectorSet(worldTransform.matrix[1], worldTransform.matrix[5], worldTransform.matrix[9], 0.0f)),
            XMVector3Normalize(XMVectorSet(worldTransform.matrix[2], worldTransform.matrix[6], worldTransform.matrix[10], 0.0f))};
        const XMVECTOR screenCenter = XMVector3Project(center, 0, 0, static_cast<float>(m_width),
            static_cast<float>(m_height), 0, 1, m_pickProjection, m_pickView, XMMatrixIdentity());
        const float cx = XMVectorGetX(screenCenter), cy = XMVectorGetY(screenCenter);
        float nearest = 12.0f;
        for (int i = 0; i < 3; ++i)
        {
            const XMVECTOR tip = XMVectorAdd(center, XMVectorScale(directions[i], length));
            const XMVECTOR screenTip = XMVector3Project(tip, 0, 0, static_cast<float>(m_width),
                static_cast<float>(m_height), 0, 1, m_pickProjection, m_pickView, XMMatrixIdentity());
            const float ex = XMVectorGetX(screenTip), ey = XMVectorGetY(screenTip);
            const float vx = ex - cx, vy = ey - cy, lengthSquared = vx * vx + vy * vy;
            if (lengthSquared < 36.0f) continue;
            const float t = (std::clamp)(((x - cx) * vx + (y - cy) * vy) / lengthSquared, 0.0f, 1.0f);
            const float distance = std::sqrt((cx + t * vx - x) * (cx + t * vx - x) +
                (cy + t * vy - y) * (cy + t * vy - y));
            if (t > 0.12f && distance < nearest)
            {
                nearest = distance; axis = i;
                start = POINT{static_cast<LONG>(cx), static_cast<LONG>(cy)};
                end = POINT{static_cast<LONG>(ex), static_cast<LONG>(ey)};
            }
        }
        return axis >= 0;
    }

    Scene::EntityId D3D11Viewport::PickSceneEntity(const int x, const int y) const noexcept
    {
        if (!m_sceneForPicking || !m_hasPickMatrices || m_width == 0 || m_height == 0) return 0;
        const XMVECTOR screenNear = XMVectorSet(static_cast<float>(x), static_cast<float>(y), 0.0f, 1.0f);
        const XMVECTOR screenFar = XMVectorSet(static_cast<float>(x), static_cast<float>(y), 1.0f, 1.0f);
        const XMVECTOR nearPoint = XMVector3Unproject(screenNear, 0.0f, 0.0f,
            static_cast<float>(m_width), static_cast<float>(m_height), 0.0f, 1.0f,
            m_pickProjection, m_pickView, XMMatrixIdentity());
        const XMVECTOR farPoint = XMVector3Unproject(screenFar, 0.0f, 0.0f,
            static_cast<float>(m_width), static_cast<float>(m_height), 0.0f, 1.0f,
            m_pickProjection, m_pickView, XMMatrixIdentity());
        const XMVECTOR rayDirection = XMVector3Normalize(XMVectorSubtract(farPoint, nearPoint));
        float nearestDistance = (std::numeric_limits<float>::max)();
        Scene::EntityId nearestEntity = 0;
        Transform::TransformSystem transformSystem(m_sceneForPicking->world);
        for (const auto& entity : m_sceneForPicking->world.GetEntities())
        {
            if (!entity.enabled) continue;
            Transform::WorldTransform transform{};
            try
            {
                if (!transformSystem.GetWorld(entity.id, transform)) continue;
            }
            catch (...) { continue; }
            const auto& m = transform.matrix;
            const float sx = std::sqrt(m[0]*m[0] + m[4]*m[4] + m[8]*m[8]);
            const float sy = std::sqrt(m[1]*m[1] + m[5]*m[5] + m[9]*m[9]);
            const float sz = std::sqrt(m[2]*m[2] + m[6]*m[6] + m[10]*m[10]);
            const auto* model = m_sceneForPicking->world.GetComponent<Scene::ModelComponent>(entity.id);
            const auto modelMesh = model ? m_modelPickMeshes.find(model->assetGuid) : m_modelPickMeshes.end();
            if (model && modelMesh != m_modelPickMeshes.end() && modelMesh->second &&
                modelMesh->second->indices.size() >= 3)
            {
                const auto& mesh = *modelMesh->second;
                XMFLOAT3 rayOrigin{}, rayDirectionFloat{};
                XMStoreFloat3(&rayOrigin, nearPoint);
                XMStoreFloat3(&rayDirectionFloat, rayDirection);
                const Scene::Ray3 ray{{rayOrigin.x, rayOrigin.y, rayOrigin.z},
                    {rayDirectionFloat.x, rayDirectionFloat.y, rayDirectionFloat.z}};
                const auto worldPoint = [&m](const Project::MeshVertex& vertex) noexcept
                {
                    const float px = vertex.position[0], py = vertex.position[1], pz = vertex.position[2];
                    return std::array<float, 3>{
                        m[0]*px + m[1]*py + m[2]*pz + m[3],
                        m[4]*px + m[5]*py + m[6]*pz + m[7],
                        m[8]*px + m[9]*py + m[10]*pz + m[11]};
                };
                for (std::size_t triangle = 0; triangle + 2 < mesh.indices.size(); triangle += 3)
                {
                    const auto i0 = mesh.indices[triangle], i1 = mesh.indices[triangle + 1], i2 = mesh.indices[triangle + 2];
                    if (i0 >= mesh.vertices.size() || i1 >= mesh.vertices.size() || i2 >= mesh.vertices.size()) continue;
                    const auto v0 = worldPoint(mesh.vertices[i0]);
                    const auto v1 = worldPoint(mesh.vertices[i1]);
                    const auto v2 = worldPoint(mesh.vertices[i2]);
                    float distance = 0.0f;
                    if (Scene::IntersectRayTriangle(ray, v0, v1, v2, distance) && distance < nearestDistance)
                    {
                        nearestDistance = distance;
                        nearestEntity = entity.id;
                    }
                }
                continue;
            }

            std::array<float, 3> localCenter{};
            float localRadius = 0.75f;
            if (model)
            {
                const auto bounds = m_modelPickBounds.find(model->assetGuid);
                if (bounds != m_modelPickBounds.end())
                {
                    localCenter = bounds->second.center;
                    localRadius = bounds->second.radius;
                }
            }
            const XMVECTOR center = XMVectorSet(
                m[0]*localCenter[0] + m[1]*localCenter[1] + m[2]*localCenter[2] + m[3],
                m[4]*localCenter[0] + m[5]*localCenter[1] + m[6]*localCenter[2] + m[7],
                m[8]*localCenter[0] + m[9]*localCenter[1] + m[10]*localCenter[2] + m[11], 1.0f);
            const float radius = localRadius * (std::max)({sx, sy, sz, 0.001f});
            const XMVECTOR offset = XMVectorSubtract(nearPoint, center);
            const float b = XMVectorGetX(XMVector3Dot(offset, rayDirection));
            const float c = XMVectorGetX(XMVector3Dot(offset, offset)) - radius * radius;
            const float discriminant = b * b - c;
            if (discriminant < 0.0f) continue;
            const float distance = -b - std::sqrt(discriminant);
            const float hitDistance = distance >= 0.0f ? distance : -b + std::sqrt(discriminant);
            if (hitDistance >= 0.0f && hitDistance < nearestDistance)
            {
                nearestDistance = hitDistance;
                nearestEntity = entity.id;
            }
        }
        return nearestEntity;
    }

    bool D3D11Viewport::PickModelElement(const int x,const int y,const bool additive) noexcept
    {
        if(!m_modelingMesh || m_modelingMesh->vertices.empty())return false;
        constexpr float radius=14.0f;
        float best=radius;std::uint32_t bestIndex=0;bool found=false;
        const auto mode=m_modelingMesh->GetSelectionMode();
        const auto distance=[&](const Modeling::Vec3& p){float sx=0,sy=0,z=0;if(!ProjectModelPoint(p,sx,sy,z))return radius+1;return std::sqrt((sx-x)*(sx-x)+(sy-y)*(sy-y));};
        if(mode==Modeling::SelectionMode::Vertex){
            for(std::uint32_t i=0;i<m_modelingMesh->vertices.size();++i){const float d=distance(m_modelingMesh->vertices[i].position);if(d<best){best=d;bestIndex=i;found=true;}}
            if(found)m_modelingMesh->SelectVertex(bestIndex,additive);
        } else if(mode==Modeling::SelectionMode::Edge){
            for(std::uint32_t i=0;i<m_modelingMesh->edges.size();++i){
                const auto e=m_modelingMesh->edges[i];
                if(e.a>=m_modelingMesh->vertices.size() || e.b>=m_modelingMesh->vertices.size()) continue;
                float ax,ay,az,bx,by,bz;
                if(!ProjectModelPoint(m_modelingMesh->vertices[e.a].position,ax,ay,az)||!ProjectModelPoint(m_modelingMesh->vertices[e.b].position,bx,by,bz))continue;
                const float vx=bx-ax,vy=by-ay,len=vx*vx+vy*vy;
                const float t=len>0?(std::clamp)(((x-ax)*vx+(y-ay)*vy)/len,0.0f,1.0f):0.0f;
                const float d=std::sqrt((ax+t*vx-x)*(ax+t*vx-x)+(ay+t*vy-y)*(ay+t*vy-y));
                if(d<best){best=d;bestIndex=i;found=true;}
            }
            if(found)m_modelingMesh->SelectEdge(bestIndex,additive);
        } else {
            // Test the actual projected face triangles, not their centroids. Interpolated
            // clip-space depth resolves overlapping faces in favor of the visible surface.
            float nearestDepth = (std::numeric_limits<float>::max)();
            for (std::uint32_t faceIndex = 0; faceIndex < m_modelingMesh->faces.size(); ++faceIndex)
            {
                const auto& face = m_modelingMesh->faces[faceIndex];
                if (face.vertices.size() < 3 ||
                    std::any_of(face.vertices.begin(), face.vertices.end(),
                        [this](const std::uint32_t index) { return index >= m_modelingMesh->vertices.size(); }))
                    continue;
                float ax=0, ay=0, az=0;
                if (!ProjectModelPoint(m_modelingMesh->vertices[face.vertices[0]].position, ax, ay, az)) continue;
                for (std::size_t corner = 1; corner + 1 < face.vertices.size(); ++corner)
                {
                    float bx=0, by=0, bz=0, cx=0, cy=0, cz=0;
                    if (!ProjectModelPoint(m_modelingMesh->vertices[face.vertices[corner]].position, bx, by, bz) ||
                        !ProjectModelPoint(m_modelingMesh->vertices[face.vertices[corner+1]].position, cx, cy, cz)) continue;
                    const float denominator = (by-cy)*(ax-cx) + (cx-bx)*(ay-cy);
                    if (std::abs(denominator) < 1.0e-6f) continue;
                    const float u = ((by-cy)*(static_cast<float>(x)-cx) + (cx-bx)*(static_cast<float>(y)-cy)) / denominator;
                    const float v = ((cy-ay)*(static_cast<float>(x)-cx) + (ax-cx)*(static_cast<float>(y)-cy)) / denominator;
                    const float w = 1.0f-u-v;
                    if (u < -1.0e-4f || v < -1.0e-4f || w < -1.0e-4f) continue;
                    const float depth = u*az + v*bz + w*cz;
                    if (depth < nearestDepth)
                    {
                        nearestDepth = depth;
                        bestIndex = faceIndex;
                        found = true;
                    }
                }
            }
            if (found) m_modelingMesh->SelectFace(bestIndex, additive);
        }
        return found;
    }

    bool D3D11Viewport::CreateDeviceAndSwapChain() noexcept { return m_core.Initialize(m_window,m_width,m_height); }

    void D3D11Viewport::CancelActiveInteraction() noexcept
    {
        if (m_modelDragging && m_modelingMesh)
        {
            *m_modelingMesh = m_dragBefore;
            m_editableMeshDirty = true;
        }
        if (m_entityTransformDragging && m_sceneForPicking &&
            m_sceneForPicking->world.FindEntity(m_selectedSceneEntity))
        {
            if (auto* transform = m_sceneForPicking->world.GetComponent<Scene::TransformComponent>(m_selectedSceneEntity))
            {
                *transform = m_entityTransformBefore;
                m_sceneForPicking->world.NotifyEntityChanged(m_selectedSceneEntity);
                m_sceneForPicking->world.NotifyComponentChanged<Scene::TransformComponent>(m_selectedSceneEntity);
            }
        }
        m_orbitDragging = false;
        m_modelDragging = false;
        m_boxSelecting = false;
        m_dragAxis = -1;
        m_entityTransformDragging = false;
        m_entityTransformAxis = -1;
        m_rightClickCandidate = false;
        m_rightButtonDragged = false;
    }

    

    

    

    

    

    



    void D3D11Viewport::UpdatePreviewCamera(const Project::MeshAsset* mesh) noexcept
    {
        if (!mesh || mesh->vertices.empty())
        {
            m_cameraFocus = XMFLOAT3{0.0f, 0.0f, 0.0f};
            m_previewCameraRadius = 0.0f;
            m_previewCameraFit = false;
            m_cameraDistance = 7.0f;
            return;
        }

        float minimum[3]{
            (std::numeric_limits<float>::max)(),
            (std::numeric_limits<float>::max)(),
            (std::numeric_limits<float>::max)()
        };
        float maximum[3]{
            (std::numeric_limits<float>::lowest)(),
            (std::numeric_limits<float>::lowest)(),
            (std::numeric_limits<float>::lowest)()
        };
        for (const auto& vertex : mesh->vertices)
        {
            for (int axis = 0; axis < 3; ++axis)
            {
                const float coordinate = vertex.position[axis];
                if (!std::isfinite(coordinate))
                {
                    m_previewCameraFit = false;
                    return;
                }
                minimum[axis] = (std::min)(minimum[axis], coordinate);
                maximum[axis] = (std::max)(maximum[axis], coordinate);
            }
        }

        m_cameraFocus = XMFLOAT3{
            minimum[0] * 0.5f + maximum[0] * 0.5f,
            minimum[1] * 0.5f + maximum[1] * 0.5f,
            minimum[2] * 0.5f + maximum[2] * 0.5f
        };
        float radiusSquared = 0.0f;
        for (const auto& vertex : mesh->vertices)
        {
            const float dx = vertex.position[0] - m_cameraFocus.x;
            const float dy = vertex.position[1] - m_cameraFocus.y;
            const float dz = vertex.position[2] - m_cameraFocus.z;
            radiusSquared = (std::max)(radiusSquared, dx * dx + dy * dy + dz * dz);
        }
        if (!std::isfinite(radiusSquared))
        {
            m_previewCameraFit = false;
            return;
        }
        m_previewCameraRadius = (std::max)(std::sqrt(radiusSquared), 1.0e-3f);
        const float aspect = m_height > 0
            ? static_cast<float>((std::max)(m_width, 1U)) / static_cast<float>(m_height) : 1.0f;
        constexpr float verticalHalfFov = 0.3926990817f;
        const float horizontalHalfFov = std::atan(std::tan(verticalHalfFov) * aspect);
        const float limitingHalfFov = (std::min)(verticalHalfFov, horizontalHalfFov);
        m_cameraDistance = m_previewCameraRadius / std::sin(limitingHalfFov) * 1.15f;
        m_cameraDistance = (std::clamp)(m_cameraDistance, 1.0e-3f, 1.0e6f);
        m_previewCameraFit = true;
    }

    bool D3D11Viewport::SetPreviewMesh(std::shared_ptr<const Project::MeshAsset> mesh) noexcept
    {
        if (!m_sceneRenderer.SetPreviewMesh(mesh)) return false;
        UpdatePreviewCamera(mesh.get());
        return true;
    }
    bool D3D11Viewport::SetModelAsset(const std::string& assetGuid, std::shared_ptr<const Project::MeshAsset> mesh) noexcept
    {
        if (assetGuid.empty() || !mesh || mesh->vertices.empty() ||
            !m_sceneRenderer.SetModelAsset(assetGuid, mesh)) return false;
        ModelPickBounds bounds{};
        float minimum[3]{(std::numeric_limits<float>::max)(), (std::numeric_limits<float>::max)(), (std::numeric_limits<float>::max)()};
        float maximum[3]{(std::numeric_limits<float>::lowest)(), (std::numeric_limits<float>::lowest)(), (std::numeric_limits<float>::lowest)()};
        for (const auto& vertex : mesh->vertices)
            for (int axis = 0; axis < 3; ++axis)
            {
                minimum[axis] = (std::min)(minimum[axis], vertex.position[axis]);
                maximum[axis] = (std::max)(maximum[axis], vertex.position[axis]);
            }
        for (int axis = 0; axis < 3; ++axis) bounds.center[axis] = (minimum[axis] + maximum[axis]) * 0.5f;
        float radiusSquared = 0.0f;
        for (const auto& vertex : mesh->vertices)
        {
            const float dx = vertex.position[0] - bounds.center[0];
            const float dy = vertex.position[1] - bounds.center[1];
            const float dz = vertex.position[2] - bounds.center[2];
            radiusSquared = (std::max)(radiusSquared, dx*dx + dy*dy + dz*dz);
        }
        bounds.radius = std::sqrt(radiusSquared);
        try
        {
            m_modelPickBounds.insert_or_assign(assetGuid, bounds);
            m_modelPickMeshes.insert_or_assign(assetGuid, std::move(mesh));
        }
        catch (...) { return false; }
        return true;
    }
    void D3D11Viewport::ClearModelAssets() noexcept
    {
        m_sceneRenderer.ClearModelAssets();
        m_modelPickBounds.clear();
        m_modelPickMeshes.clear();
    }

    void D3D11Viewport::Resize(const int width, const int height) noexcept
    {
        if (width <= 0 || height <= 0) return;
        m_minimized = false;
        const UINT requestedWidth = static_cast<UINT>(width);
        const UINT requestedHeight = static_cast<UINT>(height);

        if (m_core.IsDeviceLost() && !m_core.RecoverDevice()) return;
        if (!IsReady()) return;

        if (!m_core.Resize(requestedWidth, requestedHeight))
        {
            if (!m_core.IsDeviceLost() || !m_core.RecoverDevice() ||
                !m_core.Resize(requestedWidth, requestedHeight))
                return;
        }

        m_width = requestedWidth;
        m_height = requestedHeight;
        m_hasPickMatrices = false;
    }

    

    void D3D11Viewport::RenderEditorOverlay(const XMMATRIX& view, const XMMATRIX& projection) noexcept
    {
        constexpr UINT stride = sizeof(Vertex);
        constexpr UINT offset = 0;
        // Screen-visible three-axis transform gizmo at the active component selection.
        if (m_modelingMesh)
        {
            const auto selected = CollectSelectedVertices(*m_modelingMesh);
            if(!selected.empty())
            {
                Modeling::Vec3 center{}; for(auto i:selected) if(i<m_modelingMesh->vertices.size()) center=center+m_modelingMesh->vertices[i].position;
                center=center*(1.0f/static_cast<float>(selected.size()));
                Modeling::Vec3 minimum{(std::numeric_limits<float>::max)(),(std::numeric_limits<float>::max)(),(std::numeric_limits<float>::max)()};
                Modeling::Vec3 maximum{(std::numeric_limits<float>::lowest)(),(std::numeric_limits<float>::lowest)(),(std::numeric_limits<float>::lowest)()};
                for(const auto& v:m_modelingMesh->vertices){minimum.x=(std::min)(minimum.x,v.position.x);minimum.y=(std::min)(minimum.y,v.position.y);minimum.z=(std::min)(minimum.z,v.position.z);maximum.x=(std::max)(maximum.x,v.position.x);maximum.y=(std::max)(maximum.y,v.position.y);maximum.z=(std::max)(maximum.z,v.position.z);}
                const float extent=(std::max)({maximum.x-minimum.x,maximum.y-minimum.y,maximum.z-minimum.z});
                const XMFLOAT3 origin{center.x, center.y, center.z};
                const float length = (std::max)(extent * 0.36f, 1.0e-3f);
                const Vertex gizmoVertices[]{
                    {origin,{1.0f,0.18f,0.16f}},{{origin.x+length,origin.y,origin.z},{1.0f,0.18f,0.16f}},
                    {origin,{0.20f,1.0f,0.30f}},{{origin.x,origin.y+length,origin.z},{0.20f,1.0f,0.30f}},
                    {origin,{0.20f,0.48f,1.0f}},{{origin.x,origin.y,origin.z+length},{0.20f,0.48f,1.0f}}
                };
                D3D11_BUFFER_DESC desc{};desc.ByteWidth=sizeof(gizmoVertices);desc.Usage=D3D11_USAGE_DEFAULT;desc.BindFlags=D3D11_BIND_VERTEX_BUFFER;
                D3D11_SUBRESOURCE_DATA data{};data.pSysMem=gizmoVertices;
                ComPtr<ID3D11Buffer> gizmoBuffer;
                if(m_core.CreateBuffer(desc,&data,&gizmoBuffer))
                {
                    const MatrixConstants constants{XMMatrixTranspose(view*projection)};
                    m_core.Context()->UpdateSubresource(m_editorOverlayConstantBuffer.Get(),0,nullptr,&constants,0,0);
                    ID3D11Buffer* buffer=gizmoBuffer.Get();m_core.Context()->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
                    m_core.Context()->IASetVertexBuffers(0,1,&buffer,&stride,&offset);m_core.Context()->IASetIndexBuffer(nullptr,DXGI_FORMAT_R16_UINT,0);
                    m_core.Context()->Draw(6,0);
                }
            }
        }
        if (!m_modelingMesh && m_sceneForPicking && m_selectedSceneEntity &&
            m_sceneForPicking->world.FindEntity(m_selectedSceneEntity))
        {
            Transform::TransformSystem transformSystem(m_sceneForPicking->world);
            Transform::WorldTransform worldTransform{};
            try
            {
                if (transformSystem.GetWorld(m_selectedSceneEntity, worldTransform))
                {
                const XMMATRIX world = XMMatrixSet(
                    worldTransform.matrix[0], worldTransform.matrix[1], worldTransform.matrix[2], worldTransform.matrix[3],
                    worldTransform.matrix[4], worldTransform.matrix[5], worldTransform.matrix[6], worldTransform.matrix[7],
                    worldTransform.matrix[8], worldTransform.matrix[9], worldTransform.matrix[10], worldTransform.matrix[11],
                    worldTransform.matrix[12], worldTransform.matrix[13], worldTransform.matrix[14], worldTransform.matrix[15]);
                const XMVECTOR center = XMVector3TransformCoord(XMVectorZero(), world);
                const float length = (std::clamp)(m_cameraDistance * 0.18f, 0.65f, 1.8f);
                const XMFLOAT3 origin{XMVectorGetX(center), XMVectorGetY(center), XMVectorGetZ(center)};
                const XMVECTOR axes[3]{
                    XMVector3Normalize(XMVectorSet(worldTransform.matrix[0], worldTransform.matrix[4], worldTransform.matrix[8], 0.0f)),
                    XMVector3Normalize(XMVectorSet(worldTransform.matrix[1], worldTransform.matrix[5], worldTransform.matrix[9], 0.0f)),
                    XMVector3Normalize(XMVectorSet(worldTransform.matrix[2], worldTransform.matrix[6], worldTransform.matrix[10], 0.0f))};
                const auto xTip = XMVectorAdd(center, XMVectorScale(axes[0], length));
                const auto yTip = XMVectorAdd(center, XMVectorScale(axes[1], length));
                const auto zTip = XMVectorAdd(center, XMVectorScale(axes[2], length));
                const Vertex vertices[]{
                    {origin,{1.0f,0.18f,0.16f}}, {{XMVectorGetX(xTip),XMVectorGetY(xTip),XMVectorGetZ(xTip)},{1.0f,0.18f,0.16f}},
                    {origin,{0.20f,1.0f,0.30f}}, {{XMVectorGetX(yTip),XMVectorGetY(yTip),XMVectorGetZ(yTip)},{0.20f,1.0f,0.30f}},
                    {origin,{0.20f,0.48f,1.0f}}, {{XMVectorGetX(zTip),XMVectorGetY(zTip),XMVectorGetZ(zTip)},{0.20f,0.48f,1.0f}}
                };
                D3D11_BUFFER_DESC desc{}; desc.ByteWidth=sizeof(vertices); desc.Usage=D3D11_USAGE_DEFAULT; desc.BindFlags=D3D11_BIND_VERTEX_BUFFER;
                D3D11_SUBRESOURCE_DATA data{}; data.pSysMem=vertices;
                ComPtr<ID3D11Buffer> buffer;
                if (m_core.CreateBuffer(desc,&data,&buffer))
                {
                    const MatrixConstants constants{XMMatrixTranspose(view*projection)};
                    m_core.Context()->UpdateSubresource(m_editorOverlayConstantBuffer.Get(),0,nullptr,&constants,0,0);
                    ID3D11Buffer* raw=buffer.Get();
                    m_core.Context()->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
                    m_core.Context()->IASetVertexBuffers(0,1,&raw,&stride,&offset);
                    m_core.Context()->IASetIndexBuffer(nullptr,DXGI_FORMAT_R16_UINT,0);
                    m_core.Context()->Draw(6,0);
                }
                }
            }
            catch (...) { /* Picking overlay is optional when transform evaluation fails. */ }
        }
    }

    void D3D11Viewport::Render(Scene::Scene* scene) noexcept
    {
        if (m_minimized)
        {
            m_sceneForPicking = nullptr;
            m_hasPickMatrices = false;
            return;
        }
        if (m_core.IsDeviceLost()) (void)m_core.RecoverDevice();
        m_sceneForPicking = scene;
        m_hasPickMatrices = false;
        if (!IsReady() || m_width == 0 || m_height == 0) return;

        if (m_editableMeshDirty) UpdateEditableMeshPreview();
        constexpr float clearColor[]{0.075f, 0.090f, 0.125f, 1.0f};
        if (!m_core.BeginFrame(clearColor)) return;

        const float viewportAspect = static_cast<float>(m_width) / static_cast<float>(m_height);
        const float horizontalDistance = m_cameraDistance * std::cos(m_cameraPitch);
        const XMVECTOR focus = XMLoadFloat3(&m_cameraFocus);
        const XMVECTOR eye = XMVectorAdd(focus, XMVectorSet(
            std::sin(m_cameraYaw) * horizontalDistance,
            std::sin(m_cameraPitch) * m_cameraDistance,
            -std::cos(m_cameraYaw) * horizontalDistance, 0.0f));
        const XMVECTOR up = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
        const float nearPlane = m_previewCameraFit
            ? (std::max)(0.001f, m_cameraDistance - m_previewCameraRadius * 1.5f) : 0.1f;
        const float farPlane = m_previewCameraFit
            ? (std::max)(nearPlane + 1.0f, m_cameraDistance + m_previewCameraRadius * 2.5f) : 100.0f;
        XMMATRIX view = XMMatrixLookAtLH(eye, focus, up);
        XMMATRIX projection = XMMatrixPerspectiveFovLH(
            XMConvertToRadians(45.0f), viewportAspect, nearPlane, farPlane);
        // Runtime CameraSystem stores matrices in the scene column-vector convention.
        if (scene && !m_modelingMesh)
        {
            const Scene::EntityId cameraId = Runtime::SelectPrimaryCamera(scene->world);
            const auto* camera = cameraId ? scene->world.GetComponent<Runtime::CameraComponent>(cameraId) : nullptr;
            if (camera && camera->matricesValid)
            {
                const auto& v = camera->view; const auto& p = camera->projection;
                view = XMMatrixTranspose(XMMatrixSet(v[0],v[1],v[2],v[3],v[4],v[5],v[6],v[7],v[8],v[9],v[10],v[11],v[12],v[13],v[14],v[15]));
                projection = XMMatrixTranspose(XMMatrixSet(p[0],p[1],p[2],p[3],p[4],p[5],p[6],p[7],p[8],p[9],p[10],p[11],p[12],p[13],p[14],p[15]));
                projection.r[0] = XMVectorSet(camera->projection[5] / viewportAspect, 0.0f, 0.0f, 0.0f);
            }
        }

        m_pickView = view;
        m_pickProjection = projection;
        m_hasPickMatrices = scene != nullptr;
        std::shared_ptr<const Media::DecodedSample> pendingFrame;
        {
            std::scoped_lock lock(m_videoFrameMutex);
            pendingFrame.swap(m_pendingVideoFrame);
        }
        if (pendingFrame) (void)m_videoPresenter.Upload(*pendingFrame);
        if (m_videoPresenter.HasFrame()) (void)m_videoPresenter.Render();
        m_sceneRenderer.RenderScene(scene, view, projection, m_modelingMesh != nullptr, m_rotation);
        RenderEditorOverlay(view, projection);
        (void)m_core.Present(m_vsync);
        m_rotation += 0.008f;
    }

    void D3D11Viewport::Destroy() noexcept
    {
        CancelActiveInteraction();
        m_sceneForPicking = nullptr;
        m_hasPickMatrices = false;
        m_modelingMesh = nullptr;
        m_selectedSceneEntity = 0;
        m_modelDragging = false;
        m_boxSelecting = false;
        m_entityTransformDragging = false;
        m_orbitDragging = false;
        m_modelPickBounds.clear();
        m_modelPickMeshes.clear();
        m_minimized = false;
        m_modelingUndo.Clear();
        m_sceneRenderer.Shutdown();
        m_videoPresenter.Shutdown();
        {
            std::scoped_lock lock(m_videoFrameMutex);
            m_pendingVideoFrame.reset();
        }
        m_editorOverlayConstantBuffer.Reset();
        m_core.Shutdown();
        if (m_deviceResourceCallbackId != 0)
        {
            m_core.UnregisterDeviceResourceCallbacks(m_deviceResourceCallbackId);
            m_deviceResourceCallbackId = 0;
        }
        if (m_window)
        {
            DestroyWindow(m_window);
            m_window = nullptr;
        }
    }
}
