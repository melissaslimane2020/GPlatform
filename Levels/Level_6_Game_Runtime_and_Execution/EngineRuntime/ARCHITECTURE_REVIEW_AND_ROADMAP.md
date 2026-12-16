# System 51 — Engine Runtime
## المراجعة المعمارية الرسمية، تحليل الفجوات، وخطة الوصول إلى مستوى إنتاج احترافي

- **المستودع:** `melissaslimane2020/GPlatform`
- **المسار المرجعي:** `Levels/Level_6_Game_Runtime_and_Execution/EngineRuntime/`
- **الفرع المستهدف:** `main`
- **نوع الوثيقة:** Architecture Review & Production Roadmap
- **تاريخ المراجعة:** 2026-12-16
- **الحالة:** مراجعة وثائق ومصادر محددة؛ ليست شهادة اكتمال أو اختبار قبول.

---

## 1. الملخص التنفيذي

يمثل **Engine Runtime** طبقة تشغيل المحرك المسؤولة عن إنشاء الخدمات والأنظمة، ترتيب اعتمادياتها، إدارة دورة حياتها، تشغيل الأعمال، مراقبة الحالة، التعامل مع الأعطال، وإيقاف الموارد بأمان. وهو الأساس الذي يسمح بتحويل المكتبات المنفصلة إلى بيئة تشغيل موحدة وقابلة للصيانة والتوسع.

تُظهر الملفات التي تمت مراجعتها وجود استثمار هندسي مهم في مكتبة C++20 مستقلة، وفي طبقة Runtime خاصة بتطبيق GPlatform، وفي عدد كبير من خدمات الذاكرة والمهام والأحداث والإضافات والتشخيص والتعافي.

لكن يجب الفصل بين أربعة أحكام مختلفة:

1. **وجود التنفيذ:** توجد ملفات ومكونات تنفذ الوظيفة.
2. **صحة التنفيذ:** السلوك يطابق العقد المطلوب في الظروف العادية والاستثنائية.
3. **التكامل:** النظام موصول فعلياً بمستهلكيه وبمسار تشغيل التطبيق.
4. **الجاهزية الإنتاجية:** تم التحقق على المنصات المستهدفة، وقياس الأداء، واختبار الأعطال والأمان والتعافي.

وجود المصدر أو اختبارات مكتوبة لا يثبت وحده المستويات الثلاثة الأخيرة.

### الحكم المعماري

الأساس الحالي واعد ومتعدد المكونات، لكنه يحتاج إلى توحيد عقود التشغيل، إثبات التكامل بين الطبقات، واستكمال حوكمة الاعتماديات والأمان والتشغيل متعدد المنصات قبل وصفه بأنه Runtime إنتاجي مكتمل.

الهدف المقترح ليس إضافة أكبر عدد من الملفات، بل بناء Runtime واحد واضح الملكية، يمكن تشغيله واختباره وتشخيصه واستعادته وترقيته دون سلوك خفي أو اعتماديات دائرية.

---

## 2. ما هو النظام وما الذي يجب أن يملكه؟

### 2.1 التعريف

Engine Runtime هو المضيف التنفيذي للخدمات والأنظمة. يحدد:

- كيف يبدأ المحرك.
- ما الخدمات المطلوبة قبل تشغيله.
- كيف يتم ترتيب تهيئة الأنظمة.
- كيف تُدار دورة التحديث والوقت.
- كيف تُنفذ الأعمال المتوازية.
- كيف تنتقل الأحداث بين الأنظمة.
- كيف تُدار الموارد والإضافات.
- كيف تُعزل الأخطاء وتُستعاد الحالة.
- كيف يتم الإيقاف وتحرير الموارد.
- كيف نعرف ما حدث أثناء التشغيل ولماذا.

### 2.2 ما لا ينبغي أن يملكه

يجب ألا يتحول Engine Runtime إلى مالك لكل نظام في GPlatform.

- **Level 1 — Foundation:** يملك الخدمات العامة مثل الذاكرة والمهام والأحداث والتسجيل والإعدادات والاعتماديات العامة. يستهلكها Runtime من خلال عقودها.
- **Level 2 — Project and Asset Content Management:** يملك محتوى المشروع وفهرسة الأصول والاستيراد والمراجع والتخزين. يطلب Runtime الأصول الجاهزة للتشغيل عبر واجهات معلنة.
- **Level 3 — 3D World and Scenes:** يملك بنية العالم والمشاهد والكيانات والتحويلات. لا يعيد Runtime تعريف ملكية العالم.
- **Level 4 — Content Creation and Editing:** يملك أدوات التأليف والتحرير. لا ينبغي أن تدخل حالة أدوات التحرير في حالة اللعب الحية دون مسار انتقال صريح.
- **Level 5 — Rendering Systems and 3D Engine:** يملك الرسم وموارد GPU وعمليات العرض والتقديم. Runtime ينسق دورة الحياة ويقدم حالة التشغيل، ولا ينشئ مسار رسم منافساً.
- **Level 6 — Game Runtime and Execution:** يملك تنفيذ اللعبة وقواعدها وسياق الجلسة والمحاكاة وتوجيه مدخلات اللعب. يستخدم Engine Runtime ولا يعيد بناء دورة حياة المحرك العامة.

**قاعدة:** Engine Runtime يملك دورة حياة المحرك والخدمات المضيفة؛ Game Runtime يملك دورة حياة جلسة اللعب وقواعد المحاكاة. يجب أن يكون الحد بينهما عقداً صريحاً.

---

## 3. ما يحتويه النظام حالياً وفق الملفات التي تمت مراجعتها

> هذا القسم يلخص ما تصفه الوثائق ومصادر البناء الحالية. لا يعني أن كل عنصر تم تشغيله أو اختباره في هذه المراجعة.

### 3.1 طبقة CoreEngineRuntime

المسار:
`CoreEngineRuntime/`

ملف CMake الذي تمت مراجعته يعرّف مكتبة ثابتة باسم `GPlatformCoreEngineRuntime` والاسم المستعار `GPlatform::CoreEngineRuntime`.

المصادر المدرجة في هدف البناء:

- `Core/Engine.cpp`
- `Snapshots/EngineSnapshot.cpp`
- `Observability/RuntimeObservability.cpp`

وتُعلن المكتبة استخدام C++20، وترتبط بـ `EngineMemory::EngineMemory` وThreads، وتوفر واجهات عامة من `Public/`.

كما يعرّف الملف هدف واجهة توافقياً باسم `GPlatformLevel1CoreEngineRuntime`، ويسجل اختبارات مخصصة عندما تكون اختبارات Engine مفعلة والهدف `Engine::Engine` متاحاً.

تصف الوثائق هذه الطبقة بأنها مالك دورة حياة Engine Runtime الخاصة بتطبيق GPlatform، بما في ذلك التنسيق واللقطات والمراقبة والتكامل.

### 3.2 طبقة StandaloneEngine

المسار:
`StandaloneEngine/`

هي مكتبة Runtime مستقلة بلغة C++20، وتوثق واجهة استهلاك عبر:

```cmake
find_package(Engine CONFIG REQUIRED)
target_link_libraries(MyApp PRIVATE Engine::Engine)
```

وتوثق أهدافاً للبناء والاختبارات والأمثلة والتثبيت. يجب عدم الخلط بين استقلال المكتبة وبين إثبات تكاملها مع تطبيق GPlatform.

### 3.3 الخدمات الموثقة في StandaloneEngine

#### أ. الذاكرة وإدارة الموارد

تصف وثيقة الحالة وجود:

- Aligned Heap Allocator.
- Fixed-size Pool Allocator مع فحوصات double-free والمؤشرات الأجنبية.
- Linear Arena.
- Thread-safe Tracking Allocator.
- Hard-budget allocator وحجوزات متزامنة وحساب peak/live.
- PMR adapter.
- Guarded Allocator مع canaries وquarantine وفحوصات تحرير الذاكرة.
- EngineResourceGovernor بحصص عامة وحصص حسب الفئة.
- MemoryManager يحقن في الأنظمة قبل التهيئة.

**حدود موثقة:** قياس الحصص يعتمد على أحجام الطلبات ولا يمثل حداً كاملاً لذاكرة العملية أو GPU أو مخصصات المكتبات الخارجية. بعض أنواع المحاذاة وإعادة الضبط لها قيود واضحة، ولا تحل أدوات الحراسة محل sanitizers.

#### ب. المهام والخيوط

الموثق يشمل:

- DAG validation ومنع الاعتماديات المجهولة والدورات.
- أولوية المهام وإعادة المحاولة والنتائج المنظمة.
- ThreadPool مع طوابير محلية ومشاركة/سرقة العمل.
- Priority aging لتقليل التجويع.
- Cooperative cancellation.
- Nested waits مع `wait_and_help`.
- Deadlines وقياس queue wait وexecution time.
- EDF dispatcher بوصفه soft real-time.
- إحصاءات تشغيلية وقياسات CSV/JSON.

**حدود موثقة:** المهام العاملة لا تُقتل قسرياً عند انتهاء الموعد؛ الإلغاء تعاوني. لا توجد ضمانات hard real-time أو إثبات WCET أو جدولة OS حتمية. بعض الطوابير تعتمد mutex وليست lock-free.

#### ج. الأحداث

الموثق يشمل:

- EventBus متزامن.
- AdvancedEventBus مع تسليم غير متزامن.
- طوابير محدودة وسياسات Reject وTimed Block وDropOldest.
- مستويات أولوية.
- إعادة المحاولة وسجل dead-letter محدود.
- DistributedEventNode عبر TCP مع framing وإقرار وإعادة محاولة وإزالة تكرار محدودة.

**حدود موثقة:** التسليم غير المتزامن داخل العملية ليس دائماً durable. إعادة المحاولة قد تعيد الأثر الجانبي إذا فشل callback بعد تنفيذه جزئياً. النقل الموزع موصوف بأنه at-least-once ضمن نافذة deduplication، وليس exactly-once. CRC ليس مصادقة، ولا توجد في الوصف الحالي حماية TLS أو هوية موثوقة للنظراء.

#### د. الإضافات

الموثق يشمل سجل إضافات وتحميل مكتبات ديناميكية على Windows وPOSIX، وعقود factory/destroy واعتماديات وفحوص ثقة وتجزئة في أجزاء من توثيق الحالة.

**حدود يجب الحفاظ عليها:** الإضافات native code داخل عملية المضيف ليست sandbox. يجب عدم وصفها بأنها آمنة ضد الإضافات الخبيثة لمجرد وجود allowlist أو SHA-256. كما يجب التحقق من حدود ABI وإصداراته وعمر الكائنات قبل unload.

#### هـ. الإعدادات والتسلسل

الموثق يشمل:

- Typed configuration.
- طبقات إعدادات ذات أولوية.
- حفظ طبقة المستخدم عبر IFileSystem.
- مراقبة تغييرات الملفات بالاستطلاع.
- Binary serialization bounded.
- Schema registration وversion migrations.
- Archive envelope مع signature/size checks.

**حدود موثقة:** مراقبة timestamp لا تضمن اكتشاف كل تغيير. التحويلات الخاصة بالترحيل يكتبها المستهلك، ولا توجد انعكاسية تلقائية كاملة للحقول.

#### و. التشخيص والمراقبة

الموثق يشمل:

- Scoped CPU timing.
- Counters وgauges آمنة للخيوط.
- Chrome Trace Event JSON export.
- Logger sink قابل للاستبدال.
- تقرير عند std::terminate.
- أدوات benchmarks ومحلل نتائج.

**حدود موثقة:** CrashReporter الموصوف ليس جامع minidump شاملاً ولا signal/SEH handler مضموناً، كما أن وجود benchmark harness لا يعني وجود نتائج أداء فعلية.

#### ز. البناء والاختبارات

توثق StandaloneEngine أهداف CMake للتثبيت والتصدير، وأمثلة واختبارات وحدة وتكامل وتزامن وضغط وتعافٍ وأمان، بالإضافة إلى مسارات ASan/UBSan/TSan وfuzzing وbenchmarks.

وثيقة الحالة تنص صراحةً على أن الاختبارات مكتوبة، لكن لا يجوز اعتبارها ناجحة قبل تشغيلها. كما لا تدعي تشغيل بناء Windows أو macOS أو sanitizers في المراجعة الموثقة.

### 3.4 Runtime الخاص بتطبيق GPlatform

توضح وثيقة CoreEngineRuntime وجود فصل بين مكتبة Engine المستقلة وبين طبقة Runtime الخاصة بالتطبيق، وتذكر تاريخياً/معمارياً المسارات:

- `Engine/include/Engine/Runtime/Engine.hpp`
- `Engine/src/Runtime/`
- `src/Core/EngineRuntime.cpp`
- `include/GPlatform/Runtime/`

كما تؤكد ضرورة توثيق جسر التكامل بين الطبقتين وعدم افتراض أن وجود واحدة يعني استخدام الأخرى.

**مطلوب حسمه:** يجب تحديد ما إذا كانت هذه المسارات التاريخية ما زالت هي المسارات النشطة بعد نقل النظام إلى موقعه المرجعي الحالي، وتحديث أي توثيق قديم لا يعكس شجرة الملفات الحالية.

---

## 4. أهم الفجوات والمخاطر التي يجب إغلاقها

هذه قائمة تدقيق معمارية. بعض البنود فجوات يجب إثبات إغلاقها، وليست ادعاءً بأن التنفيذ غائب قطعاً.

### P0 — حواجز تمنع إعلان الجاهزية

1. **مصدر واحد لدورة الحياة:** إثبات أن التطبيق يستخدم مالكاً واحداً لبدء وإيقاف المحرك، مع عدم وجود Engine lifecycle موازٍ في Game Runtime أو Host.
2. **جسر تكامل موثق:** رسم مسار الاستدعاء من GPlatform host إلى CoreEngineRuntime ثم StandaloneEngine والخدمات التابعة.
3. **Service dependency graph:** ترتيب حتمي، كشف الدورات، كشف الخدمات المفقودة، ورسائل توضح سبب فشل التهيئة.
4. **Transactional startup:** إذا فشل subsystem رقم N، يجب إيقاف ما بدأ قبله بترتيب عكسي، وإعادة الموارد إلى حالة سليمة.
5. **Shutdown protocol:** منع قبول أعمال جديدة، إلغاء الأعمال التعاونية، تصريف ما يجب تصريفه، إيقاف workers، تحرير الإضافات والموارد بالترتيب الصحيح.
6. **Thread ownership:** تحديد مالك كل خدمة وكل مورد، وتوثيق قواعد الوصول بين الخيوط.
7. **Host integration:** إثبات التشغيل على Windows x64 الفعلي، وعدم اعتبار دعم POSIX في المكتبة المستقلة إثباتاً لدعم GPlatform الكامل على Linux/macOS/Android.
8. **اختبارات فعلية:** تسجيل نتائج configure/build/CTest/sanitizers لكل منصة مستهدفة؛ لا تُستنتج من وجود ملفات الاختبار.
9. **ABI وعقود الإضافات:** إصدار ABI، توافق compiler/runtime، التحقق من واجهة المصنع، ومنع unload مع وجود callbacks أو كائنات أو خيوط حية.
10. **Security boundary:** توثيق أن native plugins موثوقة فقط، وتأمين النقل الموزع قبل استخدامه عبر شبكات غير موثوقة.

### P1 — جودة إنتاجية عالية

1. إدارة موحدة للوقت: monotonic clock، fixed-step accumulator، delta clamp، time scale، pause، frame pacing.
2. فصل واضح بين lifecycle tick وgame simulation tick وrender frame.
3. مراقبة زمن الإطار ووقت التحديث والانتظار والمهام المتأخرة.
4. Backpressure وسياسات admission موحدة لكل الطوابير.
5. سياسة shutdown موحدة للمهام والأحداث والاتصالات.
6. إدارة memory pressure وOOM behavior وسياسة فشل تخصيص واضحة.
7. Resource ownership/RAII موحدة، ومنع use-after-free عند إيقاف الخدمات.
8. Configuration validation قبل startup مع تقارير أخطاء قابلة للتصحيح.
9. Versioning وسياسة deprecation للعقود العامة.
10. Telemetry قابلة للتصدير دون فرض اعتماد خارجي على التطبيق.

### P2 — قدرات متقدمة

1. Runtime health dashboard وstructured diagnostics.
2. Flight recorder محدود الذاكرة للأحداث المهمة قبل الأعطال.
3. Crash dump/minidump adapters بحسب المنصة.
4. Hot reload آمن للخدمات التي تسمح بذلك فقط، مع عدم افتراض إمكانية إعادة تحميل كل subsystem.
5. Replay deterministic للأحداث والمدخلات حيث تكون الدلالات حتمية.
6. Remote diagnostics مع مصادقة وصلاحيات.
7. Resource quotas حسب subsystem وقياس الضغط.
8. Benchmark baselines موثقة على أجهزة فعلية.
9. Fault injection harness لحقن فشل التهيئة والتخصيص والاتصال.
10. أدوات تحليل dependency graph وruntime lifecycle trace.

---

## 5. التخطيط البرمجي المقترح

لا يُنصح بإعادة كتابة النظام من الصفر. الأفضل هو تطويره تدريجياً مع الحفاظ على التنفيذ الحالي، ثم توحيد العقود والملكية.

### 5.1 الهيكل المستهدف

الهيكل التالي **اقتراح معماري مستهدف** وليس ادعاءً بأن جميع هذه المجلدات موجودة:

```text
EngineRuntime/
├── README.md
├── ARCHITECTURE_REVIEW_AND_ROADMAP.md
├── CoreEngineRuntime/
│   ├── Public/
│   │   └── Engine/Runtime/
│   │       ├── IEngineHost.hpp
│   │       ├── IRuntimeSubsystem.hpp
│   │       ├── IRuntimeService.hpp
│   │       ├── RuntimeContext.hpp
│   │       ├── RuntimeState.hpp
│   │       ├── RuntimeResult.hpp
│   │       └── RuntimeContractsVersion.hpp
│   ├── Core/
│   │   ├── Engine.cpp
│   │   ├── LifecycleCoordinator.cpp
│   │   ├── StartupTransaction.cpp
│   │   └── ShutdownCoordinator.cpp
│   ├── DependencyGraph/
│   ├── Scheduling/
│   ├── Time/
│   ├── Threading/
│   ├── ServiceRegistry/
│   ├── Snapshots/
│   ├── Observability/
│   ├── FailureHandling/
│   ├── Platform/
│   │   ├── Windows/
│   │   ├── Linux/
│   │   ├── macOS/
│   │   └── Android/
│   ├── Tests/
│   │   ├── Unit/
│   │   ├── Integration/
│   │   ├── Concurrency/
│   │   ├── Stress/
│   │   ├── FaultInjection/
│   │   └── Platform/
│   └── docs/
└── StandaloneEngine/
    ├── include/
    ├── src/
    ├── tests/
    ├── examples/
    ├── tools/
    └── docs/
```

لا تنشئ هذه الملفات دفعة واحدة لمجرد مطابقة المخطط. أضف فقط الملفات التي تملك عقداً وتنفيذاً واختبارات حقيقية. حافظ على المجلدات الحالية حيث تكون صالحة، ولا تنقل أو تنسخ التنفيذ دون خطة ملكية واضحة.

### 5.2 عقود عامة مقترحة

ينبغي أن تكون الواجهات صغيرة وصريحة، وأن تستخدم أنواع النتائج والأخطاء المعتمدة في المشروع. المثال التالي توضيحي فقط، وليس API معتمداً أو كوداً مطلوباً نسخه كما هو:

```cpp
enum class RuntimeState {
    Uninitialized,
    Initializing,
    Ready,
    Running,
    Pausing,
    Paused,
    Stopping,
    Stopped,
    Failed
};

struct SubsystemDescriptor {
    std::string_view id;
    std::span<const std::string_view> dependencies;
    std::uint32_t contract_version;
};

class IRuntimeSubsystem {
public:
    virtual ~IRuntimeSubsystem() = default;

    virtual SubsystemDescriptor descriptor() const noexcept = 0;
    virtual RuntimeResult initialize(RuntimeContext&) = 0;
    virtual RuntimeResult start(RuntimeContext&) = 0;
    virtual RuntimeResult update(const RuntimeTick&, RuntimeContext&) = 0;
    virtual RuntimeResult stop(RuntimeContext&) noexcept = 0;
    virtual void shutdown(RuntimeContext&) noexcept = 0;
};
```

المهم ليس أسماء الدوال، بل ثبات المعاني:

- `initialize`: ربط الخدمات والتحقق من الاعتماديات وحجز الموارد.
- `start`: بدء استقبال العمل بعد نجاح تهيئة كل الاعتماديات.
- `update`: تنفيذ العمل المسموح به ضمن عقد الزمن والخيط.
- `stop`: إيقاف قبول العمل وتصريف أو إلغاء ما هو مسموح.
- `shutdown`: تحرير الموارد بعد توقف المستخدمين عنها.

يجب تحديد ما إذا كان `stop` قابلاً للفشل، وكيف تُجمع أخطاؤه دون إسقاط بقية عملية الإيقاف.

### 5.3 مخطط دورة الحياة

```text
Uninitialized
   |
   v
Initializing ---- failure ----> Rollback
   |                                |
   v                                v
Ready                            Failed
   |
   v
Running <---- resume ---- Paused
   |                         ^
   v                         |
Pausing ---------------------+
   |
   v
Stopping
   |
   v
Stopped
```

قواعد أساسية:

- لا يسمح بتحديث subsystem قبل نجاح start.
- لا يسمح ببدء subsystem قبل اعتمادياته.
- التهيئة بترتيب dependency graph، والإيقاف بترتيب عكسي.
- كل انتقال له نتيجة قابلة للفحص.
- لا يسمح باستدعاء shutdown مرتين بطريقة تؤدي إلى تحرير مزدوج.
- يجب أن يكون الإيقاف آمناً حتى بعد فشل جزئي في التهيئة.

---

## 6. نموذج الوقت والجدولة

هذه من أهم إضافات الجودة التي يجب حسمها في Runtime حتى لا تتوزع قواعد الوقت بين المحاكاة والرسم والأنظمة.

### 6.1 أنواع الوقت

- **Monotonic real time:** لقياس الفترات والمهل.
- **Simulation time:** الوقت الذي تتقدم به المحاكاة.
- **Fixed tick:** خطوة ثابتة للفيزياء والمنطق الذي يتطلب استقراراً زمنياً.
- **Presentation frame:** معدل عرض مستقل عن معدل المحاكاة.
- **Scaled game time:** وقت اللعبة بعد time scale.
- **Paused time:** لا تتقدم فيه المحاكاة وفق السياسة المعلنة، مع استمرار الخدمات المسموح بها.

### 6.2 قواعد التنفيذ

- لا تستخدم wall clock لحساب delta time.
- استخدم accumulator لخطوات المحاكاة الثابتة.
- حدد سقفاً لعدد fixed steps في الإطار لمنع spiral of death.
- عرّف بوضوح ما يحدث عند lag spike أو فقدان التركيز.
- لا تخلط بين إيقاف اللعبة وإيقاف خدمات الصوت أو الشبكة أو التسجيل أو أدوات التشخيص.
- يجب أن تكون سياسات pause وsingle-step وtime-scale قابلة للاختبار.

### 6.3 توزيع المراحل

1. Poll platform events.
2. Process runtime commands.
3. Advance fixed simulation ticks.
4. Publish/dispatch permitted events.
5. Produce immutable render-facing snapshots.
6. Allow rendering/presentation consumer to process its frame.
7. Record diagnostics and frame timing.

هذا ترتيب مرجعي؛ يجب تكييفه مع عقود Level 3 وLevel 5 دون فرض تبعية عكسية.

---

## 7. الاعتماديات والخدمات

### 7.1 Dependency graph

لكل subsystem يجب أن يعلن:

- معرفاً ثابتاً وفريداً.
- إصدار العقد.
- الاعتماديات الإلزامية والاختيارية.
- شروط التهيئة.
- ترتيب بدء/إيقاف واضحاً.
- الموارد التي يملكها.
- الخيوط التي يعمل عليها.
- سياسة الفشل وإعادة المحاولة.
- الخدمات التي يتيحها للمستهلكين.

يجب كشف الدورات قبل بدء أي subsystem. لا تعتمد على ترتيب تسجيل الملفات أو ترتيب البناء لتحديد ترتيب التشغيل.

### 7.2 Service Registry

- يمنع الوصول إلى خدمة قبل Ready.
- يحدد مالك الخدمة وعمرها.
- يمنع الاحتفاظ بمراجع بعد shutdown.
- يدعم واجهات typed بدلاً من مفاتيح نصية غير محكومة متى أمكن.
- يتيح optional capabilities دون افتراض وجودها.
- لا يتحول إلى global service locator يخفي الاعتماديات.

### 7.3 التكامل مع Foundation

يستهلك Runtime خدمات Level 1 عبر واجهات رسمية، ولا يعيد بناء Job System أو Event Bus أو Memory Manager أو Logger داخل Level 6.

ينبغي وجود اختبار يثبت أن كل خدمة معلنة في RuntimeContext هي الخدمة الفعلية نفسها المستخدمة في التطبيق، وليس نسخة احتياطية أو mock غير موصول.

---

## 8. الأمان والموثوقية

### 8.1 الإضافات

قبل اعتبار plugin loading جاهزاً للإنتاج:

- ABI version وcapability negotiation.
- تحقق من حجم/نوع/هوية الملف ومسار التحميل.
- allowlist للتوقيعات أو hashes ضمن سياسة ثقة واضحة.
- لا تعتبر hash بديلاً عن توقيع موثوق أو مصدر موثوق.
- تحقق من واجهة المصنع والإصدار قبل استدعاء plugin code.
- منع unload طالما يوجد object أو callback أو task أو thread تابع للإضافة.
- timeout تعاوني لعمليات الإضافة، مع عدم الادعاء بإمكانية قتل native thread بأمان.
- سجل تدقيق لكل تحميل ورفض وفشل.
- عزل العمليات غير الموثوقة في process منفصل عند الحاجة إلى sandbox حقيقي.

### 8.2 الأحداث الموزعة

قبل استخدامها خارج loopback أو شبكة موثوقة:

- TLS مع تحقق هوية الطرف.
- مصادقة وتفويض لكل topic/action.
- replay protection وsequence/epoch policy.
- rate limits وحصص لكل peer.
- حدود حجم ورسائل ووقت اتصال.
- durable inbox/outbox إذا تطلب المنتج بقاء الأحداث بعد restart.
- سياسة واضحة للترتيب والازدواجية والتسليم.
- عدم استخدام CRC على أنه حماية أمنية.

### 8.3 الأعطال والتعافي

- fault domains محددة.
- تصنيف أخطاء recoverable/fatal.
- منع retry loops غير المحدودة.
- circuit breaker عند فشل خدمة خارجية.
- حفظ آخر حالة سليمة عند وجود snapshot contract صالح.
- لا تستعد حالة جزئية غير متوافقة مع الإصدار الحالي.
- crash reports لا تحتوي أسراراً أو بيانات مستخدم غير لازمة.
- كل recovery يجب أن يملك نتيجة قابلة للتحقق.

---

## 9. الاختبارات المطلوبة وبوابات القبول

### 9.1 Unit tests

- انتقالات lifecycle الصحيحة والخاطئة.
- ترتيب الاعتماديات وكشف الدورات.
- service unavailable قبل Ready.
- فشل initialize في كل موضع.
- reverse shutdown.
- repeated start/stop.
- time accumulator وpause/time scale.
- cancellation وqueue saturation.
- invalid configuration وversion mismatch.

### 9.2 Integration tests

- تشغيل المحرك عبر GPlatform host الحقيقي.
- التحقق من ربط الخدمات الحقيقية.
- تشغيل subsystem يعتمد على أكثر من خدمة.
- انتقال من Ready إلى Running ثم Paused ثم Running ثم Stopped.
- إيقاف المحرك أثناء وجود أعمال معلقة.
- فشل plugin أثناء التهيئة.
- تحميل snapshot والتحقق من توافقه.
- عدم وجود دورة حياة ثانية في Game Runtime.

### 9.3 Fault injection

اختبر عمداً:

- فشل تخصيص الذاكرة.
- نفاد budget.
- exception في initialize/start/update/stop.
- انقطاع اتصال TCP.
- callback يعلق أو يفشل.
- امتلاء كل طابور.
- إلغاء أثناء انتظار nested task.
- تلف snapshot أو archive.
- غياب ملف إعداد أو خدمة مطلوبة.
- فشل تحميل مكتبة ديناميكية.

### 9.4 Concurrency وsanitizers

- ThreadSanitizer على مسارات التزامن المدعومة.
- AddressSanitizer وUndefinedBehaviorSanitizer.
- stress متكرر مع seed قابل لإعادة الإنتاج.
- اختبار إغلاق أثناء ضغط المهام والأحداث.
- اختبار عدم وجود callbacks بعد تحرير مالكها.
- اختبار عدم وجود deadlock في nested waits.
- اختبار أن كل مهمة مقبولة تنتهي بنتيجة موثقة وفق سياسة shutdown.

### 9.5 المنصات

يجب أن تكون مصفوفة التحقق صريحة:

| المنصة | المطلوب |
|---|---|
| Windows x64 | MSVC build + runtime integration + tests |
| Linux x64 | compiler/build/tests إذا كان هدف دعم رسمي |
| macOS | native build/tests إذا كان هدف دعم رسمي |
| Android | NDK/ABI build + lifecycle/host integration + device tests إذا كان هدف دعم رسمي |

لا تكتب Supported لمنصة لم يتم بناء وتشغيل مسارها الفعلي. دعم المكتبة المستقلة لا يثبت دعم التطبيق المضيف.

### 9.6 بوابة القبول

لا يعتبر النظام جاهزاً إلا عند توفر:

- API وعقود موثقة.
- dependency graph صالح.
- startup rollback ناجح.
- shutdown آمن ومتكرر.
- integration test مع التطبيق.
- نتائج build/test حقيقية لكل منصة مستهدفة.
- sanitizer evidence للمسارات الحرجة.
- benchmark evidence على الأجهزة المستهدفة.
- توثيق للقيود المعروفة.
- عدم وجود TODO أو stub يُعرض كميزة مكتملة.

---

## 10. خطة التنفيذ المرحلية

### المرحلة 0 — تثبيت الحقيقة المعمارية

- جرد الملفات والtargets والمستهلكين الفعليين.
- تحديد المالك الوحيد لدورة حياة المحرك.
- توثيق bridge بين CoreEngineRuntime وStandaloneEngine.
- تحديث المسارات التاريخية في الوثائق.
- رسم dependency graph من واقع CMake والاستدعاءات.
- توثيق ما هو integrated وما هو source-only وما هو planned.

**معيار الخروج:** لا توجد ازدواجية ملكية غير موثقة، ولا توجد ادعاءات تكامل بلا دليل.

### المرحلة 1 — Lifecycle Contract

- توحيد RuntimeState وRuntimeResult.
- توحيد عقود subsystem.
- dependency graph والتحقق من الدورات.
- transactional initialization وrollback.
- reverse shutdown.
- idempotent stop/shutdown.
- fault injection tests.

**معيار الخروج:** اختبارات lifecycle وrollback وshutdown ناجحة فعلياً.

### المرحلة 2 — Host وPlatform Integration

- تثبيت واجهة EngineHost.
- ربط Windows host بالـ Core Runtime.
- حسم ملكية OS services.
- capability discovery موحد.
- فصل المنصات خلف adapters.
- اختبار startup/shutdown من التطبيق الحقيقي.

**معيار الخروج:** تشغيل موثق من نقطة دخول التطبيق، وليس من test harness فقط.

### المرحلة 3 — Time وExecution Orchestration

- monotonic clock.
- fixed-step simulation coordinator.
- variable presentation coordination.
- pause/resume/time scale.
- safe points للأوامر والتغييرات.
- ربط ThreadPool وTaskScheduler بسياسة lifecycle.
- قياسات frame/tick/task.

**معيار الخروج:** اختبارات زمنية قابلة للتكرار، وعدم اعتماد المحاكاة على FPS.

### المرحلة 4 — Resource وEvent Governance

- توحيد shutdown للمهام والأحداث.
- memory budget policy.
- queue admission/backpressure.
- lifetime tracking.
- event delivery policy.
- فصل in-process events عن distributed transport.
- security hardening قبل أي استخدام شبكي غير موثوق.

**معيار الخروج:** اختبارات ضغط وفشل وإيقاف دون تسرب أو deadlock أو نجاح زائف.

### المرحلة 5 — Plugin وRecovery Hardening

- ABI versioning.
- lifecycle-safe plugin unload.
- trust policy.
- snapshot compatibility/versioning.
- crash diagnostics.
- recovery verification.
- audit logs.

**معيار الخروج:** اختبارات فشل الإضافة والتعافي والملفات التالفة والنسخ غير المتوافقة.

### المرحلة 6 — Production Qualification

- Windows native build/test.
- منصات إضافية فقط إذا كانت ضمن أهداف الدعم.
- ASan/UBSan/TSan.
- stress/fuzz campaigns.
- benchmarks قابلة للتكرار.
- قياس startup time وmemory footprint وshutdown latency.
- مراجعة API/ABI.
- وثائق التشغيل والتشخيص والإصدار.

**معيار الخروج:** تقرير أدلة موثق لكل منصة، مع قائمة صريحة بالقيود المتبقية.

---

## 11. ملفات ووثائق إضافية مقترحة

هذه ملفات مقترحة؛ لا تُنشأ إلا عندما يوجد محتوى تنفيذي حقيقي يبررها:

| الملف المقترح | الغرض |
|---|---|
| `docs/ENGINE_RUNTIME_ARCHITECTURE.md` | حدود النظام ومخطط الطبقات |
| `docs/LIFECYCLE_CONTRACT.md` | الحالات والانتقالات وسياسات الفشل |
| `docs/STARTUP_ROLLBACK_AND_SHUTDOWN.md` | ضمانات بدء التشغيل والإيقاف |
| `docs/SUBSYSTEM_DEPENDENCY_GRAPH.md` | قواعد الاعتماد والترتيب |
| `docs/TIME_AND_TICK_MODEL.md` | الوقت والمحاكاة والتوقف |
| `docs/HOST_PLATFORM_CONTRACT.md` | مسؤوليات host وplatform adapters |
| `docs/THREADING_AND_OWNERSHIP.md` | ملكية الخيوط والموارد |
| `docs/PLUGIN_ABI_AND_TRUST.md` | ABI وسياسة الثقة والتحميل |
| `docs/FAILURE_AND_RECOVERY_MODEL.md` | العزل والتعافي |
| `docs/SECURITY_THREAT_MODEL.md` | حدود الثقة والتهديدات |
| `docs/PRODUCTION_QUALIFICATION.md` | مصفوفة البناء والاختبار والأدلة |
| `docs/PERFORMANCE_BUDGETS.md` | أهداف القياس والذاكرة والزمن |

### ملفات مصدر محتملة عند إثبات الحاجة

- LifecycleCoordinator.
- StartupTransaction.
- ShutdownCoordinator.
- RuntimeDependencyGraph.
- RuntimeClock / FixedStepCoordinator.
- EngineHost adapters.
- RuntimeHealthSnapshot.
- FaultInjection support.

لا تضف ملفاً إذا كانت وظيفته موجودة بالفعل في مكون صحيح؛ الأفضل تطوير المكون الحالي بدلاً من إنشاء نسخة منافسة.

---

## 12. مؤشرات الجودة التي يجب قياسها

لا تضع أرقاماً مستهدفة اعتباطية قبل قياس الأجهزة والاستخدامات. أنشئ baseline ثم اعتمد budgets موثقة.

- Engine startup duration.
- Subsystem initialization duration.
- Shutdown duration.
- Fixed tick duration وmissed ticks.
- Frame/tick jitter.
- Task queue wait p50/p95/p99.
- Event queue depth وdrop/retry counts.
- Memory live/peak/budget rejections.
- Plugin load/unload duration.
- Snapshot save/restore duration.
- Recovery success/failure counts.
- Number of active workers and pending tasks.
- Deadlocks/race reports and sanitizer findings.

يجب أن تكون القياسات قابلة للتصدير، مع source revision والمنصة والمترجم وإعداد البناء.

---

## 13. قواعد لا يجوز كسرها أثناء التطوير

1. لا توجد دورة حياة محرك ثانية أو متنافسة.
2. لا توجد تبعية من Level 1–5 إلى Level 6.
3. لا يملك Runtime بيانات المشاهد أو الأصول أو الرسم التي تملكها المستويات الأخرى.
4. كل subsystem يعلن اعتمادياته وملكيته وعقد إيقافه.
5. لا يتم تحرير خدمة قبل توقف جميع مستهلكيها.
6. لا يتم unload لإضافة بينما يوجد كود تابع لها قيد التنفيذ.
7. لا تُستخدم deadlines بوصفها ضمان hard real-time.
8. لا يوصف النقل الموزع بأنه exactly-once.
9. لا يوصف native plugin بأنه sandbox.
10. لا تُعلن منصة مدعومة من دون build/test evidence.
11. لا تُعلن الاختبارات ناجحة لمجرد وجود ملفاتها أو تسجيلها في CTest.
12. لا تُضاف stubs أو placeholders ثم تُعرض كتنفيذ.
13. لا تُخفى أخطاء التهيئة أو الإيقاف.
14. كل تغيير في عقد عام يرفق معه تحليل المستهلكين والتوافق والترحيل.
15. لا تنشأ نسخة تنفيذ ثانية خارج المسار المرجعي.

---

## 14. تعريف النجاح النهائي

يصل Engine Runtime إلى المستوى الاحترافي المستهدف عندما:

- يمتلك دورة حياة واحدة معلومة الملكية.
- يربط StandaloneEngine وCoreEngineRuntime وGPlatform Host بعقود مثبتة.
- يهيئ الأنظمة حسب dependency graph موثوق.
- يتراجع بأمان عند أي فشل جزئي.
- ينسق الوقت والمحاكاة والخدمات دون ربطها بمعدل العرض.
- يضبط المهام والأحداث والذاكرة وفق سياسات معلنة.
- يحترم حدود الثقة وملكية الإضافات.
- يدعم تشخيصاً وتعافياً يمكن التحقق منهما.
- يعمل على المنصات المعلنة بنتائج بناء واختبار فعلية.
- يملك قياسات أداء قابلة لإعادة الإنتاج.
- لا يكرر مسؤوليات Level 1–5 أو Game Runtime.
- يوثق قيوده بوضوح ولا يدعي قدرات غير مثبتة.

**النتيجة المستهدفة:** Runtime يمكن الاعتماد عليه بوصفه المضيف التنفيذي المركزي لـ GPlatform، وقاعدة مستقرة لبناء ألعاب وتطبيقات معقدة، مع قابلية صيانة وتوسع واختبار طويلة الأمد.

---

## 15. المراجع التي تمت مراجعتها

- `Levels/Level_6_Game_Runtime_and_Execution/README.md`
- `Levels/Level_6_Game_Runtime_and_Execution/EngineRuntime/README.md`
- `Levels/Level_6_Game_Runtime_and_Execution/EngineRuntime/CoreEngineRuntime/README.md`
- `Levels/Level_6_Game_Runtime_and_Execution/EngineRuntime/CoreEngineRuntime/CMakeLists.txt`
- `Levels/Level_6_Game_Runtime_and_Execution/EngineRuntime/StandaloneEngine/README.md`
- `Levels/Level_6_Game_Runtime_and_Execution/EngineRuntime/StandaloneEngine/docs/IMPLEMENTATION_STATUS.md`
- `Levels/Level_6_Game_Runtime_and_Execution/EngineRuntime/StandaloneEngine/docs/TESTING.md`
- Repository root `README.md` وقواعد مستويات GPlatform.

### ملاحظة تدقيقية

هذه الوثيقة مراجعة معمارية وخطة تطوير مبنية على الملفات المذكورة أعلاه. لم يتم في هذه المراجعة إجراء جرد كامل لكل ملفات المصدر أو تشغيل CMake/CTest أو بناء Windows/Android أو تنفيذ قياسات أداء. لذلك لا تعتبر أي نقطة فيها شهادة نجاح اختبار أو تأكيداً بأن فجوة معينة غائبة قطعاً؛ يجب إغلاق كل بند بأدلة من المصدر والتكامل والاختبار.
