# World Persistence — المواصفات الهندسية وخارطة الطريق الاحترافية

> **النظام:** System 33 — World Persistence  
> **المستوى:** Level 3 — 3D World and Scenes  
> **المالك المعماري الوحيد:** `Levels/Level_3_3D_World_and_Scenes/WorldPersistence/`  
> **الحالة:** تدقيق مصدر الكود ومرجع تطوير؛ ليست شهادة بأن كل البنود المقترحة منفذة.  
> **آخر مراجعة للمستودع:** 2026-12-16  
> **لغة الوثيقة:** العربية، مع إبقاء أسماء الواجهات والمفاهيم البرمجية بالإنجليزية عند الحاجة.

---

## 1. الهدف والرؤية

يجب أن يكون World Persistence هو الحدّ الموثوق الذي يحوّل الحالة الدائمة للعالم والمشهد من ذاكرة التشغيل إلى بيانات قابلة للاسترجاع عبر إغلاق التطبيق وإعادة تشغيله، وتحديث إصدارات المحرك، وفشل عمليات الحفظ أو التحميل.

لا ينبغي أن يكون النظام مجرد كتابة حقول ECS إلى ملف. المستوى الاحترافي المطلوب هو منظومة متكاملة تشمل:

- التقاط Snapshot متسق للحالة المعتمدة authoritative state.
- ترميز وفك ترميز مضبوطين بإصدارات ومخططات معلنة.
- حفظ ذري ومقاوم لانقطاع الكهرباء أو انهيار التطبيق.
- تحميل مرحلي لا يلمس العالم الحي قبل اكتمال التحقق.
- ترحيل بيانات الإصدارات القديمة دون فقدانها.
- إدارة المراجع إلى الأصول والموارد والكيانات.
- حفظ كامل وتزايدي ولقطات احتياطية واستعادة.
- عمل موثوق مع العوالم الكبيرة وعمليات الحفظ الخلفية.
- أدوات تشخيص وقياس واختبارات أعطال وتوافق طويلة الأمد.

**قاعدة التصميم العليا:** احفظ البيانات التي تمثل الحالة الدائمة، ولا تحفظ كائنات التشغيل أو مقابض GPU أو عناوين الذاكرة أو اشتراكات الأحداث أو مثيلات الأنظمة. أعد بناء الموارد المشتقة من بياناتها بعد التحميل.

## 2. الملخص التنفيذي للتدقيق الحالي

### 2.1 الموجود فعلياً في المستودع

استناداً إلى الملفات التي تمت مراجعتها في هذا المسار:

- `WorldPersistenceSystem.hpp`: واجهة Save/Load لعالم ECS، أحداث نجاح، ونتيجة تحتوي success/error/entity count/path.
- `SceneSerializer.hpp/.cpp`: حفظ وتحميل ملف Scene ذي ترويسة إصدار وسجلات نصية.
- `SceneIntegrity.hpp`: إضافة والتحقق من SHA-256 trailer، وحد أقصى لحجم ملف المشهد 256 MiB.
- `SceneSchemaMigration.hpp`: سجل ترحيل مشاهد حتى الإصدار 8، مع خطوات تحويل للسجلات القديمة.
- `WorldSerializer.hpp`: مسار Binary مستقل قائم على codecs مسجلة بأسماء مستقرة وإصدارات، وتحميل مرحلي إلى World مرشح.
- `IncrementalWorldSerializer.hpp`: تنسيق دلتا للكيانات، cursors، وتمثيل الحذف.
- `WorldPersistenceSystemTests.cpp`: اختبارات round-trip، رفض component غير مدعوم، حماية العالم عند تحميل ملف تالف، كشف تعديل checksum، ودلتا مع حذف كيان.
- `SceneSchemaMigrationTests.cpp`: اختبارات ترحيل، سجل غير صالح، خطوات ناقصة، وحالة 100,000 سجل.
- تسجيل اختبار `GPlatform.WorldPersistence` في CMake الجذر.

### 2.2 حدود التغطية المثبتة

المسار الذي يستعمله `WorldPersistenceSystem::Save/Load` حالياً يستدعي `SceneSerializer`، وليس `WorldSerializer` الثنائي. لذلك لا يجوز وصف واجهة WorldPersistenceSystem الحالية بأنها تحفظ عبر Binary ECS archive. يوجد مساران للتسلسل داخل الوحدة، لكن توحيدهما وبيان علاقتهما ما زال قراراً معمارياً مطلوباً.

وفق توثيق الوحدة وتنفيذ SceneSerializer الذي تمت مراجعته، المكونات المعروفة في مسار Scene هي:

- TransformComponent
- ModelComponent
- MaterialComponent
- TextureComponent
- AudioSourceComponent
- ActorKindComponent

ويتم حفظ معرّف الكيان واسمه وحالة enabled والعلاقات الأب/الابن. أي Component مستخدم وغير معروف في قائمة الدعم يرفضه WorldPersistenceSystem بدلاً من إسقاطه بصمت.

### 2.3 الحكم الهندسي

الوحدة تمتلك أساساً جيداً: staging، رفض البيانات غير المدعومة، checksum، schema migration، hierarchy validation، ودلتا تزايدية. لكنها **ليست بعد منظومة حفظ عالم إنتاجية مكتملة**؛ فهناك فجوات في توحيد تنسيقات الحفظ، التغطية الوظيفية، المعاملات الذرية للدلتا، الموارد والمراجع، الاستعادة والنسخ الاحتياطي، الحفظ غير المتزامن، قابلية النقل، والأدلة الاختبارية.

---

## 3. خريطة الملفات الحالية ومسؤولية كل ملف

| الملف | المسؤولية الحالية / الملحوظة |
|---|---|
| `include/GPlatform/Scene/WorldPersistenceSystem.hpp` | واجهة حفظ/تحميل World، بناء snapshot مرحلي، فحص أنواع المكونات، التحقق من hierarchy، نشر أحداث. |
| `include/GPlatform/Scene/SceneSerializer.hpp` | الواجهة العامة الثابتة لحفظ Scene وقراءته. |
| `src/Scene/SceneSerializer.cpp` | تنسيق Scene النصي، كتابة السجلات، قراءة المرشح، التحقق من envelope، استدعاء migration وintegrity. |
| `include/GPlatform/Scene/SceneIntegrity.hpp` | SHA-256 trailer والتحقق منه وحدود الحجم. |
| `include/GPlatform/Scene/SceneSchemaMigration.hpp` | سجل تحويل سجلات Scene بين الإصدارات 1 إلى 8. |
| `include/GPlatform/Scene/WorldSerializer.hpp` | Binary ECS archive مع component codecs مستقرة، schema versions، وmigration callbacks. |
| `include/GPlatform/Scene/IncrementalWorldSerializer.hpp` | حفظ/تطبيق entity deltas، tombstones، cursors والتحقق من السجلات. |
| `tests/WorldPersistenceSystemTests.cpp` | اختبارات سلوك WorldPersistence وIncremental serializer. |
| `tests/SceneSchemaMigrationTests.cpp` | اختبارات سجل ترحيل Scene. |
| `docs/WORLD_PERSISTENCE.md` | العقد التشغيلي الحالي وملاحظات codec. |

**ملاحظة تنظيمية:** هذه الوحدة هي المالك الوحيد لتطبيقات Persistence. يجوز لـ SceneManager والأنظمة الأعلى استهلاك الواجهات العامة، لكن لا تنشئ نسخاً موازية من serializer أو migration أو integrity خارج هذا المجلد.

---

## 4. تدفق البيانات المطلوب

### 4.1 مسار الحفظ

1. استلام طلب Save مع World ID وslot/path وسياسة الحفظ.
2. التحقق من أن الطلب مسموح وأن world ليس في مرحلة انتقال غير آمنة.
3. أخذ Snapshot متسق عند نقطة زمنية محددة؛ لا تقرأ World mutable من worker thread.
4. تصنيف البيانات إلى Persistent / Derived / Transient / External Reference.
5. جمع بيانات World والـ entities والـ components والعلاقات والموارد المطلوبة.
6. التحقق من codecs، IDs، القيم العددية، المراجع، الحدود، والإصدارات.
7. إنشاء manifest يصف الإصدار والملفات والأحجام والـ hashes والاعتماديات.
8. ترميز البيانات في staging output.
9. ضغط اختياري مضبوط بعد القياس.
10. كتابة إلى ملف مؤقت في نفس volume، ثم flush للبيانات، وflush metadata حيث تدعمه المنصة.
11. التحقق من الملف المؤقت بإعادة القراءة والتحقق من manifest/checksum.
12. تدوير النسخة السابقة إلى backup وفق سياسة الاحتفاظ.
13. Commit ذري للملف/الحزمة، ثم تحديث سجل slot.
14. نشر SaveCompleted فقط بعد نجاح commit الدائم.

عند أي فشل قبل commit، تبقى آخر نسخة سليمة قابلة للتحميل. يجب ألا تعلن الواجهة نجاحاً قبل اكتمال الكتابة والالتزام النهائي.

### 4.2 مسار التحميل

1. تحديد save slot وقراءة manifest قبل تخصيص ذاكرة كبيرة.
2. التحقق من signature، format version، engine compatibility، file sizes، offsets، counts، hashes.
3. رفض الملفات المستقبلية غير المدعومة برسالة واضحة؛ لا تحاول تفسيرها تخميناً.
4. قراءة payload إلى staging state مستقل.
5. تطبيق migrations بالتتابع مع نسخة احتياطية/معاملة قابلة للإلغاء.
6. التحقق من كل entity ID وcomponent schema وreference وparent graph.
7. التحقق من وجود الأصول أو تسجيلها كمراجع مفقودة قابلة للمعالجة.
8. إنشاء candidate World والموارد التابعة له دون لمس live World.
9. إعادة بناء الأنظمة والموارد المشتقة عبر lifecycle APIs المعتمدة.
10. التحقق النهائي من candidate world ومن عدم وجود تعارض IDs أو علاقات دورية.
11. تنفيذ commit/swap واحد على نقطة آمنة.
12. إعادة ربط EventBus والخدمات المسموح الاحتفاظ بها وفق عقد واضح.
13. إعادة نشر transform/render/physics/audio state المشتقة.
14. نشر LoadCompleted وتقرير diagnostics.

إذا فشل أي تحقق قبل commit، يبقى العالم الحالي كما هو تماماً. لا تستخدم تحميلًا يدمج أجزاءً من الملف في العالم الحي ثم يحاول التراجع يدوياً.

### 4.3 رسم معماري مختصر

```text
Save Request
    |
World Snapshot Coordinator
    |
Consistency Barrier / Immutable Snapshot
    |
Persistence Classification + Reference Collection
    |
Schema Validation + Component Codecs
    |
Archive Writer -> Manifest -> Compression -> Hash
    |
Temporary Storage -> Flush -> Verify -> Atomic Commit
    |
Save Slot / Backup Catalog

Load Request
    |
Manifest + Bounds + Integrity Validation
    |
Version Detection -> Migration Pipeline
    |
Decode -> Candidate World -> Reference Resolution
    |
Hierarchy / Component / Resource Validation
    |
Runtime Reconstruction
    |
Atomic World Swap
    |
Subsystem Rebind + Derived State Rebuild
    |
Load Completed
```

---

## 5. تصنيف البيانات: ما الذي يجب حفظه؟

يجب أن يمتلك كل Component/Resource سياسة persistence صريحة ضمن schema registry. لا تعتمد على التخمين من اسم النوع.

| التصنيف | أمثلة | السياسة |
|---|---|---|
| Persistent Authoritative | Entity stable ID، Transform، حالة الأبواب، تقدم المهمات، خصائص اللاعب، حالة AI الدائمة | تحفظ. |
| Persistent Reference | Model/Material/Texture/Audio asset GUID، script asset ID | تحفظ كـ stable GUID/path + version، لا كمؤشر ذاكرة. |
| Reconstructible Derived | GPU buffers، render proxies، physics broadphase، spatial indexes، cached transforms | يعاد بناؤها. |
| Runtime Transient | Event subscriptions، jobs، delegates، thread handles، temporary commands | لا تحفظ. |
| Device/Platform State | GPU handles، window handles، device pointers | لا تحفظ؛ تعاد تهيئتها. |
| Optional Session State | camera/editor selection، viewport layout، playhead | تحفظ في profile/editor-session منفصل عند الحاجة. |

### البيانات التي ينبغي تقييم إضافتها

- World-level resources غير المرتبطة بكيان.
- Random generator seeds/states إذا كان استمرار المحاكاة يتطلب determinism.
- Simulation tick/game clock إذا كانت جزءاً من الحالة authoritative.
- Spawn/despawn state والـ entity allocator state وفق قواعد ECS.
- روابط الكيانات المتبادلة والـ ownership والـ constraints.
- Script variables وbehavior state عبر contracts آمنة ذات schemas.
- Physics/gameplay state الذي لا يمكن إعادة اشتقاقه بدقة من Transform وحده.
- بيانات streaming partition: الخلايا المعدلة، loaded/unloaded persistent state، وtombstones.
- Asset dependency manifest وإصدارات الأصول.
- بيانات المستخدم/المشروع والإصدار وplatform metadata.

لا تحفظ كل هذه العناصر تلقائياً. يحدد مالك كل نظام هل بياناته authoritative أم مشتقة، ويقدم codec واختبارات.

---

## 6. الفجوات والمخاطر ذات الأولوية

### P0 — يجب حسمها قبل اعتبار النظام إنتاجياً

#### 6.1 توحيد مساري التسلسل

هناك فرق واضح بين:
- SceneSerializer: صيغة نصية لسجلات Scene ويستعملها WorldPersistenceSystem.
- WorldSerializer: صيغة Binary مستقلة ذات component codec registry.

المطلوب:
- اختيار Archive Contract رسمي واحد لمسار WorldPersistence العام.
- يمكن الاحتفاظ بـ Scene text format كصيغة debug/interchange، لكن يجب أن يكون ذلك مقصوداً ومعلنًا.
- أو اعتماد Binary archive للتشغيل مع Scene text importer/exporter منفصل.
- وضع versioning واضح على مستوى archive وcomponent schema كل على حدة.
- إضافة اختبارات parity تثبت أن كل صيغة تدعم نفس semantics إذا استمر الاثنان.
- إزالة التكرار في تعريف قائمة المكونات المدعومة؛ يجب أن تكون registry واحدة هي المصدر الموثوق.

#### 6.2 ذرية تطبيق Incremental Delta

تتحقق ApplyDelta من كثير من المدخلات قبل التعديل، لكنها تبدأ بتغيير destination عبر حذف/إنشاء/استبدال entities. إذا فشل إجراء لاحق أثناء تطبيق الدلتا، قد يبقى destination معدلاً جزئياً بينما cursor لم يتقدم.

المطلوب:
- تطبيق delta على candidate copy/staging world.
- التحقق من كامل hierarchy والـ references بعد التطبيق.
- commit واحد باستبدال World بعد النجاح.
- اختبارات fault injection في كل مرحلة تثبت أن World وcursor لا يتغيران عند أي فشل.

#### 6.3 اتساق Snapshot تحت التزامن

Save الحالي يبني staging copy من World عبر قراءة entities/components. لم يثبت العقد الحالي وجود lock أو snapshot barrier يمنع نظاماً آخر من تغيير World أثناء النسخ.

المطلوب:
- تحديد thread-affinity صريح.
- إما أخذ immutable snapshot على owner thread، أو استخدام read lock/versioned snapshot/command barrier.
- لا يقرأ worker thread كائنات ECS الحية.
- إضافة اختبار تعديل متزامن/تعارض snapshot حسب نموذج التزامن المعتمد.

#### 6.4 صحة commit الذري واستعادة الأعطال

الموجود يستخدم ملفاً مؤقتاً وMoveFileExW مع write-through، وهي خطوة جيدة على Windows. لكن العقد الكامل يجب أن يحدد:
- سلوك temp file عند انقطاع التطبيق.
- flush للملف وبيانات الدليل حيث تسمح المنصة.
- وجود نسخة backup سليمة.
- استعادة تلقائية من آخر commit صالح.
- التعامل مع فشل rename/replace والمساحة غير الكافية.
- اختبار crash/fault injection قبل وبعد كل نقطة commit.

#### 6.5 حدود التحقق من سلامة الملف

SHA-256 هنا يكشف التلف العرضي أو تعديل المحتوى مقارنة بالـ digest المخزن. **لا يثبت أصالة الملف** إذا استطاع طرف خبيث تغيير الملف والـ digest معاً. لا تقدمه كحماية ضد التلاعب المتعمد.

إذا كان هناك محتوى موثوق أو مزامنة/سوق أصول، أضف توقيعاً رقمياً أو HMAC بمفتاح محفوظ خارج ملف الحفظ، حسب نموذج التهديد. لا تضع سر التوقيع داخل save file.

#### 6.6 قابلية النقل

SceneSerializer.cpp وSceneIntegrity.hpp يعتمدان على Windows APIs وCNG/BCrypt وMoveFileExW. هذا يربط التنفيذ الحالي بـ Windows. إذا كان GPlatform يستهدف Windows فقط حالياً فوثّق ذلك كقيد صريح؛ وإذا كان الهدف متعدد المنصات فاعزل العمليات في IPlatformFileSystem/IHashProvider مع implementations واختبارات لكل منصة.

### P1 — توسعة ضرورية للمستوى الاحترافي

- Codec registry موحدة مع stable type IDs، schema version، encode/decode/validate/migrate، وcapability flags.
- دعم world resources وcomponent references وexternal asset GUID resolution.
- Manifest مستقل يتضمن save ID، world ID، engine/build version، archive version، timestamp، platform، compression، payload sizes، hashes، dependencies.
- Backup rotation وsave slots وquarantine للملفات التالفة بدلاً من حذفها.
- Save metadata/catalog API لاستعراض slots والتاريخ والحجم والنسخة.
- Autosave، quicksave، checkpoint policy، وmanual save slots دون الكتابة فوق بعضها.
- Background save من immutable snapshot، مع cancellation/progress/error reporting.
- Load progress stages وإمكانية إلغاء آمن قبل commit.
- Compression قابلة للتبديل بعد benchmark (مثل Zstd أو بديل معتمد)، لا تفرضها دون قياس.
- دعم full snapshot + incremental journal مع compaction وإعادة تأسيس baseline.
- سياسة واضحة لتوافق الإصدارات القديمة والجديدة ورفض future versions.
- Resource resolution report للأصول المفقودة/المتغيرة.
- تشخيص structured errors مع error codes، لا رسائل نصية عامة فقط.

### P2 — ميزات متقدمة بعد استقرار الأساس

- Cloud save adapter وconflict resolution دون ربط Core persistence بمزود سحابي.
- Save encryption فقط إذا كانت هناك حاجة خصوصية/حماية فعلية ومفتاح إدارة صحيح.
- Deterministic snapshots وcontent-addressed chunks لتقليل حجم التغييرات.
- Deduplication بين النسخ وchunk-level compression.
- Multi-world/save campaign packages.
- Event journal أو event sourcing عند وجود حاجة منتج حقيقية للتاريخ/replay، وليس كتعقيد افتراضي.
- Editor undo history/session recovery كمنتج منفصل عن runtime game save.
- أدوات CLI/Editor لفحص manifest وdiff وrepair وmigration preview.

---

## 7. التصميم المستهدف للواجهات والكلاسات

هذه أسماء مقترحة للتخطيط، وليست ادعاءً بأنها موجودة حالياً. يجب اعتماد الأسماء النهائية بما يتفق مع اصطلاحات GPlatform قبل التنفيذ.

| الواجهة/الكلاس المقترح | الدور |
|---|---|
| `IWorldSnapshotProvider` | أخذ snapshot متسق من World عند safe point. |
| `WorldSnapshot` | بيانات immutable تمثل حالة world المحددة زمنياً. |
| `PersistenceSchemaRegistry` | registry موحدة للمكونات والموارد والمخططات. |
| `IComponentPersistenceCodec` | encode/decode/validate لمكون واحد. |
| `IWorldResourceCodec` | حفظ موارد العالم غير المرتبطة بكيان. |
| `WorldPersistenceCoordinator` | تنسيق save/load عالي المستوى. |
| `WorldArchiveWriter` / `WorldArchiveReader` | كتابة وقراءة تنسيق archive. |
| `WorldArchiveManifest` | وصف metadata والـ sections والـ dependencies. |
| `WorldSchemaMigrationPipeline` | ترحيل archive/component schemas. |
| `WorldReferenceResolver` | حل GUIDs والمراجع الخارجية بعد القراءة. |
| `WorldSnapshotValidator` | التحقق من IDs، hierarchy، values، references والقيود. |
| `IAtomicFileStore` | temp/write/flush/replace/backup/restore abstraction. |
| `IIntegrityProvider` | hash/checksum/signature abstraction. |
| `WorldSaveSlotCatalog` | إدارة slots وmetadata والنسخ الاحتياطية. |
| `WorldAutosaveController` | سياسة autosave والـ checkpoints. |
| `WorldSaveJob` | حفظ خلفي لبيانات snapshot immutable. |
| `WorldLoadTransaction` | candidate world + validation + atomic commit. |
| `PersistenceDiagnostics` | metrics وstructured errors وtimings. |

### عقود أساسية مقترحة

- كل codec يعلن stable schema ID لا يعتمد على RTTI أو compiler ABI.
- كل codec يعلن schema version مستقلاً.
- لا يقبل decoder trailing bytes أو lengths غير منطقية.
- كل collection/array/string لها hard limit موثق.
- كل float/vector يتم التحقق من finite/range وفق معنى المكون.
- لا يتم تفسير bytes كـ C++ object layout عشوائياً.
- لا تستخدم `RegisterBinary<T>` لمكونات تحتوي pointers أو STL containers أو padding غير مضمون أو layout غير ثابت بين compilers/platforms.
- يجب أن تكون migrations متسلسلة وصريحة وقابلة للاختبار، مع فشل آمن.
- يجب أن يكون تحميل ملف قديم deterministic قدر الإمكان، مع تقرير عن التحويلات.
- لا يسمح للـ codec بتنفيذ side effects على World الحي.

---

## 8. تنسيق ملف الحفظ المقترح

يفضل Archive versioned واضح مع Manifest وsections. مثال تصوري فقط:

```text
GPlatformWorldArchive
  Header
    signature
    archive_format_version
    flags
    byte_order
    manifest_offset
    manifest_size
  Manifest
    save_id
    world_id
    engine_version
    content_schema_version
    created_utc
    platform
    compression
    section_table[]
    dependencies[]
    integrity_records[]
  Sections
    WorldMetadata
    Entities
    Components
    Hierarchy
    WorldResources
    ExternalReferences
    OptionalSessionState
  Integrity
    section_hashes
    archive_hash
    optional_signature
```

هذه بنية مفاهيمية وليست صيغة bytes نهائية. قبل اعتمادها يجب تحديد:
- byte order ثابت (مثلاً little-endian).
- أحجام الحقول وأنواعها بدقة.
- offsets وalignment وقواعد overflow.
- هل lengths مضغوطة أم غير مضغوطة.
- حدود حجم الملف والـ section والـ entity والـ component.
- كيفية تجاهل/حفظ sections الاختيارية غير المعروفة.
- متى يرفض النظام unknown required section.
- قواعد backward/forward compatibility.

لا تكتب C++ structs مباشرة إلى الملف كتمثيل ABI. اكتب الحقول صراحة.

---

## 9. قواعد IDs والمراجع والـ Hierarchy

- Entity ID الدائم يجب أن يكون مستقراً عبر save/load، مع منع الصفر والتكرار.
- افصل Persistent Entity ID عن runtime handle/generation إذا كان ECS يستخدم handles متغيرة.
- احفظ allocator state أو قاعدة توليد IDs تضمن عدم إعادة استخدام ID بشكل خاطئ.
- احفظ العلاقات بصيغة IDs مستقرة لا raw pointers.
- تحقق من أن كل parent موجود، وأن العلاقات لا تنشئ cycles.
- حدد سياسة حذف parent: cascade أو detach أو reject؛ يجب أن تتطابق مع ECS contract.
- تحقق من أن كل reference target موجود أو معلن external dependency.
- استخدم GUIDs للأصول، لا absolute machine-specific paths فقط.
- وفر redirect/alias mechanism لتغيير asset IDs دون كسر saves القديمة.
- أضف اختبارات remapping عند تحميل sub-world أو merge/import إن كان ذلك مدعوماً.
- حدد هل ترتيب الكيانات/المكونات deterministic لأغراض reproducibility وdiff.

---

## 10. الأداء والعوالم الكبيرة

يجب قياس كل مرحلة على حدة، لا الاكتفاء بزمن Save الإجمالي.

### Metrics مطلوبة

- Snapshot capture time.
- Serialize/encode time.
- Compression time.
- Disk write + flush + commit time.
- Load read/decode/migration/validation time.
- Reference resolution time.
- Runtime reconstruction time.
- Total bytes، compressed bytes، compression ratio.
- Entity count، component count، resource count.
- Peak temporary memory.
- Delta changed/deleted entity count.
- Backup/restore duration.

### تحسينات مقترحة

- Immutable snapshot ثم worker thread للترميز والكتابة.
- Chunk/section streaming بدلاً من بناء archive كامل في RAM.
- Compression per section مع حدود ذاكرة.
- Incremental dirty tracking بدلاً من مسح كل العالم عند كل delta.
- Journaling مع checkpoint/compaction لمنع نمو الدلتا بلا حد.
- Backpressure لطلبات autosave المتكررة.
- لا تكتب أكثر من save job متعارض لنفس slot دون serialization/queue policy.
- حافظ على deterministic ordering عندما يكون ذلك مفيداً للـ tests/cache.
- Benchmark لعوالم صغيرة ومتوسطة وكبيرة جداً مع مكونات متنوعة وملفات على قرص بطيء.

لا تضع أرقام أداء مستهدفة قبل قياس baseline على الأجهزة المدعومة. بعد القياس، ضع budgets رقمية لكل منصة وحجم عالم.

---

## 11. الأمان والمتانة

اعتبر save file مدخلاً غير موثوق؛ فقد يكون قديماً أو مقطوعاً أو معدلاً أو صادراً عن جهاز آخر.

يجب:
- فحص file size قبل allocation.
- فحص count/length/offset arithmetic مع overflow protection.
- منع allocation ضخم من untrusted lengths.
- رفض NaN/Infinity والقيم خارج الحدود الدلالية.
- رفض duplicate IDs وduplicate components غير المسموح بها.
- رفض unknown required schema وعدم إسقاطه بصمت.
- رفض trailing garbage غير المسموح به.
- التحقق من UTF-8 وstring lengths.
- التحقق من hierarchy cycles والمراجع المفقودة.
- عدم تنفيذ scripts أو callbacks عشوائية أثناء parsing.
- إبقاء آخر save صالح وعدم استبداله بملف غير متحقق منه.
- وضع الملفات التالفة في quarantine مع diagnostic report.
- فصل integrity من authenticity: checksum لا يساوي signature.
- إضافة fuzzing وAddressSanitizer/UndefinedBehaviorSanitizer حيث تدعم toolchain.
- عدم تسجيل بيانات شخصية أو أسرار في logs.

---

## 12. خطة الاختبار المطلوبة

### 12.1 Unit tests

- كل Component codec round-trip.
- كل World Resource codec round-trip.
- stable IDs وenabled state وhierarchy.
- empty world / one entity / deep hierarchy / wide hierarchy.
- duplicate IDs، missing parents، cycles.
- invalid floats، oversized strings، malformed UTF-8.
- unknown required component/schema.
- old component schema migration لكل خطوة.
- future archive version rejection.
- checksum mismatch/truncation/trailing bytes.
- unsupported compression/flags.
- references missing/redirected/valid.
- event bus preservation and rebinding contract.

### 12.2 Transaction/failure tests

حقن فشل مصطنع عند:
- snapshot capture.
- codec encode/decode.
- migration step.
- allocation.
- compression.
- temporary write.
- flush.
- hash generation.
- verification.
- backup rotation.
- atomic replace.
- candidate world reconstruction.
- reference resolution.
- final commit.

في كل فشل: يجب إثبات بقاء live World وآخر save صالح دون تغيير غير مقصود.

### 12.3 Incremental tests

- إنشاء كيان وتعديله وحذفه.
- تغيير parent/reparent.
- تغيير مكون ثم إزالته.
- عدة تغييرات لنفس الكيان ضمن delta واحدة.
- انقطاع cursor/consumer lag.
- إعادة إرسال delta.
- delta خارج الترتيب.
- base cursor mismatch.
- parent deleted مع child retained.
- فشل منتصف التطبيق مع إثبات atomic rollback.
- full snapshot + delta replay يساوي full current snapshot.

### 12.4 Integration / End-to-End

- تشغيل عالم، تغيير حالة gameplay، حفظ، إغلاق كامل، إعادة تشغيل، تحميل، ومقارنة الحالة.
- اختبار حفظ ثم تحديث إصدار المحرك ثم تحميل save القديم.
- اختبار assets مفقودة أو IDs أعيدت تسميتها.
- اختبار multi-world دون تداخل IDs أو resources.
- اختبار SceneManager وWorldStreaming وAsyncSceneLoading وSceneRecovery وSceneReferenceManagement مع العقد العامة.
- اختبار renderer/physics/audio rebuild بعد التحميل دون حفظ موارد GPU/physics runtime.
- اختبار autosave أثناء لعب طويل ووجود manual save مستقل.
- اختبار restore من backup بعد تلف أحدث save.

### 12.5 اختبارات خصائص وFuzzing

- Property-based generation لعوالم عشوائية وround-trip invariants.
- Fuzz archive headers/lengths/records/component payloads/migrations.
- Golden files لكل schema version مدعوم.
- Differential test بين text/debug serializer وbinary runtime archive إذا استمر الاثنان.
- Memory/time regression tests على أحجام world محددة.

---

## 13. التكامل مع بقية GPlatform

هذه الوحدة في Level 3، ولذلك يجب احترام اتجاه الاعتماد: Level 3 يعتمد على Level 3 أو المستويات الأدنى فقط، ولا يعتمد على Editor أو الأنظمة الأعلى.

### المستهلكون والمجاورون الذين يجب مراجعة عقودهم

- **ECSWorld / World / WorldHierarchy:** stable IDs، component enumeration، world replacement، hierarchy validation، event bus.
- **SceneManager:** يطلب save/load ويملك orchestration للمشهد، لكنه لا يكرر serialization logic.
- **AsyncSceneLoading:** يستعمل candidate scene ثم commit على نقطة آمنة.
- **AsyncSceneSavePipeline:** يجب أن يأخذ immutable snapshot قبل نقل encode/write إلى worker.
- **WorldStreaming:** يجب أن يحفظ state للخلايا/الكيانات التي تم unload لها، وأن ينسق dirty state مع full snapshots.
- **DifferentialSceneSnapshots:** يجب توحيد معنى delta/cursor مع IncrementalWorldSerializer وعدم وجود مصدرين متضاربين للتغييرات.
- **SceneRecovery:** يستعيد آخر snapshot/backup سليم من خلال public persistence contract.
- **SceneReferenceManagement / AssetReferenceResolution:** يحلان GUIDs والاعتماديات بعد parsing وقبل commit.
- **Level 10 Editor systems:** يمكنها استهلاك APIs لحفظ مشاريع/مشاهد، لكن لا تجعل WorldPersistence يعتمد على واجهات المحرر.
- **Level 11 automation:** يرسل أوامر عبر public APIs فقط ولا يصل إلى تفاصيل التخزين الداخلية.

يجب إجراء impact analysis قبل تغيير أي public API لأن عدة أنظمة أعلى قد تعتمد عليه.

---

## 14. ملفات إضافية موصى بها داخل الوحدة

لا تنشئ كل الملفات دفعة واحدة. أضف الملف عندما توجد مسؤولية فعلية واختبار وتكامل له.

```text
WorldPersistence/
├── README.md
├── CMakeLists.txt                         # إذا تقرر أن الوحدة تملك target مستقلاً
├── include/GPlatform/Scene/
│   ├── WorldPersistenceSystem.hpp          # الواجهة الحالية أو facade بعد التوحيد
│   ├── WorldSerializer.hpp                 # archive codec layer
│   ├── IncrementalWorldSerializer.hpp
│   ├── SceneSerializer.hpp                 # يبقى debug/interchange إن تقرر ذلك
│   ├── SceneIntegrity.hpp
│   ├── SceneSchemaMigration.hpp
│   ├── PersistenceSchemaRegistry.hpp       # مقترح: registry موحدة
│   ├── WorldArchiveManifest.hpp             # مقترح
│   ├── WorldSnapshot.hpp                    # مقترح
│   ├── WorldSnapshotValidator.hpp           # مقترح
│   ├── WorldReferenceResolver.hpp            # مقترح
│   ├── WorldSaveSlotCatalog.hpp              # مقترح
│   ├── WorldPersistenceDiagnostics.hpp       # مقترح
│   └── WorldPersistenceConfig.hpp             # مقترح
├── src/Scene/
│   ├── SceneSerializer.cpp
│   ├── WorldPersistenceCoordinator.cpp       # مقترح بعد اعتماد facade
│   ├── WorldArchiveWriter.cpp                # مقترح
│   ├── WorldArchiveReader.cpp                # مقترح
│   ├── WorldSnapshotValidator.cpp             # مقترح
│   ├── WorldReferenceResolver.cpp              # مقترح
│   ├── WorldSaveSlotCatalog.cpp                # مقترح
│   └── WorldPersistenceDiagnostics.cpp         # مقترح
├── tests/
│   ├── WorldPersistenceSystemTests.cpp
│   ├── SceneSchemaMigrationTests.cpp
│   ├── WorldPersistenceCodecTests.cpp          # مقترح
│   ├── WorldPersistenceTransactionTests.cpp    # مقترح
│   ├── WorldPersistenceCrashRecoveryTests.cpp  # مقترح
│   ├── WorldPersistenceFuzzTests.cpp            # مقترح
│   ├── WorldPersistenceCompatibilityTests.cpp  # مقترح
│   ├── WorldPersistencePerformanceTests.cpp    # مقترح
│   └── fixtures/                                # golden archives لكل إصدار
└── docs/
    ├── WORLD_PERSISTENCE.md
    ├── WORLD_PERSISTENCE_ARCHITECTURE.md       # هذه الوثيقة
    ├── ARCHIVE_FORMAT.md                       # مقترح: مواصفة bytes نهائية
    ├── COMPONENT_CODEC_GUIDE.md                # مقترح
    ├── SCHEMA_MIGRATION_POLICY.md               # مقترح
    ├── FAILURE_RECOVERY_MATRIX.md               # مقترح
    └── PERFORMANCE_BENCHMARKS.md                # مقترح
```

---

## 15. خارطة التنفيذ المرحلية

### المرحلة 0 — تثبيت الحقيقة والعقود

- توثيق المسارين الحاليين (Scene text وWorld binary) بدقة.
- تحديد المسار الرسمي الذي تستخدمه WorldPersistenceSystem.
- توحيد component support registry.
- حصر كل المكونات والموارد التي يجب أن تحفظها اللعبة فعلياً.
- تحديد platform support وthreading contract.
- مراجعة اعتماديات الأنظمة المجاورة وعدم نقل مسؤولياتها إلى هذه الوحدة.

**بوابة الخروج:** لا توجد ازدواجية أو غموض حول format المستخدم أو قائمة البيانات المحفوظة.

### المرحلة 1 — صحة البيانات والمعاملات

- تقوية validation لكل حقول archive.
- إصلاح ApplyDelta ليكون transactional بالكامل.
- ضمان snapshot consistency.
- وضع manifest/version contracts.
- استكمال migrations واختبارات كل نسخة.
- إضافة structured error codes.

**بوابة الخروج:** كل فشل اصطناعي يثبت عدم تغيير العالم الحي أو آخر save صالح.

### المرحلة 2 — مراجع الأصول والموارد

- دعم resource codecs وworld resources.
- Asset GUID resolver وredirects.
- missing asset policies.
- stable IDs وallocator semantics.
- اختبار تحميل العالم مع موارد مفقودة أو محدثة.

**بوابة الخروج:** يمكن استعادة العالم ومراجعة جميع اعتمادياته دون raw runtime pointers.

### المرحلة 3 — التخزين والإنتاجية

- atomic file-store abstraction.
- backups، slots، catalog، quarantine.
- compression بعد benchmark.
- async save من immutable snapshots.
- load progress/cancellation قبل commit.
- autosave/checkpoints.

**بوابة الخروج:** حفظ خلفي موثوق مع استعادة آخر نسخة سليمة بعد fault injection.

### المرحلة 4 — العالم الكبير والتزايدي

- dirty tracking فعلي.
- delta journal وإدارة cursors.
- checkpoint/compaction.
- chunk/section streaming.
- قياس memory, IO, CPU.
- تكامل WorldStreaming وDifferentialSceneSnapshots.

**بوابة الخروج:** delta replay يعيد نفس النتيجة التي يعطيها full snapshot، مع ميزانيات أداء موثقة.

### المرحلة 5 — التوافق والأمان

- golden fixtures.
- fuzzing وsanitizers.
- migration compatibility matrix.
- integrity/signature policy حسب threat model.
- portability implementations عند اعتماد منصات إضافية.
- crash/recovery qualification.

**بوابة الخروج:** ملفات قديمة وتالفة ومستقبلية ومعدلة تتعامل معها المنظومة بسلوك محدد وآمن.

### المرحلة 6 — أدوات المطور والاعتماد النهائي

- Save inspector وmanifest viewer.
- migration preview/report.
- world snapshot diff.
- repair/restore workflow.
- performance dashboards.
- release checklist وcompatibility policy.

**بوابة الخروج:** يستطيع المطور تشخيص save، معرفة سبب فشل load، ومقارنة نسختين دون تعديل يدوي للملف.

---

## 16. معايير القبول النهائية (Definition of Done)

لا يعلن عن اكتمال World Persistence حتى تتحقق جميع الشروط التالية:

- [ ] مسار serialization رسمي واحد أو عقد واضح بين runtime archive وdebug/interchange format.
- [ ] كل مكون/مورد مطلوب له stable codec وschema version واختبارات.
- [ ] لا تحفظ runtime handles أو pointers أو GPU resources.
- [ ] snapshot consistent ومحدد زمنياً.
- [ ] save commit ذري مع backup واستعادة موثقة.
- [ ] load مرحلي وatomic؛ الفشل لا يغير live World.
- [ ] delta application transactional؛ الفشل لا يغير World ولا cursor.
- [ ] manifest يصف إصدار المحرك والملف والمخططات والاعتماديات.
- [ ] migrations متسلسلة ومختبرة بملفات golden.
- [ ] unknown required data لا يسقط بصمت.
- [ ] asset references تحل أو تظهر كتقرير واضح.
- [ ] autosave وmanual slots لا يتلف أحدهما الآخر.
- [ ] async jobs تعمل على immutable snapshots فقط.
- [ ] crash/fault injection وfuzz tests ناجحة على toolchain المعتمد.
- [ ] performance وmemory budgets مقاسة وموثقة.
- [ ] تكامل SceneManager/Streaming/Recovery/Asset Resolution مثبت.
- [ ] لا توجد نسخة تنفيذ ثانية خارج المجلد المالك.
- [ ] لا يعلن عن اختبار أو منصة أو أداء لم يتم تشغيله والتحقق منه فعلياً.

---

## 17. قرارات يجب عدم اتخاذها دون قياس أو عقد

- لا تستبدل format الحالي بـ Binary لمجرد أن Binary أسرع نظرياً؛ قس الأداء وحاجة debugging أولاً.
- لا تستخدم Event Sourcing لكل العالم إلا إذا كان replay/history/rollback مطلباً حقيقياً.
- لا تضع SQLite أو Cloud provider داخل Core Persistence قبل إثبات الحاجة وتحديد حدود المسؤولية.
- لا تحفظ كل Editor state داخل game save.
- لا تضف encryption دون إدارة مفاتيح سليمة.
- لا ترفع limits بلا دراسة memory exhaustion.
- لا تجعل serializer يعرف تفاصيل Renderer أو Physics أو Editor؛ هذه الأنظمة تقدم بياناتها عبر codecs/contracts.
- لا تخلط Scene asset authoring format مع Runtime SaveGame format إذا اختلفت متطلبات العمر والتوافق.
- لا تجعل schema migration تنفذ side effects أو تعتمد على تحميل الأصول الفعلي أثناء parsing.

---

## 18. قائمة المراجعة عند إضافة Component جديد

1. هل هذا component authoritative أم derived/transient؟
2. ما الحقول التي يجب حفظها تحديداً؟
3. هل يحتوي pointers/handles أو بيانات خاصة بالمنصة؟
4. ما stable schema ID؟
5. ما schema version الابتدائي؟
6. كيف يتم validate لكل حقل؟
7. كيف يتم encode/decode دون ABI dependence؟
8. هل توجد references إلى entities/assets/resources؟
9. ما سياسة missing reference؟
10. هل توجد migration من الإصدارات السابقة؟
11. هل أضيفت round-trip وcorrupt-input وmigration tests؟
12. هل اختبر التوافق مع ملفات save القديمة؟
13. هل تم توثيق تأثيره على الأداء وحجم الملف؟

---

## 19. مراجع هندسية مساندة

هذه المراجع للاستئناس بالمبادئ العامة، وليست وصفاً لكود GPlatform:

- [Save systems — versioning, atomic writes, backups and autosave](https://github.com/greg-althoff/gamedev-agents/blob/main/skills/disciplines/save-systems/SKILL.md)
- [SIECS — Scenes and Serialization](https://docs.siecs.dev/scenes/)
- [Unreal Engine — Persisting World State with Actors, Instanced Actors and Mass](https://dev.epicgames.com/community/learning/tutorials/1mj4/unreal-engine-persisting-world-state-with-actors-instanced-actors-and-mass)

المبادئ التي يجب الاستفادة منها: حفظ البيانات authoritative لا كائنات runtime، فصل التحقق عن التفعيل، versioned schemas، atomic commit، إعادة بناء الموارد المشتقة، وإدارة حالة العوالم الكبيرة.

---

## 20. خلاصة القرار الهندسي

**التوصية:** احتفظ بـ WorldPersistence كمالك وحيد للحفظ الدائم في Level 3، وطورّه حول immutable snapshots + schema registry + versioned archive + staged transactional load + atomic storage + reference resolution.

أولوية العمل ليست إضافة عشرات الملفات أو الميزات دفعة واحدة. الأولوية هي إزالة الغموض بين SceneSerializer وWorldSerializer، ثم جعل كل عملية Save/Load/Delta ذرية ومختبرة، ثم إكمال الموارد والمراجع والنسخ الاحتياطي والحفظ الخلفي، وبعد ذلك التوسع للعوالم الكبيرة والسحابة والأدوات.

بهذا الترتيب يصبح النظام أساساً موثوقاً لبقية GPlatform، ويمكن للأنظمة الأعلى استهلاكه دون تكرار منطق الحفظ أو الاعتماد على تفاصيله الداخلية.
