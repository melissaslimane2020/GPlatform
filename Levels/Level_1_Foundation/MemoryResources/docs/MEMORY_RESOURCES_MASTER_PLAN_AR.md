# الخطة المعمارية الرئيسية — GPlatform MemoryResources
## التدقيق الرسمي، تحليل الفجوات، التصميم المستهدف، وخارطة التطوير

> **المستوى:** Level 1 — Foundation  
> **النظام:** MemoryResources — Memory & Resource Management  
> **المسار المرجعي:** `Levels/Level_1_Foundation/MemoryResources/`  
> **لغة الوثيقة:** العربية  
> **حالة الوثيقة:** مراجعة ساكنة للمصدر وملفات البناء والاختبارات؛ ليست شهادة نجاح بناء أو اختبار وقت التشغيل.  
> **الملكية:** هذا المسار هو المالك الوحيد لتنفيذ خدمات الذاكرة والموارد العامة، مع بقاء تكاملات الأنظمة الأخرى في حدود adapters موثقة.

---

## 1. الملخص التنفيذي

MemoryResources هو الأساس الذي يحدد كيف تخصص GPlatform الذاكرة، وتحدّها، وتعيد استخدامها، وتتتبعها، وتحدد من يملك الموارد ومتى يمكن تحريرها. تأثيره يمتد إلى كل النظام: Runtime، المشاهد، ECS، الأصول، الصوت، الفيديو، Character Creator، Rendering، Editor، وأدوات البناء.

الموجود حاليًا قاعدة حقيقية وليست مجرد واجهات فارغة. يتضمن:

- واجهة Allocator موحدة مع Heap وTracking وBudget وGoverned وGuarded وPool allocators.
- EngineResourceGovernor للحصص العامة وحصص الفئات وحجوزات RAII.
- MemoryManager ينسق تخصيصات عامة وفئوية ومخازن ثابتة.
- Linear/Stack/Frame/DoubleBuffered/ThreadLocal Arenas.
- تكاملًا مع C++ PMR عبر PmrMemoryResource.
- ResourceManager بمقابض typed تعتمد generation، مع ResourceRef وWeakResourceRef وResourceLease.
- ملكية موارد العالم WorldResourceOwnership.
- FixedMemoryPool محدود الكتل، مناسب لمسارات حساسة مثل Audio callback عند الالتزام بعقده.
- اختبارات وحدات وتكامل وأمان وضغط، وBenchmark أولي.

**التقييم:** النظام غني بالقدرات، لكنه يحتاج إلى توحيد عقود الملكية والمحاسبة والعمر، وإكمال التكامل بين الذاكرة والموارد، وإصلاح حدود الحزم والتثبيت، وربط الاختبارات والـ Benchmarks بالبناء، وإزالة النسخ المتكررة. التحدي الأكبر هو ضمان أن كل تخصيص مهم يدخل في سياسة محاسبة واحدة، وأن كل مؤشر/Handle/Arena لا يُستخدم بعد انتهاء عمر مالكه.

### أهم الأولويات

| الأولوية | المجال | الخطر أو الفائدة |
|---|---|---|
| P0 | إزالة النسخة المكررة من FixedMemoryPool | منع مصدرين للحقيقة في Level 1 وLevel 7 |
| P0 | هوية ResourceHandle | منع قبول Handle صادر من ResourceManager مختلف |
| P0 | حوكمة كل مسارات التخصيص | عدم تجاوز الذاكرة الفعلية للميزانية بسبب Arenas/Resources |
| P0 | عمر Reservation وAllocator | منع استخدام Governor أو Upstream بعد انتهاء عمره |
| P0 | صحة الحزم والتثبيت | ضمان أن المستهلك الخارجي يستطيع تضمين كل public headers |
| P1 | محاسبة Pools وArenas وResourceManager | أرقام استخدام حقيقية بدل قياسات جزئية |
| P1 | عمر Frame/DoubleBuffered Arenas | منع إعادة استخدام الذاكرة قبل انتهاء CPU/GPU consumers |
| P1 | ربط الاختبارات وBenchmarks | ضمان أن الملفات الموجودة تدخل فعلًا في CTest |
| P2 | Memory Telemetry/Leak Diagnostics | كشف التسرب والتجزئة والذروة حسب الفئة |
| P3 | تحسينات NUMA/Virtual Memory/Compaction | بعد القياس وتحديد الحاجة |

---

## 2. الدور الرسمي للنظام داخل Level 1

### 2.1 المسؤولية الأساسية

يوفر MemoryResources خدمات الذاكرة والموارد المشتركة التي لا ينبغي أن يعيد كل نظام أعلى بناءها منفردًا:

1. تخصيص الذاكرة وتحريرها مع محاذاة صحيحة.
2. فرض ميزانيات عامة وفئوية ومنع تجاوزها.
3. توفير Allocator strategies مناسبة لأنماط العمل المختلفة.
4. تخصيص سريع ومحدود للذاكرة المؤقتة والإطارية.
5. إدارة مخازن ثابتة الكتل للأعمال ذات الحجم المعروف.
6. تتبع التخصيصات والذروة والتسربات والانتهاكات.
7. توفير Resource IDs وHandles مستقرة ضد إعادة استخدام الفهارس.
8. تحديد ملكية المورد ومدة بقائه وإمكانية استعارة استخدامه.
9. دعم C++ standard containers عبر PMR.
10. تقديم سياسات واضحة عند نفاد الذاكرة: رفض، نتيجة خطأ، fallback محدود، أو استرداد مضبوط.

### 2.2 ما لا ينبغي أن يفعله

- لا يقرر متى يُحمّل Asset أو يُحذف من المشهد؛ هذه مسؤولية مالك المورد الأعلى.
- لا يحرر GPU resources مباشرة من CPU allocator؛ يجب أن يمر ذلك عبر مالك Graphics/Render lifecycle.
- لا يفرض shared_ptr على كل كائن في المحرك؛ يجب اختيار الملكية بحسب طبيعة المورد.
- لا يبتلع فشل التخصيص بصمت أو يحول كل الأخطاء إلى nullptr دون سبب قابل للتشخيص.
- لا يفرض Global Singleton أو Heap عالمي مخفي.
- لا يخلط الذاكرة الدائمة وFrame Scratch وAudio callback وGPU staging في سياسة واحدة غير متخصصة.
- لا يعد بأن GuardedAllocator بديل عن ASan/TSan أو أدوات النظام.
- لا يسمح لأنظمة Level أعلى أن تملك نسخًا مستقلة من خدمات الذاكرة الأساسية.

### 2.3 اتجاه الاعتماد

- MemoryResources في Level 1 لا يعتمد على Audio أو Rendering أو Scene Runtime.
- Audio يستهلك FixedMemoryPool من واجهته العامة دون أن يربط MemoryResources بمكتبة Audio.
- Scene/World lifecycle يمكن أن يستهلك WorldResourceOwnership عبر public contract.
- Runtime يملك دورة حياة MemoryManager/Governor ويحقن الخدمات للمستهلكين.
- JobSystem يستهلك ThreadLocalArena أو Task Scratch فقط من خلال عقود عمر واضحة.
- ResourceManager لا ينبغي أن يصبح بديلًا عن AssetDatabase أو Resource Cache في المستويات العليا؛ إنه سجل ملكية عام منخفض المستوى.
- تكامل Subsystem Registry يجب أن يبقى adapter مستقلًا ولا يخلق اعتمادًا دائريًا.

---

## 3. جرد المكونات الموجودة حاليًا

هذا الجرد مبني على الملفات الموجودة في شجرة المستودع وقت التدقيق. وجود الملف لا يثبت اجتياز كل الحالات أو صحة كل تكامل.

### 3.1 البناء والملكية

الموجود في `CMakeLists.txt`:

- مكتبة ثابتة `GPlatformLevel1MemoryResources`.
- Aliases: `GPlatform::Level1::MemoryResources` و`EngineMemory` و`EngineMemory::EngineMemory`.
- C++20 وThreads.
- Include roots من مجلد النظام ومن `Engine/include`.
- Install/export package باسم EngineMemory.
- ملفات Config وVersion للتثبيت.
- اختبار وحدة واحد مسجل داخل CMake الخاص بالنظام: `GPlatform.FixedMemoryPool`.

ويضيف `Levels/Level_1_Foundation/CMakeLists.txt` هذا الهدف إلى تجميعة Level 1، كما يربط تجميعة Foundation بالمستهلكين الرئيسيين عند وجود Targetsهم.

### 3.2 عائلات API الحالية

| العائلة | الملفات الأساسية | المسؤولية |
|---|---|---|
| Allocator | `Allocator.hpp/.cpp` | Heap، Tracking، Budget، Governed، Guarded، Pool |
| Governor | `EngineResourceGovernor.hpp` | global/category quotas وRAII reservations |
| Manager | `MemoryManager.hpp/.cpp` | التخصيص العام والفئوي والمخازن الثابتة |
| Arenas | `LinearArena.hpp/.cpp` و`Arena/*` | Linear/Stack/Scope/Frame/DoubleBuffer/ThreadLocal |
| PMR | `PmrMemoryResource.hpp` | ربط IAllocator مع std::pmr::memory_resource |
| Resource identity | `ResourceHandle.hpp` | typed index + generation |
| Resource lifetime | `ResourceRef.hpp` | strong/weak refs وleases |
| Registry | `Resources/ResourceManager.hpp` | create/get/acquire/weak/lease/destroy |
| World ownership | `GPlatform/Scene/WorldResourceOwnership.hpp` | ملكية المورد من World وإعارته بعقد Lease |
| Audio fixed pool | `GPlatform/Audio/FixedMemoryPool.hpp` | مخزن ثابت الكتل bounded وبدون heap fallback في مسار Acquire |

### 3.3 Allocator implementations

- **HeapAllocator:** يستخدم aligned new/delete ويرفض الحجم صفر أو alignment غير صالح بإرجاع nullptr.
- **TrackingAllocator:** يسجل pointer والحجم والمحاذاة والذاكرة الحية والذروة، ويعرض قائمة التخصيصات الباقية.
- **BudgetAllocator:** يحجز السعة قبل استدعاء upstream allocator ويمنع تجاوز حد البايتات حتى مع عدة خيوط.
- **GovernedAllocator:** يربط كل تخصيص بحجز من EngineResourceGovernor.
- **GuardedAllocator:** يضيف حواجز قبل/بعد الكتلة، نمط Freed، وQuarantine محدودًا لاكتشاف بعض حالات overflow وuse-after-free وdouble-free.
- **PoolAllocator:** مخزن ثابت الكتل بحجم موحد وقائمة كتل حرة.
- **MemoryManager:** يربط Heap + Governor + Governed + Tracking، ويوفر Pools مسماة وحصص فئات.

### 3.4 Arena implementations

- **LinearArena:** تخصيص متزايد مع محاذاة، ثم reset كامل.
- **StackArena:** Mark/Rewind/Reset.
- **ArenaScope:** يعيد StackArena إلى marker عند الخروج من النطاق.
- **FrameArena:** يعيد استخدام المنطقة عند بداية إطار جديد.
- **DoubleBufferedArena:** يتناوب بين منطقتين ويعيد ضبط المنطقة التي يعاد استخدامها.
- **ThreadLocalArena:** يرفض التخصيص وإعادة الضبط من غير خيط الإنشاء.

### 3.5 Resource ownership

- ResourceHandle يحتوي index وgeneration.
- ResourceManager يخزن shared_ptr/type_index/generation في Slots.
- destroy يبطل slot ويرفع generation ويؤجل تدمير object النهائي إلى ما بعد تحرير قفل registry.
- ResourceRef يحتفظ بمرجع قوي.
- WeakResourceRef يحتفظ بمرجع ضعيف.
- ResourceLease يعبّر عن pin صريح لعمر المورد.
- WorldResourceOwnership يحتفظ بموارد يملكها World، ويسمح لعوالم أخرى باكتساب leases حتى يمكن تأجيل التحرير النهائي.

### 3.6 الاختبارات والقياس الموجودان

الملفات الموجودة:

- `Tests/Unit/BudgetAllocatorTests.cpp`
- `Tests/Unit/FixedMemoryPoolTests.cpp`
- `Tests/Unit/MemoryModuleTests.cpp`
- `Tests/Integration/EngineResourceGovernanceTests.cpp`
- `Tests/Integration/MemoryIntegrationTests.cpp`
- `Tests/Integration/WorldResourceOwnershipTests.cpp`
- `Tests/Security/MemorySafetyTests.cpp`
- `Tests/Security/MemorySecurityTests.cpp`
- `Benchmarks/MemoryBenchmark.cpp`

مهم: CMake الخاص بالموديول يسجل FixedMemoryPoolTests فقط. CMake الجذر يسجل WorldResourceOwnershipTests. بقية الملفات المذكورة موجودة في الشجرة، لكن لم يظهر لها تسجيل CTest في CMake الذي تمت مراجعته. لذلك يجب اعتبارها **مصادر اختبارات موجودة لكنها غير مثبتة كجزء من مسار الاختبار الآلي الحالي** إلى أن يتم ربطها وتشغيلها.

---

## 4. نتائج التدقيق والفجوات الحرجة

### 4.1 P0 — نسخة FixedMemoryPool مكررة في Level 7

توجد نسختان من:

`GPlatform/Audio/FixedMemoryPool.hpp`

- النسخة الرسمية داخل `Levels/Level_1_Foundation/MemoryResources/include/GPlatform/Audio/`.
- نسخة ثانية داخل `Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/include/GPlatform/Audio/`.

أظهرت شجرة Git أن النسختين لهما نفس Blob SHA وقت التدقيق؛ أي إن المحتوى متطابق الآن، لكن وجود نسختين فعليًا يخالف مبدأ المصدر الواحد ويخلق خطر اختلافهما مستقبلًا.

**القرار:**
1. الإبقاء على النسخة داخل MemoryResources بوصفها المالك الوحيد.
2. جرد include paths وtargets التي تصل إلى نسخة Level 7.
3. تعديل Audio target ليستهلك include root الرسمي من MemoryResources.
4. إزالة النسخة المكررة بعد التحقق من عدم اعتماد أي package مستقل عليها.
5. إضافة اختبار build/install يثبت أن Audio يستهلك النسخة الرسمية.
6. توثيق التغيير في CHANGELOG الخاص بالنظام.

لا تحذف النسخة القديمة قبل فحص package/export والاستخدامات.

### 4.2 P0 — ResourceHandle لا يحدد مالك الـ Registry

التعريف الحالي يتكون من `index` و`generation` فقط. كل ResourceManager يبدأ بفهرس 0 وجيل 1. لذلك يمكن إنشاء Manager A وManager B، وإنشاء مورد من النوع نفسه في الموضع نفسه، ثم تمرير Handle من A إلى B؛ قد ينجح B في إرجاع مورده الخاص إذا تطابقت القيم.

هذه ليست مشكلة generation التقليدية؛ الجيل يمنع stale handles داخل registry واحد، لكنه لا يمنع cross-registry handle collision.

**المطلوب:**
- إضافة `RegistryId` أو `ManagerEpoch` فريد لكل ResourceManager.
- تضمين هوية registry في Handle والتحقق منها في get/destroy/acquire/weak/lease.
- اختيار عرض الهوية (64-bit أو UUID/nonce) مع عدم إعادة استخدامها خلال عمر العملية.
- اختبار Handles من Manager آخر، ونسخ Manager، وإعادة إنشاء Manager.
- منع تحويل Handle من نوع T إلى نوع آخر.
- الاحتفاظ بسياسة عدم تدوير generation عند overflow؛ السلوك الحالي يعطل slot بدل إعادة استخدامه وهذا قرار أمان جيد.

### 4.3 P0 — EngineResourceGovernor لا يملك عمر Reservation

Reservation يحتفظ بمؤشر خام إلى EngineResourceGovernor. تدمير Governor قبل تدمير Reservation يجعل `Reservation::reset()` يستدعي release على مالك انتهى عمره.

العقود الحالية تعتمد على أن يبقى Governor حيًا أطول من كل Reservation، وهذا الشرط يجب ألا يظل ضمنيًا.

**الحلول المقبولة:**
- Shared control state داخلي يحتفظ به Reservation حتى تحريره.
- أو ownership type يمنع إنشاء Reservation مستقلة عن owner lifetime.
- أو عقد صارم موثق مع فصل واجهات runtime ومنع نقل الحجز خارج نطاق المالك.

التوصية: Control Block صغير مستقل وآمن العمر، مع counters ذرية أو mutex، حتى لا يصبح كل Reservation مالكًا لمؤشر غير محمي.

### 4.4 P0 — الحوكمة لا تشمل كل مسارات الذاكرة

المسار الافتراضي في MemoryManager يخضع لـ GovernedAllocator وTrackingAllocator. التخصيصات الفئوية تستخدم Governor مباشرة. لكن توجد مسارات أخرى قد تخصص ذاكرة خارج الميزانية:

- LinearArena تنشئ backing storage مباشرة عبر `make_unique<byte[]>`.
- StackArena تنشئ backing storage مباشرة.
- FrameArena وDoubleBufferedArena يعتمدان على LinearArena.
- ThreadLocalArena يعتمد على LinearArena.
- PoolAllocator المستقل ينشئ backing storage مباشرة.
- FixedMemoryPool ينشئ backing storage مباشرة.
- ResourceManager يستخدم vector/shared_ptr/control blocks دون Allocator injection.

MemoryManager يحجز backing storage الخاص بالـ pools التي ينشئها عبر `create_pool`، لكن ذلك لا يجعل كل PoolAllocator أو Arena مستقلة خاضعة تلقائيًا للحوكمة.

**المشكلة:** قيمة global budget لا تعني بالضرورة أنها سقف كل الذاكرة التي تخصصها هذه العائلات. يجب أن يكون هناك فرق صريح بين Managed allocation وUnmanaged/externally-owned backing storage.

**المطلوب:**
1. إدخال `IAllocator` أو `std::pmr::memory_resource` إلى Arena constructors.
2. دعم حجز backing storage عبر Governor.
3. ربط ResourceManager بمورد تخصيص اختياري.
4. إدراج Pool وArena backing bytes في snapshots.
5. تحديد ما إذا كانت ذاكرة GPU/OS/third-party تدخل في budget نفسه أو في ResourceDomain مستقل.
6. منع double-accounting عند التفاف Allocator بآخر.

### 4.5 P0 — حدود التثبيت والحزم العامة

CMake الخاص بالموديول يثبت مجلد `include/` وملف `Engine/Core/Error.hpp` فقط من `Engine/include`.

لكن `include/GPlatform/Scene/WorldResourceOwnership.hpp` يتضمن:

`GPlatform/Scene/WorldLifecycleManager.hpp`

وهذا الملف موجود في root `include/GPlatform/Scene` وليس داخل include directory الخاص بـ MemoryResources. لا يظهر أن تثبيت EngineMemory يثبت هذا الاعتماد العام أو يصدّره ضمن package.

**النتيجة:** يمكن أن يعمل البناء الداخلي بفضل include paths عامة في المشروع، بينما يفشل مستهلك package مثبت خارج المستودع عند تضمين WorldResourceOwnership.

**المطلوب:**
- فصل WorldResourceOwnership عن حزمة EngineMemory الأساسية إذا كان يعتمد على Scene Runtime أعلى، أو
- نقل العقد الأدنى اللازم إلى واجهة Foundation مستقلة لا تعتمد على World implementation، أو
- إنشاء package dependency صريح يوفر WorldLifecycleManager مع version/config واضح.
- إضافة اختبار install-consumer مستقل ينشئ مشروع CMake خارجيًا ويضم كل public header منفردًا.

يجب ألا تعتمد حزمة MemoryResources على include path عابر من المشروع الأم.

### 4.6 P1 — MemoryConfig غير موصول بالكامل

`MemoryConfig.hpp` يحتوي:
- global_budget
- default_arena_size
- max_resource_count
- collect_allocation_traces
- validate_on_free

لكن MemoryManager يستخدم قيمة افتراضية 256 MiB مباشرة في constructor، ولا يظهر في الواجهة الحالية constructor يستقبل MemoryConfig أو يربط جميع خياراته.
كما أن ResourceManager لا يستخدم max_resource_count.
وخيارات allocation traces وvalidate_on_free لا تظهر كسياسة مركزية موحدة.

**المطلوب:**
- جعل MemoryConfig مصدر إعدادات واحد.
- Validate للحدود والمحاذاة والأحجام.
- تطبيق max_resource_count أو حذف الخيار إذا لم يكن جزءًا من العقد.
- توصيل trace/validation إلى Diagnostics Adapter.
- دعم per-subsystem budgets وper-platform defaults.
- عدم جعل إعدادات Editor/Debug مكلفة في Release دون طلب.

### 4.7 P1 — محاسبة Pool غير مكتملة

MemoryManager يحتفظ بحجز backing bytes لكل Pool، لكنه لا يعرض من خلال Snapshot:
- عدد الكتل المستخدمة.
- عدد الكتل المتاحة.
- أعلى عدد كتل مستخدمة.
- عدد مرات فشل Acquire بسبب الامتلاء.
- زمن بقاء الكتلة.
- اسم الفئة والـ subsystem owner.

كما أن live_allocations/live_bytes لا تشمل كتل Pool التي استعارها المستخدمون؛ هي تحسب tracked وcategorized allocations فقط.

**المطلوب:** PoolSnapshot موحد يميز بين backing bytes وin-use bytes وcapacity وpeak utilization وallocation failures.

### 4.8 P1 — Arena lifetime وEpoch safety

FrameArena وDoubleBufferedArena يعيدان استخدام الذاكرة عند begin_frame. الوثائق تنبه إلى ضرورة تدمير objects غير trivial وإكمال GPU use قبل إعادة الاستخدام، لكن لا توجد آلية تحقق من ذلك داخل العقد.

المخاطر:
- CPU task يحتفظ بمؤشر من frame سابق.
- GPU command buffer لا يزال يستخدم region عند تدوير DoubleBuffer.
- إعادة ضبط Arena بينما object غير trivial لا يزال حيًا.
- Marker قديم من StackArena يستخدم بعد Reset أو بعد دورة تخصيص جديدة.
- ArenaScope يفترض ترتيب تراجع LIFO، لكن لا توجد آلية تمنع scopes من التدمير بترتيب خاطئ.

**المطلوب:**
- Epoch/Generation لكل Arena reset.
- ArenaSlice/AllocationToken يحمل epoch ويكشف stale use في Debug.
- Frame fence أو retirement token يربط إعادة استخدام المنطقة بإكمال GPU/CPU consumers.
- destructor registry اختياري للكائنات المنشأة عبر create.
- Marker يتضمن epoch ويُرفض إذا كان من دورة سابقة.
- توثيق LIFO لـ ArenaScope أو تصميم scope stack يتحقق منه.
- لا تجعل المؤشر الخام يوحي بأنه صالح بعد reset.

### 4.9 P1 — ResourceManager ownership semantics

ResourceManager يستخدم shared_ptr لكل مورد. هذا يمنح lifetime pin جيدًا، لكنه يضيف control block وallocation منفصلين، ولا يدخل تلقائيًا في Governor أو MemoryManager.

نقاط أخرى:
- لا يوجد max_resource_count مطبق.
- لا توجد Resource metadata أو category/budget/owner subsystem.
- لا يوجد clear/shutdown report أو snapshot مفصل حسب النوع.
- لا توجد سياسة صريحة إذا حاول المستخدم destroy بينما توجد leases.
- get() يعيد shared_ptr ويتيح للمستهلك الاحتفاظ بالمورد بعد إزالة التسجيل؛ هذا سلوك صحيح لكنه يجب أن يكون مقصودًا وموثقًا.
- WeakResourceRef لا يعني أن المورد ما زال مسجلًا؛ قد يبقى object حيًا بسبب ResourceRef خارجية بعد destroy. يجب التمييز بين registry validity وobject lifetime.
- ResourceHandle لا يحمل registry identity كما ذكر في P0.

**المطلوب:** فصل ResourceRegistry identity عن Object lifetime، وتقديم ResourceSnapshot وowner metadata، وإضافة PMR-aware storage أو allocator injection عند الحاجة، مع الحفاظ على API بسيط.

### 4.10 P1 — Governor reservation counters ودقة القياس

EngineResourceGovernor يحتفظ بعدادات total_reservations وrejections، وCategorySnapshot.reservations. يجب توضيح هل reservations تعني إجمالي محاولات ناجحة تراكمية أم عدد الحجوزات النشطة. حاليًا العداد يزداد عند الحجز ولا ينقص عند release؛ لذلك لا يمثل Active Reservations.

**المطلوب:** أسماء واضحة مثل:
- total_successful_reservations
- active_reservations
- total_rejections
- current_reserved_bytes
- peak_reserved_bytes

مع منع overflow للعدادات أو توثيق saturating behavior.

### 4.11 P1 — GuardedAllocator ليس بديلًا عن Memory Sanitizers

GuardedAllocator يضيف guard bytes وquarantine، وهي مفيدة لاكتشاف بعض الأخطاء، لكن:
- لا يضمن اكتشاف كل out-of-bounds.
- لا يمنع كل use-after-free بعد إخراج الكتلة من quarantine.
- لا يكتشف data races.
- لا يضمن حماية الصفحة كما يفعل page protection.
- يمكن أن تتأثر نتائجه بذاكرة allocator upstream.

يجب وصفه كأداة Debug/diagnostics مساعدة لا كضمان أمني كامل. اربطه بخيارات ASan/UBSan/TSan وPlatform heap diagnostics.

### 4.12 P1 — FixedMemoryPool وقيود المنصة

FixedMemoryPool يفرض:

`static_assert(std::atomic<std::uint64_t>::is_always_lock_free)`

هذا يرفض أي منصة لا توفر lock-free 64-bit atomics، حتى لو كان بإمكانها تشغيل Audio عبر بديل آمن أو تنفيذ مختلف. يجب اعتبار هذا قيد منصة حقيقيًا، وليس دعمًا عامًا لكل Android/ARM أو الأجهزة منخفضة الطاقة.

كذلك Initialize/Reset عمليات تحكم خارج Audio callback، لكن Reset لا يمكن أن يكون آمنًا إذا تزامن مع TryAcquire/Release. يجب أن يفرض عقد Quiescence صريحًا أو state machine تمنع الوصول أثناء Reset.

**المطلوب:**
- تحديد منصات Audio المعتمدة.
- توفير implementation بديل عند غياب lock-free 64-bit atomic إذا كانت المنصة ضمن الدعم.
- منع Reset/Initialize أثناء وجود مستخدمين.
- إضافة lifecycle token أو external quiescence contract.
- اختبارات contention boundedness وcallback-safe behavior.
- لا تستدعِ heap fallback داخل callback.

### 4.13 P1 — Thread safety ليست مساوية لسلامة عمر الكائن

وجود mutex في LinearArena وStackArena وMemoryManager لا يعني أن المؤشر المعاد من allocate آمن للاستخدام بعد reset أو بعد تدمير allocator. يجب فصل:
- Thread-safe allocator operation.
- Pointer lifetime validity.
- Object construction/destruction.
- Owner lifetime.
- Resource reclamation.

هذه عقود مستقلة ويجب ألا تختلط في README.

### 4.14 P2 — تداخل مفاهيم Allocator وResource Manager

الاسم MemoryResources يغطي عدة طبقات مختلفة:
1. Raw allocation.
2. Memory budget governance.
3. Arena/pool allocation strategy.
4. Resource registry.
5. Resource lifetime/ownership.
6. World ownership adapter.

هذا التجميع مقبول في Level 1 إذا كانت العقود والحدود واضحة، لكن يجب فصل submodules منطقيًا داخل النظام حتى لا تصبح كل طبقة مرتبطة بالأخرى. ResourceManager يجب أن يستطيع العمل مع Allocator interface دون أن يعتمد على MemoryManager concrete implementation.

### 4.15 P2 — ملف Architecture File Map لا يطابق الشجرة بالكامل

ARCHITECTURE_FILE_MAP وREADME يشيران إلى:
`MemoryResources/integrations/Subsystems/ResourceSubsystemAdapter.*`

لكن الملفين موجودان فعليًا تحت:
`Levels/Level_1_Foundation/DependencyGraph/Subsystems/integrations/MemoryResources/`

هذا قد يكون قرار ملكية صحيحًا لأن Adapter يربط MemoryResources مع Subsystem Registry المملوك لـ DependencyGraph، لكن التوثيق الحالي يوحي بمسار غير موجود.

**المطلوب:** تحديث file map لذكر المسار الحقيقي وتفسير أن Adapter تكامل يملكه نظام Subsystem/DependencyGraph، وليس تنفيذًا مكررًا داخل MemoryResources.

---

## 5. التصميم المستهدف الاحترافي

### 5.1 مبادئ أساسية

1. **One Accounting Domain:** كل تخصيص يعلن بوضوح هل هو governed أو external.
2. **Explicit Ownership:** كل backing allocation له مالك وعمر معروف.
3. **No Hidden Global Heap:** لا يوجد singleton أو global allocator يفرض نفسه على كل النظام.
4. **Budget Before Allocate:** حجز الميزانية قبل تخصيص backing storage، ثم rollback تلقائي عند الفشل.
5. **Correct Alignment:** دعم أي alignment صالح وفق عقد المنصة، مع overflow checks.
6. **Typed Resource Identity:** Handle يحدد Registry + Slot + Generation + Type.
7. **Lifetime Before Reuse:** لا يعاد استخدام Arena/Pool storage قبل انتهاء كل المستهلكين.
8. **Deterministic Failure:** نفاد الذاكرة يعيد Error واضحًا ولا ينتج فسادًا صامتًا.
9. **Diagnostics by Policy:** tracking/guard/quarantine يمكن تفعيلها حسب build/profile.
10. **Measure Before Optimize:** لا تضف allocator جديدًا لمجرد الاسم؛ أثبت فائدته بالقياس.

### 5.2 الطبقات المقترحة

```text
Higher-Level Systems
  Assets / Scene / ECS / Audio / Rendering / Video / Editor / Runtime
                            |
                 MemoryResources Public API
                            |
       Resource Identity + Registry + Ownership / Leases
                            |
              MemoryManager / Resource Domains
                            |
          Governor / Budgets / Reservations / Telemetry
                            |
        Allocation Strategies / PMR / Arenas / Pools
                            |
           Platform Heap / Virtual Memory / OS APIs
                            |
                 System Allocator / OS
```

يجب أن تكون طبقة ResourceRegistry منفصلة منطقيًا عن طبقة raw allocation، حتى لا يؤدي تغيير طريقة تخصيص الكائن إلى تغيير هوية المورد أو سلوك الـ Handle.

### 5.3 MemoryDomain

أضف مفهومًا موحدًا مثل MemoryDomain يحدد:
- DomainId.
- اسم الفئة.
- subsystem owner.
- hard/soft budget.
- upstream allocator.
- allocation policy.
- diagnostics flags.
- lifetime owner.

أمثلة Domains:
- General.
- AssetCPU.
- Geometry.
- Animation.
- AudioRealtime.
- VideoDecode.
- EditorScratch.
- SceneTransient.
- RenderUploadCPU.
- Diagnostics.

لا تجمع GPU VRAM مع CPU RAM في counter واحد؛ يمكن ربطهما بتقرير موارد موحد مع domains منفصلة.

### 5.4 تخصيص النتائج والأخطاء

بدل الاعتماد على nullptr وحده في كل المستويات، وفر API typed:

- `AllocationResult`: pointer + requested bytes + alignment + error code.
- `MemoryErrorCode`: InvalidAlignment، SizeOverflow، BudgetExceeded، OutOfMemory، DomainClosed، InvalidFree، UnknownPointer.
- `AllocationOptions`: category/domain، tag، trace policy.
- `MemorySnapshot`: current/peak/budget/allocations/failures حسب domain.
- `AllocationTag`: subsystem/resource/job/frame/trace identifiers.

يمكن الإبقاء على IAllocator منخفض المستوى بإرجاع nullptr للتوافق، مع طبقة checked API فوقه.

### 5.5 Resource Handles

صيغة مفاهيمية:

`ResourceHandle<T> = { RegistryId, SlotIndex, Generation }`

مع:
- RegistryId فريد.
- Generation لا يعاد استخدامه عند overflow.
- Type validation.
- Slot retirement.
- Optional resource category and owner metadata.
- Handle serialization contract إذا كانت هناك حاجة لتخزينه؛ لا تحفظ raw process-local IDs كمعرفات دائمة.

الـ Handle لا يملك المورد بذاته. ResourceRef/Lease هما اللذان يثبتان عمر الكائن. يجب أن يوضح API الفرق بين:
- Registry lookup validity.
- Object lifetime validity.
- Owner permission/lease validity.

### 5.6 Arenas وFrame Memory

التوصية:
- LinearArena عام يعتمد على upstream resource قابل للحقن.
- StackArena يدعم Mark/Restore مع epoch وLIFO validation.
- FrameArena يوفر frame token وretirement.
- DoubleBufferedArena يتحول إلى N-buffer أو ring-buffer عند الحاجة إلى أكثر من frame latency، مع fence token من مالك GPU.
- ThreadLocalArena لكل Worker من JobSystem، مع reset فقط عند barrier يضمن انتهاء المهام التابعة.
- ScopedArena/RAII يضمن تدمير الكائنات المسجلة عند rewind إذا كانت منشأة عبر construct API.

لا تجعل FrameArena متزامنة عبر mutex ثم تفترض أنها مناسبة لكل مسارات frame؛ الأفضل تصميمها كـ thread-confined ما لم توجد حالة استخدام حقيقية مشتركة.

### 5.7 Pool design

يجب التمييز بين:
- Fixed-size pool.
- Size-class pool.
- Slab allocator.
- Lock-free real-time pool.

لا تحاول جمعها في implementation واحد معقد. كل Pool يعلن:
- block size/alignment.
- capacity.
- thread-safety.
- realtime guarantees.
- exhaustion policy.
- owner/domain.
- reset/quiescence contract.
- telemetry.

---

## 6. هيكل الملفات المستهدف

الهيكل التالي **اقتراح تطوير** وليس جردًا لملفات موجودة. لا تنشئ ملفات فارغة أو stubs لمجرد مطابقة الهيكل.

```text
MemoryResources/
├── CMakeLists.txt
├── README.md
├── ARCHITECTURE.md
├── ARCHITECTURE_FILE_MAP.md
├── USER_GUIDE_AR.md
├── CHANGELOG.md
├── docs/
│   ├── MEMORY_RESOURCES_MASTER_PLAN_AR.md
│   ├── ALLOCATION_CONTRACTS.md
│   ├── MEMORY_BUDGETS_AND_DOMAINS.md
│   ├── OWNERSHIP_AND_LIFETIME.md
│   ├── ARENA_AND_FRAME_MEMORY.md
│   ├── RESOURCE_HANDLES_AND_REGISTRY.md
│   ├── REALTIME_AUDIO_MEMORY.md
│   ├── PLATFORM_MEMORY_SUPPORT.md
│   ├── PACKAGE_INSTALL_CONSUMER_TEST.md
│   ├── DIAGNOSTICS_AND_LEAKS.md
│   └── PERFORMANCE_BENCHMARKS.md
├── include/
│   ├── Engine/Memory/
│   │   ├── IAllocator.hpp
│   │   ├── AllocationResult.hpp
│   │   ├── MemoryDomain.hpp
│   │   ├── MemorySnapshot.hpp
│   │   ├── MemoryManager.hpp
│   │   ├── EngineResourceGovernor.hpp
│   │   ├── Allocator.hpp
│   │   ├── PmrMemoryResource.hpp
│   │   ├── Arena/
│   │   │   ├── LinearArena.hpp
│   │   │   ├── StackArena.hpp
│   │   │   ├── FrameArena.hpp
│   │   │   ├── FrameToken.hpp
│   │   │   ├── ArenaScope.hpp
│   │   │   └── ThreadLocalArena.hpp
│   │   ├── Pools/
│   │   │   ├── PoolAllocator.hpp
│   │   │   ├── SizeClassPool.hpp
│   │   │   └── FixedBlockPool.hpp
│   │   ├── Ownership/
│   │   │   ├── RegistryId.hpp
│   │   │   ├── ResourceHandle.hpp
│   │   │   ├── ResourceRef.hpp
│   │   │   └── ResourceLease.hpp
│   │   └── Resources/
│   │       ├── ResourceManager.hpp
│   │       ├── ResourceMetadata.hpp
│   │       └── ResourceSnapshot.hpp
│   └── GPlatform/
│       ├── Audio/FixedMemoryPool.hpp
│       └── Scene/WorldResourceOwnership.hpp (only if dependency contract is valid)
├── src/
│   ├── Allocators/
│   ├── Governance/
│   ├── Arenas/
│   ├── Pools/
│   ├── Resources/
│   └── Diagnostics/
├── platform/
│   ├── Windows/
│   ├── Linux/
│   ├── Apple/
│   └── Android/
├── Tests/
│   ├── Unit/
│   ├── Integration/
│   ├── Concurrency/
│   ├── Lifetime/
│   ├── Security/
│   ├── Fuzz/
│   ├── Stress/
│   └── PackageInstall/
└── Benchmarks/
    ├── HeapVsBudget.cpp
    ├── ArenaThroughput.cpp
    ├── PoolContention.cpp
    ├── ResourceRegistry.cpp
    ├── Fragmentation.cpp
    └── FrameMemory.cpp
```

### ملفات/عقود ناقصة ذات أولوية

1. `MemoryDomain.hpp`: توحيد الفئة والمالك والميزانية.
2. `AllocationResult.hpp`: سبب فشل تخصيص typed.
3. `RegistryId.hpp`: منع cross-manager handle collision.
4. `FrameToken.hpp`: إثبات عمر frame allocations.
5. `MemorySnapshot.hpp`: قياسات متسقة لكل أنواع الذاكرة.
6. `ResourceMetadata.hpp`: owner/domain/creation frame/source tag.
7. `PackageInstallConsumerTest`: اختبار استهلاك الحزمة من مشروع مستقل.
8. `AllocatorLifetimeContract`: توثيق upstream/owner lifetime.
9. `PoolSnapshot`: مراقبة الاستعمال الفعلي للكتل.
10. `MemoryRecoveryPolicy`: سياسة ضغط/استرداد اختيارية ومحددة.

---

## 7. تكامل الأنظمة الأخرى

### 7.1 Runtime

Runtime يجب أن يملك MemoryManager وGovernor ويحقنهما إلى الأنظمة التي تحتاجهما. تجنب global allocator singleton.

ترتيب الإنشاء:
1. تحميل MemoryConfig والتحقق منه.
2. إنشاء platform heap/upstream.
3. إنشاء Governor وMemoryDomains.
4. إنشاء MemoryManager.
5. إنشاء ResourceManager مع domain/allocator مناسب.
6. إنشاء Arenas الخاصة بـ Runtime/Workers/Frame.
7. تسجيل Diagnostics adapters.
8. السماح للأنظمة العليا بالتخصيص.

ترتيب الإيقاف:
1. منع allocations جديدة من الأنظمة العليا.
2. إيقاف Producers والمهام التي تستخدم الموارد.
3. تحرير Resource leases وWorld ownership.
4. إنهاء Frame/GPU consumers قبل إعادة تدوير memory regions.
5. أخذ Leak/Memory snapshots.
6. إغلاق Domains.
7. التأكد من تحرير Reservations.
8. تدمير ResourceManager ثم MemoryManager/Governor ثم upstream.

### 7.2 JobSystem

- تخصيص ThreadLocalArena لكل Worker أو لكل Task Scope.
- إعادة الضبط فقط بعد انتهاء كل المهام التي استخدمتها.
- لا تشارك Arena واحدة بين Workers إلا بعقد تزامن واضح.
- ربط JobId/TaskId بـ AllocationTag لتتبع المهام التي تسبب نمو الذاكرة.
- لا تستخدم FrameArena لعمل قد يتجاوز عمر الإطار دون token.

### 7.3 EventBus

- يمكن أن يستخدم bounded pool للأحداث قصيرة العمر إذا أثبت القياس فائدته.
- لا تستخدم Event payload pointer بعد تحرير Arena الذي خصصه.
- Event queues يجب أن تملك أو تستعير payload lifetime بشكل واضح.
- لا تربط MemoryResources بـ EventBus لتجنب dependency cycle.

### 7.4 Audio

- FixedMemoryPool مناسب لعمليات callback إذا لم يخصص heap ولم ينتظر mutex.
- Initialize/Reset يجب أن يكونا خارج callback وبعد quiescence.
- كل block يعاد مرة واحدة فقط.
- عند exhaustion يجب أن يتبع Audio policy واضحة (drop/defer/voice fallback) بدل heap fallback.
- تحقق من lock-free atomics على كل منصة صوت مستهدفة.
- لا تجعل pool محدود 64 blocks دون تبرير workload؛ يمكن أن تكون عدة pools حسب block class.

### 7.5 Rendering وGPU

- CPU allocator لا يدير عمر GPU resource بذاته.
- Render upload/staging memory تحتاج ring buffers وfence tokens.
- لا يعاد تدوير buffer قبل إشارة اكتمال GPU.
- VRAM budget يجب أن يكون domain منفصلًا عن CPU heap.
- Resource handles قد تشير إلى CPU metadata بينما GPU allocation لها owner/fence مستقل.
- لا تنفذ GPU destruction من thread غير المالك.

### 7.6 Scene/ECS/World

- WorldResourceOwnership يحدد owner World والـ leases.
- Component storage يفضل pools/SoA/arenas حسب access pattern، لا shared_ptr لكل Component.
- إزالة Entity لا تعني تحرير الموارد المشتركة التي لا تزال مستعارة.
- يجب أن تكون world shutdown عملية drain للـ leases مع تقرير موارد معلقة.

### 7.7 Asset/Video/Character Creator

- Asset import يستخدم transient domain منفصل.
- Texture decode يخصص scratch arena محدودة.
- Mesh/animation allocations تصنف بحسب النوع.
- Editor undo/redo قد يحتفظ ببيانات كبيرة؛ يجب قياسها وفرض budgets.
- Video frame buffers تحتاج ring pool وbackpressure.
- Character Creator mesh/morph/texture data يجب أن تملك lifecycle واضحًا بين preview/save/export.
- لا تستخدم memory snapshots وحدها لاتخاذ قرار حذف asset دون مرجعية ResourceManager/AssetDatabase.

---

## 8. خارطة التطوير المرحلية

### P0 — صحة الملكية والميزانية والحزم

- إزالة نسخة FixedMemoryPool المكررة بعد ترحيل include paths.
- إضافة RegistryId إلى ResourceHandle واختبارات cross-manager.
- حسم عمر EngineResourceGovernor::Reservation.
- تحديد المسارات التي لا تدخل في governor وإما ربطها أو إعلانها external.
- إصلاح package export الخاص بـ WorldResourceOwnership dependency.
- توصيل MemoryConfig أو إزالة الخيارات غير المستخدمة.
- إضافة tests للـ lifetime والـ budget والـ overflow.

**بوابة القبول:** لا يمكن استخدام Handle من registry آخر؛ لا توجد Reservation dangling؛ كل تخصيص معروف domain/accounting؛ package consumer يضم كل public header.

### P1 — Arena/Pool correctness and telemetry

- Arena upstream allocator injection.
- Epoch tokens للـ Frame/DoubleBuffered/Stack markers.
- GPU/CPU retirement token قبل buffer reuse.
- Pool usage/peak/failure snapshots.
- ResourceManager metadata and budget.
- توضيح GuardedAllocator limitations.
- اختبار cross-thread misuse وstale arena token.

**بوابة القبول:** لا يمكن إعادة تدوير storage قبل انتهاء consumers في المسارات المدعومة، وكل pool/arena يظهر في memory report.

### P2 — Resource Registry and ownership maturity

- فصل registry identity عن object lifetime.
- Resource metadata and category.
- shutdown/leak report.
- سياسة max_resource_count.
- PMR/allocator-aware registry storage.
- World lease diagnostics.
- اختبار owner destruction مع leases متعددة وreentrant destructors.

**بوابة القبول:** كل مورد يمكن تتبع owner/domain/lifetime، ولا يحدث stale lookup أو double reclamation.

### P3 — Diagnostics and platform support

- Memory snapshots حسب domain/subsystem/allocator.
- Allocation tags وsampling.
- Leak report مع stack traces في Debug.
- ASan/UBSan/TSan support.
- Virtual memory/page allocator عند الحاجة.
- Platform support matrix لـ Windows/Linux/macOS/Android.
- package install consumer tests.

**بوابة القبول:** تقارير الذاكرة قابلة للمقارنة، وتوثق حدود كل منصة وأدوات التحقق.

### P4 — Performance and scalability

- Benchmark كل allocator ضد std::allocator وPMR baseline.
- Fragmentation tests.
- Multi-thread contention.
- Arena reset throughput.
- ResourceManager create/get/destroy throughput.
- Memory overhead لكل allocation.
- NUMA/page policy فقط بعد قياس.
- Adaptive pools وsize classes فقط عند إثباتها.

**بوابة القبول:** لا يوجد ادعاء performance دون بيانات reproducible، ولا يوجد allocator جديد دون مكسب مثبت.

### P5 — Advanced capabilities

- Virtual memory reservation/commit.
- Large-page support اختياري.
- Defragmentation/relocation للموارد التي تدعم ذلك فقط.
- GPU memory telemetry adapters.
- Crash-time memory snapshot.
- Runtime memory pressure policy.
- Resource streaming and eviction hints بالتعاون مع Asset system.

هذه قدرات مستقبلية وليست شرطًا لصحة النواة.

---

## 9. خطة الاختبارات المطلوبة

### 9.1 Allocator correctness

- zero-size وinvalid alignment.
- alignment من 1 إلى alignments كبيرة.
- size overflow وaddress overflow.
- upstream allocation failure/exception.
- deallocate foreign pointer وdouble free.
- budget boundary وconcurrent reservation.
- changing budget while allocations active.
- reservation rollback on failure.
- destructor with outstanding allocations.
- allocator wrapper order and deallocation pairing.

### 9.2 Governor lifetime/concurrency

- Reservation destroyed before Governor.
- Governor lifetime ownership contract.
- reserve/release من عدة threads.
- category/global limit changes أثناء الضغط.
- counter overflow policy.
- category creation race.
- snapshot consistency.
- zero-byte and unknown category rejection.

### 9.3 Arenas

- alignment and exhaustion.
- reset and stale pointer contract.
- Stack marker LIFO and stale epoch.
- ArenaScope nested and out-of-order destruction.
- FrameArena object destruction.
- DoubleBuffer delayed consumer/fence.
- ThreadLocalArena wrong-thread use.
- allocation during reset.
- huge alignment/size overflow.

### 9.4 ResourceManager

- handle from another registry.
- stale handle after destroy/recreate.
- generation max/slot retirement.
- wrong-type lookup.
- create/destroy concurrent.
- acquire/destroy race.
- weak expiration after last strong pin.
- lease survives registry removal.
- reentrant destructor.
- max_resource_count.
- memory budget integration.

### 9.5 Pools

- capacity exhaustion.
- alignment mismatch.
- foreign/interior pointer.
- double release.
- concurrent acquire/release.
- reset while blocks checked out.
- reset concurrent with users must be rejected or externally quiesced.
- in-use/high-water metrics.
- bounded attempts for real-time pool.

### 9.6 Security and sanitizers

- ASan for buffer and lifetime.
- UBSan for arithmetic/alignment.
- TSan for concurrent pools/governor/registry.
- Fuzz allocation sizes, alignments, handles, and markers.
- guard/quarantine tests.
- test invalid pointer handling without dereferencing foreign memory.
- package consumer compile for all public headers.

### 9.7 Benchmarks

يجب أن تشمل:
- allocations/sec حسب الحجم والمحاذاة.
- P50/P95/P99 allocation latency.
- single-thread vs multi-thread throughput.
- Arena bump/reset cost.
- Pool acquire/release contention.
- PMR container workloads.
- ResourceManager create/get/destroy.
- fragmentation and internal waste.
- memory metadata overhead.
- budget/governor overhead.
- Audio pool worst-case bounded attempts.
- CPU and memory behavior on target devices.

يجب حفظ hardware, compiler, build mode, allocator settings, iterations, raw CSV, median and percentile. لا تضع أرقامًا مستهدفة قبل Baseline موثوق.

---

## 10. معايير القبول النهائية

- [ ] مصدر واحد لكل public allocator/pool implementation.
- [ ] FixedMemoryPool لا توجد له نسخة تنفيذية موازية في Level 7.
- [ ] RegistryId يمنع cross-manager handles.
- [ ] Reservation لا يحتفظ بمالك خام قابل للتدمير المبكر دون عقد.
- [ ] جميع تخصيصات MemoryManager/Arenas/Pools/ResourceManager مصنفة بوضوح.
- [ ] Global budget لا يُعرض على أنه يغطي allocations غير المحكومة.
- [ ] MemoryConfig متصل فعليًا أو الخيارات غير المستخدمة محذوفة.
- [ ] Pool usage metrics تظهر في snapshots.
- [ ] Arena tokens تمنع إعادة استخدام regions قبل انتهاء عمرها.
- [ ] GPU staging reuse مرتبط بفنس/retirement token.
- [ ] ResourceRegistry يميز registry validity عن object lifetime.
- [ ] WorldResourceOwnership package dependency صالح ومثبت.
- [ ] كل public headers يمكن تضمينها من package install خارجي.
- [ ] كل test source إما مسجل في CTest أو موثق بوضوح كاختبار يدوي.
- [ ] Sanitizers تعمل على المنصات التي تدعمها.
- [ ] Benchmarks قابلة للتكرار وموثقة.
- [ ] لا توجد ادعاءات lock-free أو real-time دون ضمانات وقياسات.
- [ ] Runtime يملك إنشاء وإيقاف MemoryResources بترتيب صحيح.
- [ ] لا يوجد memory leak أو use-after-free في lifecycle tests.

---

## 11. قرارات يجب تجنبها

1. لا تحول كل object إلى shared_ptr؛ استخدم ownership مناسبًا.
2. لا تستخدم Arena لمورد عمره غير معروف أو يمتد عبر frames دون token.
3. لا تخلط CPU RAM وGPU VRAM في budget واحد.
4. لا تدّعِ أن global budget يراقب allocations التي تتجاوز Governor.
5. لا تجعل Debug GuardedAllocator هو آلية الأمان الوحيدة.
6. لا تضف lock-free pool إلا لمسار يحتاجه فعلًا.
7. لا تجعل Audio callback ينتظر mutex أو يطلب heap memory.
8. لا تستخدم generation وحده كهوية عالمية للـ Handle.
9. لا تحذف النسخة المكررة قبل جرد include paths والـ packages.
10. لا تعلن اجتياز اختبارات لأن ملفات الاختبار موجودة فقط.
11. لا تضع أرقام أداء من benchmark واحد دون baseline ومقارنة.
12. لا تنشئ stubs أو ملفات فارغة لمجرد استكمال شجرة مقترحة.

---

## 12. مراجع هندسية

هذه المراجع تدعم مبادئ إدارة العمر والملكية وPMR، ولا تعني أن GPlatform يطابق تنفيذها:

- C++ Core Guidelines — Resource Management: RAII، ownership، raw pointers، وإدارة الموارد:  
  https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#S-resource
- cppreference — C++ memory resources / PMR:  
  https://en.cppreference.com/w/cpp/memory
- C++ Working Draft — pool resources وmonotonic resources:  
  https://timsong-cpp.github.io/cppwp/draft/mem.res.pool
- C++ Working Draft — `std::pmr::memory_resource`:  
  https://timsong-cpp.github.io/cppwp/n4861/mem.res.class

---

## 13. سجل التدقيق وحدود الإثبات

- تمت مراجعة شجرة `main`، وملفات CMake، والواجهات العامة، والتنفيذ، والاختبارات، والـ Benchmark، ووثائق النظام.
- المراجعة ساكنة؛ لم يتم تشغيل Build أو CTest أو Sanitizers أو Benchmarks ضمن هذا التدقيق.
- وجود ملف اختبار لا يعني أنه مسجل أو أنه اجتاز التنفيذ.
- بعض المخاطر مرتبطة بعقود عمر/تزامن وتتطلب اختبارات لإثبات أثرها وقت التشغيل.
- الميزات المقترحة ليست منفذة لمجرد ذكرها في هذه الوثيقة.
- لا تحذف أو تنقل أي ملف قديم قبل فحص المستهلكين والـ include paths والـ package exports.
- يجب تحديث هذه الخطة عندما تتغير العقود أو الملكية أو سياسة الميزانية.

**الخلاصة:** MemoryResources يمتلك مجموعة جيدة من اللبنات: Allocators وGovernor وArenas وPools وResource Handles وOwnership. المستوى الاحترافي التالي يأتي من جعلها منظومة واحدة ذات محاسبة موحدة، وعمر مضمون، وهوية موارد صحيحة، وحزم قابلة للاستهلاك، وقياسات موثوقة — لا من إضافة أسماء Allocators أكثر.
