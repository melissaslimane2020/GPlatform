# قائمة تعديلات نظام 3D المطلوبة

> المستودع: `melissaslimane2020/GPlatform`  
> الفرع: `main`  
> مرجع القائمة: `f793ff2aebb56af78811bc1bd133b16a14139bf6`  
> **التنسيق:** المستوى — الملف — المشكلة — الحل المطلوب.

## P0 — إصلاحات تمنع صحة العرض الحالي

- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/ModelRendering/src/Renderer/D3D11SceneRenderer.cpp` — يتم تطبيع أبعاد Mesh أثناء رفعه إلى GPU وتغيير مقياس الأصل — أزل التطبيع من مسار Runtime، واحتفظ بحجم Mesh الأصلي، واجعل ملاءمة النموذج للكاميرا مسؤولية Camera/Preview فقط.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/ModelRendering/src/Renderer/D3D11SceneRenderer.cpp` — إنشاء Cube ثابت داخل Renderer يخلط موارد الاختبار بموارد الإنتاج — انقل Cube إلى DebugGeometry أو TestFixtures، واجعل Renderer يرسم Mesh المسجل فقط.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/ModelRendering/src/Renderer/D3D11SceneRenderer.cpp` — استخدام Normal لإنتاج لون Vertex بدل حساب إضاءة سطح — مرّر Normal وTangent إلى Vertex/Pixel Shader، واستخدم Normal Matrix، واحسب الإضاءة في Pixel Shader.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/ModelRendering/CMakeLists.txt` — الاعتماد على `${PROJECT_SOURCE_DIR}/include` يخرق ملكية واجهات الأنظمة — احذف المسار العام، وأضف فقط include directories المملوكة التي يحتاجها target، ثم أصلح جميع المستهلكين.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/ModelRendering/include/GPlatform/Renderer/D3D11SceneRenderer.hpp` — واجهة Renderer مرتبطة مباشرة بتفاصيل D3D11 ولا تقدم عقد Scene محايدًا — افصل واجهة SceneRenderer المحايدة عن تنفيذ D3D11، واجعل D3D11 implementation خلفها.
- **Level 3** — `Levels/Level_3_3D_World_and_Scenes/TransformSystem/include/GPlatform/Scene/TransformSystem.hpp` — لا يوجد عقد موحد مثبت للتحويلات الهرمية وتحديث الأبناء — أضف قواعد parent/child، ومنع الدورات، وdirty propagation، وحساب world matrix، واختبارات تغيير/حذف الأب.
- **Level 3** — `Levels/Level_3_3D_World_and_Scenes/SceneRuntimeSynchronization/CMakeLists.txt` — لا يوجد عقد Render Snapshot ثابت ومحدد للـ Renderer — أضف `RenderSnapshot.hpp` و`RenderSnapshotBuilder.cpp` لتوليد snapshot immutable يتضمن entity handle وworld matrix وmesh/material references وbounds.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/SceneRendering/CMakeLists.txt` — لا توجد وحدة مشتركة مثبتة لاستخراج Render Items من Scene Snapshot — أنشئ target `GPlatformSceneRendering` يستهلك RenderSnapshot ويولد RenderItems دون استدعاء D3D11/Vulkan أو تعديل World.
- **Level 2** — `Levels/Level_2_Project_Asset_Content_Management/AssetCooking/3D/MeshCooker/CMakeLists.txt` — لا يوجد عقد cooked mesh موحد يربط CIR بالـ Renderer — أنشئ MeshCooker يحول CIR إلى runtime mesh artifact بإصدار schema ثابت ويحتفظ بالـ positions/normals/tangents/UVs/indices/submeshes/bounds.
- **Level 2** — `Levels/Level_2_Project_Asset_Content_Management/AssetCooking/3D/MaterialCooker/CMakeLists.txt` — لا يوجد artifact موحد يحفظ خصائص PBR التي يوفرها CIR — أنشئ MaterialCooker يحفظ baseColor/metallic/roughness/normal/occlusion/emissive/alpha mode/texture references/color spaces.
- **Level 2** — `Levels/Level_2_Project_Asset_Content_Management/AssetCooking/3D/TextureCooker/CMakeLists.txt` — لا توجد مرحلة موحدة لإنتاج Texture runtime formats — أضف فك الصور والتحقق منها وتوليد mipmaps واختيار format وضغط مناسب للمنصة وتسجيل sRGB/linear.
- **Level 2** — `Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/tests/CIRImportServiceTests.cpp` — لا يوجد إثبات آلي لعدم فقد خصائص CIR المهمة — أضف fixtures واختبارات round-trip للتحقق من hierarchy وPBR textures وtangents وskin وmorph وanimation channels.

## P1 — إكمال خط العرض الأساسي

- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/Camera/CMakeLists.txt` — لا يوجد عقد Camera موحد قابل للاستهلاك من كل Backend — أنشئ Camera projection/view contract يدعم perspective وorthographic وaspect ratio وnear/far validation.
- **Level 3** — `Levels/Level_3_3D_World_and_Scenes/CameraComponents/CameraComponent.hpp` — لا يوجد موضع موحد مثبت لحالة كاميرا المشهد — أضف CameraComponent إلى Scene/ECS مع بيانات projection والـ enabled/priority دون وضع حسابات GPU فيه.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/Camera/CameraEvaluator.cpp` — اختلافات projection بين D3D وVulkan وGLES قد تنتج قلب Y أو اختلاف depth — وحّد coordinate/depth conventions، وأضف تحويل backend صريحًا واختبارات مصفوفات.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/Materials/MaterialSystem.hpp` — لا يوجد نظام Material runtime يستهلك PBR properties — أنشئ MaterialSystem موحدًا وGPU material layout/version، واربطه بـ ShaderPipeline.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/ModelRendering/Shaders/PBRVertex.hlsl` — لا يوجد مسار shader PBR مكتمل — أضف vertex shader يمرر world position وnormal/tangent وUV ويدعم normal transform.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/ModelRendering/Shaders/PBRPixel.hlsl` — shader العرض الحالي لا يطبق metallic/roughness/normal/emissive — أضف BRDF موثقًا واستهلاك خرائط PBR وalpha modes مع اختبارات مرجعية.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/Lighting/LightingSystem.hpp` — لا يوجد عقد إضاءة موحد — أضف directional/point/spot lights وattenuation وlight limits وGPU upload contract.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/Shadows/ShadowRenderer.hpp` — لا يوجد Shadow pass متكامل — أضف shadow maps وlight-space matrices وbias/filtering وموارد depth مستقلة.
- **Level 6** — `Levels/Level_6_Game_Runtime_and_Execution/AnimationRuntime/AnimationEvaluator.cpp` — بيانات Animation الموجودة في CIR لا تملك مسار Runtime مثبتًا — أضف clip sampling وinterpolation وblend state وroot motion وanimation events.
- **Level 2** — `Levels/Level_2_Project_Asset_Content_Management/AssetCooking/3D/SkeletonCooker/SkeletonCooker.cpp` — لا يوجد cooked skeleton artifact مثبت — حوّل bone hierarchy وinverse bind matrices وjoint weights إلى schema بإصدار واختبارات صلاحية.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/ModelRendering/Animation/SkinningPass.cpp` — لا يوجد skinning GPU path مثبت في D3D11 scene renderer — أضف bone palette upload وskinning shader وحدود bone count وCPU fallback واختبار pose.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/ModelRendering/Animation/MorphTargetPass.cpp` — morph targets المستوردة لا تطبق على Mesh وقت الرسم — أضف morph weights وتطبيق position/normal/tangent deltas وتحديث bounds.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/RenderGraph/RenderGraph.hpp` — لا يوجد Render Graph موحد لإدارة ترتيب passes واعتماديات الموارد — أنشئ graph يعرّف resources وpasses وread/write dependencies وbarriers والتحقق من الدورات.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/Visibility/FrustumCulling.cpp` — لا يوجد مسار culling عام مثبت قبل draw submission — أضف frustum tests باستخدام bounds من RenderItems، واختبر حدود الكاميرا والتحويلات.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/Submission/RenderQueueBuilder.cpp` — لا يوجد تجميع وفرز موحد لعناصر الرسم — أنشئ opaque/transparent queues مع sorting حسب pipeline/material/depth واحفظ ترتيب الشفافية.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/Diagnostics/Profiling/GpuProfiler.cpp` — لا يوجد قياس GPU pass timings موحد مثبت — أضف timestamp queries لكل pass وسجل CPU/GPU frame metrics دون خلطهما.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/Viewport3D/src/D3D11Viewport.cpp` — لا يوجد عقد Picking عام يربط موضع الشاشة بالكيان — أضف ID/depth picking مع generation-safe Entity handles واختبار حذف الكيان أثناء/بعد الالتقاط.
- **Level 10** — `Levels/Level_10_Studio_Interface_and_User_Experience/ViewportTools/TransformGizmoController.cpp` — لا يوجد مسار أدوات تحرير واضح مبني على Scene/Geometry contracts — أضف translate/rotate/scale gizmos، واربط كل تعديل بأوامر Undo/Redo بدل تعديل Renderer مباشرة.

## P2 — إكمال Backends وتكافؤها

- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/Direct3D12Backend/include/GPlatform/Rendering/D3D12Backend.hpp` — Backend يركز على Buffer/Fence ولا يوفر موارد الرسم الكاملة — أضف Texture/Image وViews وSamplers وDescriptor heaps وresource barriers وpipeline state.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/Direct3D12Backend/Presentation/D3D12Swapchain.cpp` — لا يوجد مسار تقديم إطار D3D12 مثبت — أضف DXGI swapchain وbackbuffer/depth management وresize/present/device-loss handling.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/Direct3D12Backend/Pipelines/D3D12GraphicsPipeline.cpp` — لا يوجد Graphics Pipeline متكامل — أضف root signature وPSO وshader bytecode validation وvertex input/blend/depth/raster states.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/VulkanBackend/Resources/VulkanMeshResources.cpp` — Backend Android لا يثبت وجود Mesh resource path — أضف vertex/index buffers وmemory allocation وupload staging وresource lifetime.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/VulkanBackend/Pipelines/VulkanGraphicsPipeline.cpp` — إنشاء shader modules لا يكفي لرسم Mesh — أضف descriptor layouts وpipeline layout وgraphics pipeline وrendering attachments وdraw commands.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/VulkanBackend/SceneRendering/VulkanSceneRenderer.cpp` — لا يوجد SceneRenderer يستهلك RenderItems على Vulkan — نفذ mesh/material/camera draw path باستخدام العقد المشتركة نفسها التي يستخدمها D3D11.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/OpenGLESBackend/SceneRendering/GLESSceneRenderer.cpp` — لا يوجد GLES scene renderer مثبت — أنشئ backend يرسم Mesh وTexture وMaterial وDepth ويستهلك RenderItems المشتركة.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/ShaderPipeline/Reflection/ShaderReflection.cpp` — لا يوجد تحقق موحد من توافق shader مع Material/Backend bindings — أضف reflection validation للـ inputs وuniforms/descriptors وresource formats وABI version.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/ColorPipeline/ColorSpaceNegotiation.cpp` — capability flags لا تثبت HDR presentation — أضف swapchain format/color-space negotiation وlinear HDR target وtone mapping واختبار SDR/HDR.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/PostProcessing/PostProcessGraph.cpp` — لا يوجد post-processing graph مكتمل — أضف exposure وtone mapping وbloom وcolor grading وanti-aliasing كـ passes قابلة للتشغيل والإيقاف.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/Instancing/InstancedDrawBuilder.cpp` — لا يوجد مسار instancing عام مثبت — أضف per-instance transforms/material grouping وinstance buffer وdraw instanced على backends المدعومة.
- **Level 2** — `Levels/Level_2_Project_Asset_Content_Management/AssetCooking/3D/LODCooker/LODCooker.cpp` — لا يوجد LOD artifact generation موحد — أضف توليد LODs وحفظ thresholds وbounds وmesh error metadata.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/LOD/LODSelector.cpp` — لا يوجد اختيار LOD runtime — اختر مستوى التفاصيل حسب screen-space error والمسافة وميزانية الأداء.
- **Level 3** — `Levels/Level_3_3D_World_and_Scenes/WorldStreaming/SpatialIndex/WorldSpatialIndex.cpp` — لا يوجد عقد spatial index موحد يربط world streaming بالـ visibility — أضف spatial cells/bounds queries وربطًا بالـ streaming دون أي اعتماد GPU.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/ResourceStreaming/ResidencyManager.cpp` — لا توجد سياسة GPU residency/eviction موحدة — أضف budget per resource class وLRU/priority eviction وasync upload وإعادة تحميل آمنة.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/Tests/BackendParity/BackendParityTests.cpp` — لا يوجد إثبات تكافؤ مشهد بين D3D11/D3D12/Vulkan/GLES — أضف مجموعة مشاهد معيارية وgolden images وtolerance حسب color space/backend.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/RenderQuality/Tests/VisualRegressionTests.cpp` — اختبارات الجودة لا تثبت وحدها صحة صورة renderer كاملة — أضف صور مرجعية لمواد/إضاءة/ظلال/شفافية/عمق وتحليل pixel diff وتقارير artifacts.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/Tests/Performance/RenderBenchmarks.cpp` — لا توجد ميزانيات أداء موحدة قابلة للمقارنة — أضف مشاهد benchmark ثابتة وقياس CPU/GPU/draw calls/triangles/VRAM/upload bandwidth لكل Backend.

## P3 — تحسينات متقدمة بعد اكتمال الأساس

- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/OcclusionCulling/OcclusionCulling.cpp` — لا يوجد occlusion culling — أضف hierarchical-Z أو آلية مناسبة لكل Backend بعد توفر bounds وGPU profiling.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/IndirectRendering/IndirectDrawBuilder.cpp` — لا يوجد GPU/indirect draw submission — أضف indirect command buffers وcapability fallback بعد استقرار instancing.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/Lighting/ClusteredLighting.cpp` — لا يوجد clustered/tiled light assignment — أضف clustering بعد قياس حد lights في forward baseline.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/RayTracing/RayTracingPipeline.cpp` — لا يوجد ray tracing runtime — لا تبدأ التنفيذ قبل اكتمال resource lifetime وshader pipeline وacceleration structures واختبارات الأجهزة المدعومة.
- **Level 2** — `Levels/Level_2_Project_Asset_Content_Management/AssetCooking/3D/VirtualTextureCooker/VirtualTextureCooker.cpp` — لا يوجد virtual texture cooking — أضف page/tile generation وmetadata فقط بعد إثبات أن texture residency الحالية لا تلبي أحجام المشاهد.

## اختبارات إلزامية لكل تعديل

- **المستويات 2 و3 و4 و5 و6** — `CMakeTests/CMakeLists.txt` داخل كل نظام مالك — الاختبارات غير موحدة عبر سلسلة 3D — أضف unit/integration tests محلية لكل عقد، ولا تنقل ملكية الاختبارات إلى CMake الجذر.
- **Level 2 → Level 5** — `Levels/Level_2_Project_Asset_Content_Management/AssetCooking/tests/ThreeDAssetPipelineIntegrationTests.cpp` — لا يوجد اختبار يثبت انتقال بيانات النموذج من الاستيراد إلى العرض — أنشئ اختبارًا يستورد glTF fixture ثم cook ثم resolve ثم يمرر الموارد إلى RenderScene.
- **Level 3 → Level 5** — `Levels/Level_3_3D_World_and_Scenes/SceneRuntimeSynchronization/tests/RenderSnapshotIntegrationTests.cpp` — لا يوجد اختبار يثبت snapshot ثابتًا أثناء تغييرات World — اختبر transform/entity create/delete والـ snapshot generation ومنع stale handles.
- **Level 5** — `Levels/Level_5_Rendering_and_3D_Engine/ModelRendering/tests/D3D11SceneRendererTests.cpp` — لا يوجد اختبار يمنع عودة mesh normalization أو فقد بيانات الرسم — اختبر المقياس الأصلي وnormals/UV/material ranges وdevice recovery.
- **Level 6 → Level 5** — `Levels/Level_6_Game_Runtime_and_Execution/AnimationRuntime/tests/AnimationRenderIntegrationTests.cpp` — لا يوجد اختبار يثبت وصول pose إلى renderer — اختبر clip sampling وbone palette وmorph weights والنتيجة المرسلة للعرض.

## قاعدة التنفيذ

- لا تنشئ واجهات عامة في جذر المشروع أو نسخًا مكررة من Scene/Mesh/Material/Camera.
- أضف كل ملف إلى CMakeLists الخاص بالنظام المالك، ثم اربط target عبر واجهته العامة فقط.
- أضف اختبارات فعلية لكل سلوك جديد، واختبارات تكامل بين المستويات عند حدود العقود.
- لا تعتبر أي نقطة مكتملة بمجرد إنشاء الملف أو إضافة target؛ يجب أن يحتوي الملف على تنفيذ فعلي ويجتاز الاختبارات والبناء الخاصين به.
