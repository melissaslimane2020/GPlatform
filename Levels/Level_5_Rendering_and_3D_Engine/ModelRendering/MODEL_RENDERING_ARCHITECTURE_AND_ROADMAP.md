# ModelRendering — التدقيق الرسمي والمعمارية المستهدفة وخطة الارتقاء
> **النظام:** GPlatform — System 45: Model Rendering  
> **الموقع المعتمد:** `Levels/Level_5_Rendering_and_3D_Engine/ModelRendering/`  
> **الفرع المستهدف:** `main` فقط  
> **تاريخ التدقيق:** 2026-12-16  
> **حالة الوثيقة:** مواصفة هندسية وخطة تنفيذ؛ ليست ادعاءً بأن الميزات المقترحة قد نُفذت.

---

## 1. الملخص التنفيذي

نظام **ModelRendering** هو طبقة تحويل موارد النماذج والمواد من بيانات المشروع/المشهد إلى موارد GPU وأوامر رسم. إنه جزء من Level 5، وليس محرك العرض الكامل بمفرده. مسؤوليته الصحيحة هي تمثيل النموذج على GPU، إدارة موارده المؤقتة، ربطه بمواد/قوام المشهد، ثم إرسال أوامر الرسم إلى Render Core الذي يملك الجهاز والسياق وأهداف الإطار.

الحالة الحالية تمثل **نواة أولية عاملة جزئياً لمسار عرض نماذج على Direct3D 11**، وليست بعد نظام Model Rendering إنتاجياً متكاملاً بمستوى محركات الألعاب الاحترافية. توجد إدارة أولية لمخازن الرؤوس والفهارس، موارد النماذج والمواد والقوام، رسم المشهد والـ preview، وموارد GPU مبنية على GUID. لكن التنفيذ الحالي ما زال محدوداً في نموذج الإضاءة والمواد، تنوع صيغ البيانات، إدارة الذاكرة والتحميل، صحة التحويلات، قابلية التوسع، التحقق والاختبارات، وتعدد واجهات الرسوم.

**الهدف النهائي:** نظام نماذج موحد، حتمي، قابل للاختبار والتوسع، يعمل من خلال واجهة رسومية مستقلة عن API، ويقدم جودة بصرية عالية مع ميزانيات أداء وذاكرة واضحة، من دون نسخ موازية أو واجهات شكلية أو ادعاء دعم غير موجود.

## 2. النطاق والمسؤوليات

### ما يملكه ModelRendering
- تحويل Mesh/Model assets المعتمدة في Level 2 إلى تمثيل GPU.
- إنشاء وإدارة Vertex Buffers وIndex Buffers وموارد النموذج الفرعية.
- بناء draw batches من تقسيمات المواد، مع الحفاظ على ترتيب الفهارس وحدود كل batch.
- ربط مراجع النموذج والمادة والقوام بمكونات المشهد.
- إدارة cache موارد GPU بحسب معرفات مستقرة ومزامنتها مع الأصول المستخدمة.
- إدارة preview mesh ومسار عرضه.
- إرسال أوامر الرسم عبر واجهة Render Core، وإرجاع أخطاء قابلة للتشخيص.
- تحرير الموارد بأمان عند إزالة أصل أو تبديل الجهاز أو إيقاف النظام.

### ما لا يملكه
- استيراد الملفات الأصلية وتحليلها أو امتلاك GUIDs للأصول: Level 2 / Asset Pipeline.
- ملكية المشاهد والكيانات والمكونات: Level 3.
- تحرير بيانات Mesh ومورفولوجيتها: Level 4.
- ملكية D3D11 device/context/swap chain/frame targets: Direct3D11RenderCore.
- دورة حياة التشغيل وربط الأنظمة العامة: RuntimeRenderer أو طبقة التشغيل المالكة.
- مؤثرات ما بعد المعالجة والإضاءة العامة وإدارة الإطار: أنظمة Level 5 المختصة بها.

يجب أن تكون العلاقة باتجاه الاعتماد من ModelRendering إلى العقود الأدنى، لا العكس. لا يُسمح بإنشاء نسخة ثانية من النظام خارج مجلده المعتمد.

## 3. ما يحتويه النظام حالياً — وفق ملفات main التي تمت معاينتها

### الملفات الموجودة
| الملف | الموجود فعلياً |
|---|---|
| `include/GPlatform/Renderer/D3D11SceneRenderer.hpp` | واجهة D3D11SceneRenderer، عمليات التهيئة والرسم والإيقاف، تعيين preview/model/material/texture، والحذف والتنظيف. |
| `src/Renderer/D3D11SceneRenderer.cpp` | إنشاء shader وinput layout ومخازن GPU، رفع Mesh، تخزين موارد النموذج والمواد والقوام، بناء batches، ورسم كيانات المشهد والـ preview وشبكة المحاور. |
| `CMakeLists.txt` | مكتبة static باسم `GPlatformModelRendering`، تشمل ملف cpp واحداً، وتربط `GPlatformRuntime` و`GPlatformD3D11RenderCore` ومكتبات Windows ذات الصلة. |
| `README.md` | وصف المسؤوليات وحدود الملكية وموقع النظام، لكنه يحتاج إلى تحديث ليتطابق مع الشجرة الفعلية. |

### الوظائف الموجودة في المصدر
1. إنشاء Vertex Shader وPixel Shader بواسطة `D3DCompile` أثناء التهيئة.
2. إنشاء Input Layout لحقول POSITION وCOLOR وTEXCOORD.
3. إنشاء مخازن أولية ومخزن شبكة أرضية.
4. رفع Mesh إلى Vertex/Index Buffers والتحقق من أن كل index يشير إلى vertex موجود.
5. حساب حدود النموذج وتطبيعه حول مركزه قبل رفعه.
6. إنشاء material batches اعتماداً على `materialRanges` وأسماء المواد.
7. تحميل diffuse texture من بيانات مضمّنة أو مسار ملف، وإنشاء Shader Resource View.
8. تخزين GPU models/materials/textures في خرائط keyed by GUID، مع عمليات إزالة وتنظيف.
9. رسم كيانات المشهد اعتماداً على Transform/Model/Material/Texture components.
10. دعم preview mesh ورسم نموذج افتراضي احتياطي عند غياب كيان قابل للرسم.

> **تنبيه دقة:** وجود دالة أو حقل لا يثبت وحده اكتمال السلوك في جميع الحالات. يلزم اختبار تكاملي لكل مسار، وخصوصاً تبديل الأصول، فشل التحميل، فقدان الجهاز، وتحديث المحتوى بعد وجوده في cache.

## 4. الفجوات والمخاطر التي كشفها التدقيق

### 4.1 فجوات معمارية وتكامل
- التنفيذ الحالي مربوط مباشرة بـ Direct3D 11 وأنواع D3D11 وDirectX داخل الواجهة والتنفيذ؛ لا توجد في هذا الموديول واجهة Backend محايدة.
- ملف CMake يضم `D3D11SceneRenderer.cpp` فقط ويربط مكتبات Windows؛ لا يظهر ضمنه Backend آخر أو مجموعة اختبارات خاصة بالنظام.
- README يذكر `RuntimeAssetResolver.hpp/.cpp` ضمن ملكية ModelRendering، لكن هذين الملفين غير موجودين في الشجرة الفعلية التي تمت معاينتها، وCMake لا يبني resolver. كما أن قرار الملكية الحالي يفصل RuntimeRenderer عن ModelRendering؛ لذلك يجب تصحيح README وعدم إعادة إنشاء نسخة resolver هنا.
- لا توجد في المجلد الحالي وثائق لعقود البيانات، دورة حياة GPU resource، سياسة cache، حدود الأداء، أو استراتيجية الاستعادة بعد فقد الجهاز.

### 4.2 فجوات جودة الصورة والمواد
- Shader الحالي يعرض لوناً diffuse وقواماً diffuse فقط؛ لا يوجد مسار PBR مكتمل (Metallic/Roughness أو Specular/Glossiness) في هذا التنفيذ.
- لا يظهر دعم فعلي في هذا المسار لـ Normal/Roughness/Metallic/AO/Emissive maps أو material variants.
- بنية Vertex المرفوعة تحتوي position/color/UV، ولا تحتفظ ببيانات normal/tangent/bitangent أو skinning attributes في GPU layout الحالي.
- حساب لون vertex من `source.normal` ليس بديلاً عن تمرير normal صحيح إلى shader؛ الـ normal لا يصل إلى مرحلة الإضاءة في shader الحالي.
- لا يظهر هنا تكامل IBL، BRDF، shadow receiving/casting، light lists، أو tone mapping؛ يجب ربطها بعقود أنظمة Level 5 الأخرى وعدم حشر ملكيتها داخل هذا الموديول.
- استخدام `R8G8B8A8_UNORM` وقراءة القوام دون سياسة موثقة للـ sRGB/linear قد يسبب أخطاء في فضاء اللون.
- لا توجد في هذا الملف معالجة كاملة للشفافية أو alpha modes أو double-sided materials أو sampler states المختلفة.

### 4.3 صحة البيانات والتحويلات
- `UploadModel` يطبّع إحداثيات كل Mesh إلى حجم معياري ومركز محلي قبل التخزين. هذا قد يغير الحجم والموقع المحلي المقصودين للأصل ويجعل transform الخاص بالكيان غير كافٍ لاستعادة أبعاده الأصلية. يجب أن تكون المحافظة على بيانات المصدر هي الأصل، وأي normalization يجب أن يكون اختياراً صريحاً في preview فقط.
- التحقق الحالي من الفهارس يفحص المجال العام، لكنه لا يكفي وحده للتحقق من صحة كل material range (بداية/عدد/تداخل/تجاوز حدود الفهارس).
- يلزم التحقق من NaN/Infinity، قيم UV، normals، أحجام buffers، overflow في حسابات الحجم وpitch، وتوافق format مع بيانات المصدر.
- يلزم التحقق من سلامة بيانات texture قبل الرفع، بما فيها حجم RGBA الفعلي، stride/pitch، mip levels، الأبعاد القصوى، وقيود الجهاز.
- سلوك `SetModelAsset` وعمليات تعيين المواد/القوام يتجاهل التحديث إذا كان GUID موجوداً مسبقاً؛ يلزم تعريف واضح لسياسة versioning/invalidation كي لا تبقى موارد قديمة عند تغير الأصل تحت GUID نفسه.
- يجب تدقيق مصفوفات التحويل واتفاقية row/column-major وموضع transpose بين Scene وRuntime وHLSL باختبارات مرجعية، لا بالافتراض.

### 4.4 إدارة الموارد والأداء
- تحميل shader يتم من نص مضمن وقت Initialize؛ لا توجد في هذا المسار منظومة shader assets أو cache للـ bytecode أو رسائل أخطاء تشخيصية كاملة.
- رفع Mesh وTexture ظاهر كمسار متزامن؛ لا توجد هنا طوابير تحميل/رفع غير متزامنة أو فصل واضح بين CPU preparation وGPU upload.
- لا تظهر إدارة mip streaming أو LOD أو meshlets أو instancing أو indirect drawing أو culling هرمي في هذا الموديول.
- لا توجد سياسة ميزانية للذاكرة أو eviction للـ cache أو إحصاءات hit/miss/bytes/draw calls.
- يلزم معالجة device removed/reset، وإعادة إنشاء الموارد من بيانات CPU المرجعية.
- يلزم ضمان عدم تنفيذ عمليات GPU من thread غير مسموح به، وتوثيق thread affinity لكل API.
- يلزم تقليل تبديل الموارد والـ state، وتجميع أوامر الرسم حسب pipeline/material عند الحفاظ على شفافية الترتيب.

### 4.5 الاختبارات والمراقبة
- لا يظهر مجلد اختبارات خاص بـ ModelRendering أو اختبارات عقدية في المجلد الحالي.
- يلزم اختبار رفع Mesh صالح/فارغ/تالف، index خارج النطاق، material ranges غير صالحة، texture ناقص، GUID مكرر وتحديثه، الحذف المتكرر، shutdown، وإعادة التهيئة.
- يلزم اختبار بصري مرجعي golden-image على أجهزة/تعريفات مختلفة، مع tolerances معلنة.
- يلزم قياس GPU timings وCPU submission time والذاكرة وعدد draw calls وحالات cache.
- لا يُعد نجاح compilation وحده إثباتاً لصحة الصورة أو الأداء أو التكامل runtime.

## 5. المعمارية الاحترافية المستهدفة

اعتمد فصل المسؤوليات التالي، مع إبقاء واجهة API عامة لا تكشف تفاصيل D3D11:

```
Scene / Entity Components (Level 3)
            |
            v
ModelRenderSystem (public orchestration API)
            |
            +--> RenderAssetResolver Contract (consume owner API; no duplicate)
            |
            +--> Mesh Validation & CPU Preparation
            |       +--> Vertex Layout / Index Validation
            |       +--> Bounds / Submeshes / LOD Metadata
            |
            +--> Render Resource Cache
            |       +--> GPU Mesh Resources
            |       +--> GPU Material Resources
            |       +--> GPU Texture Views
            |       +--> Versioning / Eviction / Recovery
            |
            +--> Render Queue & Draw Packet Builder
            |       +--> Visibility / Frustum Culling
            |       +--> Sorting / Batching / Instancing
            |
            v
       IRenderDevice / IRenderBackend
            |
            +--> D3D11 Backend (current platform path)
            +--> Future backend(s), only when supported and integrated
            |
            v
       Render Core: Device / Context / Frame Targets
```

### قواعد التصميم
- **API مستقل عن Backend:** الواجهات العامة تتعامل مع handles وdescriptors وresource IDs، ولا تكشف `ID3D11*` أو DirectX types.
- **المصدر هو الحقيقة:** لا تُعدّل بيانات Mesh الأصلية أثناء الرفع. احتفظ بالـ local-space geometry؛ preview normalization ميزة اختيارية منفصلة.
- **معرّفات وإصدارات:** استخدم Asset GUID + content revision/hash. تغيّر revision يجب أن يبطل cache القديم بأمان.
- **ملكية واضحة:** لكل GPU resource مالك واحد، وسياسة release واحدة، ولا توجد موارد يتيمة أو double-free.
- **الفشل الصريح:** نتيجة عملية typed result تحمل error code/context؛ لا تبتلع shader compiler diagnostics.
- **قابلية الاستعادة:** احتفظ ببيانات CPU أو مرجع قابل لإعادة التحميل كي يعاد بناء موارد GPU بعد device reset.
- **حتمية:** نفس المدخلات ونفس إعدادات renderer تنتج draw packets متكافئة، باستثناء اختلافات API الموثقة.
- **عدم الادعاء:** أي backend أو feature لا يملك implementation + integration + tests يبقى Planned أو Partial.

## 6. التصميم الداخلي المقترح ومخرجات الملفات

هذه **خطة ملفات مستهدفة** وليست وصفاً لملفات موجودة الآن. تُضاف تدريجياً عند تنفيذ كل عقد فعلي، ولا تُنشأ ملفات فارغة أو stubs.

```
ModelRendering/
├── README.md
├── MODEL_RENDERING_ARCHITECTURE_AND_ROADMAP.md
├── CMakeLists.txt
├── include/GPlatform/Renderer/ModelRendering/
│   ├── ModelRenderSystem.hpp
│   ├── ModelRenderTypes.hpp
│   ├── RenderMeshDesc.hpp
│   ├── RenderMaterialDesc.hpp
│   ├── RenderResourceHandle.hpp
│   ├── RenderResourceCache.hpp
│   ├── RenderQueue.hpp
│   ├── DrawPacket.hpp
│   ├── MeshValidation.hpp
│   ├── VertexLayout.hpp
│   ├── RenderDiagnostics.hpp
│   └── IModelRenderBackend.hpp
├── src/ModelRendering/
│   ├── ModelRenderSystem.cpp
│   ├── RenderResourceCache.cpp
│   ├── RenderQueue.cpp
│   ├── DrawPacketBuilder.cpp
│   ├── MeshValidation.cpp
│   ├── VertexLayout.cpp
│   └── RenderDiagnostics.cpp
├── backends/D3D11/
│   ├── D3D11ModelRenderBackend.hpp
│   ├── D3D11ModelRenderBackend.cpp
│   ├── D3D11MeshResource.hpp
│   ├── D3D11MaterialResource.hpp
│   ├── D3D11TextureResource.hpp
│   └── shaders/
│       ├── ModelStatic.hlsl
│       ├── ModelSkinned.hlsl
│       └── ModelDepthOnly.hlsl
├── tests/
│   ├── CMakeLists.txt
│   ├── MeshValidationTests.cpp
│   ├── RenderResourceCacheTests.cpp
│   ├── DrawPacketBuilderTests.cpp
│   ├── MaterialBatchTests.cpp
│   ├── ModelRenderingContractTests.cpp
│   └── fixtures/
├── docs/
│   ├── RESOURCE_LIFECYCLE.md
│   ├── MATERIAL_PIPELINE.md
│   ├── VERTEX_FORMATS.md
│   ├── PERFORMANCE_BUDGETS.md
│   └── BACKEND_CONTRACT.md
└── benchmarks/
    ├── ModelUploadBenchmark.cpp
    └── DrawSubmissionBenchmark.cpp
```

**ملاحظات ملكية مهمة:**
- لا تنقل `RuntimeAssetResolver` إلى هذا المجلد ولا تنشئ نسخة منه؛ استهلك عقد المالك الصحيح في RuntimeRenderer.
- لا تنشئ Backend Vulkan/Metal/OpenGL أو ملفات shader توحي بالدعم قبل توفر منصة، تنفيذ، ربط، واختبارات حقيقية.
- إذا كان المشروع يعتمد حالياً على اصطلاح مجلدات مختلفاً، تُكيّف الأسماء مع الاصطلاح القائم من دون تغيير حدود الملكية.
- لا تُكرر `D3D11RenderCore` أو أنظمة HDR/PBR/Shadow/Texture Streaming هنا؛ اربطها عبر public contracts.

## 7. القدرات المستهدفة للوصول إلى مستوى إنتاجي رفيع

### A. هندسة Mesh
- Static وSkinned meshes، submeshes، material slots، vertex/index formats متعددة.
- تحقق صارم من topology/index ranges/attribute streams وbounds.
- Tangent-space صحيح، normal/tangent handedness، دعم UV channels متعددة وvertex colors.
- LOD chains، mesh simplification metadata، bounds لكل LOD.
- دعم instancing وGPU-driven submission حيث تبرره المنصة.
- المحافظة على local coordinates وscale والوحدات واتفاقية المحاور.

### B. المواد والقوام
- PBR metallic-roughness أولاً، مع تعريف واضح لـ linear/sRGB لكل texture.
- BaseColor, Normal, MetallicRoughness, Occlusion, Emissive، وخصائص إضافية حسب عقد Material.
- Alpha Opaque/Mask/Blend، double-sided، normal scale، sampler/address/filter modes.
- Texture mipmaps، compression formats المدعومة، streaming، residency budget.
- Material variants وshader permutation cache مع حدود تمنع الانفجار في عدد permutations.
- عدم افتراض نجاح تحميل texture؛ fallback واضح ومقاس ومسجل.

### C. التحريك
- Vertex streams لأوزان وعظام skinning.
- دعم skeleton palette وقيود عدد العظام حسب backend، مع partitioning عند الحاجة.
- مسارات static/skinned منفصلة في draw packets.
- Morph targets وGPU deformation فقط من خلال عقد النظام المالِك، مع اختبارات تطابق CPU/GPU.
- عدم الخلط بين ModelRendering وملكية نظام Animation أو Character Rig.

### D. الأداء
- Frustum/occlusion culling عند توفر بياناته، ثم LOD selection.
- Render queue، sorting حسب pipeline/material/depth، instancing.
- asynchronous asset preparation وGPU upload queue مع synchronization آمن.
- Resource cache بإصدارات، reference tracking، eviction، وdevice recovery.
- قياس draw calls، triangles، upload bytes، resident bytes، cache hit rate، CPU/GPU time.
- ميزانيات معلنة للأجهزة المستهدفة؛ لا تفرض 8K textures أو أعلى LOD على كل جهاز.

### E. الجودة والاعتمادية
- Validation layer داخلية، GPU debug labels، error reporting، diagnostics panel.
- اختبارات unit/contract/integration، واختبارات stress وdevice-loss.
- Golden image tests مع توثيق اختلافات التعريفات وعتبات المقارنة.
- Profiling scenes ثابتة وقابلة لإعادة الإنتاج.
- توافق صيغ الأصول وإصداراتها، وتوثيق أي تغيير breaking في API.
- اختبارات تحميل/إزالة آلاف الأصول ومنع تسرب الذاكرة.

## 8. خطة التنفيذ ذات الأولوية

| المرحلة | العمل | معيار الإغلاق |
|---|---|---|
| P0 — تصحيح الأساس | تصحيح README؛ تثبيت حدود الملكية؛ حسم سياسة التحويلات؛ توثيق vertex/material contracts؛ إصلاح التحقق من ranges والبيانات | لا تناقض بين الوثائق وCMake والشجرة؛ اختبارات validation ناجحة |
| P1 — صحة النموذج | إزالة التطبيع الإجباري من مسار الأصل؛ بناء mesh upload descriptor؛ الحفاظ على normals/tangents/UVs؛ submesh/material validation | Mesh يحتفظ بمقاسه وبياناته، ونتائج الاختبارات تثبت ذلك |
| P2 — الموارد | فصل cache عن renderer؛ asset revision invalidation؛ texture validation/mips/sRGB؛ device recovery | تحديث/إزالة/إعادة إنشاء الموارد دون stale handles أو leaks |
| P3 — المواد والإضاءة | ربط Material contract بنظام PBR وHDR وLighting الموجود في Level 5؛ shader variants موثقة | تحقق بصري مرجعي للمواد والفضاء اللوني؛ لا ادعاء PBR قبل الاختبار |
| P4 — قابلية التوسع | Render queue، sorting، culling، LOD، instancing، تحميل تدريجي | benchmarks تثبت التحسن ضمن مشاهد مرجعية |
| P5 — التحريك | static/skinned pipelines وmorph integration عبر المالكين | نموذج متحرك صحيح مع اختبارات عظام/أوزان/حالات حدودية |
| P6 — تعدد المنصات | واجهة backend محايدة ثم backend إضافي عند وجود منصة فعلية | نفس contract tests تعمل على كل backend مدعوم |
| P7 — الإنتاج | stress tests، golden images، profiling، budgets، وثائق API/migration | بوابة إصدار موثقة بنتائج فعلية على الأجهزة المستهدفة |

لا تبدأ P4/P5/P6 قبل تثبيت صحة البيانات والموارد في P0–P3؛ تحسين الأداء فوق مسار غير صحيح يضاعف التعقيد.

## 9. مصفوفة الحالة

| المجال | الحالة حسب المصدر الحالي | المطلوب |
|---|---|---|
| D3D11 mesh upload | موجود جزئياً | validation أوسع وحفظ attributes |
| GPU model cache | موجود أولياً | revisions, eviction, recovery |
| material batches | موجودة أولياً | range validation وmaterial contract كامل |
| diffuse texture | موجودة | mip/sRGB/compression/streaming |
| PBR | غير مثبت في هذا الموديول | ربط حقيقي بعقد PBR |
| normals/tangents في shader | غير مكتمل | vertex streams وlighting صحيح |
| preview mesh | موجود | فصل preview transforms عن بيانات الأصل |
| scene draw submission | موجود | render queue/culling/sorting |
| LOD/instancing | غير ظاهر هنا | تنفيذ وقياس |
| skeletal/morph rendering | غير ظاهر هنا | تكامل مع أنظمة التحريك |
| backend abstraction | غير موجود في الواجهة الحالية | عقد مستقل عن D3D11 |
| device recovery | غير مثبت | إعادة بناء الموارد |
| tests/benchmarks | غير موجودة في المجلد الحالي | test suite وbenchmarks |
| RuntimeAssetResolver | موصوف في README فقط؛ غير موجود هنا | تحديث الوثيقة واستهلاك المالك الفعلي |

## 10. شروط قبول أي تغيير مستقبلي

لا يُعتبر أي جزء مكتملاً إلا إذا تحققت جميع الشروط ذات الصلة:
1. ملفاته موجودة في المجلد المالك الصحيح، ولا توجد نسخة موازية.
2. API متكامل مع المستهلك الحقيقي؛ لا واجهات أو stubs غير مستخدمة.
3. بيانات الأصل لا تتغير بصمت، والتحويلات والفضاء اللوني موثقان.
4. معالجة الفشل والموارد والتحرير وإعادة التهيئة مثبتة.
5. اختبارات مناسبة أضيفت ونُفذت فعلياً، وتذكر النتائج بدقة.
6. اختبارات الأداء/الصورة نُفذت عندما يكون الادعاء متعلقاً بالأداء/الجودة.
7. توثيق README وعقود النظام متطابق مع المصدر.
8. التقرير النهائي يميز بين Implemented / Integrated / Partial / Planned / Not Verified.

## 11. سياسة التغيير الخاصة بالمستودع

- المستودع الرسمي: https://github.com/melissaslimane2020/GPlatform
- جميع التغييرات مباشرة على `main` فقط.
- ممنوع إنشاء فروع جديدة أو التحويل إلى فرع آخر أو الدمج من فرع آخر.
- بعد أي push/commit، لا تشغّل أو تعِد تشغيل أو تحفّز GitHub Actions أو أي workflow بأي وسيلة. المستخدم وحده يشغّل workflows يدوياً.
- لا تدّعِ أن build أو tests أو runtime أو visual validation نجحت ما لم تُنفذ فعلياً.
- لا تضع ملفات شكلية أو placeholders وتصفها بأنها أنظمة مكتملة.
- حافظ على نظام واحد ومجلد authoritative واحد لكل مسؤولية.

## 12. تعريف النجاح النهائي

يكون ModelRendering بمستوى إنتاجي رفيع عندما:
- يستقبل أصولاً موثقة وصحيحة من مستويات المشروع الأدنى دون تعديل بياناتها.
- يحولها إلى GPU resources بكفاءة، ويعالج تحديثها وإزالتها وفقد الجهاز.
- يقدم مواد PBR وقواماً صحيحاً لونياً عبر أنظمة Level 5 المالكة لتلك القدرات.
- يبني draw packets محسّنة مع culling وLOD وinstancing وفق دعم المنصة.
- يدعم static/skinned/morph paths بالتكامل مع الأنظمة المختصة.
- يعمل من خلال Backend contract مستقل عن API، مع تنفيذ مثبت لكل منصة معلنة.
- يملك اختبارات آلية وبصرية وقياسات أداء وميزانيات ذاكرة.
- تكون وثائقه دقيقة، ولا تتجاوز ادعاءاتها ما يثبته المصدر والاختبار.

**الخلاصة:** الأولوية ليست إضافة أكبر عدد من الملفات أو المؤثرات، بل إصلاح صحة البيانات وحدود الملكية وإدارة الموارد أولاً، ثم بناء pipeline مواد/إضاءة صحيح، وبعدها التوسع في الأداء والتحريك والمنصات. هذا الترتيب هو الطريق الأكثر أماناً للوصول إلى نظام قوي وقابل للصيانة بدلاً من renderer متضخم يصعب الوثوق به.
