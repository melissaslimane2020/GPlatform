# نظام Viewport3D — التقييم الرسمي والهندسة المستهدفة وخطة الوصول إلى مستوى إنتاجي احترافي

**المستودع:** `melissaslimane2020/GPlatform`  
**المستوى:** Level 5 — Rendering and 3D Engine  
**المسار المعتمد:** `Levels/Level_5_Rendering_and_3D_Engine/Viewport3D/`  
**الفرع المستهدف:** `main` فقط  
**نوع الوثيقة:** تقييم هندسي وخطة تنفيذ؛ ليست شهادة بأن الميزات المخطط لها قد نُفذت.  
**نطاق المراجعة:** فحص ملفات الوحدة الظاهرة في المستودع على `main`، وبالأخص README والواجهة العامة وملف التنفيذ. لا تعني هذه المراجعة أن المشروع بُني أو شُغّل أو اختُبر على جهاز فعلي.

---

## 1. الملخص التنفيذي

يمثل **Viewport3D** نافذة العرض ثلاثية الأبعاد التفاعلية داخل محرر GPlatform. وظيفته ليست أن يكون محرك الرسم بأكمله، بل أن يربط واجهة المحرر بمشهد قابل للرسم، ويعرضه، ويتيح للمستخدم التفاعل معه: تحريك الكاميرا، اختيار الكيانات وعناصر المجسم، استعمال أدوات التحويل، معاينة النماذج، وإظهار إطارات الفيديو داخل نافذة العرض.

الحالة التي يمكن إثباتها من الملفات المفحوصة هي وجود أساس فعلي لنافذة عرض أصلية على Windows باستخدام Direct3D 11، مع دورة إنشاء/تغيير حجم/رسم/تدمير، وتفاعل بالماوس، واختيار عناصر، ومعاينة Mesh، وعرض إطار فيديو عبر Presenter منفصل. هذه قاعدة مفيدة وليست بعدُ محرر Viewport بمستوى أدوات الإنتاج المتقدمة.

**التقييم المختصر:** وحدة عاملة من حيث البنية والوظائف الأساسية المعلنة في المصدر، لكنها تحتاج إلى فصل معماري أكبر، وعقود واضحة للتفاعل والرسم، واختبارات مستقلة، وتحسين إدارة الموارد والأداء، وتوسيع دعم المنصات، وتوثيق سلوك كل أداة قبل اعتبارها نظام Viewport إنتاجياً مكتملاً.

لا يجوز وصف النظام بأنه بمستوى Blender أو Unreal Editor أو Unity Editor قبل إثبات تكافؤ الوظائف المطلوبة واختبارها؛ الهدف هنا بناء نظام أصلي متين وقابل للتوسع، لا مجرد تقليد واجهة تلك المنتجات.

## 2. المسؤولية الرسمية وحدود الملكية

### 2.1 ما يملكه Viewport3D

1. نافذة العرض وربطها بنافذة المحرر الأم.
2. استقبال أحداث الإدخال وتحويلها إلى أوامر Viewport.
3. كاميرا العرض التفاعلية: Orbit وPan وZoom، مع مزامنة كاميرا المشهد عند اختيار وضع المعاينة المناسب.
4. عرض المشهد ومحتوى النماذج عبر واجهات أنظمة الرسم الأدنى.
5. اختيار الكيانات وعناصر المجسمات، وتحديد العنصر النشط.
6. عرض أدوات التحويل والـ overlays والـ gizmos ومؤشرات الاختيار.
7. تمرير طلبات التعديل إلى أنظمة المشهد والنمذجة من خلال عقود صريحة.
8. استقبال معاينة الفيديو وعرضها على خيط الرسم.
9. إدارة دورة حياة موارد Viewport التابعة له، وإعادة إنشائها عند تغيير الحجم أو فقدان الجهاز بالتنسيق مع Render Core.
10. توفير معلومات تشخيصية عن حالة النافذة والكاميرا والاختيار والرسم.

### 2.2 ما لا ينبغي أن يملكه

- **Scene / World:** ملكية الكيانات والتحويلات والتسلسل الهرمي وحالة العالم تعود إلى Level 3.
- **Mesh Authoring / Modeling:** هندسة المصدر، عمليات النمذجة، تاريخ التراجع/الإعادة وبيانات التحرير تعود إلى Level 4 وأنظمة النمذجة المختصة.
- **GPU Device / Swap Chain:** ملكية الجهاز والسياق وموارد العرض الأساسية ودورة تقديم الإطار تعود إلى `Direct3D11RenderCore` أو Backend آخر.
- **Model/Asset Registry:** هوية الأصول واستيرادها وتخزينها وإدارة دورة حياتها تعود إلى Level 2.
- **Video decoding / timeline scheduling:** فك الترميز والجدولة ومصدر الإطارات تعود إلى أنظمة الوسائط والجدول الزمني؛ Viewport يعرض إطاراً جاهزاً فقط.
- **Editor UI ownership:** المحرر المضيف يملك تخطيط اللوحات والقوائم وتوجيه الأوامر؛ Viewport لا يصبح نظام واجهة المستخدم بأكمله.

يجب ألا تنشأ نسخة ثانية من أي نظام يملكه مستوى آخر، وألا تُنقل مسؤولية Viewport إلى Render Core لمجرد أن كليهما يتعامل مع الرسم.

## 3. ما يحتويه النظام حالياً بحسب المصدر المفحوص

### 3.1 الوحدة والملفات الظاهرة

المحتوى الذي ظهر في شجرة المجلد:

- `README.md`
- `include/GPlatform/Renderer/D3D11Viewport.hpp`
- `src/D3D11Viewport.cpp`

لم يظهر ضمن هذه الشجرة ملف `CMakeLists.txt` خاص بالوحدة أو مجلد اختبارات محلي. قد تكون عملية البناء موصولة من إعدادات CMake أعلى المستودع، لكن ذلك لا يعوّض غياب عقد بناء واختبارات واضحين مملوكين للوحدة.

### 3.2 الواجهة العامة الموجودة

تتضمن الواجهة العامة التي تمت مراجعتها وظائف من قبيل:

- `Create`, `Resize`, `Destroy`
- `Render(Scene*)`
- `SetVSync`
- `SetPreviewMesh`, `SetModelAsset`, `ClearModelAssets`
- `SetVideoPreviewFrame`
- `SetModelingMesh`, `SetSelectionMode`, `MarkModelingMeshDirty`
- `SetTransformTool`, `SetSelectedEntity`
- callbacks لاختيار الكيان وتغيير التحويل وطلب قائمة السياق
- `IsReady` و `GetWindow`

هذا يثبت وجود نقطة تكامل فعلية بين المضيف والـ Viewport، لكنه لا يثبت وحده اكتمال كل سلوك واجهة أو أداة تحويل.

### 3.3 الوظائف التي تظهر في التنفيذ

- نافذة Windows أصلية ورسائل ماوس عبر Win32.
- تهيئة D3D11 من خلال `D3D11RenderCore`.
- كاميرا منظور افتراضية مع yaw/pitch/distance.
- قراءة كاميرا المشهد الأساسية عند توافر مصفوفاتها.
- اختيار كيانات المشهد، واختيار عناصر Mesh في أوضاع Vertex/Edge/Face.
- تحديد مستطيل (Box Selection) واختيار تراكمي باستخدام Shift.
- اختبار مقابض المحاور وبدء سحب التحويل.
- عرض gizmo للمحاور فوق التحديد.
- تحديث معاينة Mesh عند تعليمها dirty.
- تسجيل/تمرير Mesh وأصول النماذج إلى Scene Renderer.
- نقل إطار الفيديو من مخزن محمي بقفل إلى خيط الرسم ثم رفعه وعرضه بواسطة Video Presenter.
- استدعاء BeginFrame ثم SceneRenderer ثم overlays ثم Present.
- تنظيف المراجع والموارد عند Destroy.

### 3.4 ما لا يمكن إثباته من هذه الملفات وحدها

لا يمكن اعتبار العناصر التالية مكتملة لمجرد وجود أسماء أو hooks أو استدعاءات عامة:

- جميع أوضاع التحويل Translate/Rotate/Scale وسلوكها الصحيح في world/local space.
- أدوات Pivot وSnapping وAxis/Plane constraints وmulti-selection.
- دقة الاختيار مع occlusion وbackface وnear/far clipping لكل الحالات.
- تكامل Undo/Redo كامل ومتسق مع Scene وModeling.
- إدارة تعدد Viewports، وتعدد المشاهد، وواجهات split view.
- عرض احترافي للمواد والإضاءة والظلال وHDR؛ هذه تعتمد على أنظمة الرسم والمواد والـ post-processing المالكة لها.
- دعم Linux أو macOS أو Android؛ الواجهة الحالية تعتمد صراحة على Win32 وD3D11.
- استعادة الجهاز بعد Device Removed/Reset.
- التزامن الآمن في كل مسارات الواجهة والرسم.
- اختبارات وحدات أو اختبارات GPU أو قياسات أداء ناجحة.

## 4. نقاط القوة الحالية

1. وجود فصل أولي بين نافذة العرض وبين `D3D11RenderCore` و`D3D11SceneRenderer` و`D3D11VideoFramePresenter`.
2. استخدام RAII/ComPtr في واجهة الموارد الظاهرة، مع اعتماد موارد الرسم على Render Core.
3. وجود اختيار للمشهد واختيار لعناصر Mesh بدلاً من الاكتفاء بعرض صورة ثابتة.
4. وجود مسار معاينة للنموذج وMesh.
5. نقل إطار الفيديو إلى خيط الرسم بدلاً من تنفيذ رفعه مباشرة من عامل فك الترميز.
6. وجود callbacks لتسليم اختيار الكيان وتغيّر التحويل إلى المضيف.
7. وجود README يحدد الملكية ومكان التنفيذ الرسمي ويمنع النسخ المتوازية.

## 5. الفجوات والمخاطر ذات الأولوية

هذه ملاحظات هندسية من الملفات المفحوصة، وليست ادعاءً بأن كل مشكلة مؤكدة في كل مسارات التشغيل.

### P0 — صحة المعمارية والتفاعل

- **ملف تنفيذ ضخم ومتعدد المسؤوليات:** `D3D11Viewport.cpp` يجمع رسائل Win32، اختيار المشهد، اختيار عناصر Mesh، الحسابات الهندسية، السحب، gizmos، تحديث المعاينة، وترتيب الرسم. يجب تفكيكه إلى وحدات داخل نفس المجلد مع بقاء Viewport3D المالك الوحيد.
- **اقتران مباشر بأنواع عدة:** الواجهة تعتمد مباشرة على Scene وProject Asset Pipeline وModeling Mesh وD3D11 Core وScene Renderer وVideo Presenter. يلزم تقليل الاقتران عبر عقود Render/Viewport/Selection/Interaction واضحة.
- **مؤشر خام إلى Mesh قابل للتحرير:** `Modeling::Mesh*` يثير سؤال دورة الحياة إذا تغير مالك الكائن أو انتهى عمره بينما Viewport يحتفظ بالمؤشر. يجب تحديد عقد الملكية/المدة أو استعمال handle/weak ownership آمن.
- **تغيير حالة Scene من مسار التفاعل:** يجب توحيد تعديل التحويلات من خلال أوامر/Transactions مع Undo/Redo، والتحقق من صلاحية الكيان قبل كل تعديل.
- **تحويلات gizmo:** يجب فصل حساب hit-testing عن تنفيذ التعديل، وتحديد world/local space وpivot وقيود المحاور والمستويات، وتثبيت سلوك Rotate وScale والتحويلات المركبة.
- **اختيار العناصر:** بعض مسارات الاختيار تنفذ إسقاطات وحسابات مثلثات وتبحث عن أقرب عمق على CPU. يجب وضع سياسة دقة/أداء واختبارات هندسية، ثم اعتماد GPU ID picking أو بنية تسريع عند الحاجة، لا تبديل الطريقة دون benchmark.

### P1 — الأداء واستقرار دورة الحياة

- **تخصيص موارد داخل كل إطار:** التنفيذ الظاهر ينشئ Vertex Buffer مؤقتاً لرسوم gizmo أثناء العرض. ينبغي تخزينه وإعادة استخدامه وتحديث بياناته فقط عند تغيرها.
- **عمل CPU متكرر:** حساب حدود Mesh وإعادة إسقاط المثلثات وفحص الأعماق في عمليات التحديد قد يصبح مكلفاً للمجسمات الكبيرة. استخدم BVH/Spatial Acceleration أو GPU picking وفق قياسات فعلية.
- **حسابات كثيفة في Window Procedure:** يجب أن تبقى رسائل النافذة قصيرة؛ حوّلها إلى أحداث إدخال/أوامر، ونفّذ العمل المناسب في مرحلة التفاعل/الإطار مع الحفاظ على استجابة الماوس.
- **دورة Resize/Minimize:** يجب أن يكون تغيير الحجم صفقة آمنة، وأن لا يتم الرسم بأبعاد صفرية، وأن تتزامن الموارد التابعة مع Render Core.
- **Device loss:** يجب أن يتلقى Viewport إشعاراً منظماً بفقدان الجهاز ويوقف أو يعيد إنشاء موارده التابعة بعد استعادة Backend.
- **المزامنة:** يجب توثيق خيط إنشاء النافذة، وخيط الإدخال، وخيط الرسم، وخيط رفع الموارد؛ لا يكفي وجود mutex لإثبات صحة كل التزامن.
- **تحديث الدوران المستمر:** أي دوران تجريبي/تلقائي لا ينبغي أن يفرض تغير المشهد كل إطار في وضع التحرير. يجب أن يكون سلوكاً صريحاً مرتبطاً بوضع preview أو إعداد المستخدم.

### P1 — اكتمال أدوات المحرر

يجب أن تصبح الأدوات التالية وظائف حقيقية موثقة ومختبرة، لا أزراراً شكلية:

- Orbit / Pan / Zoom / Frame Selected / Frame All / Focus.
- Translate / Rotate / Scale مع World وLocal.
- Pivot modes: Median, Individual Origins, Active Element, Cursor/Custom Pivot.
- Vertex / Edge / Face / Object selection، مع Single وMulti وBox وLasso إن اعتمد.
- Axis/Plane constraints وAngle/Distance snapping وGrid snapping.
- Gizmo hit zones واضحة، ودعم DPI scaling وحجم ثابت على الشاشة.
- إظهار المحاور والشبكة وWorld origin وcamera frustum وbounds وwireframe وnormals عند الطلب.
- أدوات عرض: Solid، Material Preview، Wireframe، Unlit، Lighting/Debug views حسب قدرات أنظمة الرسم.
- قائمة سياق، اختصارات لوحة مفاتيح، Focus، وتلميحات قابلة للوصول.
- اختيار دقيق مع حجب الأجسام، وتحديد خلفي/أمامي حسب الوضع.
- تراجع/إعادة ذرّي لعمليات التحويل والاختيار والتحرير، مع إلغاء السحب عند Escape.

### P2 — التوسع والإنتاجية

- دعم عدة Viewports مستقلة، كل منها يملك camera state وrender settings وselection context.
- Docking/split layouts يتركها المحرر المضيف، مع عقد واضح لإنشاء وإغلاق Viewport.
- إعدادات قابلة للحفظ: projection، camera speed، shading mode، overlays، grid، snapping.
- دعم HiDPI وتعدد الشاشات وتغيير DPI.
- accessibility وkeyboard navigation وواجهات إدخال قابلة للتخصيص.
- telemetry وتشخيص أخطاء وتسجيل أحداث دورة الحياة.
- لقطات مرجعية واختبارات مقارنة صور (Golden Images) بعد تثبيت مسار رسم حتمي قدر الإمكان.

## 6. الهندسة المستهدفة

### 6.1 مسار البيانات المقترح

`Editor Host → Viewport API → Input/Event Router → Interaction Controller → Viewport State/Camera → Selection & Picking → Render Submission → Scene Renderer/Render Core → Overlay Pass → Present`

مسار تعديل الكائن:

`Input Gesture → Transform Tool → Transform Transaction → Scene/Modeling Public API → Undo/Redo History → Updated Render Snapshot`

مسار الفيديو:

`Media Decoder → Immutable Decoded Frame + Metadata → Thread-safe Frame Queue → Render-thread Upload → Video Presentation Pass`

مسار فقدان الجهاز:

`Backend Device Event → Viewport Suspend → Release Device-bound Viewport Resources → Backend Recovery → Recreate Viewport Resources → Resume`

### 6.2 الوحدات المقترحة

التقسيم التالي **خطة مستقبلية** وليس قائمة ملفات موجودة حالياً:

```text
Viewport3D/
├── README.md
├── ARCHITECTURE_AND_ROADMAP.md
├── CMakeLists.txt
├── include/GPlatform/Viewport/
│   ├── Viewport.hpp
│   ├── ViewportConfig.hpp
│   ├── ViewportState.hpp
│   ├── ViewportEvents.hpp
│   ├── ViewportDiagnostics.hpp
│   ├── ViewportTypes.hpp
│   ├── IViewportRenderer.hpp
│   ├── IViewportHost.hpp
│   ├── IViewportInput.hpp
│   ├── IViewportSelection.hpp
│   └── IViewportTool.hpp
├── include/GPlatform/Viewport/Tools/
│   ├── CameraTool.hpp
│   ├── TransformTool.hpp
│   ├── SelectionTool.hpp
│   ├── Gizmo.hpp
│   └── Snapping.hpp
├── src/
│   ├── Core/Viewport.cpp
│   ├── Core/ViewportState.cpp
│   ├── Input/ViewportInputRouter.cpp
│   ├── Input/Win32ViewportWindow.cpp
│   ├── Camera/ViewportCamera.cpp
│   ├── Selection/ViewportPicker.cpp
│   ├── Selection/CpuPicker.cpp
│   ├── Selection/GpuIdPicker.cpp
│   ├── Tools/TransformTool.cpp
│   ├── Tools/SelectionTool.cpp
│   ├── Tools/GizmoRenderer.cpp
│   ├── Overlays/ViewportGrid.cpp
│   ├── Overlays/ViewportOverlays.cpp
│   ├── Preview/ViewportVideoBridge.cpp
│   ├── Backend/D3D11ViewportRenderer.cpp
│   └── Diagnostics/ViewportDiagnostics.cpp
└── tests/
    ├── ViewportStateTests.cpp
    ├── CameraInteractionTests.cpp
    ├── PickingGeometryTests.cpp
    ├── TransformTransactionTests.cpp
    ├── ResizeLifecycleTests.cpp
    ├── InputRoutingTests.cpp
    ├── ViewportContractTests.cpp
    └── Integration/
        ├── D3D11ViewportSmokeTests.cpp
        ├── DeviceRecoveryTests.cpp
        └── GoldenImageTests.cpp
```

لا تُنشأ هذه الملفات دفعة واحدة كقوالب فارغة. كل ملف يضاف فقط عندما توجد وظيفة حقيقية، واستدعاء فعلي، واختبار يثبت سلوكه.

### 6.3 فصل المنصة عن المنطق

- واجهة Viewport الأساسية لا ينبغي أن تكشف HWND أو DirectX types.
- يكون Win32/D3D11 backend تنفيذاً خاصاً بالمنصة خلف واجهة واضحة.
- تُعرّف أحداث الإدخال بصيغة محايدة: pointer move/down/up، wheel، key، focus، resize، DPI.
- لا تُنشأ واجهة Android شكلية لمجرد ادعاء تعدد المنصات. يجب بناء backend فعلي مناسب لـ Android/OpenGL ES أو Vulkan وفق استراتيجية المشروع، واختباره على جهاز.
- لا ينبغي أن تعتمد طبقة Viewport العامة على Direct3D11RenderCore مباشرة؛ تعتمد على عقد رسم عام، ويظل D3D11 backend واحداً من تطبيقاته.
- إذا كان المشروع Windows-only حالياً، فيجب إعلان ذلك صراحة بدلاً من الادعاء بدعم منصات غير موجودة.

### 6.4 حالة Viewport المعيارية

يجب تعريف دورة حياة صريحة مثل:

`Uninitialized → Creating → Ready → Suspended → Recovering → Ready → Destroying → Destroyed`

مع حالات فشل قابلة للتشخيص. يجب أن تكون `Destroy` آمنة عند التكرار، وألا يسمح `Render` باستخدام موارد غير جاهزة، وألا يختلط فشل تغيير الحجم بفشل إنشاء النافذة أو فقدان الجهاز.

### 6.5 نموذج الأدوات والأوامر

كل أداة تفاعل تنفذ عقداً موحداً يتضمن:

- `CanActivate(context)`
- `Begin(pointer, context)`
- `Update(pointer, modifiers, context)`
- `Commit(context)`
- `Cancel(context)`
- وصف الأمر وبياناته القابلة للتراجع.
- حدود صلاحية الكيان/المجسم، ووحدة القياس، ونظام الإحداثيات.
- نتيجة واضحة: Applied / Rejected / Cancelled / Failed.

يجب أن تكون عملية السحب معاملة واحدة: عشرات تحديثات الماوس تنتج عملية Undo واحدة عند Commit، وEscape يعيد الحالة السابقة.

## 7. مواصفات الوظائف الاحترافية المطلوبة

### 7.1 الكاميرا

- Perspective وOrthographic.
- Orbit حول نقطة Pivot محددة، وليس حول أصل العالم دائماً.
- Pan وفق اتجاه الكاميرا ومستوى العرض.
- Zoom مع حدود دنيا/عليا وسلوك ثابت عبر DPI.
- Frame Selected وFrame All باستخدام bounds موثوقة.
- حفظ واستعادة وضع الكاميرا لكل Viewport.
- منع قلب الكاميرا أو singular matrices، وضبط near/far planes.
- دعم camera navigation presets والسرعات القابلة للتخصيص.

### 7.2 الاختيار Picking

- اختيار Object/Entity وVertex/Edge/Face.
- مراعاة depth/occlusion والـ clipping والـ transforms.
- دعم إضافة/إزالة الاختيار، Box/Lasso إن اعتمد.
- سياسة واضحة للـ backface وwireframe.
- GPU ID buffer اختيارية للمشاهد الكبيرة، مع CPU fallback موثق.
- Spatial acceleration مثل BVH للمسارات CPU.
- اختبارات هندسية لحالات الحواف، والتداخل، والمثلثات degenerate، والـ non-uniform scale.

### 7.3 Gizmos والتحويل

- Translate/Rotate/Scale كاملة، لا مجرد محور سحب خطي.
- World/Local coordinate modes.
- محور منفرد، مستوى، شاشة، ومحور حر حسب الأداة.
- Pivot selection مستقل عن مركز bounding box.
- Snapping زاوي/خطي/شبكي قابل للتفعيل.
- منع القفز عند بدء السحب وحساب التحويل من ray/plane intersection بدلاً من الاعتماد على pixels فقط عندما يلزم.
- Undo/Redo وCancel ذرّيان.
- دعم multi-selection مع الحفاظ على العلاقات النسبية.

### 7.4 overlays وطرق العرض

- Grid وAxes وOrigin وSelection Outline وBounds.
- Camera/Light helpers عندما توفر الأنظمة المالكة بياناتها.
- Wireframe وNormals وTangents وUV/debug overlays عند وجود البيانات.
- عدم تنفيذ shaders أو إضاءة بديلة داخل Viewport؛ يطلب أوضاع العرض من Renderer/Material systems.
- فصل overlay pass عن scene pass مع سياسة depth/blend واضحة.

### 7.5 الفيديو والمعاينة

- Frame queue محدودة السعة وسياسة إسقاط إطارات معلنة.
- metadata للـ pixel format وstride وorientation وtimestamp وcolor primaries/transfer/range.
- عدم تخصيص texture جديدة لكل إطار.
- إدارة تغير أبعاد الفيديو وإعادة إنشاء الموارد عند الحاجة.
- فصل العرض عن فك الترميز وعن timeline scheduling.
- اختبارات frame lifetime وstride وformat conversion والتزامن.

## 8. عقود التكامل مع بقية GPlatform

| النظام | ما يقدمه إلى Viewport3D | ما لا ينبغي أن يحدث |
|---|---|---|
| Level 1 Foundation | logging/events/jobs/configuration/diagnostics | إنشاء نظام logging أو job system موازٍ |
| Level 2 Assets | asset handles وبيانات Mesh/Texture المحلولة | إنشاء asset registry ثانية داخل Viewport |
| Level 3 Scene | scene snapshot/handles وواجهات قراءة/تعديل التحويل | أن يصبح Viewport مالك العالم والكيانات |
| Level 4 Modeling | editable mesh handle وأوامر تعديل وhistory | نسخ نظام modeling أو امتلاك Mesh بلا عقد عمر |
| Direct3D11RenderCore | device/frame/target/presentation services | إنشاء device أو swap chain ثانٍ |
| ModelRendering | renderable model submission | إعادة تنفيذ رسم النماذج في Viewport |
| Video/Timeline | decoded frame + metadata | فك الترميز أو إدارة timeline داخل Viewport |
| Editor Host | إنشاء وإغلاق اللوحة وتوجيه الاختصارات والقوائم | بناء نظام Docking/Editor shell موازٍ |

يجب أن تكون اتجاهات الاعتماد داخل Level 5 غير دورية، وأن تستخدم الأنظمة العقود العامة الموثقة لا تضمين ملفات تنفيذ بعضها مباشرة.

## 9. ملفات ووثائق واختبارات ناقصة أو موصى بها

### P0 — ضرورية قبل التوسع

- `CMakeLists.txt`: هدف بناء مستقل للوحدة، public include dirs، روابط backend المطلوبة، وربط الاختبارات وفق سياسة المشروع.
- `ViewportState.hpp/.cpp`: حالة الكاميرا والاختيار والإعدادات ودورة الحياة.
- `ViewportDiagnostics.hpp/.cpp`: أخطاء وحالات وفشل Resize/Device Lost ومقاييس أساسية.
- `ViewportContractTests.cpp`: اختبار حدود الملكية وتدفق الأوامر.
- `PickingGeometryTests.cpp`: اختبارات إسقاط/تقاطع/عمق.
- `TransformTransactionTests.cpp`: Commit/Cancel/Undo/Redo.
- توثيق خيوط التنفيذ وعمر الكائنات وملكية Mesh.

### P1 — جودة الأدوات والرسم

- `ViewportInputRouter.hpp/.cpp`
- `ViewportCamera.hpp/.cpp`
- `ViewportPicker.hpp/.cpp`
- `TransformTool.hpp/.cpp`
- `GizmoRenderer.hpp/.cpp`
- `ViewportOverlays.hpp/.cpp`
- `ResizeLifecycleTests.cpp`
- `InputRoutingTests.cpp`
- `D3D11ViewportSmokeTests.cpp`

### P2 — إنتاجية وأداء

- `GpuIdPicker.hpp/.cpp` بعد إثبات الحاجة والقياس.
- `ViewportPerformanceCounters.hpp/.cpp`
- `GoldenImageTests/` لسيناريوهات العرض الثابتة.
- `MULTI_VIEWPORT_DESIGN.md`
- `INPUT_AND_SHORTCUTS.md`
- `PLATFORM_SUPPORT_MATRIX.md`
- `PERFORMANCE_BUDGETS.md`

### ملاحظة مهمة

وجود ملف مقترح في هذه القائمة لا يعني أنه مفقود حتماً من المستودع كله؛ المقصود أنه لم يظهر ضمن محتويات وحدة Viewport3D التي تمت مراجعتها أو أنه مطلوب كعقد خاص بها. قبل إضافة أي ملف يجب البحث عن مالكه الحالي في بقية المستودع وإعادة استخدامه إن كان موجوداً، وعدم إنشاء نسخة موازية.

## 10. خطة التنفيذ المرحلية

### المرحلة 0 — تثبيت خط الأساس

- جرد كل المستهلكين الحاليين لـ `D3D11Viewport`.
- تتبع المسار من Editor Host إلى Create/Render/Resize/Destroy.
- مراجعة root CMake والـ source lists والـ compile definitions.
- توثيق Windows SDK وcompiler وD3D feature levels والمنصات المستهدفة.
- تسجيل الحالة الحالية دون تعديل سلوك الأدوات.

**بوابة الخروج:** خريطة استدعاءات وملكية دقيقة، ومكان وحيد معتمد للتنفيذ، وخط أساس قابل لإعادة التحقق.

### المرحلة 1 — فصل المسؤوليات والعقود

- استخراج إدخال Win32 من منطق Viewport.
- استخراج الكاميرا والاختيار وgizmo إلى وحدات صغيرة.
- تعريف handles آمنة لعمر Mesh والكيانات.
- توحيد الأخطاء والنتائج والتشخيص.
- تثبيت عقود الخيوط ودورة الحياة.

**بوابة الخروج:** واجهة عامة واضحة، لا تغيير غير مقصود في السلوك، ولا اعتماد دائري.

### المرحلة 2 — صحة الاختيار والتحويلات

- إكمال Translate/Rotate/Scale.
- إضافة world/local/pivot/snapping.
- تحويل السحب إلى Transactions.
- اختبار دقة اختيار الكيانات والمكونات.
- تحسين CPU picking باستخدام bounds/BVH عند الحاجة.

**بوابة الخروج:** اختبارات تفاعل وهندسة ناجحة، وUndo/Redo وCancel متسقان.

### المرحلة 3 — دورة الحياة والاعتمادية

- معالجة Resize/Minimize/DPI.
- التكامل مع Device Lost/Reset.
- تحرير وإعادة إنشاء الموارد التابعة.
- إيقاف الرسم الآمن عند التعليق أو الإغلاق.
- اختبارات دورات إنشاء/تغيير حجم/تدمير متكررة.

**بوابة الخروج:** لا موارد قديمة أو استخدام لمؤشرات منتهية، وحالات الفشل قابلة للتشخيص.

### المرحلة 4 — overlays وطرق العرض

- فصل scene pass وoverlay pass.
- إضافة Grid/Axes/Bounds/Selection Outline.
- أوضاع العرض تعتمد على Material/Renderer systems.
- حفظ إعدادات Viewport.

**بوابة الخروج:** overlays لا تسرّب GPU state، وطرق العرض لا تكرر منطق الإضاءة والمواد.

### المرحلة 5 — الأداء

- إزالة allocations من مسار كل إطار.
- إعادة استخدام buffers وGPU resources.
- قياس CPU picking مقابل GPU ID picking.
- قياس وقت render-thread وGPU وpresent.
- وضع budgets لمشاهد مرجعية متعددة الأحجام.

**بوابة الخروج:** benchmark قابل للتكرار وتحسن مقاس دون إضعاف الدقة.

### المرحلة 6 — تعدد Viewports والمنصات

- دعم أكثر من Viewport مع state مستقل.
- تعريف backend abstraction محايد.
- تنفيذ backend إضافي فقط إذا كان ضمن نطاق المنصات المعتمد.
- لا إعلان دعم Android/Linux/macOS قبل وجود تنفيذ واختبارات فعلية.

**بوابة الخروج:** اختبار فتح/إغلاق/تبديل عدة Viewports، ومصفوفة منصات موثقة بالأدلة.

### المرحلة 7 — التحقق والإطلاق

- Unit/contract tests.
- D3D11 WARP integration tests حيث تكون مناسبة.
- Hardware tests على Intel/AMD/NVIDIA عند توافرها.
- اختبارات stress وlong-run وrapid resize وdevice recovery.
- اختبارات مقارنة صور لمشاهد مرجعية.
- مراجعة أداء وذاكرة وموارد GPU.

**بوابة الخروج:** نتائج فعلية موثقة لكل منصة/جهاز جرى اختباره، مع فصل ما لم يُختبر.

## 11. معايير الجودة والقبول

لا تعتبر أي ميزة مكتملة إلا إذا تحققت جميع الشروط ذات الصلة:

1. تنفيذ حقيقي وليس stub أو placeholder.
2. استدعاؤها من مسار GPlatform الفعلي.
3. ملكية وعمر موارد واضحان.
4. عقود API موثقة وتوافق مع الأنظمة المالكة.
5. هدف بناء واعتماديات صحيحة.
6. اختبارات آلية ناجحة للمنطق القابل للاختبار.
7. اختبار تكامل على backend فعلي.
8. قياس أداء عند وجود أثر على الإطار.
9. تشخيص واضح للفشل والـ fallback.
10. عدم إنشاء تنفيذ موازٍ أو خرق اتجاه الاعتماد.

يجب أن يميز التقرير النهائي بين:

- Implemented: الكود موجود.
- Integrated: متصل بمسار التطبيق الحقيقي.
- Unit-tested: اجتاز الاختبارات الوحدوية ذات الصلة.
- Backend-tested: اختُبر على backend فعلي.
- Hardware-tested: اختُبر على العتاد المذكور.
- Performance-measured: توجد قياسات قابلة لإعادة الإنتاج.
- Not verified: لم تتوفر أدلة كافية.

## 12. مؤشرات الأداء الواجب قياسها

لا توضع أرقام FPS مطلقة قبل تحديد جهاز مرجعي ومشهد اختبار. يجب جمع:

- CPU input-to-visual-response latency.
- CPU Viewport frame time.
- GPU scene/overlay/picking pass time.
- Present wait وframe pacing.
- زمن اختيار Mesh بحسب عدد المثلثات.
- عدد draw calls وstate changes.
- GPU memory للـ targets والـ buffers والـ textures.
- عدد allocations لكل إطار؛ الهدف صفر تخصيصات غير ضرورية في المسار الساخن.
- Device recovery time.
- dropped video frames وupload latency.

يجب تحديد budgets مختلفة لأجهزة مرجعية منخفضة ومتوسطة وعالية المواصفات، مع وصف المشهد ودقته وإعداداته.

## 13. الأمن والاستقرار وصحة البيانات

- رفض أبعاد/مؤشرات/فهارس غير صالحة قبل الوصول إلى الذاكرة.
- حماية callbacks من إعادة الدخول أو استخدام Viewport بعد التدمير.
- تحديد سلوك فقدان التركيز أثناء السحب.
- إنهاء عمليات capture عند إغلاق النافذة أو فقدان focus.
- منع تعديل كيان لم يعد موجوداً.
- عدم مشاركة موارد D3D11 بين الخيوط دون عقد مزامنة صريح.
- عدم تمرير بيانات فيديو غير موثوقة إلى GPU قبل التحقق من الحجم والـ stride والـ format.
- إبقاء diagnostics قابلة للاستخدام دون تعطيل التطبيق في Release.

## 14. قرارات يجب تثبيتها قبل التنفيذ

1. هل Viewport3D مستهدف حالياً لـ Windows فقط، أم أن دعم Android مطلوب في هذا النظام أيضاً؟
2. ما الواجهة العامة المعتمدة بين Viewport وRender Core: واجهة محايدة أم D3D11 مباشرة؟
3. هل تعديل Scene/Modeling يتم عبر command system مركزي أم API معاملات خاص بكل نظام؟
4. ما سياسة GPU picking مقابل CPU picking، بناءً على أحجام المشاهد المستهدفة؟
5. ما سياسة multi-viewport ومشاركة الموارد؟
6. ما الحد الأدنى للأجهزة/دقة العرض/معدل الإطارات المستهدف؟

يجب حسم هذه القرارات بناءً على هيكل المستودع الحالي واحتياجات المنتج، لا بإضافة abstractions زائدة دون مستهلك حقيقي.

## 15. تعليمات إلزامية لأي تنفيذ لاحق في GPlatform

- المستودع الرسمي: `https://github.com/melissaslimane2020/GPlatform`.
- كل التغييرات مباشرة على `main` فقط.
- ممنوع إنشاء أي branch جديد أو التبديل إلى branch آخر أو الدفع إليه أو الدمج منه.
- بعد أي push/commit لا تشغّل أو تعِد تشغيل أو تحفّز GitHub Actions أو أي workflow بأي وسيلة؛ المستخدم وحده يشغّل workflows يدوياً.
- يجب فحص المصدر الحالي قبل التعديل وعدم افتراض وجود ملفات أو APIs غير مفحوصة.
- لا تنشئ نسخاً موازية؛ `Viewport3D` هو الموضع المعتمد لوظائف Viewport، وRender Core والأنظمة الأخرى تحتفظ بمسؤولياتها.
- لا تعتبر وجود Header أو زر أو callback دليلاً على اكتمال الوظيفة؛ يجب أن تكون موصولة فعلياً.
- لا تستخدم stubs أو fake success أو placeholder implementations.
- لا تدّعِ نجاح build أو tests أو runtime أو visual validation إلا إذا نُفذت فعلاً وكانت نتائجها متاحة.
- إذا تعذر اختبار Windows/D3D11 على البيئة الحالية، صرّح بذلك وحدد ما تم فحصه وما لم يتم.
- فضّل إصلاح المصدر والتكامل الفعلي على الاكتفاء بتشغيل workflows.
- لا تغيّر ملفات خارج نطاق النظام إلا عند ضرورة تكامل موثقة، مع الحفاظ على ملكية كل مستوى.

## 16. المراجع الداخلية

- [Viewport3D README](./README.md)
- [Level 5 architecture](../README.md)
- [Direct3D11RenderCore architecture and roadmap](../Direct3D11RenderCore/ARCHITECTURE_AND_ROADMAP.md)
- [Direct3D 11 Graphics Pipeline — Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/direct3d11/overviews-direct3d-11-graphics-pipeline)
- [Direct3D 11 Devices and Feature Levels — Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/direct3d11/overviews-direct3d-11-devices-downlevel-intro)
- [DirectX Graphics Tools and debugging — Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/direct3dtools/dx-graphics-tools)

---

## 17. الحكم النهائي

**ما هو موجود:** نافذة Viewport أصلية مبنية على D3D11، مرتبطة بالمشهد، مع كاميرا وتفاعل واختيار Mesh/Entity وgizmos ومعاينة نماذج وفيديو.

**ما ينقص للوصول إلى مستوى احترافي قوي:** فصل الملف الضخم إلى وحدات، عقود مستقلة للمنصات، إدارة lifecycle/device loss، اختيار عالي الدقة وقابل للتوسع، أدوات تحويل كاملة مع transactions، إدارة آمنة لعمر الكائنات والخيوط، overlays وطرق عرض متكاملة، multi-viewport، اختبارات محلية وتكاملية، وقياسات أداء فعلية.

**أفضل مسار:** ابدأ بصحة العقود والملكية والاختيار والتحويلات، ثم الاعتمادية، ثم أدوات العرض، ثم الأداء، ثم التوسع إلى تعدد Viewports والمنصات. لا تبدأ بإضافة عشرات الملفات أو مؤثرات شكلية قبل تثبيت صحة المسار الأساسي.

المعيار النهائي ليس عدد الملفات ولا طول الكود؛ بل أن يكون كل تفاعل صحيحاً، وكل مورد مملوكاً بوضوح، وكل أداة متكاملة، وكل فشل قابلاً للتشخيص، وكل ادعاء مدعوماً باختبار أو تحقق فعلي.
