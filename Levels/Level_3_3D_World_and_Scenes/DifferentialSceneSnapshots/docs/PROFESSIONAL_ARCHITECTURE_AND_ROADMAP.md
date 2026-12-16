# Differential Scene Snapshots — المواصفات الهندسية وخطة الوصول إلى المستوى الاحترافي

> **النظام:** 34 — Differential Scene Snapshots  
> **المستوى:** Level 3 — 3D World and Scenes  
> **الملكية الوحيدة:** `Levels/Level_3_3D_World_and_Scenes/DifferentialSceneSnapshots/`  
> **الحالة المرجعية:** مراجعة مصدر `main` بتاريخ 2026-12-16  
> **نوع الوثيقة:** تدقيق معماري، تحليل فجوات، مواصفات مستهدفة، وخطة تنفيذ واختبار  
> **قاعدة مهمة:** هذه الوثيقة لا تعني أن العناصر المصنفة «مقترحة» قد نُفذت. لا يُعلن أي عنصر مكتملاً قبل وجود تنفيذ فعلي وتكامل واختبارات ناجحة موثقة.

---

## 1. الملخص التنفيذي

Differential Scene Snapshots هو نظام تاريخي لاستعادة حالة المشهد ثلاثي الأبعاد بكفاءة، عن طريق الاحتفاظ بلقطة أساس (Baseline) ثم تسجيل التغييرات اللاحقة فقط بدلاً من نسخ العالم كاملاً عند كل عملية حفظ.

المطلوب أن يصبح النظام طبقة موثوقة لإصدارات المشاهد داخل GPlatform، بحيث يتيح:

- التقاط الحالة الأولية للمشهد ثم التغييرات اللاحقة على مستوى الكيانات والمكونات.
- استعادة أي نقطة تاريخية محفوظة دون إفساد المشهد الحي عند فشل العملية.
- تخزين اللقطات على القرص بصورة دائمة وقابلة للتحقق والاسترداد بعد إغلاق التطبيق أو انهياره.
- إدارة سلاسل التاريخ والفروع ونقاط الاستعادة وسياسات الاحتفاظ والمساحة.
- العمل بكفاءة مع المشاهد الكبيرة والتعديلات المتكررة.
- دعم ترقية مخططات المكونات والبيانات بين إصدارات GPlatform.
- توفير واجهات واضحة للأنظمة الأعلى، دون جعلها تعتمد على تفاصيل التخزين الداخلية.
- تقديم أدلة اختبار وقياس أداء وتوافق، لا مجرد واجهات أو وعود.

**الحكم المعماري:** النواة الحالية بداية وظيفية جيدة لالتقاط الفروق وإعادة تشغيلها داخل الذاكرة. لكنها ليست بعد نظام Snapshot إنتاجياً متكاملاً؛ وأكبر فجوة واضحة هي غياب التخزين الدائم. كما يلزم توسيع الأمان، التزامن، إدارة التاريخ، التوافق، الأداء، والاختبارات.

## 2. ما الذي يحتويه النظام حالياً؟

المراجعة مبنية على الملفات الفعلية في المسار الرسمي، وعلى مصدر الاختبار وملف CMake الجذري.

### 2.1 الملفات الموجودة

| الملف | دوره الحالي |
|---|---|
| `README.md` | يحدد الملكية والمسؤوليات والاعتماديات وحدود التخزين والتحقق. |
| `include/GPlatform/Scene/DifferentialSceneSnapshotSystem.hpp` | الواجهة العامة والتنفيذ الحالي لإدارة اللقطات وسلاسلها وإعادة البناء. |
| `tests/DifferentialSceneSnapshotSystemTests.cpp` | اختبارات التقاط الأساس والفروق والحذف والاستعادة وإدارة الحذف من نهاية السلسلة وعزل الفشل. |
| `docs/DIFFERENTIAL_SCENE_SNAPSHOTS.md` | عقد السلوك الحالي ومتطلبات تسجيل codecs والقيود ومثال الاستخدام. |
| `docs/PROFESSIONAL_ARCHITECTURE_AND_ROADMAP.md` | هذه الوثيقة: التدقيق والخطة المستهدفة. |

### 2.2 الوظائف الموجودة فعلياً في النواة

1. **Baseline Capture:** أول التقاط للمشهد يسجل الحالة الموجودة انطلاقاً من مؤشر تغييرات العالم صفر.
2. **Differential Capture:** الالتقاط اللاحق يقرأ سجلات التغيير بعد آخر مؤشر محفوظ بدلاً من إعادة حفظ كل الكيانات.
3. **Entity-level changes:** يحفظ التغييرات على مستوى الكيانات وفق ما يقدمه سجل العالم و`IncrementalWorldSerializer`.
4. **Deletion tombstones:** يمثل حذف الكيانات بعلامات حذف ضمن الفروق.
5. **Change coalescing:** يستفيد من دمج التغييرات المتكررة للكيان عبر المسلسل التفاضلي.
6. **Linear parent chain:** يخزن معرف اللقطة الأب ومؤشر التغيير وحجم البيانات وعدد الكيانات المعدلة والمحذوفة.
7. **Integrity check:** يحسب FNV-1a checksum لمحتوى كل فرق.
8. **Staged reconstruction:** يعيد تطبيق السلسلة على World مؤقت قبل استبدال العالم المقصود.
9. **Hierarchy validation:** يتحقق من صلاحية التسلسل الهرمي قبل اعتماد الاستعادة.
10. **Failure isolation:** الفشل في العثور على لقطة أو فك البيانات أو التحقق منها لا ينبغي أن يستبدل العالم الحي.
11. **History listing:** يوفر قائمة اللقطات المحفوظة للمشهد.
12. **Leaf-only removal:** يسمح بحذف أحدث لقطة فقط حتى لا تنكسر اللقطات التابعة لها.
13. **Explicit history clearing:** يوفر مسحاً صريحاً لتاريخ مشهد كامل.
14. **EventBus preservation:** يحتفظ بمرجع EventBus الخاص بالوجهة عند اعتماد العالم المعاد بناؤه.
15. **Scene dirty marking:** يعلّم المشهد بأنه تغير بعد الاستعادة.

### 2.3 الاعتماديات وحدود الملكية

النظام يستهلك واجهات أنظمة أخرى ولا ينبغي أن ينسخ تنفيذها داخله:

- **ECS World:** الكيانات والمكونات ومعرف العالم وسجل التغييرات.
- **IncrementalWorldSerializer / WorldSerializer:** ترميز وفك ترميز الفروق وتسجيل مخططات المكونات.
- **Scene Manager:** هوية المشهد وإدارته.
- **World Hierarchy:** التحقق من علاقات الأبناء والآباء وصحة الهيكل.
- **World Persistence:** مرجع تكامل مهم لتنسيقات البيانات والحفظ الدائم، لكن لا يجوز افتراض أن وجوده يعني أن Snapshot الحالي يكتب إلى القرص.

تبقى هذه الأنظمة مالكة لواجهاتها وملفاتها. لا تنقل ملفاتها إلى هذا المجلد ولا تنشئ نسخاً موازية منها.

### 2.4 تكامل الاختبارات في CMake

يوجد بالفعل تسجيل للاختبار في `CMakeLists.txt` الجذري تحت الخيار `GPLATFORM_BUILD_TESTS`، باسم:

- Executable: `GPlatformDifferentialSceneSnapshotTests`
- CTest: `GPlatform.DifferentialSceneSnapshots`
- Source: `DifferentialSceneSnapshots/tests/DifferentialSceneSnapshotSystemTests.cpp`

لذلك لا ينبغي إضافة تسجيل مكرر للاختبار. أي توسعة مستقبلية يجب أن تحافظ على اسم الهدف الحالي أو توثق سبباً تقنياً واضحاً لتغييره. وجود التسجيل لا يثبت أن البناء أو الاختبارات قد شُغّلت.

---

## 3. النواقص والفجوات الحالية

التصنيف التالي يميز بين ما يظهر من التنفيذ الحالي وبين ما يجب إثباته لاحقاً.

### 3.1 فجوات حرجة — تمنع وصف النظام بأنه إنتاجي

| الأولوية | الفجوة | الأثر |
|---|---|---|
| P0 | لا يوجد تخزين دائم لسلاسل اللقطات؛ البيانات في الذاكرة. | تضيع اللقطات عند إغلاق التطبيق أو انهياره. |
| P0 | لا يوجد بروتوكول ملف Snapshot موثق ومُرقّم الإصدارات. | لا توجد صيغة مستقرة قابلة للفحص والترقية والاسترداد. |
| P0 | لا توجد عملية كتابة ذرية مع استرداد من الكتابة المنقطعة. | قد يؤدي انقطاع الكتابة إلى ملف ناقص أو سجل غير صالح عند إضافة التخزين. |
| P0 | FNV-1a ليس خوارزمية تشفير أو مصادقة. | يكشف بعض التلف العرضي، لكنه لا يحمي من العبث المتعمد ولا يقدم ضماناً تشفيرياً. |
| P0 | لا توجد سياسة موثقة لتوافق مخططات المكونات عبر إصدارات البرنامج. | قد تصبح اللقطات القديمة غير قابلة للاستعادة بعد تحديث أنواع المكونات. |

### 3.2 فجوات عالية الأولوية

- **Thread safety:** الحاويات الداخلية `m_histories` وخرائطها لا يظهر حولها قفل أو عقد تزامن. يجب تحديد هل النظام آمن للاستدعاء المتزامن، أو يفرض تسلسلاً صريحاً.
- **عمر serializer:** يحتفظ النظام بمؤشر غير مالك إلى `WorldSerializer`. يجب توثيق عمره وضمانه بنيوياً أو استخدام ملكية/مرجع آمن يناسب نمط المشروع.
- **فروع التاريخ:** السلسلة الحالية خطية؛ لا توجد واجهة لإنشاء فرع من لقطة قديمة أو دمج تاريخين أو حل تعارض.
- **Retention / quotas:** لا توجد سياسة احتفاظ حسب العدد أو العمر أو الحجم ولا سقف ذاكرة/قرص ولا ضغط تلقائي.
- **Checkpoint compaction:** لا توجد آلية لدمج سلسلة طويلة في Baseline جديد مع الإبقاء على نقاط الاستعادة المطلوبة.
- **Storage recovery:** لا توجد فهرسة دائمة أو اكتشاف تلقائي للملفات الناقصة أو سجلات الكتابة غير المكتملة.
- **Atomic restore contract:** يلزم توثيق حدود الضمان عند نقل World المؤقت إلى الوجهة، وما يحدث إذا فشل اعتماد الحالة أو حدث استثناء في مراحل ما بعد الاعتماد.
- **Cancellation and progress:** لا توجد واجهة تقدم أو إلغاء لعمليات الالتقاط والاستعادة الطويلة.
- **Observability:** لا توجد تقارير موحدة عن زمن الالتقاط والاستعادة وحجم الفروق ومعدل الضغط وأسباب الفشل.
- **Resource limits:** لا تظهر حدود معلنة لحجم الفرق أو عدد الكيانات أو عمق السلسلة أو استهلاك الذاكرة.
- **Snapshot branching semantics:** لا توجد قواعد موثقة لمصدر التغيير عندما يتم الاستعادة ثم مواصلة التعديل والتقاط تاريخ جديد.
- **Concurrency with live edits:** يلزم تعريف نقطة اتساق الالتقاط إذا كان العالم يتغير أثناء قراءة سجل التغييرات أو تسلسل المكونات.

### 3.3 فجوات الاختبار

الاختبارات الحالية تغطي المسار الأساسي بصورة مفيدة، لكنها لا تكفي لنظام إنتاجي. من الحالات التي ينبغي إضافتها:

- تلف بايت واحد أو عدة بايتات في payload.
- غياب الأب أو وجود حلقة أو انقطاع في سلسلة اللقطات.
- عدم تطابق المؤشر أو تراجعه أو تكراره بصورة غير قانونية.
- اختلاف إصدار schema أو غياب codec أو تغيّر تعريفه.
- حفظ وقراءة اللقطة من قرص فعلي بعد إعادة تشغيل العملية.
- انقطاع الكتابة أثناء إنشاء الملف، ثم إعادة فتح المخزن.
- مساحة قرص غير كافية، صلاحيات مرفوضة، مسار غير صالح، وفشل rename.
- ضغط وفك ضغط payload والتحقق من حدود الحجم.
- آلاف اللقطات وسلاسل عميقة ومشاهد كبيرة.
- التقاط واستعادة متزامنان أو تعديل العالم أثناء الالتقاط.
- إلغاء عملية طويلة والتحقق من بقاء المشهد سليماً.
- استعادة لقطة قديمة ثم إنشاء فرع جديد دون إفساد التاريخ السابق.
- اختبارات property-based وfuzzing لمدخلات الملفات والـ codecs.
- قياس الذاكرة والوقت والحجم مقارنة بحفظ Snapshot كامل.

---

## 4. الرؤية المستهدفة

يجب أن يكون النظام **محرك تاريخ واستعادة للمشهد** وليس مجرد vector يحتفظ بنصوص الفروق.

### 4.1 القدرات المستهدفة

1. لقطات أساسية وفروق متسلسلة.
2. تخزين دائم متعدد الملفات أو حاوية تخزين ذات فهرس ثابت.
3. استعادة ذرية مع عزل كامل للفشل.
4. فروع تاريخية مستقلة عند الحاجة.
5. ضغط قابل للتبديل حسب المنصة والبيانات.
6. checksums قوية للتلف العرضي، مع خيار مصادقة تشفيرية عند الحاجة الأمنية.
7. versioned schemas وعمليات ترحيل للبيانات القديمة.
8. سياسات احتفاظ ذكية وحدود موارد واضحة.
9. تنفيذ غير متزامن مع تقدم وإلغاء آمن.
10. واجهة استعلام عن التاريخ والفرق بين لقطتين.
11. أدوات تشخيص واسترداد للملفات المعطوبة.
12. اختبارات تكامل وضغط واستقرار طويلة الأمد.

### 4.2 مبادئ غير قابلة للتفاوض

- **Correctness first:** لا تضحية بصحة الاستعادة مقابل السرعة.
- **No silent data loss:** لا تتجاهل مكوناً غير مسجل أو فرقاً فاسداً بصمت.
- **Atomic publication:** لا تظهر لقطة في التاريخ قبل اكتمال payload وmetadata والتحقق منها.
- **Immutable snapshots:** بعد اعتماد اللقطة لا تتغير بايتاتها أو metadata الأساسية.
- **Stable identity:** كل مشهد ولقطة وفرع ومخطط بيانات له معرف واضح ومستقر.
- **Bounded resources:** كل عملية لها حدود ذاكرة وحجم وعمق ووقت قابلة للضبط.
- **Deterministic replay:** نفس baseline والفروق والـ codecs تنتج الحالة نفسها.
- **Explicit compatibility:** لا تخمين في إصدارات المخططات أو تفسير البيانات القديمة.
- **Single ownership:** هذا المجلد هو المالك الوحيد لمنطق Differential Scene Snapshots.
- **Truthful status:** لا توصف ميزة بأنها مكتملة إذا كانت مجرد API أو مخطط أو placeholder.

---

## 5. أفضل تخطيط معماري

التوصية هي فصل النظام إلى طبقات صغيرة بعقود واضحة. لا يُنصح بتوسيع الملف الحالي حتى يصبح ملفاً ضخماً يجمع التخزين والتنسيق والضغط والتزامن والاستعادة.

### 5.1 مخطط تدفق البيانات

```text
Scene / World
    |
    v
Capture Coordinator
    |
    +--> Consistent Change Cursor / Capture Boundary
    |
    v
IncrementalWorldSerializer + Registered Codecs
    |
    v
Snapshot Payload + Versioned Metadata
    |
    +--> Checksum / Optional Authentication
    +--> Compression
    |
    v
Snapshot Storage Interface
    |
    +--> In-Memory Backend (tests / transient use)
    +--> Durable File Backend
    |
    v
Snapshot Catalog / History Index
    |
    v
Restore Planner
    |
    +--> Resolve target + parent chain + checkpoints
    +--> Verify metadata, payload, cursors and schemas
    +--> Decode into isolated staging World
    +--> Migrate schemas when explicitly supported
    +--> Validate hierarchy and world invariants
    |
    v
Atomic Commit to Destination Scene
    |
    v
Diagnostics / Metrics / Events
```

### 5.2 الطبقات ومسؤولياتها

| الطبقة | المسؤولية | ما لا ينبغي أن تفعله |
|---|---|---|
| Public API / Facade | واجهة الاستخدام المستقرة ونتائج العمليات. | لا تتعامل مباشرة مع تفاصيل نظام الملفات. |
| Capture Coordinator | تحديد cursor متسق، جمع delta، وإدارة دورة الالتقاط. | لا تنسخ مسؤولية ECS أو serializer. |
| Snapshot Model | تعريف SnapshotId وSceneId وBranchId وmetadata. | لا يقرأ أو يكتب الملفات بنفسه. |
| Codec / Envelope | ترميز metadata وpayload وإصدارات schema. | لا يملك World ولا يعدل المشهد. |
| Integrity Layer | حساب والتحقق من hashes وقيود الحجم. | لا يدعي أن hash غير المفتاحي يوفر مصادقة. |
| Compression Layer | ضغط وفك ضغط payload عبر واجهة قابلة للاستبدال. | لا يغير المحتوى المنطقي للـ delta. |
| Storage Backend | حفظ وقراءة وحذف الملفات والفهرس بطريقة آمنة. | لا يفسر مكونات ECS. |
| History Catalog | ترتيب اللقطات والفروع والروابط والاحتفاظ. | لا يملك نسخاً من scene state. |
| Restore Planner | بناء خطة إعادة التشغيل والتحقق من اكتمال السلسلة. | لا يلمس الوجهة قبل نجاح staging والتحقق. |
| Staging / Commit | إعادة البناء والتحقق ثم اعتماد النتيجة. | لا يترك الوجهة نصف مستعادة. |
| Diagnostics | metrics وأحداث وأخطاء قابلة للتشخيص. | لا يسجل محتوى سرياً أو payload كاملاً بلا داعٍ. |

### 5.3 قواعد الاعتماد

- تعتمد طبقات النظام الداخلية على عقود هذا المجلد والواجهات العامة للأنظمة الأدنى.
- لا تعتمد طبقة التخزين على Editor UI أو Renderer أو أي نظام من مستوى أعلى.
- لا تضع منطق Snapshot في SceneManager أو ECS World؛ تلك الأنظمة توفر الأحداث والبيانات فقط.
- لا تنشئ نسخة ثانية من WorldSerializer أو Scene Persistence أو Hierarchy Manager.
- يجب أن يكون بالإمكان استبدال التخزين الدائم بذاكرة اختبارية دون تغيير منطق الالتقاط والاستعادة.

---

## 6. الملفات المقترحة داخل المجلد

هذه **خريطة ملفات مستهدفة** وليست ادعاء بأن الملفات موجودة. يجب إنشاء الملفات على مراحل عند تنفيذ مسؤوليات حقيقية، وعدم إضافة ملفات فارغة.

```text
DifferentialSceneSnapshots/
├── README.md
├── CMakeLists.txt                         # هدف مكتبة مستقل إذا اكتمل فصل البناء
├── include/GPlatform/Scene/
│   ├── DifferentialSceneSnapshotSystem.hpp # Facade عام متوافق مع API الحالية
│   ├── DifferentialSceneSnapshotTypes.hpp  # IDs, metadata, options, results
│   ├── ISnapshotStorage.hpp                # عقد التخزين
│   ├── ISnapshotCodec.hpp                  # عقد envelope / codec عند الحاجة
│   ├── ISnapshotCompressor.hpp              # عقد الضغط
│   ├── SnapshotHistory.hpp                 # نموذج الفروع والعلاقات
│   ├── SnapshotRetentionPolicy.hpp         # سياسة الاحتفاظ والحدود
│   ├── SnapshotRestorePlan.hpp              # خطة الاستعادة والتحقق
│   ├── SnapshotDiagnostics.hpp              # metrics / diagnostic events
│   └── SnapshotErrors.hpp                   # أخطاء موحدة ورموز مستقرة
├── src/
│   ├── DifferentialSceneSnapshotSystem.cpp
│   ├── SnapshotCaptureCoordinator.cpp
│   ├── SnapshotRestorePlanner.cpp
│   ├── SnapshotHistory.cpp
│   ├── SnapshotEnvelope.cpp
│   ├── SnapshotIntegrity.cpp
│   ├── SnapshotRetentionPolicy.cpp
│   └── SnapshotDiagnostics.cpp
├── storage/
│   ├── FileSnapshotStorage.hpp
│   ├── FileSnapshotStorage.cpp
│   ├── InMemorySnapshotStorage.hpp
│   ├── InMemorySnapshotStorage.cpp
│   ├── SnapshotCatalog.hpp
│   └── SnapshotCatalog.cpp
├── codecs/
│   ├── SnapshotEnvelopeCodec.hpp
│   ├── SnapshotEnvelopeCodec.cpp
│   ├── SnapshotSchemaRegistry.hpp
│   └── SnapshotSchemaRegistry.cpp
├── compression/
│   ├── SnapshotCompression.hpp
│   └── SnapshotCompression.cpp
├── tests/
│   ├── DifferentialSceneSnapshotSystemTests.cpp
│   ├── SnapshotStorageTests.cpp
│   ├── SnapshotIntegrityTests.cpp
│   ├── SnapshotSchemaCompatibilityTests.cpp
│   ├── SnapshotRetentionTests.cpp
│   ├── SnapshotConcurrencyTests.cpp
│   ├── SnapshotCrashRecoveryTests.cpp
│   ├── SnapshotPropertyTests.cpp
│   ├── SnapshotFuzzTests.cpp
│   └── SnapshotPerformanceTests.cpp
├── benchmarks/
│   ├── SnapshotCaptureBenchmark.cpp
│   ├── SnapshotRestoreBenchmark.cpp
│   └── SnapshotStorageBenchmark.cpp
└── docs/
    ├── DIFFERENTIAL_SCENE_SNAPSHOTS.md
    ├── PROFESSIONAL_ARCHITECTURE_AND_ROADMAP.md
    ├── SNAPSHOT_FILE_FORMAT.md
    ├── SNAPSHOT_COMPATIBILITY_AND_MIGRATION.md
    ├── SNAPSHOT_FAILURE_RECOVERY.md
    └── SNAPSHOT_PERFORMANCE_BENCHMARKS.md
```

### 6.1 ملاحظات على الخريطة

- يمكن دمج بعض الملفات الصغيرة إذا لم يكن لها سبب معماري مستقل؛ لا نريد تضخيماً شكلياً.
- يظل `DifferentialSceneSnapshotSystem.hpp` نقطة الدخول العامة، مع نقل التنفيذ إلى `src/` عندما يسمح أسلوب بناء المشروع بذلك.
- `InMemorySnapshotStorage` مفيد للاختبارات والاستخدام المؤقت، لكنه لا يُعرض بديلاً عن التخزين الدائم.
- `FileSnapshotStorage` هو المطلوب لتحقيق الاستمرارية عبر إعادة تشغيل التطبيق.
- لا تنشأ ملفات تشفير أو ضغط خاصة بالمشروع قبل اختيار مكتبة معتمدة ومراجعة تراخيصها وتوافرها على منصات GPlatform.
- لا تضف ملفات واجهة Editor لهذا النظام داخل هذا المجلد؛ واجهة المستخدم تستهلك API العامة من مستواها.

---

## 7. مواصفات التخزين الدائم

هذه أهم خطوة انتقالية من النواة الحالية إلى نظام يعتمد عليه.

### 7.1 صيغة Snapshot Envelope

كل سجل دائم يجب أن يحتوي على الأقل على:

- Magic bytes للتعرف على الملف.
- إصدار صيغة الملف.
- إصدار النظام المنتج.
- SceneId وSnapshotId وParentSnapshotId وBranchId.
- نوع السجل: Baseline أو Delta أو Checkpoint.
- Source cursor وحدود التغيير.
- schema identifiers وإصداراتها أو fingerprint ثابت لها.
- codec/compression identifiers.
- أحجام البيانات قبل الضغط وبعده.
- checksum للخانات والـ payload.
- payload bytes.
- metadata اللازمة للتحقق وإعادة البناء.

يجب توثيق ترتيب الحقول، الترميز، endian policy، حدود الأحجام، وطريقة رفض الحقول غير المدعومة في `SNAPSHOT_FILE_FORMAT.md`.

### 7.2 الكتابة الآمنة

التسلسل المقترح:

1. إنشاء payload كامل في ملف مؤقت داخل نفس volume الخاص بالمخزن.
2. كتابة envelope والـ payload.
3. flush للبيانات والتأكد من نتيجة الكتابة.
4. إعادة قراءة البيانات أو التحقق من checksum قبل النشر عند الحاجة.
5. إغلاق الملف.
6. تنفيذ atomic rename/replace وفق ضمانات نظام التشغيل.
7. تحديث catalog عبر سجل معاملات أو آلية commit مقاومة للانقطاع.
8. نشر اللقطة في الذاكرة بعد نجاح التخزين والفهرسة.

يجب ألا يصبح Snapshot مرئياً في الفهرس على أنه مكتمل قبل نجاح عملية النشر. يجب تحديد سلوك الاسترداد إذا اكتُشف ملف مؤقت أو catalog يشير إلى ملف مفقود.

### 7.3 الفهرسة

يجب أن يتيح catalog:

- البحث عن لقطة بواسطة SnapshotId.
- سرد تاريخ مشهد أو فرع بترتيب ثابت.
- معرفة الأبناء والأب والـ checkpoint الأقرب.
- اكتشاف اللقطات اليتيمة والملفات غير المشار إليها.
- معرفة أحجام التخزين والإصدارات وحالة التحقق.
- إعادة بناء الفهرس من manifest أو ملفات موثوقة إذا تلف الفهرس.

### 7.4 Integrity وSecurity

- FNV-1a الحالي يصلح كفحص بسيط غير تشفيري، ولا ينبغي تسويقه كحماية من العبث.
- يجب اعتماد SHA-256 أو BLAKE3 للتحقق القوي من التلف العرضي، بعد مراجعة توفر التنفيذ وتوافقه مع المشروع.
- إذا كان مطلوباً إثبات مصدر البيانات أو منع العبث المتعمد، يجب إضافة MAC أو توقيع بمفتاح مُدار بصورة صحيحة؛ hash وحده لا يكفي.
- يجب التحقق من الحجم قبل تخصيص الذاكرة أو فك الضغط لمنع ملفات تضخمية أو غير محدودة.
- يجب رفض مسارات الملفات غير الآمنة، وأي path traversal، وأي معرفات أو أطوال خارج الحدود.
- لا تُخزن مفاتيح التشفير داخل ملفات Snapshot أو داخل المصدر.

---

## 8. الاستعادة الصحيحة والذرية

يجب أن تمر الاستعادة بالمراحل التالية:

1. Resolve: العثور على اللقطة والفرع والمخطط المطلوب.
2. Plan: تحديد baseline/checkpoint وسلسلة الفروق اللازمة.
3. Preflight: التحقق من وجود الملفات، أحجامها، إصدارها، وسلامة روابطها.
4. Verify: التحقق من integrity لكل payload قبل تطبيقه.
5. Decode: فك الترميز والتحقق من أن جميع المكونات المطلوبة لها codecs.
6. Migrate: تشغيل migrations معلنة فقط عند اختلاف schema.
7. Replay: تطبيق الفروق بترتيب حتمي على World معزول.
8. Validate: فحص Hierarchy وقيود ECS ومرجعيات الكيانات وأي invariants مطلوبة.
9. Commit: استبدال الوجهة بعملية اعتماد واحدة موثقة.
10. Notify: نشر أحداث الاستعادة وتحديث dirty state والقياسات بعد نجاح الاعتماد فقط.

### ضمانات الاستعادة

- لا تتغير الوجهة عند فشل أي خطوة قبل Commit.
- لا يتم تجاهل مكون غير معروف أو غير مسجل بصمت.
- تكون رسائل الخطأ قابلة للتشخيص وتحتوي على المرحلة ومعرف اللقطة دون تسريب payload.
- يجب توثيق أثر الاستعادة على EventBus وScene references والـ handles والأنظمة التي تحتفظ بمؤشرات إلى World.
- يجب أن يكون إلغاء الاستعادة قبل Commit آمناً، وبعد Commit لا يُعرض الإلغاء على أنه تراجع تلقائي.
- يجب تحديد ما إذا كانت هناك hooks أو transaction boundary لازمة لإشعار الأنظمة المستهلكة بتبدل World.

---

## 9. التاريخ والفروع ونقاط Checkpoint

### 9.1 نموذج التاريخ

بدلاً من افتراض قائمة خطية فقط، النموذج المستهدف:

- SceneId: هوية المشهد.
- BranchId: هوية مسار التاريخ.
- SnapshotId: هوية فريدة للّقطة.
- ParentSnapshotId: اللقطة الأب.
- SnapshotKind: Baseline / Delta / Checkpoint.
- SourceCursor: نقطة التغيير في World.
- CreatedAt: وقت الإنشاء لأغراض العرض والسياسات، لا لترتيب replay وحده.
- SchemaFingerprint: هوية مخططات المكونات المستخدمة.
- ContentHash: بصمة payload.

### 9.2 الفروع

عند استعادة لقطة قديمة ثم متابعة التعديل، يجب ألا يُمحى التاريخ اللاحق. يتم إنشاء فرع جديد مرتبط بنقطة الانطلاق، مع تعريف واضح لكيفية التعامل مع سجلات World cursor بعد الاستعادة.

لا تنفذ merge بين فرعين في المرحلة الأولى. دمج تاريخين يتطلب قواعد تعارض للمكونات والكيانات والهوية والترتيب، ولا يجوز تقديمه كميزة سطحية.

### 9.3 Checkpoints وCompaction

- أنشئ Checkpoint بعد عدد قابل للضبط من الفروق أو عندما تتجاوز كلفة الاستعادة حداً معيناً.
- يجب أن يكون Checkpoint مكافئاً منطقياً لإعادة تشغيل كل ما قبله.
- لا تحذف الأصول القديمة قبل التحقق من صلاحية Checkpoint الجديد وكل اللقطات التي ستعتمد عليه.
- اجعل compaction عملية transactional قابلة للاسترداد.
- احتفظ بنقاط الاستعادة التي تحميها سياسة retention أو التي ما زالت مطلوبة من الفروع.

### 9.4 سياسات الاحتفاظ

يجب دعم سياسات قابلة للضبط، مثل:

- الاحتفاظ بآخر N لقطات.
- الاحتفاظ بتاريخ آخر X أيام.
- سقف أقصى للقرص أو الذاكرة.
- الاحتفاظ بالـ Baseline وCheckpoints المطلوبة.
- حماية لقطات معلّمة كمهمة أو مثبتة.
- تنظيف آمن للملفات اليتيمة بعد فحص catalog.

لا تحذف لقطة أب ما زالت مطلوبة من ابن أو فرع. يجب أن تعتمد عملية الحذف على graph dependencies لا على ترتيب القائمة وحده.

---

## 10. الأداء وقابلية التوسع

### 10.1 تحسينات أساسية

- تجنب نسخ payload أكثر من مرة؛ استخدم buffers أو streams بملكية واضحة.
- احسب الحجم والـ checksum أثناء الكتابة بدلاً من المرور الإضافي على البيانات متى أمكن.
- استخدم streaming للبيانات الكبيرة حتى لا تتطلب الاستعادة تحميل كل الملفات دفعة واحدة.
- اضغط الفروق فقط إذا كان الحجم/الوقت الناتج أفضل وفق قياسات فعلية.
- استخدم checkpoints لتقليل طول replay.
- افصل I/O عن thread الواجهة، مع عقد واضح للتزامن.
- لا تحتفظ بكل payload في الذاكرة بعد انتقال النظام إلى التخزين الدائم؛ استخدم cache محدوداً.
- وفر إعدادات للأجهزة محدودة الذاكرة، دون تغيير صحة البيانات.

### 10.2 القياسات المطلوبة

كل benchmark يجب أن يسجل:

- حجم العالم: عدد الكيانات والمكونات.
- حجم التغيير: عدد الكيانات المعدلة والمحذوفة.
- bytes قبل الضغط وبعده.
- زمن Capture وSerialize وCompress وWrite.
- زمن Read وVerify وDecompress وReplay وCommit.
- Peak memory.
- طول السلسلة وعدد checkpoints.
- معدل النجاح والفشل وأسباب الفشل.

يجب مقارنة النظام بحفظ Snapshot كامل على نفس المشهد ونفس الجهاز. لا تذكر نسبة تسريع أو توفير مساحة دون نتائج قابلة لإعادة الإنتاج.

### 10.3 أهداف أداء أولية

هذه أهداف قياس وليست وعوداً حالية، ويجب تعديلها بعد جمع baseline حقيقي:

- لا يزيد زمن الالتقاط المتزايد على كلفة قراءة/تسلسل التغييرات الفعلية إلا بهامش إدارة محدود.
- لا يؤدي مشهد بلا تغييرات إلى إعادة تسلسل كل الكيانات.
- تبقى الذاكرة المؤقتة محدودة بميزانية قابلة للضبط.
- تكون الاستعادة قابلة للتنبؤ مع نمو عدد الفروق بفضل checkpoints.
- لا يحدث I/O متزامن طويل على thread الواجهة.
- لا تُقبل أي خسارة بيانات مقابل تحقيق هذه الأهداف.

---

## 11. التزامن ودورة حياة الموارد

يجب توثيق عقد Thread Safety لكل public method.

التوصية:

- ابدأ بتنفيذ تسلسلي آمن بعقد واضح إذا لم تكن بنية World تسمح بقراءة متزامنة.
- أضف locking على مستوى History/Storage عند الحاجة، وتجنب قفل عالمي طويل أثناء عمليات I/O.
- خذ Snapshot cursor ثابتاً عند بداية Capture، ثم تأكد من أن سجلات التغيير المقروءة تغطي تلك النقطة بصورة متسقة.
- لا تسمح لعمليتي Capture لنفس الفرع بتعديل parent/cursor بصورة متداخلة.
- اسمح باستعادة مستقلة إلى وجهة staging، لكن اجعل Commit للوجهة محمياً من التبدل المتزامن.
- وثق عمر WorldSerializer والـ codecs والمخزن وكل الكائنات المشار إليها.
- استخدم cancellation token أو آلية المشروع المعتمدة، ولا تترك عمليات خلفية تشير إلى Scene تم تدميره.

---

## 12. التوافق وترحيل البيانات

- يجب أن تحمل صيغة الملف إصداراً مستقلاً عن إصدار التطبيق.
- يجب أن يحمل كل component schema version أو fingerprint.
- يجب أن تكون migrations صريحة ومختبرة، لا تحويلات ضمنية غير موثقة.
- يجب دعم قراءة الإصدارات السابقة التي يعلن المشروع دعمه لها.
- إذا لم تتوفر migration، أعد خطأ compatibility واضحاً ولا تعدل الوجهة.
- لا تغيّر تفسير codec قائم دون تحديث version أو migration.
- يجب أن تكون هناك اختبارات golden files لعينات من الإصدارات المدعومة.
- يجب أن تتضمن خطة الإصدار طريقة ترحيل المخزن وفهرسه دون فقد التاريخ.

---

## 13. واجهة API المستهدفة

الأسماء التالية توضيحية لتحديد العقد المطلوب، وليست إعلاناً عن وجودها حالياً:

```cpp
struct SnapshotCaptureOptions;
struct SnapshotRestoreOptions;
struct SnapshotStorageOptions;
struct SnapshotRetentionPolicy;
struct SnapshotOperationResult;
struct SnapshotHistoryInfo;

class DifferentialSceneSnapshotSystem
{
public:
    SnapshotOperationResult Capture(
        const Scene& scene,
        SnapshotId id,
        const SnapshotCaptureOptions& options);

    SnapshotOperationResult Restore(
        Scene& destination,
        SnapshotId id,
        const SnapshotRestoreOptions& options);

    SnapshotHistoryInfo ListHistory(
        SceneId sceneId,
        BranchId branchId) const;

    SnapshotOperationResult CreateBranch(
        SceneId sceneId,
        SnapshotId fromSnapshot,
        BranchId newBranch);

    SnapshotOperationResult CreateCheckpoint(
        SceneId sceneId,
        BranchId branchId);

    SnapshotOperationResult ApplyRetentionPolicy(
        SceneId sceneId,
        const SnapshotRetentionPolicy& policy);

    SnapshotOperationResult Verify(
        SceneId sceneId,
        SnapshotId snapshotId) const;

    SnapshotOperationResult DeleteSnapshot(
        SceneId sceneId,
        SnapshotId snapshotId);

    SnapshotOperationResult RecoverStorage(
        SceneId sceneId);
};
```

### قواعد API

- حافظ على التوافق مع API الحالية أو وفر انتقالاً واضحاً لها.
- استخدم أنواع IDs قوية بدلاً من تمرير كل المعرفات كسلاسل غير مميزة.
- استخدم Result/Error typed مع error codes مستقرة، ورسائل وصفية.
- لا تعرض تفاصيل FileStorage في الواجهة العامة.
- لا تجعل الخيارات الاختيارية معقدة لدرجة أن الاستخدام الأساسي يصبح صعباً.
- أضف overloads أو adapters فقط عندما تحافظ على وضوح الملكية وعمر الموارد.

---

## 14. خطة الاختبار والجودة

### 14.1 Unit Tests

- Baseline وDelta وNo-op capture.
- Add / Update / Delete / Recreate entity.
- تعديلات متعددة للمكون نفسه بين التقاطين.
- تغييرات hierarchy والعلاقات.
- duplicate IDs وinvalid IDs.
- missing codec وschema mismatch.
- checksum mismatch وinvalid envelope.
- branch parent and child rules.
- retention وcheckpoint safety.

### 14.2 Integration Tests

- File storage round-trip بعد إنشاء مخزن جديد.
- إغلاق النظام وإعادة إنشائه ثم Restore.
- تكامل WorldSerializer وScene وHierarchy وWorldPersistence.
- الحفاظ على الوجهة وEventBus والـ references وفق العقد.
- فرع جديد بعد Restore.
- إعادة بناء catalog بعد فقده أو تلفه.
- تطبيق migration على بيانات قديمة.

### 14.3 Failure / Fault Injection

- فشل الكتابة بعد عدد محدد من البايتات.
- فشل flush وclose وrename.
- نفاد المساحة.
- حذف ملف parent.
- تلف catalog أو manifest.
- إيقاف العملية أثناء الكتابة.
- فشل codec في منتصف replay.
- استثناء أثناء validation أو commit.

### 14.4 Stress / Performance

- آلاف الكيانات ومئات آلاف الكيانات.
- مكونات كثيرة ومختلفة الأحجام.
- آلاف الفروق وسلاسل طويلة.
- حذف/إضافة كثيف.
- مشاهد بلا تغييرات.
- عدة مشاهد مستقلة.
- قياس Peak memory وI/O والوقت.
- مقارنة full snapshot مع differential snapshot.

### 14.5 Fuzzing وProperty Testing

- fuzzing للـ envelope والـ metadata والـ compressed payload.
- توليد تسلسلات عشوائية من تغييرات ECS ثم مقارنة العالم المعاد بناؤه بالحالة المرجعية.
- property: Restore لأي Snapshot صالح يعيد الحالة التي التقطت عنده.
- property: فشل Restore لا يغير الوجهة.
- property: حذف Snapshot لا يترك أي child أو branch يشير إلى أصل محذوف.
- property: replay المتكرر يعطي النتيجة نفسها.

---

## 15. مراحل التنفيذ المقترحة

يجب أن تكون كل مرحلة قابلة للمراجعة والقياس، وأن لا يتم الانتقال إلى المرحلة التالية مع وجود تلف بيانات أو كسر للعقود.

| المرحلة | النطاق | معيار الخروج |
|---|---|---|
| 0 — Contract hardening | تثبيت IDs وError model وThread-safety/lifetime contracts وحدود الموارد. | عقود مكتوبة واختبارات تغطي حالات الرفض الأساسية. |
| 1 — Durable storage | FileSnapshotStorage، envelope، catalog، atomic publish/recovery. | حفظ ثم إغلاق العملية ثم فتحها واستعادة اللقطة بنجاح. |
| 2 — Integrity & compatibility | hash قوي، schema versioning، migration registry. | اكتشاف التلف والإصدارات غير المدعومة دون تغيير الوجهة. |
| 3 — Restore hardening | Restore planner، staging، validation، commit boundary، cancellation. | fault injection يثبت عدم إفساد الوجهة. |
| 4 — History evolution | branches، checkpoints، compaction، retention. | حذف آمن وعدم فقد اللقطات المحمية أو التابعة. |
| 5 — Performance | streaming، bounded cache، compression، async I/O. | benchmarks قابلة للتكرار مقابل baseline. |
| 6 — Production readiness | stress، fuzzing، crash recovery، observability، docs. | تقرير تحقق كامل وقيود موثقة ومشاكل حرجة صفر. |

### ترتيب الأولوية

**P0:** التخزين الدائم، atomic writes، استرداد الملفات، integrity، schema compatibility.

**P1:** سلامة الاستعادة، التزامن، حدود الموارد، diagnostics.

**P2:** الفروع، checkpoints، compaction، retention.

**P3:** compression المتقدم، async streaming، أدوات المقارنة والتحليل.

لا تبدأ بواجهة مستخدم أو ضغط متقدم قبل ضمان الحفظ والاستعادة الدائمين والصحيحين.

---

## 16. التكامل مع أنظمة GPlatform

- **ECS World:** مصدر التغييرات وكيانات ومكونات العالم؛ يجب تسجيل كل تعديل مؤثر في journal.
- **World Persistence:** الاستفادة من عقود serialization والمخططات الموجودة، مع إبقاء Snapshot delta format مسؤولية واضحة.
- **Scene Manager:** توفير SceneId وملكية المشهد، دون أن يصبح مديراً لملفات اللقطات.
- **World Hierarchy:** التحقق من العلاقات بعد إعادة البناء.
- **Scene Recovery:** يمكن أن يستهلك نقاط Snapshot لاسترداد المشهد، لكن لا يكرر منطق snapshot chain.
- **Transactional Scene Save:** يجب توضيح الفرق: حفظ حالة مشهد كاملة/معاملة حفظ مقابل تاريخ فروق متعاقب. يمكن أن يتكاملا عبر عقود واضحة، لا عبر نسخ الكود.
- **World Streaming:** يمكن مستقبلاً استخدام snapshots كمرجع لاستعادة chunks أو مناطق، لكن يجب أن يكون نطاق اللقطة وحدود الاتساق واضحين.
- **World State Synchronization:** لا تخلط Snapshot history المحلي ببروتوكول replication أو network state؛ يمكن مشاركة serialization primitives فقط.
- **Editor/Undo/Redo:** يمكن استهلاك التاريخ من أدوات أعلى، لكن لا تضع منطق الواجهة أو command stack داخل هذا المجلد.

### قاعدة اتجاه الاعتماد

Level 3 يعتمد على Level 3 والطبقات الأدنى فقط. الأنظمة الأعلى تستهلك API النظام ولا تجعل Level 3 يعتمد عليها. يجب أن تبقى الاعتماديات بين أنظمة المستوى نفسه موثقة وخالية من الدورات.

---

## 17. متطلبات التوثيق والتشغيل

قبل اعتبار النظام جاهزاً، يجب أن تتوفر وثائق محدثة تغطي:

- README: ما النظام وكيفية ربطه.
- Architecture/Roadmap: هذه الوثيقة.
- File Format: مواصفات البايتات والإصدارات.
- Compatibility/Migration: دعم schemas القديمة.
- Failure Recovery: حالات الانقطاع والاسترداد.
- Performance Benchmarks: بيئة القياس والنتائج.
- API usage: أمثلة Capture/Restore/Verify/Retention.
- Operational limits: حدود الحجم والذاكرة والعمق والتزامن.
- Troubleshooting: معنى الأخطاء وكيفية إصلاح المخزن دون فقد بيانات.

يجب أن تكون الأمثلة قابلة للترجمة عند اعتمادها كأمثلة تنفيذية، وألا تحتوي على API غير موجودة دون وسمها بوضوح كتصميم مستقبلي.

---

## 18. تعريف «مكتمل واحترافي»

لا يُعلن النظام مكتملاً لمجرد أن الاختبار الحالي ينجح أو أن واجهة التخزين أضيفت. يجب تحقق جميع الشروط التالية:

- [ ] Snapshot دائم يبقى بعد إغلاق التطبيق وإعادة فتحه.
- [ ] كتابة ذرية واسترداد موثق بعد انقطاع العملية.
- [ ] كل payload محمي بفحص integrity مناسب.
- [ ] لا يتم استبدال العالم الحي عند فشل Restore.
- [ ] جميع codecs والمخططات المطلوبة معروفة ومتحقق منها.
- [ ] توجد سياسة توافق وترحيل لإصدارات البيانات.
- [ ] التزامن وعمر الموارد موثقان ومختبران.
- [ ] توجد حدود للذاكرة والملفات والأحجام وعمق التاريخ.
- [ ] إدارة الفروع والـ checkpoints والاحتفاظ لا تكسر التبعيات.
- [ ] اختبارات unit/integration/failure/stress/fuzz متوفرة حسب الإمكان.
- [ ] benchmarks منشورة بنتائج حقيقية قابلة لإعادة الإنتاج.
- [ ] diagnostics كافية لتشخيص أخطاء التخزين والاستعادة.
- [ ] التكامل مع أنظمة Level 3 يتم عبر واجهاتها العامة دون نسخ.
- [ ] لا توجد واجهات وهمية أو ملفات placeholders أو ادعاءات غير متحققة.
- [ ] توثيق الاستخدام والقيود والتوافق محدث.

---

## 19. تعليمات تنفيذ إلزامية للمساهمين

1. المجلد الرسمي الوحيد لهذا النظام هو `Levels/Level_3_3D_World_and_Scenes/DifferentialSceneSnapshots/`.
2. لا تنشئ نسخة موازية من ملفات النظام أو اختبارات النظام أو وثائقه في مكان آخر.
3. لا تنقل ملكية ECS أو Scene Manager أو World Persistence أو Hierarchy إلى هذا النظام.
4. لا تضف dependency على مستوى أعلى.
5. لا تغيّر API الحالية دون توثيق التوافق والترحيل.
6. لا تتجاهل component غير مسجل أو payload تالف.
7. لا تدّع أن التخزين دائم قبل اختبار إعادة الفتح بعد إغلاق العملية.
8. لا تدّع أن checksum يوفر تشفيراً أو مصادقة.
9. لا تدّع أن النظام thread-safe دون عقد واختبارات.
10. لا تدّع أن الأداء تحسن دون benchmark.
11. لا تضع ملفات أو دوال شكلية لا تستخدمها مسارات حقيقية.
12. يجب أن تتضمن كل ميزة جديدة اختباراً يناسب سلوكها، لا اختباراً شكلياً لوجود الفئة فقط.
13. حافظ على تسجيل CTest الحالي `GPlatform.DifferentialSceneSnapshots` ولا تضف هدفاً مكرراً.
14. سجّل في تقارير العمل ما تم تنفيذه فعلياً وما لم يتم اختباره وما بقي مخططاً.

---

## 20. خلاصة القرار الهندسي

الوضع الحالي يقدم **نواة Differential Snapshot داخل الذاكرة**: baseline، deltas، tombstones، سلسلة آباء، checksum بسيط، replay على World مؤقت، تحقق hierarchy، وإدارة تاريخ محدودة. هذه قاعدة جيدة يمكن البناء عليها.

لكن الأولوية ليست إضافة عشرات الملفات أو ميزات واجهة؛ الأولوية هي إكمال دورة حياة البيانات:

**Capture → Encode → Verify → Durable Commit → Index → Reopen → Plan Restore → Decode → Replay → Validate → Atomic Commit**

إذا لم تنجح هذه الدورة بعد إغلاق التطبيق، ومع تلف البيانات، وانقطاع الكتابة، واختلاف schema، فلا يمكن اعتبار النظام نظام نسخ تاريخية إنتاجياً.

أفضل مسار لـ GPlatform هو تنفيذ التخزين الدائم والاسترداد والتوافق أولاً، ثم تقوية الاستعادة والتزامن، ثم إضافة الفروع والـ checkpoints والاحتفاظ، وأخيراً تحسين الأداء والضغط. بهذه الأولويات يصبح النظام أساساً موثوقاً يمكن لأنظمة المحرر والاسترداد والتشغيل الاعتماد عليه دون تضخيم مسؤولياته أو تكرار أنظمة أخرى.

---

**نهاية الوثيقة — System 34 / Differential Scene Snapshots**
