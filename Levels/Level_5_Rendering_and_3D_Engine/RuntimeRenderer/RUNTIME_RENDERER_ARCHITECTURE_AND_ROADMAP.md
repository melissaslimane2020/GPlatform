# System 49 — Runtime Renderer
## الوثيقة الرسمية للهندسة المعمارية والتقييم وخطة الوصول إلى مستوى إنتاجي احترافي

- **المستودع:** `melissaslimane2020/GPlatform`
- **المستوى:** `Level_5_Rendering_and_3D_Engine`
- **الوحدة المالكة:** `RuntimeRenderer`
- **المسار القانوني الوحيد للتنفيذ:** `Levels/Level_5_Rendering_and_3D_Engine/RuntimeRenderer/`
- **النظام:** System 49
- **حالة هذه الوثيقة:** مواصفات هندسية وخطة تطوير وتحقق؛ ليست ادعاءً بأن جميع القدرات المذكورة منفذة.
- **نطاق المنصة الذي يظهر في التنفيذ الحالي:** Windows + Direct3D 11.
- **قاعدة الملكية:** التنفيذ الخاص بالمشغّل يبقى في هذه الوحدة. الأنظمة المشتركة تبقى في وحداتها المالكة وتُستهلك عبر واجهاتها العامة.

---

## 1. الملخص التنفيذي

Runtime Renderer هو مسار تشغيل اللعبة المستقل في GPlatform. مسؤوليته تحويل مشروع أو مشهد قابل للتشغيل إلى تجربة مرئية وتفاعلية: تهيئة منصة التشغيل، تحميل المشروع وحزمته، بدء GameRuntime، استقبال الإدخال، تحديث الإطار، مزامنة أصول المشهد مع موارد GPU، تنفيذ التصيير، تقديم الصورة إلى نافذة العرض، ثم تحرير الموارد بأمان.

يجب ألا يعتمد المشغّل على تطبيق المحرر أو لوحات المحرر أو دورة حياة واجهته. يجب أن يكون بالإمكان تشغيل اللعبة من خلال `GPlatformPlayer` باستخدام مشروع أو مشهد أو حزمة منشورة، مع المحافظة على عقود الأنظمة المشتركة وعدم نسخ ملكيتها.

**الهدف النهائي:** Runtime مستقل، قابل للتوسعة، قابل للتشخيص والاختبار، ثابت الأداء، ذو جودة صورة عالية، مع مسار واضح لإضافة منصات رسومية أخرى دون ربط منطق اللعبة بواجهة رسومية واحدة.

## 2. ما الموجود حالياً وفق الملفات التي تمت مراجعتها

تمت مراجعة الملفات التالية على الفرع `main` وقت إعداد الوثيقة:

- `README.md`
- `CMakeLists.txt`
- `include/GPlatform/Renderer/D3D11RuntimeRenderer.hpp`
- `include/GPlatform/Renderer/RuntimeAssetResolver.hpp`
- `src/Renderer/D3D11RuntimeRenderer.cpp`
- `src/Renderer/RuntimeAssetResolver.cpp`
- `src/PlayerMain.cpp`

### 2.1 البنية الحالية المثبتة في المصدر

1. **مكتبة Runtime Renderer:** هدف CMake باسم `GPlatformD3D11RuntimeRenderer`.
2. **مشغّل مستقل:** هدف تنفيذي باسم `GPlatformPlayer` بنافذة Win32.
3. **اعتماد رسومي:** يستخدم `D3D11RenderCore` و`D3D11SceneRenderer` من الوحدات المشتركة، ويربط `GPlatformRuntime` و`GPlatformModelRendering` و`d3dcompiler`.
4. **دورة حياة renderer:** توجد عمليات Initialize وResize وRender وShutdown، مع فحص حالة الجاهزية.
5. **Swap chain / frame flow:** يبدأ الإطار عبر `BeginFrame` وينهيه عبر `Present` مع خيار VSync.
6. **الكاميرا:** يحاول اختيار الكاميرا الأساسية من المشهد، ويستخدم كاميرا احتياطية ثابتة عند عدم توفر مصفوفات كاميرا صالحة.
7. **مزامنة الأصول:** يتتبع RuntimeAssetResolver أصول النماذج والخامات والأنسجة المشار إليها في كيانات المشهد، ويحملها عبر GameRuntime ويضيفها إلى D3D11SceneRenderer، ويحذف ما لم يعد مستخدماً.
8. **إدارة التغييرات:** يعيد ضبط مخازن الأصول عند تغير جذر المشروع أو مراجعة الأصول.
9. **Player host:** يقرأ مساراً من سطر الأوامر، ويدعم امتدادات `.gproj` و`.gscene` و`.gpack`، ويفك الحزمة إلى مجلد مؤقت ثم يتحقق من manifest المضمن.
10. **إدخال اللعبة:** توجد روابط أساسية للحركة عبر WASD والمسافة وCtrl، وتُمرر رسائل Win32 إلى InputSystem.
11. **دورة الإطار:** يستخدم `GameRuntime::TickFrame` لمعالجة الإدخال وتحديث الإطار واستدعاء renderer.
12. **إدارة الإغلاق:** توجد عمليات إيقاف للـ runtime والـ renderer وتنظيف مجلد الحزمة المؤقت وإلغاء تسجيل النافذة.

### 2.2 ما لا تثبته الملفات التي تمت مراجعتها

وجود استدعاء إلى نظام مشترك لا يثبت وحده أن كل ميزة داخل ذلك النظام مكتملة أو متصلة أو تعمل على جميع الأجهزة. لذلك لا تعتبر هذه الوثيقة HDR أو PBR أو الظلال أو الإضاءة أو Android أو Vulkan أو Direct3D 12 ميزات مكتملة في Runtime Renderer لمجرد وجود وحدات أخرى في Level 5.

يجب فحص المصدر الفعلي والاختبارات والتشغيل لكل ميزة قبل نقل حالتها إلى «مكتملة».

---

## 3. التقييم الهندسي: ما ينقص النظام

التقييم أدناه يميز بين النواقص الظاهرة في نطاق الوحدة وبين القدرات التي يجب تدقيق مالكها المشترك قبل تقرير حالتها.

### 3.1 فجوات ظاهرة في Runtime Renderer

- واجهة renderer مرتبطة مباشرة بـ D3D11 وأنواع Win32؛ لا يوجد حتى الآن عقد backend محايد يتيح تبديل Graphics API دون تسرب تفاصيل المنصة.
- Player host خاص بـ Win32، ولا تظهر في هذه الوحدة طبقة Player مستقلة عن نظام النوافذ.
- اختيار الكاميرا الاحتياطية ثابت، ولا يظهر نظام واضح لإدارة عدة كاميرات أو أولوية الكاميرا أو الانتقال بينها أو التحقق من صلاحية إعداداتها.
- إعداد aspect ratio للمصفوفة يُعدل يدوياً في مسار الكاميرا؛ يلزم توحيد حساب projection مع إعدادات الكاميرا وحجم viewport ونوع الإسقاط.
- استدعاء `RenderScene(scene, view, projection, false, 0.0f)` يستخدم قيماً ثابتة للوسائط الأخيرة؛ يجب توثيق معناها وربطها بحالة الإطار الفعلية عند الحاجة.
- لا تظهر في الوحدة واجهة موحدة لتقارير الأداء أو إحصاءات GPU أو أسماء موارد التصيير أو رسائل debug markers.
- لا تظهر اختبارات مستقلة خاصة بدورة حياة Runtime Renderer أو Player host أو Asset Resolver ضمن محتويات المجلد التي تمت مراجعتها.
- لا تظهر سياسة واضحة لاستعادة الجهاز عند فقدان/إعادة إنشاء موارد الرسوم أو عند تغيير adapter أو فشل Present.
- لا تظهر سياسة معلنة للتعامل مع النافذة المصغرة أو إيقاف التصيير عند عدم وجود سطح عرض صالح، بخلاف تجاهل Resize ذي الأبعاد الصفرية.
- لا توجد في الواجهة العامة الحالية خيارات موثقة لجودة التصيير أو الدقة الديناميكية أو حد الإطارات أو إعدادات العرض.
- لا تظهر آلية تحميل غير متزامن للأصول أو جدولة رفع الموارد إلى GPU أو إدارة أولويات streaming.
- لا يظهر نظام موحد لإعادة المحاولة للأصول الفاشلة؛ معرفات الفشل تبقى في مجموعة الفشل إلى أن تتغير مراجعة المشروع/الأصول أو تزال الإشارة إليها.
- يلزم تدقيق سلامة فك الحزم: منع path traversal، التحقق من أحجام الملفات وعددها والحدود الإجمالية، منع الروابط غير الآمنة، والتحقق من المسارات قبل الكتابة.
- يلزم تدقيق تنظيف الملفات المؤقتة عند الانهيار أو انقطاع الطاقة، مع سياسة احتفاظ وتنظيف آمنة لا تحذف بيانات خارج مجلد المشغّل.
- لا تظهر سياسة واضحة لرسائل الأخطاء المنظمة أو سجلات التشغيل أو تقارير الأعطال أو رمز خروج يميز نوع الفشل.

### 3.2 مجالات يجب تدقيقها مع الوحدات المالكة

لا ينبغي إعادة تنفيذ هذه الأنظمة داخل RuntimeRenderer. المطلوب التأكد من أن Runtime Renderer يستهلك عقودها الصحيحة وأنها متصلة في المسار النهائي:

- Direct3D 11 Render Core: device/context/swap chain، إدارة الموارد، framebuffer/targets، resize، state cache، device-loss handling.
- Model Rendering: mesh/material/texture binding، draw submission، instancing، skinning، LOD، culling.
- Runtime: fixed/variable timestep، lifecycle، scene activation، pause/resume، deterministic update عند الحاجة.
- Asset Pipeline: manifest، dependency graph، validation، cooked assets، versioning، compression، integrity checks.
- Camera & Visibility: camera selection، frustum culling، occlusion culling، LOD selection.
- Lighting: PBR، shadow maps، image-based lighting، environment probes، light limits and batching.
- HDR & Post Processing: HDR render targets، exposure، tone mapping، bloom، color grading، anti-aliasing، upscaling.
- Shader/Pipeline: shader variants، reflection، cache، compilation diagnostics، fallback shaders.
- Input/Audio/Window: focus changes، suspend/resume، device hot-plug، DPI، fullscreen/windowed، audio interruption.
- Android: lifecycle، surface recreation، context loss، touch/gamepad، thermal/battery-aware quality. لا يوجد في هذه الوحدة الحالية دليل على Player Android مكافئ.

---

## 4. المعمارية المستهدفة

### 4.1 مبدأ فصل المسؤوليات

يجب فصل النظام إلى طبقات واضحة، مع منع اعتماد الطبقات الأساسية على واجهة المحرر:

1. **Player Platform Host**
   - نافذة العرض، event/message pump، DPI، fullscreen، focus، suspend/resume.
   - إدخال المنصة وربطها بـ InputSystem.
   - لا يحتوي منطق تحميل الأصول أو تنفيذ التصيير.

2. **Player Application / Bootstrap**
   - قراءة arguments/configuration.
   - اختيار project/scene/package.
   - التحقق من المدخلات والـ manifest.
   - تهيئة الخدمات بالترتيب الصحيح وإدارة rollback عند الفشل.

3. **Runtime Session**
   - إدارة GameRuntime، حالة المشروع والمشهد، Start/Pause/Resume/Stop.
   - fixed timestep وframe pacing وdelta-time policy.
   - لا يعرف تفاصيل D3D11.

4. **Runtime Asset Orchestration**
   - تحليل asset dependencies من المشهد.
   - تحميل CPU-side، validation، decompression، scheduling.
   - تسليم أوامر إنشاء الموارد إلى backend على thread المسموح به.
   - cache keys تتضمن asset GUID + version/hash + device generation.
   - eviction وretry وfailure reporting.

5. **Renderer Frontend**
   - عقد محايد للـ graphics API.
   - frame lifecycle، camera packet، render settings، render graph inputs.
   - لا يحتوي HWND أو ID3D11Device في الواجهات العامة.

6. **Graphics Backend**
   - D3D11 حالياً؛ backends أخرى عند اعتمادها.
   - device/swapchain/resource creation، command submission، synchronization، presentation.
   - كل backend يعلن capabilities الحقيقية.

7. **Render Pipeline**
   - passes مرتبة صراحةً مع dependencies وresource lifetime.
   - depth/prepass عند الحاجة، opaque، masked، transparent، shadows، lighting، sky/environment، post-processing، UI/composition، output.
   - لا يُفترض أن كل pass متاح لكل backend؛ pipeline يختار المسار المدعوم.

8. **Diagnostics & Quality**
   - GPU/CPU timings، memory budgets، draw/triangle counts، shader errors، validation messages.
   - quality profiles حسب المنصة والقدرات والحرارة والذاكرة.

### 4.2 تدفق البيانات المطلوب

`Project/Package → Manifest Validation → Runtime Session → Active Scene → Camera & Visibility → Asset Dependency Resolution → CPU Asset Data → GPU Resource Upload → Render Graph → HDR/LDR Output Pipeline → Swap Chain/Surface → Display`

يجب أن تكون لكل مرحلة عقود واضحة، وأخطاء قابلة للتشخيص، واختبارات تغطي النجاح والفشل وإعادة التهيئة.

### 4.3 اتجاه الاعتماد

- RuntimeRenderer يعتمد على GameRuntime وInputSystem والوحدات الرسومية المشتركة عبر public APIs.
- الوحدات المشتركة لا تعتمد على RuntimeRenderer أو Player executable.
- لا يستورد RuntimeRenderer ملفات أو واجهات من EditorUI.
- لا تنشأ نسخة ثانية من D3D11RenderCore أو ModelRendering أو Asset Pipeline داخل هذا المجلد.
- أي API عامة جديدة يجب أن تتضمن سياسة توافق وإصدار واختبارات للمستهلكين.

---

## 5. التخطيط المقترح للملفات

هذا تخطيط مستهدف تدريجي، وليس قائمة ملفات يجب إنشاؤها كقوالب فارغة. لا يُضاف ملف إلا عندما توجد مسؤولية فعلية وتنفيذ واختبارات مرتبطة به.

```text
RuntimeRenderer/
├── CMakeLists.txt
├── README.md
├── RUNTIME_RENDERER_ARCHITECTURE_AND_ROADMAP.md
├── include/GPlatform/Renderer/Runtime/
│   ├── IRuntimeRenderer.hpp
│   ├── RuntimeRendererTypes.hpp
│   ├── RuntimeRenderSettings.hpp
│   ├── RuntimeFrameContext.hpp
│   ├── RuntimeRendererCapabilities.hpp
│   ├── RuntimeRendererDiagnostics.hpp
│   ├── RuntimeCameraProvider.hpp
│   ├── RuntimeAssetStreaming.hpp
│   └── RuntimePlayerConfiguration.hpp
├── src/
│   ├── PlayerMain.cpp
│   ├── Bootstrap/
│   │   ├── PlayerBootstrap.cpp
│   │   └── PlayerConfiguration.cpp
│   ├── Platform/
│   │   └── Win32/
│   │       ├── Win32PlayerHost.cpp
│   │       ├── Win32Window.cpp
│   │       └── Win32MessagePump.cpp
│   ├── Renderer/
│   │   ├── RuntimeRendererFacade.cpp
│   │   ├── RuntimeFrameCoordinator.cpp
│   │   ├── RuntimeCameraProvider.cpp
│   │   ├── RuntimeAssetResolver.cpp
│   │   ├── RuntimeAssetStreaming.cpp
│   │   └── Diagnostics/
│   │       ├── RuntimeGpuProfiler.cpp
│   │       └── RuntimeRenderTelemetry.cpp
│   └── Security/
│       └── RuntimePackageValidation.cpp
├── tests/
│   ├── CMakeLists.txt
│   ├── RuntimeRendererLifecycleTests.cpp
│   ├── RuntimeAssetResolverTests.cpp
│   ├── RuntimeCameraSelectionTests.cpp
│   ├── RuntimePackageSecurityTests.cpp
│   ├── RuntimeResizeAndSuspendTests.cpp
│   └── RuntimeFrameCoordinatorTests.cpp
├── docs/
│   ├── RENDERER_CONTRACTS.md
│   ├── PLATFORM_SUPPORT_MATRIX.md
│   ├── ASSET_STREAMING_POLICY.md
│   ├── PERFORMANCE_BUDGETS.md
│   └── TROUBLESHOOTING.md
└── benchmarks/
    ├── CMakeLists.txt
    └── RuntimeRendererBenchmarks.cpp
```

**ملاحظات مهمة:**
- `IRuntimeRenderer` عقد مقترح، وليس مبرراً لإضافة abstraction غير مستخدم. يجب تصميمه حول احتياجات أكثر من backend أو فصل المنصة عن renderer.
- لا تكرر ملفات الـ D3D11 backend التي يملكها Render Core. أضف داخل RuntimeRenderer فقط orchestration الخاص بالمشغّل.
- إذا بقي المشروع Windows/D3D11 فقط في المرحلة الحالية، يمكن أن يبقى backend محدداً داخلياً، مع فصل واجهة Player host عن تفاصيله.
- Android host وVulkan/D3D12 backends مراحل مستقلة تتطلب منصات بناء واختبارات وأجهزة فعلية؛ لا تُعلن مدعومة قبل ذلك.

---

## 6. متطلبات الجودة والميزات المستهدفة

### 6.1 دورة حياة الإطار

- ترتيب موثق وثابت: platform events → input → runtime update → camera/visibility → asset streaming → render graph → present.
- دعم fixed timestep للمحاكاة مع interpolation للتصيير عند الحاجة.
- delta-time clamping وسياسة واضحة عند التوقف الطويل أو فقدان التركيز.
- عدم تنفيذ rendering على surface بحجم صفر.
- التعامل مع resize المتكرر دون تسريب موارد أو استخدام موارد قديمة.
- استعادة منظمة بعد suspend/resume وإعادة إنشاء surface/device عند الحاجة.
- إغلاق آمن idempotent؛ يمكن استدعاء Shutdown دون double-release أو حالة غير صالحة.

### 6.2 إدارة الأصول والذاكرة

- asset manifest موثوق مع schema/version وhashes وdependency graph.
- فصل CPU asset lifetime عن GPU resource lifetime.
- تحميل غير متزامن، إلغاء الطلبات، ترتيب الأولويات، ورفع الموارد إلى GPU في نقاط آمنة.
- cache deduplication ومنع تحميل الأصل نفسه عدة مرات.
- retry policy مع backoff أو إعادة المحاولة عند تغير الملف/المراجعة/الجهاز.
- eviction حسب budgets وLRU/priority مع احترام الموارد النشطة.
- memory telemetry: system RAM وGPU memory المقدرة، أحجام textures/meshes، وعدد الموارد.
- streaming للـ mip levels وLOD عند دعم pipeline.
- fallback واضح عند غياب أصل، مع error report لا يخفي السبب.

### 6.3 الكاميرا والرؤية

- Primary camera selection بعقد واضح وأولوية deterministic.
- التحقق من matrices وnear/far/FOV/orthographic bounds.
- فصل view وprojection عن viewport/aspect policy.
- دعم أكثر من camera عند الحاجة: game camera، cutscene، spectator، split-screen.
- frustum culling وLOD وocclusion culling حسب دعم Model Rendering.
- معالجة تغير دقة العرض وrender scale دون تشويه.

### 6.4 جودة التصيير

يجب أن يستهلك RuntimeRenderer مسار التصيير المشترك ويضمن أن إعدادات التشغيل تصل إليه فعلياً:

- Physically Based Rendering مع material workflow موحد.
- HDR targets بدقة مناسبة مثل RGBA16F عند دعمها، مع فحص framebuffer/format capabilities.
- exposure وtone mapping وcolor-space correctness.
- shadow quality tiers وcascaded shadows عند الحاجة.
- IBL/environment lighting.
- anti-aliasing، bloom، color grading، motion blur أو depth of field فقط عند وجود مبرر أداء/جودة.
- resolution scaling/dynamic resolution مع حدود واضحة.
- shader fallback وpipeline cache.
- لا تقم بالـ clamp المبكر لقيم HDR ولا تدّع HDR عند استخدام مسار SDR.
- أي جودة 4K/8K هي هدف إخراج/أصول يتطلب قياس الذاكرة والأداء، وليست ضماناً تلقائياً من renderer.

### 6.5 Player وتجربة التشغيل

- CLI موثق: project/scene/package، configuration، log level، window mode، resolution، safe mode.
- رسائل خطأ مفهومة للمستخدم مع تفاصيل تقنية في السجل.
- دعم windowed/fullscreen/borderless، DPI، multi-monitor، display refresh.
- pause/resume عند فقدان التركيز أو تصغير النافذة وفق إعدادات المشروع.
- إعدادات VSync/frame cap قابلة للضبط.
- حفظ crash dump/diagnostic bundle بموافقة وسياسة خصوصية واضحة.
- فصل exit codes: invalid arguments، invalid package، project load، runtime start، graphics initialization، fatal frame failure.

---

## 7. الأمان والموثوقية

### 7.1 التحقق من حزم GPack

قبل استخراج أي حزمة:
- رفض المسارات المطلقة ومسارات `..` وأي مسار يخرج عن مجلد الاستخراج.
- canonicalize لكل destination والتحقق من أنه داخل جذر الاستخراج.
- رفض symlinks أو reparse points غير المسموح بها.
- تحديد أقصى عدد ملفات وحجم إجمالي وحجم ملف منفرد ونسبة ضغط.
- منع archive bombs والملفات المتكررة أو المتعارضة case-insensitively على Windows.
- التحقق من manifest وschema وhashes والإصدارات والتبعيات.
- استخراج ذري قدر الإمكان إلى staging directory ثم اعتماد النتيجة بعد نجاح التحقق.
- تنظيف staging عند الفشل دون لمس ملفات خارج النطاق.
- اختبار fuzzing لمدخلات الحزم غير السليمة.

### 7.2 حدود الفشل

- لا تبتلع الاستثناءات بصمت؛ سجل السبب والسياق ومعرف الأصل.
- لا تترك asset في failed set إلى الأبد دون retry/invalidation policy.
- لا تستخدم موارد GPU بعد device generation قديم.
- لا تسمح للـ renderer أن يواصل العرض بعد فشل تهيئة أساسي وكأن كل شيء سليم.
- كل عملية تهيئة متعددة الخطوات يجب أن تدعم rollback جزئياً وبترتيب عكسي.

---

## 8. الاختبارات ومعايير القبول

لا يُعلن النظام جاهزاً للإنتاج بناءً على نجاح compilation فقط.

### 8.1 اختبارات الوحدة

- اختيار الكاميرا وصحة مصفوفات العرض والإسقاط.
- asset resolver: تحميل/إزالة/تغيير revision/فشل/إعادة محاولة.
- حساب budgets وcache invalidation.
- إعدادات renderer والتحقق من القيم غير الصالحة.
- manifest schema والتحقق من hashes والاعتماديات.

### 8.2 اختبارات التكامل

- تشغيل مشروع بسيط من `.gproj`.
- تشغيل مشهد مستقل من `.gscene`.
- تشغيل حزمة `.gpack` سليمة.
- رفض حزمة تالفة أو manifest غير صحيح أو مسارات خبيثة.
- مشهد يحوي عدة نماذج وخامات وأنسجة وكاميرات.
- تغيير scene/project أثناء الجلسة إذا كان runtime يدعم ذلك.
- تغيير حجم النافذة بشكل متكرر.
- minimize/restore/focus loss/suspend/resume.
- فشل GPU initialization أو shader compilation أو asset upload.
- إغلاق طبيعي وفشل في منتصف التهيئة.

### 8.3 اختبارات الأداء والاستقرار

- frame time: median و95th و99th percentile، وليس FPS المتوسط فقط.
- CPU time لكل مرحلة وGPU time لكل pass.
- draw calls، triangles، state changes، texture binds، upload bytes.
- RAM/VRAM trends واكتشاف التسرب بعد جلسات طويلة.
- cold start وwarm start ووقت تحميل المشروع.
- اختبارات soak طويلة ومشاهد stress.
- قياس على أجهزة مرجعية متعددة، مع حفظ GPU/driver/OS/build metadata.

### 8.4 بوابة القبول

لا تتحول الميزة إلى `Implemented` إلا إذا:
1. يوجد تنفيذ حقيقي داخل المالك الصحيح.
2. موصولة فعلياً في مسار التشغيل.
3. لها اختبارات مناسبة ناجحة أو تحقق يدوي موثق حيث يتعذر الاختبار الآلي.
4. تم التحقق من سلوك الفشل وإدارة الموارد.
5. تم قياس الأداء على المنصات المعلنة.
6. لا توجد stubs أو placeholders تقدم نفسها كميزات مكتملة.
7. تم توثيق القيود المعروفة.

---

## 9. خطة التنفيذ المرحلية

### المرحلة 0 — تثبيت خط الأساس
- جرد كل الملفات والاعتماديات ومواقع الاستدعاء.
- مراجعة CMake dependency graph ومنع أي اعتماد على EditorUI.
- توثيق العقود الحالية لـ GameRuntime وD3D11RenderCore وD3D11SceneRenderer.
- إضافة خريطة ميزة: Implemented / Partial / Missing / Unverified.
- عدم نقل ملفات أو إعادة تسمية APIs قبل فهم كل المستهلكين.

**مخرج المرحلة:** تقرير baseline موثق وخريطة ملكية واعتماديات.

### المرحلة 1 — صلابة Player lifecycle
- فصل bootstrap عن WinMain تدريجياً.
- توحيد cleanup وrollback.
- معالجة resize/minimize/focus/suspend/resume.
- إضافة logging وexit codes وdiagnostics.
- اختبارات lifecycle وfailure injection.

**مخرج المرحلة:** Player مستقر في حالات التشغيل والإغلاق والفشل.

### المرحلة 2 — Renderer contracts والكاميرا
- تعريف frame context وrender settings وcapabilities.
- إزالة القيم الثابتة غير المبررة من مسار الكاميرا.
- توحيد viewport/aspect/projection.
- إضافة camera validation وcamera selection tests.
- الحفاظ على backend الحالي دون كسر المستهلكين.

**مخرج المرحلة:** مسار إطار وكاميرا واضح وقابل للاختبار.

### المرحلة 3 — Asset pipeline داخل Runtime
- توحيد dependency resolution.
- تحميل غير متزامن وجدولة GPU upload.
- retry/invalidation/eviction وresource generation.
- حدود ذاكرة وstreaming.
- اختبارات الحزم والأصول والفشل.

**مخرج المرحلة:** تحميل أصول موثوق وقابل للتوسع دون توقف الإطار بسبب تحميل غير ضروري.

### المرحلة 4 — Render pipeline والجودة
- تدقيق ربط RuntimeRenderer بالـ Render Core وModel Rendering.
- إكمال HDR وPBR والإضاءة والظلال وpost-processing في الوحدات المالكة.
- ربط runtime settings بهذه القدرات.
- GPU profiling وquality tiers وdynamic resolution.
- مقارنة صور مرجعية واختبارات أداء.

**مخرج المرحلة:** صورة نهائية متسقة وقابلة للقياس، مع إعلان صريح للميزات المدعومة.

### المرحلة 5 — تعدد المنصات والـ backends
- تصميم Player platform contract مستقل عن Win32.
- إضافة Android host بعد تجهيز lifecycle/surface/input.
- إضافة backend جديد فقط عند وجود متطلبات واختبارات وأجهزة مرجعية.
- توحيد capability negotiation وfallbacks.

**مخرج المرحلة:** تعدد منصات حقيقي، لا مجرد أسماء أو واجهات فارغة.

### المرحلة 6 — الإنتاج والتحسين
- soak tests، crash diagnostics، security fuzzing.
- performance budgets لكل فئة أجهزة.
- asset compatibility/version migration.
- packaging/release validation.
- توثيق الدعم الرسمي ونطاق الأجهزة.

**مخرج المرحلة:** إصدار إنتاجي له معايير قبول وقياسات وقيود معلنة.

---

## 10. مصفوفة حالة المزايا

| المجال | ما يظهر حالياً | المطلوب قبل اعتباره احترافياً |
|---|---|---|
| Standalone Player | Win32 Player موجود | lifecycle tests، CLI، crash diagnostics |
| D3D11 integration | يعتمد على D3D11 Render Core | device-loss recovery وcapability reporting |
| Scene rendering | يستدعي D3D11SceneRenderer | توثيق passes وربط الإعدادات والتحقق البصري |
| Camera | primary camera مع fallback ثابت | camera policy واختبارات projection/viewport |
| Asset sync | GUID tracking للنماذج والخامات والأنسجة | async streaming، retry، budgets، telemetry |
| GPack | extraction + manifest verification | archive security limits وfuzzing وatomic extraction |
| Frame loop | TickFrame مع input/render callbacks | fixed timestep policy وframe pacing/telemetry |
| Resize | يمرر أبعاد النافذة إلى core | minimize/restore/device recovery tests |
| HDR/PBR/Shadows | غير مثبتة من ملفات هذه الوحدة وحدها | تدقيق الوحدات المالكة وإثبات end-to-end |
| Android | غير ظاهر في الوحدة | Android host وsurface lifecycle واختبارات أجهزة |
| Backend abstraction | API الحالي D3D11-specific | عقد محايد فقط عند وجود backend إضافي فعلي |
| Tests/Benchmarks | لا تظهر في محتويات المجلد التي تمت مراجعتها | suites مستقلة وbenchmarks وCI policy متوافقة مع قواعد المشروع |

---

## 11. الملفات والمخرجات الإضافية ذات الأولوية

الأولوية ليست إنشاء أكبر عدد من الملفات؛ الأولوية سد فجوات موثقة:

1. `tests/CMakeLists.txt` واختبارات lifecycle/asset resolver/package validation.
2. `docs/PLATFORM_SUPPORT_MATRIX.md` لتحديد ما يعمل فعلياً على كل منصة وAPI.
3. `docs/RENDERER_CONTRACTS.md` لتثبيت واجهات frame/camera/capabilities.
4. `docs/PERFORMANCE_BUDGETS.md` لتحديد أهداف frame time والذاكرة حسب فئة الجهاز.
5. `RuntimeRendererDiagnostics` بعد تحديد مصدر بيانات GPU/CPU الحقيقي.
6. `RuntimePackageValidation` إذا لم تكن ضوابط الأمان مملوكة ومطبقة بالكامل في AssetCooker/ProjectExportService.
7. `RuntimeAssetStreaming` فقط بعد تدقيق إمكانيات التحميل والرفع الحالية في GameRuntime وRender Core لتجنب التكرار.

كل ملف جديد يجب أن يحتوي منطقاً حقيقياً، وأن يُضاف إلى CMake عند الحاجة، وأن يملك tests أو سبباً موثقاً لعدم وجودها.

---

## 12. قواعد التنفيذ والتغيير في المستودع

هذه القواعد إلزامية لكل عمل على GPlatform:

- المستودع الرسمي: `https://github.com/melissaslimane2020/GPlatform`.
- جميع التغييرات مباشرة على الفرع `main) فقط.
- ممنوع إنشاء فرع جديد أو التبديل إلى فرع آخر أو الدفع إلى فرع غير `main`.
- بعد أي push/commit منشور، ممنوع تشغيل أو إعادة تشغيل أو تحفيز GitHub Actions أو أي workflow بأي وسيلة. المستخدم وحده يشغّل workflows يدوياً.
- لا تُنقل ملكية نظام إلى RuntimeRenderer إذا كان له module owner مستقل.
- لا تنشأ نسخ تنفيذية متوازية؛ يجب أن تبقى الوحدة المالكة هي المرجع الوحيد.
- لا placeholders ولا stubs ولا واجهات شكلية بدلاً من التنفيذ.
- لا يُقال «تم التنفيذ» أو «تم الاختبار» أو «تم البناء» أو «تم التحقق بصرياً» إلا إذا حدث ذلك فعلياً.
- عند تعذر تشغيل الاختبارات، يجب التصريح بذلك وتحديد ما تمت مراجعته فقط.
- يجب توثيق الملفات المتغيرة، سبب التغيير، الاعتماديات، الاختبارات المنفذة ونتائجها، والقيود المتبقية.

---

## 13. تعريف النجاح النهائي

يُعتبر Runtime Renderer بمستوى إنتاجي عندما يستطيع مستخدم GPlatform:

1. تشغيل مشروع أو مشهد أو package دون فتح المحرر.
2. الحصول على تجربة متسقة مع إعدادات المشروع والأصول والـ runtime.
3. تشغيل المشهد بكاميرا صحيحة ومواد وإضاءة وتصوير نهائي صحيح حسب قدرات الجهاز.
4. تحميل الأصول تدريجياً وإدارة ذاكرة CPU/GPU دون تسرب أو توقفات غير مقبولة.
5. التعامل مع resize وfocus وsuspend/resume والفشل الرسومي بشكل موثوق.
6. معرفة سبب أي فشل من logs/diagnostics واضحة.
7. تشغيل build على كل منصة معلن دعمها مع اختبارات وقياسات موثقة.
8. المحافظة على استقلال Player عن EditorUI وعلى ملكية الأنظمة المشتركة.
9. تحقيق أهداف الأداء والجودة المحددة مسبقاً على أجهزة مرجعية، لا بمجرد الانطباع البصري.

**الخلاصة:** لا تتحقق الاحترافية بإضافة قائمة طويلة من أسماء التقنيات. تتحقق بوجود مسار بيانات متصل من المشروع إلى الشاشة، وعقود صحيحة، وإدارة موارد موثوقة، واختبارات أمن واستقرار وأداء، وقياس فعلي على الأجهزة، مع فصل صارم للملكية والمسؤوليات.
