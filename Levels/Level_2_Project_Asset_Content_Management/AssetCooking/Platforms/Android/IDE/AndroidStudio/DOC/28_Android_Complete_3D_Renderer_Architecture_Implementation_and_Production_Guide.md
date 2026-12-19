# دليل بناء Renderer ثلاثي الأبعاد مكتمل لنظام Android وربطه بمنصة GPlatform

> **نوع الوثيقة:** مواصفة معمارية وتنفيذية وعقد قبول إنتاجي  
> **المالك:** Level 5 — Rendering Systems and 3D Engine  
> **المستهلكون:** Level 2 Exporter/Assets، Level 3 Scene، Level 4 Geometry، Level 6 Runtime، Level 7 Audio، Level 10 Editor/Studio  
> **النطاق:** Renderer وقت التشغيل على Android، مع عقود المشاركة مع محرر GPlatform وواجهات المعاينة  
> **الحالة:** مواصفة الهدف والتنفيذ المطلوب؛ ليست شهادة بأن Renderer Android الحالي مكتمل.

---

## 1. الغرض والنتيجة المطلوبة

تحدد هذه الوثيقة كيف يُبنى Renderer ثلاثي الأبعاد فعلي، احترافي وقابل للإنتاج داخل GPlatform Android، وكيف يتكامل مع بقية المنصة من دون تكرار ملكية الأنظمة أو خلط مسؤوليات المستويات.

Renderer المكتمل لا يعني إنشاء Vulkan instance أو EGL context أو swapchain ثم تنفيذ clear/present. تلك خطوات تأسيس نافذة رسومية فقط. Renderer الإنتاجي يجب أن يستقبل بيانات مشهد حقيقية، ويحوّلها إلى موارد GPU وعمليات رسم صحيحة، ويطبق الكاميرا والهندسة والخامات والإضاءة والعمق والشفافية، وينفذ render passes وpost-processing عند دعمها، ثم يعرض الصورة مع إدارة التزامن والذاكرة ودورة الحياة وفقد الجهاز.

المسار النهائي المطلوب:

`Project/Scene -> Render Extraction -> Visibility -> Render Queue -> Render Graph -> GPU Resources -> Pipelines/Descriptors -> Draw -> Post Process -> Present`

والنتيجة القابلة للإثبات: تشغيل مشهد ثلاثي الأبعاد حقيقي على Android يحتوي meshes وmaterials وtextures وcamera وإضاءة، مع استجابة صحيحة للإدخال وتغيّر حجم الشاشة واستعادة surface، وقياسات أداء وتشخيصات قابلة لإعادة الإنتاج.

## 2. قراءة الوضع الحالي وحدود الادعاء

### 2.1 ما هو موجود فعلياً في Level 5

وفق ملفات المصدر الحالية:

- Level 5 مقسّم إلى وحدات منفصلة: Direct3D11RenderCore وDirect3D12Backend وModelRendering وRuntimeRenderer وViewport3D وVulkanBackend.
- وحدات D3D11 وModelRendering وRuntimeRenderer وViewport3D تقدم أساساً تنفيذياً على Windows، لكن لا يجوز افتراض أن هذه التطبيقات تنتقل تلقائياً إلى Android؛ واجهات GPU والموارد والـ swapchain خاصة بالـ backend.
- Android VulkanBackend يبني المكتبة المشتركة `libgplatform_renderer.so` من `AndroidGraphicsBackend.cpp` و`AndroidGraphicsBackendC.cpp`.
- backend Android ينشئ Vulkan instance/device/surface/swapchain وأوامر clear/present، ويقدم EGL/OpenGL ES 3 fallback.
- C ABI الحالي يتيح create/destroy وattach/detach وresize وpresent-clear، وإنشاء/تدمير GLES programs وVulkan shader modules، والتحقق من Vulkan validation status والرسائل.
- Shader variant selector يتحقق من backend وtarget وshader ABI وinterface hash والقدرات المطلوبة. لكنه يرفض حالياً GLES selection بنتيجة `InterfaceContractUnavailable` لأن توحيد reflection مع عقد Level 5 لم يكتمل.
- وجود shader module أو GLES linked program لا يعني وجود graphics pipeline مكتملة ولا يثبت وجود scene draw path.
- لا يربط Android backend حالياً ModelRendering أو RuntimeRenderer بمسار Android end-to-end.

### 2.2 الفجوات التي تمنع وصفه بأنه Renderer ثلاثي الأبعاد مكتمل

لا تزال الأعمال التالية مطلوبة قبل ادعاء اكتمال Android 3D Renderer:

1. Backend-neutral render contract يربط Level 6 وLevel 5 مع المحافظة على ملكية GPU داخل Level 5.
2. Graphics pipeline/layout creation وربط vertex/index buffers وdescriptor/resource sets.
3. GPU texture/image allocation وupload وsampler creation وresource transitions.
4. Render targets وdepth/stencil وrender passes أو dynamic rendering policy.
5. scene/model submission من Level 3/4 عبر Level 5 ModelRendering إلى Android backend.
6. runtime asset resolver وGPU cache خاصان بتكامل Android، دون نسخ Asset Registry الخاص بـ Level 2.
7. camera/view/projection وvisibility/culling وrender queue وdraw sorting/batching.
8. material system وlighting/shading contract وshadow policy.
9. synchronization متعددة الإطارات وإدارة الموارد المؤجلة وsurface recreation.
10. GLES reflection normalized إلى shader ABI نفسه، أو رفض GLES بوضوح إذا لم يستطع تنفيذ العقد.
11. اختبارات رسم مشهد فعلي على أجهزة Vulkan وGLES، لا clear-color smoke tests فقط.

هذه الفجوات ليست تفاصيل تحسين اختيارية؛ إنها مكونات أساسية من Renderer قابل لتشغيل لعبة.

## 3. الملكية المعمارية بين المستويات

| المستوى | ما يملكه | ما يقدمه للـ Renderer | ما لا ينبغي أن يفعله |
|---|---|---|---|
| Level 1 Foundation | math/primitives/jobs/containers/logging وفق وحداته | vectors/matrices/jobs/diagnostics/allocators | لا يملك Vulkan أو scene draw policy |
| Level 2 Project & Assets | asset identity، cooking، compression، manifests، package/dependency closure | mesh/texture/material/shader artifacts وmetadata وasset provider | لا ينشئ GPU objects ولا يدير swapchain |
| Level 3 Scene | world/entity/component/transform/camera/light data | snapshot أو render extraction data للمشهد | لا يستدعي Vulkan أو GLES |
| Level 4 Geometry/Modeling | geometry authoring وmesh data وindices/attributes | cooked mesh/LOD/geometry metadata | لا يملك GPU buffers runtime |
| Level 5 Renderer | render graph، backend، GPU resources، pipelines، scene draw، presentation | واجهة render مستقرة للمستويات الأعلى | لا يصبح مالكاً لبيانات المشروع الأصلية أو GameSession |
| Level 6 Runtime | session/lifecycle/frame scheduling/input routing | frame token وscene snapshot وsurface generation | لا ينشئ GPU resources مباشرة ولا يملك swapchain |
| Level 7 Audio | AudioEngine وaudio device | يتزامن مع frame/session عبر Runtime events عند الحاجة | لا يعتمد على Renderer لتشغيل الصوت |
| Level 10 Editor | viewport tools وpreview/export UX | يطلب preview/render/export عبر APIs | لا يضيف Renderer Android موازياً داخل IDE |

### 3.1 اتجاه الاعتماد

- Level 5 يعتمد على Level 1–4 من خلال public contracts فقط.
- Level 6 يستهلك Renderer من Level 5، ولا يملك backend implementations.
- Level 2 يصدر artifacts ويصفها؛ Level 5 يقرأها ويحولها إلى GPU resources.
- Level 10 يستخدم Level 5 viewport/preview في بيئة التحرير، ولا يصبح مالكاً لمكتبة Android renderer.
- يمنع إنشاء implementation ثانية لنفس المسؤولية في Android Studio أو GameActivity أو Level 6.

## 4. المعمارية المستهدفة

```text
Level 10 Editor / Export UI
        |
        | project, scene, export profile
        v
Level 2 Asset Cooking + Android Exporter
        | mesh/texture/material/shader artifacts
        | dependency closure + hashes + runtime manifest
        v
Android Package (APK/AAB)
        |
        | GameActivity + ANativeWindow + runtime services
        v
Level 6 Game Runtime
        | frame token + scene snapshot + surface generation
        v
Level 5 Renderer API (backend-neutral contract)
        |
        +-- Render Extraction / Visibility / Sorting / Batching
        |
        +-- Render Graph / Pass Scheduler
        |
        +-- Resource Manager / GPU Lifetime / Upload Queue
        |
        +-- Shader & Pipeline Cache
        |
        +-- Android Backend Selection
                |
                +-- Vulkan device / queues / swapchain
                |
                +-- OpenGL ES 3 context / EGL surface
        |
        v
GPU submission -> post-processing -> presentation
```

لا تجعل Runtime يرسل مئات أو آلاف استدعاءات Vulkan مباشرة. Runtime يقدم snapshot أو render packet واضحاً؛ Level 5 يحوله إلى عمليات backend-specific.

## 5. عقود الواجهة بين Runtime وRenderer

### 5.1 واجهة محايدة عن backend

أنشئ public API داخل Level 5 لا يكشف Vulkan handles أو GLuint إلى Level 6. يفضّل أن تكون الواجهة C ABI versioned عند عبور shared-library boundary، أو C++ API داخلياً عندما يكون الطرفان ضمن build/ABI موحد موثق.

الوظائف المنطقية المطلوبة:

| المجموعة | الوظائف |
|---|---|
| Discovery | renderer ABI version، build identity، supported backend/features |
| Device | enumerate/select device، capabilities، memory limits، driver metadata |
| Surface | attach/detach/resize مع generation وwindow ownership rules |
| Frame | beginFrame، submitScene/RenderPacket، endFrame/present |
| Resources | create/upload/destroy buffers/images/samplers/material resources |
| Pipelines | create/destroy graphics pipeline، layouts، shader reflection validation |
| Diagnostics | query backend state، GPU counters، validation messages، last error |
| Recovery | request recreate/recover، report device lost/out-of-date |
| Shutdown | stop submissions، wait/retire safe work، release resources |

لا تفرض أسماء دوال نهائية إذا كانت conventions الحالية مختلفة؛ الأهم ثبات semantics وownership.

### 5.2 تصميم structs والـ handles

- استخدم `struct_size` و`abi_version` في كل struct قابل للتوسع.
- استخدم opaque 64-bit handles مع generation bits أو registry تمنع stale-handle reuse.
- لا تعرّض VkImage/VkBuffer/GLuint مباشرة للمستهلك.
- حدد هل input pointer borrowed أم copied، ومتى تنتهي مدة صلاحيته.
- كل دالة ترجع stable status code، ولا تسمح بعبور C++ exception إلى C ABI.
- اجعل destroy idempotent حيث يمكن، وارفض استخدام handle بعد destroy.
- لا تخزن pointer إلى بيانات render packet بعد انتهاء frame إلا إذا كان العقد ينص على copy/retain واضح.

### 5.3 Render packet

يجب أن يتضمن render packet بيانات frame immutable أو versioned:

- frameId وsimulation timestamp.
- viewport extent وsurface generation.
- camera view/projection وnear/far وprojection type.
- renderable list: mesh handle، material handle، transform، bounds، layer/mask.
- lights/environment references.
- render settings/quality tier.
- optional debug overlays.
- asset residency state أو references إلى resources المضمونة residency.

لا تضع pointers عشوائية إلى ECS components داخل packet. استخرج البيانات في مرحلة Render Extraction إلى snapshot آمن thread-wise.

## 6. دورة الإطار كاملة

يجب أن ينفذ Renderer دورة واضحة لكل frame:

1. **Frame acquire:** استلام frame token من Runtime scheduler والتحقق من surface/device state.
2. **Snapshot:** قراءة render packet immutable.
3. **Visibility:** frustum culling، layer filtering، distance/LOD selection، optional occlusion policy.
4. **Queue building:** فصل opaque وalpha-tested وtransparent وshadow casters وUI/debug.
5. **Sorting:** ترتيب opaque حسب pipeline/material/depth لتقليل state changes، وترتيب transparent حسب سياسة blending.
6. **Resource resolve:** التأكد من residency لكل mesh/material/texture/shader.
7. **Upload scheduling:** رفع موارد جديدة عبر upload queue دون تعطيل UI/Game thread.
8. **Render graph compile:** تحديد passes/dependencies/resource transitions/targets.
9. **Command recording:** إنشاء أو إعادة استخدام command buffers/command lists أو GLES state sequence.
10. **Submit:** إرسال العمل مع fences/semaphores أو synchronization الخاصة بـ GLES.
11. **Post-processing:** تنفيذ passes المدعومة مثل tone mapping وcolor conversion.
12. **Present:** عرض الصورة أو معالجة surface out-of-date/suboptimal.
13. **Retirement:** تحرير الموارد المؤجلة بعد اكتمال GPU work.
14. **Telemetry:** حفظ CPU/GPU timings وdraw counts وmemory counters.

إذا لم يتوفر resource إلزامي، يجب أن تكون النتيجة واضحة: fail frame/scene أو controlled placeholder معلن في policy. لا تترك undefined GPU binding.

## 7. Render Graph وRender Passes

### 7.1 Render Graph

Render Graph يصف موارد الإطار والاعتماديات بين passes، ويحدد lifetime لكل resource. لا تكتب كل pass كاستدعاءات مباشرة مبعثرة داخل AndroidGraphicsBackend.

المكونات الأساسية:

- logical resources: color/depth textures، transient targets، sampled images.
- passes: depth prepass (إن كان مفيداً)، opaque, alpha-test, transparent, shadow, post-process, UI/composition.
- resource access: read/write/read-write.
- dependencies: producer/consumer edges.
- barriers/transitions: backend-specific mapping.
- aliasing: إعادة استخدام transient memory فقط عندما تكون lifetimes غير متداخلة وآمنة.
- validation: منع read-before-write وcycle وincompatible format/sample count.

### 7.2 Minimum viable production graph

ابدأ بمسار 3D أساسي مكتمل قبل إضافة عشرات المؤثرات:

1. swapchain color target.
2. depth target.
3. opaque geometry pass.
4. alpha-tested geometry pass عند الحاجة.
5. transparent pass بسياسة blending محددة.
6. final color conversion/output.
7. present.

بعد ذلك أضف shadows وpost-process وHDR وفق قدرات الجهاز والميزانية.

### 7.3 Render pass correctness

- حدد formats وsample counts وload/store operations بوضوح.
- تحقق من framebuffer completeness في GLES.
- في Vulkan تحقق من format features وimage usage وlayout transitions.
- لا تستخدم transfer-only swapchain path لتمرير draw commands graphics.
- لا تفترض أن جميع الأجهزة تدعم نفس depth format أو sample count.
- يجب أن يكون fallback policy مبنياً على capabilities المعلنة لا على محاولة عشوائية ثم تجاهل الخطأ.

## 8. Vulkan Backend: ما يجب بناؤه

### 8.1 Device and queue selection

عند تهيئة Vulkan:

- enumerate instance extensions/layers وdevice extensions.
- إنشاء Android surface باستخدام window صالح.
- اختيار physical device يدعم presentation على surface الفعلية.
- اكتشاف graphics وpresent queue families، وcompute/transfer إذا احتاجت الخطة.
- قراءة limits وfeatures وmemory heaps وformats.
- اختيار device profile وfeature tier.
- تفعيل الميزات المطلوبة فقط بعد التحقق من availability.
- تسجيل vendor/device/driver/API/UUID والميزات المفعلة.

لا يكفي العثور على physical device؛ يجب التحقق من قدرته على تنفيذ render path المحدد.

### 8.2 Swapchain and frames in flight

- query surface capabilities/formats/present modes.
- اختيار format/color space/extent/image count وفق policy.
- التعامل مع FIFO كخيار baseline آمن، واختيار modes أخرى فقط وفق supported policy.
- إنشاء image views وdepth attachments وframebuffers أو dynamic rendering attachments.
- إدارة frames-in-flight بعدد محدود (غالباً 2 أو 3 وفق latency/memory policy).
- كل frame slot يمتلك command buffer وsync primitives وfence/timeline state.
- لا تعِد استخدام command buffer أو descriptor أو upload region قبل اكتمال GPU use.
- surface generation تتغير مع recreate؛ ارفض نتائج قديمة من generation سابقة.

### 8.3 Graphics pipelines

يجب بناء pipeline من contract معلوم:

- shader stages وentry points.
- vertex input bindings/attributes.
- primitive topology.
- rasterization/cull/front-face.
- multisample state.
- depth/stencil state.
- color blend attachments.
- dynamic state.
- pipeline layout / descriptor set layouts / push constants.
- render target formats/sample count.
- specialization constants عند الحاجة.

pipeline cache key يجب أن يحتوي كل العناصر التي تؤثر على binary pipeline، بما فيها device/driver identity وshader hashes وrender target formats وlayout ABI. لا تستخدم cache key ناقصاً يؤدي إلى إعادة استخدام pipeline غير متوافق.

### 8.4 Synchronization

- اتبع Vulkan synchronization model صراحة.
- حدد semaphore/fence ownership لكل frame.
- استخدم barriers للـ image/buffer hazards وqueue-family ownership transfer عند الحاجة.
- لا تفترض أن acquire semaphore وpresent semaphore يمكن إعادة استخدامهما بلا تحقق من completion.
- تجنب global queue idle في كل frame؛ استخدم per-frame synchronization.
- اجعل validation-layer runs جزءاً من qualification لا من release performance runs.

### 8.5 Out-of-date وDevice Lost

- `VK_ERROR_OUT_OF_DATE_KHR` و`VK_SUBOPTIMAL_KHR` يستلزمان مسار swapchain recreation وفق policy.
- لا تستمر في present بعد surface destruction.
- `VK_ERROR_DEVICE_LOST` يجب أن ينقل backend إلى DeviceLost state ويمنع submission.
- recovery: أوقف submissions، حرر device-owned resources بترتيب آمن، أعد إنشاء device/backend إن كان recovery مدعوماً، وأعد بناء resources من CPU-side cooked data/cache.
- إذا لم يكن recovery ممكناً، أرجع fatal renderer status واضحاً إلى Runtime؛ لا تترك التطبيق في loop يعيد المحاولة بلا نهاية.

## 9. OpenGL ES 3 Backend/Fallback

GLES ليس مجرد EGL swap fallback. لكي يكون Renderer 3D حقيقياً، يجب أن يطبق نفس semantics الأساسية لعقد Level 5:

- create EGL display/config/context/window surface.
- التحقق من GLES version/extensions/limits.
- compile/link shaders مع diagnostics مفصلة.
- reflection موحد للـ uniforms/blocks/attributes/samplers.
- إنشاء VAO/VBO/IBO وtextures/samplers/framebuffers/renderbuffers.
- depth/blend/cull/scissor/viewport state.
- draw calls أو instanced draw عند supported capability.
- synchronization/resource deletion ضمن context owner thread.
- surface/context loss handling وإعادة إنشاء الموارد.

### 9.1 عقد Shader ABI

يجب ألا يعلن GLES نفسه متوافقاً مع shader interface hash لمجرد أن manifest يحمل قيمة. نفّذ reflection adapter يقارن:

- vertex attributes: names/locations/types/array sizes.
- uniform blocks: binding/size/member offsets/array strides.
- samplers/textures: binding/type/stage.
- outputs: location/type.
- stage interfaces.
- required extensions and precision policy.

إذا تعذر استخراج أو توحيد معلومة مطلوبة، ارفض shader variant بنتيجة `InterfaceContractUnavailable`، ولا تتجاوز الفحص بتخمين أو allow-all.

### 9.2 Feature parity

Vulkan وGLES لا يلزم أن يستخدما implementation داخلياً واحداً، لكن يجب أن يقدما minimum rendering contract موحداً. لكل capability سجّل:

- Required: لا تعمل اللعبة دونها.
- Optional: يمكن تعطيل الميزة مع fallback معلن.
- Tiered: تنفذ بجودة مختلفة حسب GPU capabilities.

لا تختَر GLES fallback إذا كان المشروع يتطلب ميزة غير متاحة فيه.

## 10. Shader Compiler وShader Runtime

### 10.1 فصل build-time عن runtime

- Level 2/Shader toolchain يبني artifacts offline لكل backend/target.
- Level 5 يختار variant compatible ويحمّله ويتحقق من interface.
- لا تترجم shaders كاملة عند كل launch إلا في أدوات التطوير وبسياسة cache آمنة.
- لا تعتمد على shader source في package release إذا كان artifact precompiled مطلوباً.
- احتفظ بsource/debug metadata وفق policy، ولا تضمّن أدوات compiler في تطبيق المستخدم.

### 10.2 Artifact contract

لكل variant يجب أن توجد بيانات:

- stable shader ID.
- backend (Vulkan/GLES).
- stage/entry point.
- target environment/API/language version.
- SPIR-V version عند Vulkan.
- shader ABI version.
- interface hash.
- source hash وcompiled artifact hash.
- required capabilities/extensions.
- compiler identity/version/options.
- reflection payload/version.
- artifact size/path.

### 10.3 Pipeline cache and invalidation

invalidate cache عند تغير shader hash أو ABI/interface hash أو device/driver identity أو pipeline layout أو render target compatibility. احفظ cache بطريقة versioned وآمنة؛ فساد cache يجب أن يؤدي إلى rebuild أو fallback لا crash غير مفهوم.

## 11. GPU Resource Manager وMemory Lifetime

### 11.1 فئات الموارد

- buffers: vertex/index/uniform/storage/staging.
- images: textures/cubemaps/depth/render targets.
- samplers.
- shader modules/programs.
- pipeline/layout/descriptor resources.
- framebuffer/render pass dependent resources.
- transient per-frame resources.

### 11.2 قواعد الملكية

- Level 2 يملك asset source identity والملفات cooked.
- Level 5 يملك GPU allocation والـ GPU handles.
- Runtime/ModelRendering يملكان logical references وفق API، لا raw native handles.
- Resource Manager يربط asset ID وcontent hash وGPU resource generation.
- لا تحرر resource بينما GPU ما زال يستخدمه؛ استخدم deferred retirement مرتبطاً fence/frame completion.
- تعامل مع surface-dependent resources بشكل منفصل عن persistent asset resources.

### 11.3 Upload pipeline

1. request asset by stable ID.
2. Level 2 provider returns validated CPU payload/stream.
3. decode/decompress على worker thread.
4. validate dimensions/format/size and limits.
5. reserve upload staging memory.
6. enqueue GPU upload.
7. transition to shader-readable/vertex-readable state.
8. publish handle only after upload completion.
9. release staging buffer after completion.
10. update residency and memory counters.

لا تنفذ decompression أو file I/O على render thread. لا تحتفظ بنسخ CPU/GPU غير ضرورية؛ احتفظ CPU copy فقط إذا كانت مطلوبة لإعادة البناء بعد device loss أو وفق streaming policy.

### 11.4 Memory budgets

حدد budget حسب device tier لـ:

- resident textures.
- geometry buffers.
- render targets/depth.
- pipeline/shader cache.
- upload staging.
- transient frame resources.

عند memory pressure: evict non-pinned cache، خفض texture/LOD residency، تقليل render-target scale أو تعطيل optional effects، ثم أبلغ Runtime. لا تحرر resource قيد الاستخدام ولا تعالج OOM بإعادة المحاولة غير المحدودة.

## 12. Mesh وModel Rendering

### 12.1 Geometry contract

يجب أن يدعم renderer vertex layouts موصوفة metadata لا افتراضات ثابتة:

- position.
- normal.
- tangent/bitangent أو tangent handedness.
- texture coordinates متعددة عند الحاجة.
- vertex color.
- skinning joints/weights عند دعم skeletal animation.
- optional instance data.

تحقق من stride/offset/alignment/format، ومن index bounds وvertex count وoverflow قبل allocation أو draw.

### 12.2 Model submission

- mesh asset يتحول إلى GPU vertex/index buffers.
- model instance يملك transform وmaterial bindings.
- submeshes تحدد index range/material slot.
- instancing يجمع instances المتوافقة.
- LOD selection يعتمد على projected size/distance policy.
- culling يستعمل bounds صالحة ومحدثة.
- mesh upload والـ GPU residency asynchronous.

### 12.3 Animation

إذا كانت المنصة تعلن skeletal animation، يجب أن يشمل العقد:

- skeleton hierarchy and bind pose.
- animation clip/sample data.
- joint palette representation.
- skinning shader variants.
- bounds update policy.
- CPU/GPU skinning selection وفق capabilities.
- interpolation and frame timing.
- tests against known pose/reference output.

لا تعلن دعم animation لمجرد وجود ملفات animation في project format.

## 13. Material وLighting وShading

### 13.1 Material model

ابدأ بـ material model موحد ومحدد، مثل metallic-roughness PBR، يتضمن:

- base color.
- metallic.
- roughness.
- normal map.
- occlusion.
- emissive.
- alpha mode/cutoff.
- double-sided policy.
- texture/sampler references.

يجب تحديد color space لكل texture: sRGB أو linear. لا تطبق gamma conversion مرتين ولا تخلط normal/data textures مع sRGB sampling.

### 13.2 Lighting

حدد minimum supported lights:

- directional.
- point.
- spot.
- ambient/environment lighting.

لكل نوع حد أقصى وسياسة overflow واضحة. اختر clustered/tiled/forward/deferred فقط بعد قياس ملاءمته للأجهزة المستهدفة. لا تفرض deferred renderer على أجهزة منخفضة الإمكانات بلا مبرر.

### 13.3 Shadows and environment

- shadow map pass منفصل مع resolution tiers.
- bias/slope bias لمنع acne/peter-panning.
- cascaded shadows فقط عند وجود احتياج وكلفة مقاسة.
- environment maps/IBL عند دعم pipeline.
- fallback واضح عند غياب feature أو memory budget.

### 13.4 Color management

- اعتمد linear lighting internally.
- حدد swapchain output color space.
- tone mapping عند HDR/intermediate formats وفق policy.
- تعامل مع Android display color space/HDR كقدرات اختيارية.
- اختبر screenshots/reference comparisons مع tolerances مناسبة لاختلاف GPU/driver.

## 14. Camera وCulling وFrame Pacing

- camera component يأتي من Level 3، والـ Runtime يختار active camera وفق game policy.
- renderer يستقبل view/projection matrices ولا يصبح مالكاً للـ gameplay camera.
- حدد handedness، clip-space convention، depth range، matrix packing، transpose policy.
- تعامل مع aspect ratio وsurface insets/orientation.
- frustum culling يجب أن يستخدم نفس coordinate convention.
- LOD hysteresis يقلل التذبذب.
- visibility results مرتبطة frame snapshot ولا تعاد بعد تغير world generation.
- Frame Pacing/Choreographer scheduler يملكه Level 6/Android host؛ Level 5 لا ينشئ scheduler ثانياً.
- renderer يعلن GPU timing/back-pressure حتى يقرر Runtime quality/frame policy.

## 15. Android Surface وLifecycle

### 15.1 ANativeWindow

- GameActivity/Level 6 يملك lifecycle callbacks ويمرر borrowed window وفق مدة واضحة.
- Level 5 يحتفظ بمرجع ANativeWindow فقط إذا نفذ acquire/release contract صحيحاً.
- attach/detach/resize يجب أن تكون serialized مع render submission.
- surface generation تمنع استخدام callbacks/handles قديمة.
- لا تستخدم ANativeWindow بعد detach/release.

### 15.2 Surface recreation

عند destroy/recreate:

1. أوقف تقديم frames على generation القديمة.
2. انتظر/رتب العمل المرسل وفق synchronization policy.
3. detach surface-dependent resources.
4. احتفظ بموارد scene assets التي لا تعتمد على surface.
5. عند window الجديدة، أنشئ surface/swapchain/context binding.
6. أعد إنشاء depth/frame targets وframebuffers/descriptors التابعة.
7. تحقق من viewport/camera extent.
8. استأنف presentation فقط عند اكتمال readiness.

لا تعِد تحميل project والـ meshes كلها لمجرد تغير surface إذا لم يفقد device.

### 15.3 Activity pause/resume

Runtime يوقف أو يستأنف frame scheduling؛ Renderer يستقبل state مناسباً ويمنع GPU submission عندما لا توجد surface/foreground policy. audio pause/focus منفصل في Level 7. لا تربط audio مباشرة بـ renderer present success.

## 16. تكامل Renderer مع Level 2 Exporter

### 16.1 مسؤولية Level 2

Level 2 يطبخ ويصدر:

- mesh/geometry artifacts.
- textures compressed variants.
- material documents.
- shader variants لكل backend.
- dependency closure.
- runtime manifest وartifact metadata.
- hashes وsizes وABI mapping للمكتبات.

Level 2 لا ينشئ GPU resources ولا يختار pipeline runtime.

### 16.2 Texture formats

- اختر ASTC/ETC2/format variants بناء على device profiles.
- احتفظ بخيارات fallback معلنة.
- تحقق من block dimensions/size/alignment قبل upload.
- لا تفترض دعم ASTC على كل GPU.
- اختر mipmap policy وstreaming tiers.
- تحقق من color-space metadata وnormal-map compression correctness.

### 16.3 Manifest validation

قبل تحميل أي artifact:

- schema/version validation.
- path traversal/absolute path rejection.
- content hash and byte size.
- backend/ABI/target compatibility.
- dependency closure.
- shader interface contract.
- asset ID uniqueness and reference resolution.

يجب أن يسجل Renderer سبب رفض artifact في diagnostics. لا يعيد تفسير manifest بطريقته إذا كان Level 2 يملك schema/loader contract.

## 17. تكامل ModelRendering وRuntimeRenderer وViewport3D

### 17.1 ModelRendering

ModelRendering هو مكان scene/model GPU representation and draw submission حسب ملكية Level 5 الحالية. المطلوب توسيع العقود حتى لا تبقى D3D11-only assumptions داخل public API. افصل:

- backend-neutral mesh/material/scene submission model.
- backend-specific resource implementations.
- shared scene extraction and validation.
- preview-only/editor features عن runtime-only features.

لا تنشئ AndroidModelRenderer موازياً يكرر ModelRendering. أضف backend implementation تحت Level 5 وربطه عبر public interface.

### 17.2 RuntimeRenderer

RuntimeRenderer هو نقطة تنظيم standalone game/player rendering في البنية الحالية، لكن تطبيقه الحالي D3D11/Windows. يجب فصل orchestration المشترك عن D3D11-specific implementation:

- shared RuntimeRender orchestration.
- D3D11 backend adapter.
- Android Vulkan/GLES backend adapters.
- runtime asset resolver contract.
- platform host adapters.

لا تنقل Win32 PlayerMain إلى Android. GameActivity host يملك Android event/window loop، بينما renderer orchestration يظل ضمن Level 5.

### 17.3 Viewport3D

Viewport3D يملك تفاعل المحرر: camera orbit/zoom/picking/gizmos/overlays. لا تخلط هذه الميزات مع Android game renderer. يمكن مشاركة scene extraction/material/mesh rendering primitives، لكن editor picking وgizmos لا تكون dependencies إلزامية داخل APK.

## 18. تكامل Level 6 Runtime

Level 6 ينفذ frame orchestration ويستدعي renderer عبر contract. التسلسل:

1. host callback يحصل على frame timestamp.
2. Level 6 يستهلك input.
3. GameSession تحدث scene.
4. Runtime يستخرج immutable render snapshot.
5. يمرر snapshot وframe token وsurface generation إلى Level 5.
6. Level 5 يجهز ويقدم frame.
7. Level 5 يعيد status/timing/counters.
8. Level 6 يقرر schedule next frame أو pause/recovery.

Level 6 لا ينشئ Vulkan instance ولا يملك command buffers ولا يختار descriptor binding. Level 5 لا يقرر gameplay state ولا يستهلك Android input مباشرة.

## 19. تكامل Level 7 Audio

Renderer وAudioEngine يعملان بالتوازي من خلال Runtime orchestration:

- gameplay event قد يصدر audio command وrender state change.
- audio timeline لا يجب أن يعتمد على نجاح present.
- frame delta ليس audio clock؛ استخدم clock policy مستقلة.
- عند pause/focus loss، Runtime ينسق lifecycle مع كل subsystem.
- renderer telemetry يمكن أن يساعد Runtime على خفض جودة الرسوم، لكنه لا يغير audio device state.
- لا يضع Renderer audio buffers داخل GPU resource manager.

## 20. CMake وNDK وGradle Packaging

### 20.1 CMake targets

حافظ على target Android الحالي `GPlatformAndroidGraphicsBackend` وoutput `gplatform_renderer`، ثم وسعه تدريجياً إلى targets منطقية:

- backend-neutral Level 5 renderer core.
- Android renderer host/backend adapter.
- Vulkan implementation.
- GLES implementation.
- shader runtime/variant validation.
- GPU resource manager.
- scene/model submission.
- tests.

لا تجعل كل شيء ملفاً ضخماً أو targetاً واحداً يربط جميع مستويات المنصة. استخدم public headers وprivate implementation dependencies.

### 20.2 Build rules

- NDK toolchain file إلزامي.
- ABI منفصل لكل build configuration.
- Android API minimum مطابق للـ manifest/toolchain contract.
- Vulkan/EGL/GLES/Android libraries المكتشفة من NDK وليس مسارات hard-coded.
- warnings as errors تدريجياً بعد معالجة warnings الحالية.
- Release optimization وsymbols policy منفصلة عن Profile/Validation.
- عدم تضمين validation layers أو debug-only assets في release package إلا بسياسة صريحة.

### 20.3 Packaging

لكل ABI:

- `libgplatform_renderer.so`.
- كل native dependencies اللازمة.
- matching shader artifacts.
- manifest metadata and hashes.
- symbols خارج APK/AAB وفق artifact policy.
- ELF architecture/needed libraries/SONAME verification.
- 16 KB LOAD segment alignment لكل مكتبة native.
- package contents verification بعد assemble.

لا تضع library تحت ABI لا يطابقها، ولا تسمح بوجود أكثر من نسخة متعارضة من renderer.

## 21. Diagnostics وObservability

كل frame يجب أن يكون قابلاً للتشخيص دون logging غير محدود:

- renderer backend/API/device/vendor/driver.
- swapchain extent/format/present mode.
- GPU capabilities and enabled feature tier.
- frameId/surfaceGeneration.
- draw calls/instances/triangles/batches.
- pipeline switches/descriptor binds.
- texture/mesh resident bytes and evictions.
- shader/pipeline cache hits/misses.
- CPU render submission time.
- GPU pass timings where supported.
- present result/out-of-date/suboptimal/device-lost counters.
- validation warning/error counts.
- resource creation/destruction and leak counters.

استخدم bounded diagnostics queues، وrate limiting، structured error codes. لا تضع synchronous GPU readback في production frame path.

## 22. Performance and Quality Tiers

### 22.1 ما يجب قياسه

- CPU frame preparation p50/p95/p99.
- GPU frame time per pass.
- total frame pacing/missed frames.
- draw calls and batch sizes.
- overdraw/transparency cost.
- texture bandwidth and memory.
- shader compilation/pipeline creation stalls.
- upload queue latency.
- thermal throttling and sustained performance.
- battery/power impact.

### 22.2 Quality tiers

ضع DeviceProfile tiers مبنية على capabilities والقياس، لا على اسم GPU فقط:

- Low: محدودية render targets/texture memory/effects.
- Balanced: baseline game quality.
- High: shadows/resolution/optional effects أعلى عند توفر الميزانية.

كل tier يحدد texture resolution/format، shadow resolution، MSAA، render scale، LOD bias، post-processing، maximum lights، streaming budget. يجب أن تكون إعدادات الجودة قابلة للتغيير دون إعادة بناء المشروع.

### 22.3 Dynamic resolution

اختياري وليس شرط البداية. إذا نُفذ:
- يعتمد على GPU timing موثوق.
- يستخدم hysteresis لتجنب التذبذب.
- يحد render scale بنطاق آمن.
- لا يغير UI/input coordinate mapping بطريقة غير متوقعة.
- يسجل scale changes وسببها.
- يختبر جودة الصورة وframe pacing على أجهزة متعددة.

## 23. الأمان والثبات

- تعامل مع mesh/texture/shader artifacts كمدخلات غير موثوقة.
- تحقق من الحجم والأبعاد والـ offsets والـ indices قبل allocation/draw.
- امنع integer overflow في حساب buffer sizes وimage dimensions.
- تحقق من shader hashes وABI/reflection.
- لا تنفذ shader source غير موثوق في release إذا كانت policy تتطلب precompiled signed artifacts.
- لا تستخدم raw GPU handles عبر public ABI.
- لا تحتفظ بwindow pointer بعد انتهاء ownership.
- لا تستخدم resources بعد device/surface generation invalidation.
- افحص malformed SPIR-V وinvalid GLES shader inputs مع bounded diagnostics.
- لا تبتلع Vulkan validation errors؛ اربطها بالـ frame/pass/resource.
- لا تنفذ GPU work بعد shutdown.
- لا تترك render thread ينتظر worker بلا timeout/cancellation policy.

## 24. استراتيجية الاختبار

### 24.1 Unit tests

- render packet validation.
- camera/matrix conventions.
- vertex layout and index validation.
- render queue sorting and batching.
- material binding resolution.
- shader ABI/reflection comparisons.
- pipeline cache key determinism.
- resource handle generation and stale-handle rejection.
- GPU resource retirement policy with fake fences.
- render graph dependency/cycle/read-before-write validation.
- device capability selection and fallback policy.
- surface generation transitions.

### 24.2 Backend contract tests

نفس suite يجب أن يطبق على Vulkan وGLES قدر الإمكان:

- create/destroy renderer.
- invalid handle and ABI version.
- attach/detach/resize.
- shader compile/load/validation.
- buffer/texture creation/upload/destruction.
- render target creation.
- draw known triangle/mesh.
- depth/blend/cull behavior.
- resource lifetime and deferred retirement.
- context/surface loss behavior.
- deterministic error reporting.

لا تعتبر test يكتفي باستدعاء الدوال أو فحص source text إثباتاً للرسم على GPU.

### 24.3 Golden scene tests

أنشئ test scene ثابتة تتضمن:

- camera perspective and orthographic.
- meshes متعددة وtransforms متنوعة.
- normals/tangents وtexture coordinates.
- عدة materials وtextures.
- directional/point lighting.
- depth overlap.
- alpha-tested وtransparent object.
- shadow caster/receiver عندما تكون shadows مدعومة.
- resize/orientation variants.

احتفظ بالـ screenshot وmanifest وshader hashes وGPU metadata. استخدم image comparison مع tolerance مبررة لا exact byte equality بين كل الأجهزة.

### 24.4 Android device matrix

اختبر على:
- Vulkan-capable GPU من أكثر من vendor عند توفره.
- GLES fallback device/profile.
- low/mid/high hardware tiers.
- Android API versions المعلنة.
- 16 KB page-size environment حيث ينطبق.
- rotation/surface recreation/background-resume.
- memory pressure/thermal sustained session.

Emulator مفيد للـ smoke/integration لكنه لا يغني عن physical GPU qualification.

## 25. بوابات القبول الإنتاجي

| Gate | شرط النجاح | ما لا يكفي |
|---|---|---|
| R0 Contracts | API/ABI/resource ownership/threading/shader ABI موثقة ومختبرة | Header موجود فقط |
| R1 Backend | Vulkan و/أو GLES device/context/surface lifecycle ثابت | instance أو EGL context فقط |
| R2 GPU Resources | buffers/images/samplers/upload/deferred destruction تعمل | shader module فقط |
| R3 Pipeline | graphics pipeline/layout/descriptor/resource binding حقيقي | shader compile/link فقط |
| R4 Geometry | mesh/index/vertex layout وdraw commands صحيحة | clear/present |
| R5 Scene | camera/material/texture/depth/lighting من scene snapshot | triangle hard-coded فقط |
| R6 Lifecycle | resize/surface recreate/pause/resume/shutdown | launch واحد |
| R7 Content | cooked assets/manifests/hashes/dependencies مستخدمة فعلياً | ملفات داخل APK فقط |
| R8 Runtime Integration | Level 6 يقدم scene frames عبر API واحد | backend test منفصل |
| R9 Device Qualification | golden scene + validation + profiler على أجهزة فعلية | unit tests أو emulator فقط |
| R10 Release | APK/AAB لكل ABI وفحوص package/ELF/16 KB/performance | build ناجح دون تشغيل |

لا ترفع حالة Renderer إلى Production Ready إلا إذا اجتازت كل gate المطلوبة للـ backend المعلن. إذا كان GLES غير مكتمل، لا تعلن دعم GLES لمجرد أن EGL swap يعمل.

## 26. خطة التنفيذ المقترحة بالترتيب

### المرحلة A — توحيد العقود

1. جرد APIs الحالية وD3D11 abstractions.
2. تحديد backend-neutral renderer contract.
3. تحديد RenderPacket/SceneSnapshot وshader/resource ABI.
4. تحديد handles/lifetime/threading/error codes.
5. كتابة contract tests قبل ربط الأجهزة.

### المرحلة B — إكمال Vulkan baseline

1. device profile/capabilities.
2. graphics queue وframe slots.
3. color/depth targets.
4. graphics pipeline/layout.
5. vertex/index buffers.
6. texture/sampler upload.
7. descriptor/resource binding.
8. known triangle ثم mesh/material.
9. render pass/graph baseline.
10. resize/recreate/synchronization.

### المرحلة C — ربط محتوى GPlatform

1. Level 2 runtime manifest/asset provider.
2. mesh/texture/material loaders.
3. shader variant selection/reflection.
4. Level 3 scene extraction.
5. ModelRendering backend-neutral submission.
6. camera/light/material data.
7. golden scene.

### المرحلة D — GLES parity

1. EGL context/surface lifecycle.
2. shader reflection normalization.
3. GPU resources and uploads.
4. framebuffer/depth/render passes.
5. mesh/material/texture draw.
6. GLES contract tests and golden scene.
7. explicit capability-tier fallback.

### المرحلة E — Runtime and production hardening

1. Level 6 adapter and frame orchestration.
2. pause/resume/surface/device loss.
3. memory/streaming/quality tiers.
4. diagnostics/profiling.
5. device matrix.
6. APK/AAB/ABI/16 KB verification.
7. release qualification report.

لا تبدأ بالـ post-processing المتقدم أو effects التسويقية قبل اكتمال mesh/material/texture/depth/scene draw path الأساسي.

## 27. تعريف Definition of Done

يعتبر Android 3D Renderer مكتملًا فقط عندما:

- يوجد تنفيذ فعلي لكل backend معلن، وليس واجهة أو stub.
- يتم بناء المكتبات لكل ABI مدعوم.
- يتم اختيار shader variant متوافق مع الجهاز والتحقق من reflection/ABI.
- تُحمّل mesh/material/texture من Android package/runtime asset provider.
- تُنشأ GPU resources وgraphics pipelines وresource bindings فعلياً.
- يتم رسم scene snapshot حقيقي من Level 3/Runtime.
- تعمل camera/depth/material/lighting ضمن الحد الأدنى المعلن.
- يعمل surface resize/recreate وpause/resume دون استخدام موارد قديمة.
- يتم قياس frame timing وmemory وGPU diagnostics.
- تجتاز golden scene والـ backend contract tests.
- توجد نتائج جهاز فعلي مع screenshots وmetadata وتقارير.
- لا توجد claims عن features غير مختبرة أو backend غير مكتمل.

## 28. مراجع Android الرسمية

- Vulkan on Android: https://developer.android.com/games/develop/vulkan
- Android NDK: https://developer.android.com/ndk
- GameActivity: https://developer.android.com/games/agdk/game-activity
- Android GPU Inspector: https://developer.android.com/agi
- Android performance: https://developer.android.com/games/optimize
- OpenGL ES on Android: https://developer.android.com/develop/ui/views/graphics/opengl/about-opengl

---

**الحكم النهائي:** Android VulkanBackend الحالي يمثل أساساً حقيقياً لتهيئة surface وswapchain وclear/present وبعض عمليات shader/validation، لكنه ليس بعد Renderer ثلاثي الأبعاد كاملاً. الطريق الإنتاجي هو إكمال عقد Level 5 وGPU resource/pipeline/render graph والـ scene submission، ثم ربطه بمحتوى Level 2 ومشهد Level 3 وRuntime Level 6، وإثبات ذلك برسم مشهد معروف على أجهزة فعلية. لا تكفي وثائق أو واجهات أو نجاح build منفرد لإعلان الاكتمال.
