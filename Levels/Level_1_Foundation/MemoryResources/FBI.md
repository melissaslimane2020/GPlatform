# FBI.md — التقرير الجنائي لمنظومة MemoryResources

## 1. نطاق الفحص ومنهجيته

- **المرجع المعماري:** `README.md` في المجلد نفسه، وهو يصف الرؤية النهائية ومعايير القبول، ولا يثبت أن أي ميزة منفذة.
- **النطاق المفحوص:** `CMakeLists.txt`، الرؤوس العامة تحت `include/Engine/Memory` و`include/GPlatform`، ملفات التنفيذ تحت `src/Memory`، الاختبارات Unit/Integration/Security/PackageInstall، وملف Benchmark.
- **طريقة الحكم:** لا أعتبر وجود اسم صنف أو واجهة دليلاً على اكتمال العقد. التقييم يفرق بين واجهة موجودة، وسلوك تنفيذي ظاهر في المصدر، وتغطية اختبارية، وميزة غائبة.
- **قيد التحقق:** هذا فحص ساكن للمصدر المنشور على `main`. لم يتم تشغيل CMake أو CTest أو sanitizers أو benchmarks في هذه المراجعة؛ لذلك لا توجد هنا نتيجة نجاح بناء أو اختبار.

## 2. النتائج الجنائية

### A. الملكية ودورة الحياة وسلامة الذاكرة

- **الملف:** `include/Engine/Memory/Arena/StackArena.hpp`  
  **المشكلة:** `Marker` لا يحمل هوية الـArena التي أنشأته؛ لذلك يمكن تمرير Marker من Arena أخرى إذا كان offset ضمن النطاق الحالي، فيُعاد المؤشر إلى موضع غير مرتبط بسياق الحجز الأصلي.  
  **اسم المشكلة:** Marker بلا هوية مالك (Cross-Arena Marker Rewind).  
  **المطلوب:** إضافة هوية/جيل خاص بكل StackArena إلى Marker، والتحقق منه في `rewind`، واختبار marker أجنبي وقديم وبعد reset.

- **الملف:** `include/Engine/Memory/Arena/ArenaScope.hpp`  
  **المشكلة:** يعتمد النطاق RAII على مؤشر خام إلى StackArena ولا يثبت عمرها؛ كما أن سلامة الاستعادة تعتمد على Marker غير مربوط بهوية Arena.  
  **اسم المشكلة:** اعتماد عمر غير محمي في ArenaScope.  
  **المطلوب:** توثيق قيد العمر صراحة أو تقديم token/lease يضمن بقاء Arena، وربط الاستعادة بهوية وجيل صحيحين، واختبار تدمير/إبطال النطاق وفق العقد.

- **الملفات:** `include/Engine/Memory/Arena/FrameArena.hpp`، `include/Engine/Memory/Arena/DoubleBufferedArena.hpp`، `include/Engine/Memory/LinearArena.hpp`  
  **المشكلة:** `create<T>` ينشئ كائنات ذات destructors غير تافهة، لكن إعادة ضبط Arena لا تستدعي destructors ولا توجد قائمة destructors أو آلية تسجيل/إنهاء. الوثائق تحمّل المستهلك مسؤولية التدمير اليدوي فقط.  
  **اسم المشكلة:** عمر الكائنات غير مُدار داخل Arenas.  
  **المطلوب:** إضافة سياسة واضحة للكائنات المنشأة: إما منع/تقييد الأنواع غير القابلة للتدمير التافه، أو تسجيل destructors بترتيب عكسي وتنفيذها قبل reset، مع اختبار الاستثناءات وتعدد الإنشاءات.

- **الملف:** `include/Engine/Memory/Resources/ResourceManager.hpp`  
  **المشكلة:** عند فشل `free_.push_back(handle.index)` أثناء `destroy` يتم ابتلاع الاستثناء بعد إبطال الـslot وزيادة generation، ثم تعيد الدالة `true`. المورد حُذف فعلاً لكن خانته لا تعود إلى قائمة الخانات الحرة، فتتآكل سعة السجل تدريجياً دون إبلاغ المستهلك.  
  **اسم المشكلة:** فقدان خانة ResourceRegistry عند فشل إعادة التدوير.  
  **المطلوب:** تصميم قائمة حرة لا تحتاج تخصيصاً عند destroy (intrusive free-list أو بنية محجوزة مسبقاً)، أو إرجاع حالة تشخيصية دقيقة، واختبار فشل تخصيص metadata أثناء destroy.

- **الملف:** `include/Engine/Memory/Resources/ResourceManager.hpp`  
  **المشكلة:** الواجهة توفر `create/get/acquire/weak/lease/destroy/live_count` لكنها لا توفر تعداداً typed للموارد الحية أو لقطة Registry مفصلة، رغم أن README يطلب تعداد الموارد الحية وفق صلاحيات واضحة.  
  **اسم المشكلة:** غياب Resource Registry Enumeration/Snapshot.  
  **المطلوب:** إضافة snapshot آمنة ومتسقة للـhandles والأنواع والحالة، دون كشف مؤشرات خام أو الاحتفاظ بقفل السجل أثناء callbacks.

- **الملف:** `include/GPlatform/Scene/WorldResourceOwnership.hpp`  
  **المشكلة:** `Acquire` يزيد `entry.leases` قبل إنشاء Lease الذي ينسخ المفتاح النصي. إذا فشل نسخ المفتاح بتخصيص ذاكرة، يخرج الاستثناء ويبقى عداد leases مرتفعاً بلا Lease قادر على خفضه.  
  **اسم المشكلة:** تسرب عداد Lease عند فشل إنشاء المقبض.  
  **المطلوب:** إنشاء كل بيانات Lease القابلة للفشل قبل زيادة العداد، أو استخدام rollback guard، وإضافة اختبار fault injection لفشل تخصيص المفتاح.

- **الملف:** `include/GPlatform/Scene/WorldResourceOwnership.hpp`  
  **المشكلة:** `Lease::Reset` و`ReleaseWorldState` قد يحذفان Entry أثناء الإمساك بـ`state.mutex`. حذف Entry قد يشغل destructor المورد داخل القفل، بما يتيح deadlock أو إعادة دخول إلى مدير الملكية.  
  **اسم المشكلة:** استدعاء Destructors تحت قفل الملكية.  
  **المطلوب:** نقل `shared_ptr` أو Entries المنتهية إلى قائمة محلية تحت القفل ثم تدميرها بعد تحريره، واختبار destructor يعيد الدخول إلى مدير الملكية.

- **الملف:** `include/GPlatform/Scene/WorldResourceOwnership.hpp`  
  **المشكلة:** `Acquire` يتحقق من أن borrower يملك WorldId غير صفري فقط؛ لا يتحقق من أن العالم مسجل أو نشط أو أن الاستعارة مسموحة وفق سياسة صلاحيات.  
  **اسم المشكلة:** تحقق ناقص من هوية وصلاحية المستعير.  
  **المطلوب:** ربط مدير الملكية بسجل عوالم موثوق أو تمرير capability موثقة، ورفض العالم المنتهي أو غير المسجل، وتغطية حالات stale/foreign borrower.

- **الملف:** `include/GPlatform/Audio/FixedMemoryPool.hpp`  
  **المشكلة:** `Reset` يرفض تحرير التخزين عند وجود blocks قيد الاستخدام، لكن destructor يستدعي `CloseAndRelease` ويحرر التخزين بعد انتظار العمليات الجارية حتى لو بقيت blocks مستعارة. هذا يختلف عن ضمان Reset وقد يحول مؤشرات المستهلكين إلى dangling pointers.  
  **اسم المشكلة:** تحرير قسري لمخزن Audio مع Blocks مستعارة.  
  **المطلوب:** عقد إغلاق صريح يفرض quiescence وإرجاع جميع blocks، مع تشخيص/تأكيد فشل الإغلاق أو آلية ownership تمنع التدمير المبكر، واختبار shutdown مع outstanding blocks.

### B. الميزانيات والمحاسبة والتخصيص

- **الملف:** `include/Engine/Memory/EngineResourceGovernor.hpp`  
  **المشكلة:** يدعم النظام global/category limits والحجز الذري، لكنه لا يقدم حصصاً دنيا أو محجوزة للفئات الحرجة، ولا سياسات أولوية أو منع استنزاف فئة لأخرى إلا عبر حدود ثابتة يحددها المستهلك.  
  **اسم المشكلة:** غياب Reserved Quotas وMinimum Guarantees.  
  **المطلوب:** إضافة حصص محجوزة قابلة للضبط وآلية admission تضمن السعة للفئات الحرجة، مع تعريف تفاعلها مع الحد الكلي واختبارات التنافس.

- **الملف:** `include/Engine/Memory/EngineResourceGovernor.hpp`  
  **المشكلة:** الفئة غير المعرفة تُرفض، لكن لا توجد واجهة لإزالة فئة أو إعادة تهيئة مجموعة السياسات كعملية ذرية، ولا lifecycle واضح لتغيير السياسات أثناء التشغيل.  
  **اسم المشكلة:** دورة حياة سياسات الميزانية غير مكتملة.  
  **المطلوب:** إضافة تحديث/إزالة سياسة مع منع حذف فئة ذات حجوزات نشطة، وعمليات batch ذرية، ونتائج أخطاء صريحة.

- **الملف:** `include/Engine/Memory/MemoryManager.hpp`، `src/Memory/MemoryManager.cpp`  
  **المشكلة:** التخصيصات المصنفة تحفظ الحجم والمحاذاة والحجز، لكن لا تحفظ مصدر التخصيص أو النظام/المستأجر/المشروع أو tag/trace؛ كما أن المسار العام يستخدم فئة واحدة `general`.  
  **اسم المشكلة:** Attribution محدود للتخصيصات.  
  **المطلوب:** إضافة AllocationTag/OwnerId اختياري آمن، وقياسات حسب النظام/المشروع/المستأجر، مع سياسة تمنع تخزين بيانات حساسة.

- **الملف:** `include/Engine/Memory/MemoryManager.hpp`، `src/Memory/MemoryManager.cpp`  
  **المشكلة:** لا توجد واجهة تحرير/إزالة مستقلة لـPool ولا دورة حياة واضحة لإعادة تكوينه أو إغلاقه؛ المؤشرات الخام الناتجة من `pool()` و`arena()` لا تحمل lease يحميها من تدمير المدير.  
  **اسم المشكلة:** غياب Resource Lifetime API داخل MemoryManager.  
  **المطلوب:** إضافة handles/leases للـpools والـarenas أو توثيق قيد عمر صارم مع API إغلاق متزامن، ومنع بقاء مؤشر بعد انتهاء المدير.

- **الملف:** `include/Engine/Memory/MemoryManager.hpp`، `src/Memory/MemoryManager.cpp`  
  **المشكلة:** لا توجد حالة تشغيل/إيقاف للمدير. يمكن استمرار قبول تخصيصات جديدة حتى لحظة التدمير، ولا توجد مرحلة توقف admission ثم انتظار المستخدمين ثم تحرير الموارد كما يطلب README.  
  **اسم المشكلة:** غياب MemoryManager Lifecycle State Machine.  
  **المطلوب:** إضافة حالات Uninitialized/Running/Stopping/Stopped، ورفض تخصيصات جديدة بعد بدء الإغلاق، وعدّاد عمليات/leases قيد الاستخدام، وShutdown قابل للتكرار وآمن.

- **الملف:** `include/Engine/Memory/MemoryErrors.hpp`  
  **المشكلة:** MemoryErrorCode محدود إلى InvalidArgument/AlreadyExists/BudgetExceeded/OutOfMemory/Internal، ولا يميز نفاد Pool أو metadata أو handle قديم أو فشل upstream أو allocator mismatch. كما أن مسارات كثيرة تعيد nullptr فقط.  
  **اسم المشكلة:** تصنيف أخطاء الذاكرة غير كافٍ.  
  **المطلوب:** توحيد Failure Result مع رموز دقيقة وسياق آمن، والإبقاء على bad_alloc حيث يفرض معيار C++ ذلك، واختبار كل سبب فشل.

- **الملف:** `include/Engine/Memory/MemoryConfig.hpp`  
  **المشكلة:** `valid()` يتحقق فقط من أن max_resource_count لا يتجاوز UINT32_MAX؛ لا توجد سياسة تحقق موحدة لبقية الإعدادات أو خيارات diagnostics أو حدود الفئات أو استراتيجية الضغط.  
  **اسم المشكلة:** تحقق MemoryConfig جزئي.  
  **المطلوب:** توسيع التحقق إلى جميع الحقول والسياسات، وإرجاع قائمة أخطاء إعدادات قبل إنشاء أي مورد، مع اختبار الحدود والقيم المتعارضة.

### C. المخصصات وPMR والتوافق

- **الملف:** `include/Engine/Memory/Allocator.hpp`، `src/Memory/Allocator.cpp`  
  **المشكلة:** `TrackingAllocator` و`BudgetAllocator` و`GovernedAllocator` تستدعي `upstream_.deallocate` أثناء الإمساك بقفلها في destructors. وبما أن upstream واجهة قابلة للحقن، فقد ينفذ كوداً يعيد الدخول أو يحجب الخيط.  
  **اسم المشكلة:** استدعاء Allocator خارجي تحت القفل.  
  **المطلوب:** نقل سجلات التخصيص إلى حاوية محلية تحت القفل ثم التحرير خارجه، وتطبيق القاعدة نفسها على جميع wrappers.

- **الملف:** `src/Memory/Allocator.cpp`  
  **المشكلة:** `GuardedAllocator` يستدعي upstream deallocate تحت mutex في destructor وبعض مسارات الفشل/التكرار، ويجعل تشخيص double-free يعتمد على بقاء العنوان في `freed_`؛ بعد إخراج block من quarantine يصبح العنوان InvalidFree بدلاً من DoubleFree.  
  **اسم المشكلة:** قفل GuardedAllocator وتصنيف التحرير المزدوج غير المستقر.  
  **المطلوب:** فصل تحرير upstream عن القفل، وتحديد سياسة احتفاظ bounded لتاريخ العناوين أو توثيق حدود كشف double-free، واختبار العنوان بعد إخلاء quarantine وإعادة استخدامه.

- **الملف:** `include/Engine/Memory/Allocator.hpp`، `src/Memory/Allocator.cpp`  
  **المشكلة:** `PoolAllocator` يقبل فقط محاذاة حتى `alignof(max_align_t)`، ويرفض أي طلب أعلى حتى لو كان ممكناً تخصيصه من upstream؛ ولا توجد فئات أحجام متعددة أو سياسة fallback موثقة.  
  **اسم المشكلة:** Pool محدود بالمحاذاة وفئة حجم واحدة.  
  **المطلوب:** إما توفير pools حسب فئات المحاذاة/الأحجام، أو عقد صريح مع fallback اختياري محكوم بالميزانية، مع قياس fragmentation والرفض.

- **الملف:** `include/Engine/Memory/PmrMemoryResource.hpp`  
  **المشكلة:** Adapter يوفر PMR أساسياً، لكن لا توجد اختبارات شاملة لسلوك المساواة بين موارد متعددة تشترك في allocator واحد، ولا اختبار دورة حياة containers المنقولة بين موارد مختلفة أو allocator propagation.  
  **اسم المشكلة:** تغطية PMR Contract غير مكتملة.  
  **المطلوب:** إضافة اختبارات مساواة/عدم مساواة وcopy/move/swap/reallocation وcontainer destruction بعد عمر adapter، وتوثيق أن المساواة identity-based عمداً.

- **الملف:** `include/Engine/Memory/Resources/ResourceManager.hpp`  
  **المشكلة:** `SharedMemoryResourceAllocator` لا يقدم تحققاً دفاعياً من مورد PMR فارغ في constructor العام، كما لا يوضح عقد allocator propagation بصورة مستقلة عن ResourceManager.  
  **اسم المشكلة:** عقد Shared PMR Allocator غير محكم.  
  **المطلوب:** حصر إنشاء allocator في مسار يضمن resource غير فارغ أو رفض null صراحة، وإضافة اختبارات allocator traits والنقل والتبديل.

- **الملف:** `CMakeLists.txt`، `cmake/EngineMemoryConfig.cmake.in`، `cmake/EngineMemoryVersion.cmake.in`  
  **المشكلة:** توجد حزمة install/export واختبار مستهلك خارجي، لكن يلزم التحقق الفعلي من dependency discovery ونسخة الحزمة وتوافقها على منصات ومولدات مختلفة؛ الفحص الحالي لا يثبت نجاح تثبيت/استهلاك خارجي.  
  **اسم المشكلة:** Package Compatibility غير مثبتة تنفيذياً.  
  **المطلوب:** جعل اختبار PackageInstall جزءاً من CTest بشكل صريح، وتشغيله على Windows/Linux ومترجمين مدعومين، والتحقق من version compatibility وdependency closure.

### D. التشخيص والضغط والأداء

- **الملف:** `include/Engine/Memory/Allocator.hpp`، `include/Engine/Memory/EngineResourceGovernor.hpp`  
  **المشكلة:** القياسات الحالية تركز على bytes الحالية والذروة والحجوزات والرفض وبعض بيانات Pool؛ لا توجد توزيعات latency أو P50/P95/P99 أو throughput حسب الفئة/المخصص أو fragmentation أو allocation-size histogram.  
  **اسم المشكلة:** Observability وPerformance Metrics ناقصة.  
  **المطلوب:** إضافة counters/histograms قابلة للتعطيل، وقياس زمن allocate/deallocate والتنافس والتجزئة والذاكرة المحتجزة وmetadata، مع snapshots متسقة.

- **الملف:** `include/Engine/Memory/MemoryConfig.hpp`، `include/Engine/Memory/Allocator.hpp`  
  **المشكلة:** الملف يصرح صراحة أن مفاتيح diagnostics غير موجودة حتى توصيل سلوكها؛ لا توجد سياسة موحدة لمستويات التتبع أو عينات stack/source أو كشف التسربات حسب العمر.  
  **اسم المشكلة:** Diagnostics Configuration غير منفذة.  
  **المطلوب:** إضافة إعدادات Release/Development/Debug، sampling وحدود metadata، وتحديد ما يجمع افتراضياً وما يتطلب opt-in.

- **الملف:** `src/Memory/Allocator.cpp`  
  **المشكلة:** GuardedAllocator يوفر canaries وfreed pattern وquarantine، لكنه لا يغطي كل أنواع أخطاء الذاكرة ولا يعوض ASan/TSan/UBSan؛ كما أن عدادات violations لا تستخدم saturation وقد تلتف.  
  **اسم المشكلة:** Guarded Diagnostics محدودة وقابلة لالتفاف العدادات.  
  **المطلوب:** تشبيع العدادات، وتوثيق حدود الحماية، وربط أوضاع الاختبار بالـsanitizers، واختبار الضغط على metadata وquarantine.

- **الملف:** `Benchmarks/MemoryBenchmark.cpp`  
  **المشكلة:** Benchmark واحد لمسار BudgetAllocator فوق Heap، بحجم متغير ثابت النمط، ولا يقارن Heap/Pool/Arena/PMR/Governed/Tracking/Guarded أو حمل متعدد الخيوط أو أحجام ومحاذاة متنوعة. لا ينتج سوى throughput وpeak bytes.  
  **اسم المشكلة:** Benchmark Suite غير ممثلة للأحمال.  
  **المطلوب:** بناء suite قابلة لإعادة الإنتاج تشمل أحمالاً صغيرة/كبيرة ومختلطة ومتزامنة، وقياس latency percentiles وthroughput والذاكرة والـfragmentation، مع توثيق الجهاز والمترجم والإعدادات.

- **الملف:** `Tests/Unit/MemoryModuleTests.cpp`، `Tests/Unit/MemoryFailureRecoveryTests.cpp`، `Tests/Integration/EngineResourceGovernanceTests.cpp`  
  **المشكلة:** توجد اختبارات مفيدة للتنافس والحجز وفشل upstream وPMR، لكن لا تظهر تغطية كافية لفشل metadata في كل خطوة مركبة، أو ABA/استنفاد generation، أو marker من Arena أخرى، أو destructor reentrancy في WorldResourceOwnership، أو إغلاق المدير مع مستخدمين نشطين.  
  **اسم المشكلة:** Failure Injection وLifetime Edge Cases ناقصة.  
  **المطلوب:** إضافة fault injection لكل تخصيص metadata، واختبارات ABA/generation exhaustion وcross-arena marker وreentrant destructors وshutdown races.

### E. الاختبارات والبناء والتكامل

- **الملف:** `CMakeLists.txt`  
  **المشكلة:** ملف CMake المحلي يسجل اختبارات Unit وSecurity وMemoryIntegration، لكنه لا يسجل `Tests/Integration/EngineResourceGovernanceTests.cpp` ولا `Tests/Integration/WorldResourceOwnershipTests.cpp` ضمن أهداف الاختبار في هذا الملف. وجود المصدر وحده لا يعني أنه يُبنى أو يُشغّل من هذا الهدف.  
  **اسم المشكلة:** Integration Tests غير موصولة بهدف الاختبار المحلي.  
  **المطلوب:** إضافة executable/CTest لكل اختبار تكامل أو إثبات تسجيله من مستوى أعلى، وإزالة أي التباس بين الاختبارات الموجودة والاختبارات المنفذة فعلياً.

- **الملف:** `CMakeLists.txt`، `Tests/PackageInstall/RunPackageInstallTest.cmake`  
  **المشكلة:** سكربت اختبار الحزمة موجود ويثبت مبدئياً مسار install ثم configure/build/CTest لمستهلك خارجي، لكن CMakeLists المحلي لا يربطه عبر `add_test`.  
  **اسم المشكلة:** Package Install Test غير قابل للتشغيل عبر CTest المحلي.  
  **المطلوب:** تسجيله كاختبار CTest مع تمرير generator/config/platform/toolset ومسارات build الصحيحة، ثم التحقق من تشغيله فعلياً.

- **الملف:** `CMakeLists.txt`  
  **المشكلة:** لا يظهر هدف benchmark أو خيار واضح لبنائه وتشغيله، رغم وجود مصدر Benchmark.  
  **اسم المشكلة:** Benchmark Target غير مدمج في نظام البناء.  
  **المطلوب:** إضافة خيار مستقل مثل `GPLATFORM_BUILD_BENCHMARKS` وربط executable دون إدخاله في اختبارات الزمن الحساسة.

- **الملف:** `CMakeLists.txt`، `Tests/Security/MemorySafetyTests.cpp`، `Tests/Security/MemorySecurityTests.cpp`  
  **المشكلة:** اختبارات الأمن الحالية تعتمد أساساً على assertions واختبارات مباشرة صغيرة؛ لا توجد في هذا المجلد إعدادات sanitizer أو stress/fuzz harness مخصصة للـallocators والـregistry.  
  **اسم المشكلة:** Memory Fuzzing وSanitizer Matrix غائبة.  
  **المطلوب:** إضافة أهداف fuzz/property tests عند توفر الأدوات، ومصفوفة ASan/UBSan/TSan، وتشغيل اختبارات طويلة للتنافس والضغط على حدود السعة.

- **الملف:** `include/GPlatform/Audio/FixedMemoryPool.hpp`، `include/GPlatform/Scene/WorldResourceOwnership.hpp`، `include/Engine/Memory/Resources/ResourceManager.hpp`  
  **المشكلة:** توجد ثلاثة نماذج ملكية متجاورة: FixedMemoryPool بإدارة blocks، WorldResourceOwnership بملكية world/leases، وResourceManager بمقابض typed ومراجع قوية/ضعيفة. لا يحدد README أو API الحالي عقد الربط بينها بصورة تنفيذية موحدة، ولا يوضح متى يستخدم المستهلك كل نموذج.  
  **اسم المشكلة:** تشتت عقود ملكية الموارد.  
  **المطلوب:** توثيق حدود كل نموذج، وتحديد ما إذا كان WorldResourceOwnership طبقة تكامل مستقلة أم واجهة فوق ResourceManager، ومنع ازدواجية العدّ أو تضارب عمر المورد.

- **الملف:** `README.md`  
  **المشكلة:** README يصف الرؤية النهائية بصورة شاملة، لكنه يصرح في نهايته أنه ليس تقريراً عن حالة التنفيذ؛ لا توجد مصفوفة تربط كل متطلب بالملف/الواجهة/الاختبار/حالة التنفيذ.  
  **اسم المشكلة:** غياب Traceability Matrix بين الرؤية والتنفيذ.  
  **المطلوب:** إضافة جدول منفصل أو وثيقة Implementation Status تربط متطلبات الأقسام 6–25 بالواجهات والتنفيذ والاختبارات، مع حالة صريحة: Implemented / Partial / Missing / Verified.

## 3. التقييم الإجمالي

- **موجود فعلياً:** Heap/Linear/Stack/Frame/DoubleBuffered/ThreadLocal allocators، PoolAllocator، Budget/Tracking/Governed/Guarded wrappers، global/category reservations، PMR adapter، typed ResourceHandle، ResourceRef/WeakResourceRef/Lease، ResourceManager، FixedMemoryPool للصوت، تكامل ملكية العالم، وحزمة CMake أولية.
- **موجود جزئياً:** قياس الاستهلاك والذروة، إدارة الفشل، سلامة التزامن، تشخيص فساد الذاكرة، تكامل PMR، حوكمة الفئات، التكامل مع الأنظمة الأعلى، واختبارات الحزمة.
- **ناقص أو غير مثبت:** lifecycle state machine للمدير، quotas محجوزة للفئات، سياسة recovery قابلة للتفويض، enumeration/snapshots للسجل، attribution تفصيلي، قياسات percentiles/fragmentation، مصفوفة sanitizer/fuzz، benchmark suite، واختبارات package/integration الموصولة والمشغلة فعلياً.
- **الحكم:** النظام يحتوي أساساً تنفيذياً حقيقياً وليس مجرد هياكل فارغة، لكنه لا يحقق بعد جميع معايير README كمنتج ذاكرة وموارد إنتاجي مكتمل. أخطر النقاط المباشرة التي تستحق الإصلاح أولاً هي: destructors تحت الأقفال في WorldResourceOwnership/wrappers، Marker غير مربوط بهوية Arena، تسرب عداد Lease عند فشل Acquire، وإغلاق FixedMemoryPool مع blocks مستعارة.

## 4. ترتيب الإصلاح المقترح

1. إصلاح أخطاء الملكية والعمر وإعادة الدخول المذكورة في القسم A، وإضافة اختبارات regression لها.
2. إكمال دورة حياة MemoryManager وResourceManager وإزالة المؤشرات الخام غير المحمية حيث يلزم.
3. تقوية حوكمة الميزانيات وتصنيف الأخطاء وattribution.
4. ربط جميع اختبارات Integration وPackageInstall وBenchmark بنظام البناء.
5. إضافة sanitizer/fuzz/benchmark matrix ثم توثيق نتائج تشغيل فعلية لكل منصة مدعومة.

> هذا التقرير يسجل عيوباً وفجوات مستندة إلى المصدر الذي تمت مراجعته. لا يعني وجود اختبار في الشجرة أنه اجتاز التشغيل، ولا يعني وجود واجهة أن عقدها اكتمل.


## 5. سجل الإصلاحات الفعلية اللاحقة للتقرير

تم تنفيذ الإصلاحات التالية على `main`، ولا تُعد بقية فجوات التقرير محلولة بمجرد تسجيل هذه البنود:

- **`include/Engine/Memory/Arena/StackArena.hpp`**  
  **الحالة:** تم الإصلاح.  
  **المشكلة المعالجة:** Marker بلا هوية مالك / Cross-Arena Marker Rewind.  
  **التغيير:** أصبح Marker يحمل هوية Arena وجيلها؛ يرفض `rewind` العلامات الأجنبية والقديمة بعد `reset`. توليد الهوية لا يلتف إلى قيمة مستخدمة بعد نفاد المجال.

- **`Tests/Unit/MemoryModuleTests.cpp`**  
  **الحالة:** أضيف اختبار انحدار، ولم يُشغّل بعد.  
  **المشكلة المعالجة:** قبول marker من Arena أخرى أو من جيل سابق.  
  **التغيير:** تغطية رفض marker أجنبي وmarker قديم بعد reset، مع تحديث علامة الأساس لاختبار ArenaScope.

- **`include/GPlatform/Scene/WorldResourceOwnership.hpp`**  
  **الحالة:** تم الإصلاح.  
  **المشكلة المعالجة:** استدعاء destructors وتحرير ذاكرة المفاتيح تحت قفل الملكية، وتسرب عداد Lease إذا فشل نسخ مفتاحه.  
  **التغيير:** تجهيز نسخة المفتاح والمقبض قبل زيادة lease count، واستخدام node extraction لنقل Entry خارج الخريطة تحت القفل ثم تدمير المورد خارج القفل. يعالج ReleaseWorld جميع Entries دون إسقاط الموارد اللاحقة عند وجود موارد ذات leases نشطة.

- **`Tests/Integration/WorldResourceOwnershipTests.cpp`**  
  **الحالة:** أضيف اختبار انحدار، ولم يُشغّل بعد.  
  **المشكلة المعالجة:** Deadlock بسبب destructor يعيد الدخول إلى ResourceCount أثناء تحرير العالم أو آخر Lease.  
  **التغيير:** إضافة موارد ذات destructors تعيد الدخول إلى مدير الملكية، والتحقق من مساري التحرير الفوري والمؤجل.

- **`CMakeLists.txt`**  
  **الحالة:** أضيف تسجيل اختبار تكامل.  
  **المشكلة المعالجة:** WorldResourceOwnership integration source غير موصول بهدف CTest المحلي.  
  **التغيير:** إضافة executable وCTest target مع مسار ترويسات المشروع. يلزم تأكيد نجاح البناء والتشغيل فعلياً.

- **`include/Engine/Memory/Resources/ResourceManager.hpp`**  
  **الحالة:** تم الإصلاح.  
  **المشكلة المعالجة:** فقدان slot عند فشل تخصيص `free_.push_back` أثناء `destroy`.  
  **التغيير:** استبدال vector الحرة بقائمة حرة intrusive عبر `Slot::next_free` و`free_head_`. أصبح `destroy` لا يحتاج تخصيصاً لإعادة تدوير slot، مع إبقاء الخانات التي استنفدت generation خارج القائمة.

- **`include/GPlatform/Audio/FixedMemoryPool.hpp`**  
  **الحالة:** تم تشديد عقد الإغلاق.  
  **المشكلة المعالجة:** تحرير backing storage مع وجود blocks مستعارة.  
  **التغيير:** ينتظر destructor خروج العمليات الجارية، ثم ينهي العملية عبر `std::terminate` إذا بقيت blocks مستعارة، بدلاً من إحداث dangling pointers بصمت. يظل `Reset()` هو المسار القابل للفحص الذي يعيد `false` عند وجود blocks قيد الاستخدام.

- **`README.md`**  
  **الحالة:** تم تحديث العقد.  
  **المشكلة المعالجة:** عدم توثيق شروط عمر Marker وإغلاق FixedMemoryPool وإعادة تدوير ResourceManager.  
  **التغيير:** إضافة قسم 26 يشرح هذه الشروط وآلية الإغلاق الآمن.

### حالة التحقق بعد الإصلاحات

- تم التحقق من نجاح كل عمليات الكتابة بإعادة جلب الملفات من GitHub بعد تحديثها.
- لم يتم تشغيل CMake أو CTest أو sanitizers أو benchmarks في هذه الجولة؛ لا توجد نتيجة بناء أو اختبار ناجحة مدعاة هنا.
- لم يتم تشغيل GitHub Actions أو أي workflow.
- ما زالت عناصر التقرير الأخرى، ومنها lifecycle الكامل لـMemoryManager، وReserved Quotas، والقياسات التفصيلية، وsanitizer/fuzz matrix، وbenchmark suite، بحاجة إلى تنفيذ مستقل.


### تحديث متابعة الإصلاحات

- **`include/Engine/Memory/Resources/ResourceManager.hpp`**  
  **الحالة:** تم الإصلاح واختبار الانحدار مضاف.  
  **التفصيل:** استُبدلت قائمة `free_` الديناميكية بقائمة intrusive داخل `Slot`، لذلك لا ينفذ `destroy()` أي تخصيص metadata. اختبار `MemoryFailureRecoveryTests.cpp` يفرض فشل تخصيص PMR التالي أثناء التدمير ثم يتحقق من إعادة استخدام index نفسه بجيل جديد.

- **`src/Memory/Allocator.cpp`**  
  **الحالة:** تم إصلاح مسارات destructors.  
  **التفصيل:** destructors الخاصة بـTrackingAllocator وBudgetAllocator وGovernedAllocator وGuardedAllocator تنقل سجلات التخصيص إلى حاويات محلية تحت القفل، ثم تستدعي upstream deallocate بعد تحرير القفل. هذا يمنع إعادة الدخول من allocator خارجي إلى wrapper أثناء امتلاك mutex الداخلي.

- **`Tests/Unit/MemoryFailureRecoveryTests.cpp`**  
  **الحالة:** أضيفت اختبارات انحدار، ولم تُشغّل بعد.  
  **التفصيل:** إضافة ReentrantAllocator يستدعي callback من deallocate، والـcallback يستعلم من wrapper نفسه أثناء destructor. الاختبارات تغطي Tracking/Budget/Governed/Guarded وتغطي كذلك إعادة تدوير ResourceManager عند فشل PMR.

- **`include/GPlatform/Audio/FixedMemoryPool.hpp`**  
  **الحالة:** تم تشديد الإغلاق، لكن اختبار destructor-fail-fast subprocess غير مضاف.  
  **التفصيل:** destructor لا يحرر backing storage إذا بقيت blocks مستعارة، بل ينهي العملية لمنع dangling pointers. اختبار Reset الرافض مع outstanding blocks موجود مسبقاً؛ يلزم اختبار death مستقل لكل منصة لإثبات سلوك destructor.

- **`CMakeLists.txt`**  
  **الحالة:** أضيف هدف WorldResourceOwnership integration test مع مسارات ترويسات WorldLifecycleManager وSystemScheduler وECSWorld وEventBus.  
  **التفصيل:** ما زال يلزم تشغيل configure/build/CTest للتأكد من dependency closure ومن أن جميع الرموز المطلوبة متاحة في target المحلي.


- **`include/Engine/Memory/MemoryManager.hpp`، `src/Memory/MemoryManager.cpp`، `include/Engine/Memory/MemoryErrors.hpp`**  
  **الحالة:** تم تنفيذ Lifecycle admission barrier.  
  **المشكلة المعالجة:** غياب حالات إيقاف واضحة وقبول تخصيصات جديدة أثناء الإغلاق.  
  **التغيير:** إضافة الحالات Running/Stopping/Stopped، وعداد عمليات مع OperationGuard، و`Shutdown()` idempotent ينتظر العمليات المقبولة قبل التحول إلى Stopped. بعد الإغلاق تُرفض التخصيصات وإنشاء pools/arenas وتغييرات الميزانية برمز ShuttingDown، بينما تبقى deallocation متاحة لتنظيف الموارد القائمة. يحتفظ Shutdown بالـarenas والـpools حتى destructor كي لا يبطل المؤشرات الخام قبل نهاية عمر المدير.

- **`Tests/Unit/MemoryModuleTests.cpp`**  
  **الحالة:** أضيف اختبار lifecycle، ولم يُشغّل بعد.  
  **المشكلة المعالجة:** قبول تخصيصات أو موارد جديدة بعد إغلاق المدير.  
  **التغيير:** اختبار idempotency، ورفض allocation/create_arena/create_pool وتغيير الميزانية بعد Shutdown، مع السماح بتحرير allocation سابق.

- **`include/Engine/Memory/Resources/ResourceManager.hpp`**  
  **الحالة:** تم إحكام Shared PMR allocator.  
  **المشكلة المعالجة:** dereference لمورد PMR فارغ عند استدعاء allocator مباشرة.  
  **التغيير:** constructor يرفض shared_ptr فارغاً برمز AllocationError.

- **`Tests/Unit/MemoryModuleTests.cpp`**  
  **الحالة:** أضيف اختبار null PMR rejection، ولم يُشغّل بعد.  
  **المشكلة المعالجة:** SharedMemoryResourceAllocator بدون memory_resource صالح.

- **`src/Memory/Allocator.cpp`**  
  **الحالة:** تم نقل cleanup في destructors خارج mutex الداخلي.  
  **المشكلة المعالجة:** allocator upstream يعيد الدخول إلى wrapper أثناء cleanup.  
  **التغيير:** Tracking/Budget/Governed/Guarded destructors تنقل سجلاتها إلى حاويات محلية ثم تحرر upstream allocations بعد فك القفل.

- **`Tests/Unit/MemoryFailureRecoveryTests.cpp`**  
  **الحالة:** أضيفت اختبارات reentrancy، ولم تُشغّل بعد.  
  **المشكلة المعالجة:** deadlock في destructors عند callback upstream يعيد استدعاء query على wrapper.

- **قيد متبقٍ:** ما زال عقد `MemoryManager` يعتمد على quiescence من المستهلكين الذين يحتفظون بمؤشرات خام إلى arenas/pools قبل destructor. كما أن shutdown لا ينهي ملكية هذه المؤشرات عبر handles/leases بعد؛ لذلك لا أعتبر مشكلة raw-pointer lifetime محلولة بالكامل.


- **`include/Engine/Memory/MemoryManager.hpp`، `src/Memory/MemoryManager.cpp`**  
  **الحالة:** تم توسيع lifecycle barrier ليشمل عمليات التنظيف التي تبدأ أثناء Running/Stopping.  
  **المشكلة المعالجة:** عدم تنسيق تحرير الموارد الجارية مع انتقال المدير إلى Stopped.  
  **التغيير:** cleanup operations التي تبدأ قبل اكتمال Shutdown تدخل عداد العمليات، ويوقظ آخر خروج شرط الانتظار تحت lifecycle mutex لتجنب lost wakeup. بعد Stopped تبقى عمليات التحرير مسموحة ما دام المدير حياً؛ تدمير المدير بالتزامن مع أي API call ممنوع.

- **`Tests/Unit/MemoryModuleTests.cpp`**  
  **الحالة:** أضيف اختبار تنافس بين خيط تخصيص/تحرير وخيط Shutdown، ولم يُشغّل بعد.  
  **المشكلة المعالجة:** سباق الإغلاق مع تخصيصات متكررة.

- **`src/Memory/MemoryManager.cpp`**  
  **الحالة:** تم إصلاح استدعاء upstream deallocate داخل categorized allocation lock.  
  **المشكلة المعالجة:** callback من heap/upstream أثناء امتلاك categorized mutex.  
  **التغيير:** نتيجة إدراج السجل تُحفظ ثم ينفذ التحرير بعد فك القفل عند فشل الإدراج.

- **`CMakeLists.txt`**  
  **الحالة:** هدف WorldResourceOwnership مشروط بوجود وحدات ECSWorld/SystemScheduler/EventBus في المستودع.  
  **المشكلة المعالجة:** كسر بناء حزمة MemoryResources المستقلة بسبب اعتماد اختبار تكامل على وحدات خارج الحزمة.

- **`src/Memory/MemoryManager.cpp`، `Tests/Unit/MemoryModuleTests.cpp`**  
  **الحالة:** تم إغلاق واجهات الحصول على المؤشرات الجديدة بعد Shutdown، مع إبقاء إعادة الكتل مسموحة.  
  **المشكلة المعالجة:** الحصول على borrowed pool/arena pointer جديد بعد توقف المدير.  
  **التغيير:** `pool()` و`arena()` يرفضان الطلب بعد بدء الإغلاق، و`deallocate_to_pool()` يبحث عن pool داخلياً حتى يسمح بإرجاع block بعد Shutdown. الاختبار يغطي رفض lookup/allocation مع نجاح إعادة block. المؤشرات الخام التي سبق تسليمها لا يمكن إبطالها بأمان، ويظل التزام المستهلك بالتوقف عن استخدامها قبل التدمير قيداً موثقاً.

- **`include/Engine/Memory/Allocator.hpp`، `src/Memory/Allocator.cpp`**  
  **الحالة:** تم إصلاح مسارات quarantine التي كانت تستدعي upstream تحت mutex.  
  **المشكلة المعالجة:** GuardedAllocator upstream callback deadlock أثناء eviction/drain/limit reduction.  
  **التغيير:** فصل `take_oldest()` عن التحرير الفعلي، ثم تنفيذ upstream deallocate خارج القفل في allocate/deallocate/set_quarantine_limit/drain_quarantine/destructor. أضيف تشبيع لعدادات violations وحماية من overflow في quarantine/live-byte accounting وعنوان بداية block.

- **`Tests/Unit/MemoryFailureRecoveryTests.cpp`**  
  **الحالة:** أضيفت اختبارات reentrant quarantine paths، ولم تُشغّل بعد.  
  **المشكلة المعالجة:** إعادة دخول upstream إلى `GuardedAllocator::stats()` أثناء تحرير quarantine.

- **`include/Engine/Memory/Resources/ResourceManager.hpp`**  
  **الحالة:** تم إصلاح ترتيب teardown.  
  **المشكلة المعالجة:** Resource destructor قد يعيد الدخول إلى ResourceManager بعد تدمير mutex بسبب ترتيب تدمير الأعضاء.  
  **التغيير:** destructor ينقل slots إلى PMR vector محلية تستخدم المورد نفسه، ويغلق create قبل نقلها، ثم تُدمّر الكائنات خارج القفل وقبل بدء تدمير mutex وPMR owner.

- **`Tests/Unit/MemoryModuleTests.cpp`**  
  **الحالة:** أضيف اختبار reentrant teardown، ولم يُشغّل بعد.  
  **المشكلة المعالجة:** تدمير ResourceManager مع كائن حي يستعلم من live_count داخل destructor.


### متابعة تنفيذ الفجوات الأربع

- **الملف:** `include/Engine/Memory/MemoryManager.hpp` و`src/Memory/MemoryManager.cpp` و`Tests/Unit/MemoryModuleTests.cpp`  
  **اسم المشكلة:** Raw Arena/Pool Borrowing Without Lifetime Lease.  
  **التغيير الفعلي:** إضافة `ArenaLease` و`PoolLease` عبر قالب `ResourceLease<T>` غير قابل للنسخ وقابل للنقل. الحصول على lease يدخل عملية طويلة العمر في حاجز MemoryManager؛ تحريره يخرج العملية. بالتالي ينتظر `Shutdown()` وتدمير المدير انتهاء جميع leases قبل تحرير arena/pool. تمت إضافة `lease_arena()` و`lease_pool()` ووسم `arena()` و`pool()` الخامين deprecated. أضيف اختبار يحجز lease على arena وpool ويتحقق من بقاء Shutdown في Stopping إلى حين تحرير الاثنين.  
  **الحالة:** التنفيذ واختبار الانحدار مضافان، لكن لم يُشغّل البناء أو الاختبار بعد. يبقى على المستهلك تحرير lease قبل استدعاء Shutdown على الخيط نفسه، وإلا ينتظر حاجز الإغلاق عمداً.

- **الملف:** `Tests/Unit/FixedMemoryPoolTests.cpp`  
  **اسم المشكلة:** Missing Destructor Fail-Fast Subprocess Test.  
  **التغيير الفعلي:** إضافة child mode إلى الاختبار نفسه؛ ينشئ FixedMemoryPool ويستعير block ثم ينتهي نطاقه دون Release، ويُشغّل parent executable كعملية فرعية ويتحقق من رمز خروج غير صفري. إذا فشل Initialize أو TryAcquire في child فإنه يرجع صفراً حتى لا يُقبل الفشل غير المتوقع كنجاح للاختبار.  
  **الحالة:** الاختبار أضيف، ولم يُشغّل بعد. يلزم تأكيد سلوك system() والرمز غير الصفري على Windows وLinux/macOS ضمن المنصات المستهدفة.

- **الملف:** `include/GPlatform/Scene/WorldResourceOwnership.hpp` و`Tests/Integration/WorldResourceOwnershipTests.cpp`  
  **اسم المشكلة:** Borrower World Identity Not Authenticated.  
  **التغيير الفعلي:** إضافة سجل `worldId -> World object address` داخل حالة الملكية، وواجهتي `RegisterWorld` و`IsRegisteredWorld` و`UnregisterWorld`. يسجل RegisterOwner المالك تلقائياً. يرفض Acquire المستعير غير المسجل أو كائن World مختلفاً حتى لو قدم هوية رقمية مطابقة. إزالة التسجيل تسحب صلاحية الاقتناءات الجديدة وتحرر الموارد المملوكة لذلك العالم، دون إبطال leases قائمة. أضيفت حالات اختبار للمستعير غير المسجل وإلغاء التسجيل.
  **الحالة:** التنفيذ واختبارات الانحدار مضافة، ولم تُشغّل بعد. يلزم مراجعة كل مستهلك لـAcquire للتأكد من تسجيل عالم المستعير وربط UnregisterWorld بدورة حياته.

- **الملف:** `include/Engine/Memory/EngineResourceGovernor.hpp` و`include/Engine/Memory/MemoryManager.hpp` و`src/Memory/MemoryManager.cpp` و`Tests/Unit/MemoryModuleTests.cpp`  
  **اسم المشكلة:** No Protected Reserved Quotas.  
  **التغيير الفعلي:** إضافة reserved quota لكل فئة عبر `set_category_reserved_quota`. يمنع governor الفئات الأخرى من استهلاك الجزء غير المستخدم من الحصة المحمية، ويسمح للفئة المالكة باستهلاك حصتها. يرفض ضبط حصة لا تتسع لها الميزانية المتاحة، ويمنع خفض الحد العام أو حد الفئة دون احترام الحجوزات والاستخدام الحالي. إتاحة الواجهة أيضاً من MemoryManager. أضيفت اختبارات عزل الحصة وحالة الاستهلاك الكامل.
  **الحالة:** التنفيذ واختبارات الانحدار مضافة، ولم تُشغّل بعد. لم تنفذ بعد واجهة إعداد quotas عبر MemoryConfig أو سياسة إعادة توزيع ديناميكية للحصص.

- **الملفات المطلوبة المتبقية:** قياسات تفصيلية مع توزيع latency وP50/P95/P99، fragmentation وmetadata attribution؛ Fuzz/property harness؛ sanitizer matrix قابلة للتشغيل على المترجمات والمنصات المدعومة؛ وBenchmark Suite بأحمال ممثلة ونتائج baseline قابلة لإعادة الإنتاج. لم تُنفذ هذه العناصر في هذه الجولة، ولا يجوز وصفها بأنها مكتملة.

### التحقق والرفع لهذه الجولة

- تم إرسال تغييرات الملفات عبر GitHub Contents API إلى الفرع `main`، لكن يلزم إعادة جلب الملفات ومقارنة commits للتحقق من الحالة النهائية.
- لم يتم تشغيل CMake أو CTest أو fuzzers أو sanitizers أو benchmarks؛ لذلك لا توجد نتائج نجاح تشغيل مدعاة.
- لم يتم تشغيل GitHub Actions أو أي workflow.


- **الملف:** `include/Engine/Memory/MemoryManager.hpp` و`src/Memory/MemoryManager.cpp` و`Tests/Unit/MemoryModuleTests.cpp`  
  **اسم المشكلة:** Missing Detailed Allocation Latency and Percentile Diagnostics.  
  **التغيير الفعلي:** إضافة DiagnosticsSnapshot مع قياسات تخصيص/تحرير اختيارية، وعدد فشل التخصيص، والموارد الحية والبايتات والذروة ولقطة فئات governor. أضيف histogram ثابت من 64 خانة لوغاريتمية لحساب P50/P95/P99 دون تخصيص metadata في مسار القياس. القياس معطل افتراضياً ويمكن تفعيله صراحة. أضيف اختبار يراجع وجود العينات وترتيب percentiles وعدد حالات الفشل.  
  **الحدود:** قيم percentiles حدود عليا تقريبية للخانات وليست latency خاماً دقيقة. ما زال fragmentation وRSS وmetadata attribution التفصيلي لكل allocator غير منفذ.

- **الملف:** `Tests/Fuzz/MemoryResourcesFuzz.cpp` و`CMakeLists.txt`  
  **اسم المشكلة:** Missing Property/Fuzz Harness.  
  **التغيير الفعلي:** إضافة libFuzzer harness يغذي StackArena وResourceManager وEngineResourceGovernor بسلاسل عمليات عشوائية ويتحقق من invariants الأساسية بعد العمليات. إضافة خيار GPLATFORM_BUILD_FUZZERS، اشتراط Clang/libFuzzer، تفعيل ASan/UBSan على المكتبة نفسها، وإضافة smoke test بعدد 1000 run عند تفعيل الاختبارات.  
  **الحالة:** target موجود في CMake، لكن لم يتم تشغيل fuzz campaign أو seed corpus بعد.

- **الملف:** `CMakeLists.txt`  
  **اسم المشكلة:** Missing Configurable Sanitizer Matrix.  
  **التغيير الفعلي:** إضافة GPLATFORM_MEMORY_SANITIZER بالقيم NONE/ADDRESS/UNDEFINED/THREAD/ADDRESS_UNDEFINED، مع إعداد MSVC ADDRESS فقط وإعدادات GCC/Clang لبقية الأنواع. تتطلب كل configuration مجلد build منفصلاً، ويُرفض الجمع بين ThreadSanitizer وlibFuzzer.  
  **الحالة:** إعدادات البناء أضيفت، ولم تُنفذ configure/build/CTest على أي compiler بعد. لا توجد نتيجة sanitizer مؤكدة.

- **الملف:** `Tests/Benchmarks/MemoryResourcesBenchmarks.cpp` و`CMakeLists.txt`  
  **اسم المشكلة:** Missing Reproducible Benchmark Suite.  
  **التغيير الفعلي:** إضافة workloads لـHeapAllocator وPoolAllocator وLinearArena وMemoryManager، بالإضافة إلى workload متعدد الخيوط لقياس contention. يقبل عدد iterations من command line، ويصدر إجمالي الزمن وns/op، ثم يطبع P50/P95/P99 من diagnostics. إضافة خيار GPLATFORM_BUILD_BENCHMARKS مستقل.
  **الحالة:** suite أضيفت، ولم تُشغّل. لا توجد baseline أو أرقام throughput/latency معتمدة، ولا benchmark fragmentation حتى الآن.

- **الملف:** `src/Memory/MemoryManager.cpp` و`README.md`  
  **اسم المشكلة:** Outstanding Pool Blocks at Manager Teardown.  
  **التغيير الفعلي:** بعد إغلاق حاجز العمليات والـleases، يفحص destructor كل pool ويستدعي std::terminate إذا بقي in_use_blocks غير صفري، بدلاً من تدمير backing storage مع blocks ما زالت مستعارة. توثيق أن على المستهلك إعادة كل blocks قبل إنهاء المدير.
  **الحالة:** التنفيذ موجود، لكن لم يضف subprocess regression مستقل لهذا المسار ولم يُشغّل.

### حالة التحقق الحالية

- تغييرات هذه المتابعة أُرسلت تباعاً عبر GitHub إلى `main`، لكن لم يجر حتى الآن تشغيل CMake/CTest أو sanitizer builds أو fuzz campaign أو benchmark suite.
- تم إجراء مراجعة ساكنة للمصادر والتأكد من وجود الملفات والتغييرات عبر إعادة جلبها، كما تم فحص نمط C++ nested lease/histogram في ترجمة C++20 مصغرة مستقلة. هذا لا يعادل ترجمة المشروع أو اختبار التكامل.
- محاولة الوصول من بيئة التنفيذ المحلية إلى GitHub عبر git فشلت بسبب تعذر حل اسم github.com؛ لذلك لا يمكن ادعاء نجاح build محلي في هذه الجولة.
- لا تزال متطلبات التحقق الفعلي على Windows/MSVC وLinux/GCC أو Clang، ومصفوفة fuzz/sanitizer والـbenchmark baselines، مفتوحة. لا تعتبر MemoryResources مكتملة أو Verified حتى تنفيذها وتسجيل نتائجها.


- **الملف:** `include/Engine/Memory/MemoryManager.hpp` و`src/Memory/MemoryManager.cpp` و`Tests/Unit/MemoryModuleTests.cpp`  
  **اسم المشكلة:** Shutdown Admission Race and Lease Lookup Teardown Race.  
  **التغيير الفعلي:** استبدال قبول العمليات العادي بفحص closed-bit ذري داخل عداد active operations؛ يغلق Shutdown القبول قبل الانتظار، وتظل عمليات cleanup أثناء Stopping مسجلة تحت lifecycle mutex حتى Stopped. كما تم تعديل lease_arena/lease_pool لإسقاط mutex البحث قبل إنقاص العداد في حالة عدم العثور على المورد، كي لا يستطيع Shutdown إيقاظ destructor بينما لا يزال lookup ممسكاً بقفل المدير. أضيف اختبار failed lookup يتبعه Shutdown.
  **الحالة:** إصلاح ساكن واختبار regression مضافان؛ لم يُشغّل الاختبار بعد.

- **الملف:** `Tests/Integration/WorldResourceOwnershipTests.cpp`  
  **اسم المشكلة:** Duplicate Borrower Unregistration Assertion.  
  **التغيير الفعلي:** إزالة تكرار كتلة اختبار إلغاء تسجيل المستعير، والإبقاء على تحقق واحد بأن UnregisterWorld يسحب صلاحية Acquire اللاحقة.

- **الملف:** `src/Memory/MemoryManager.cpp` و`README.md`  
  **اسم المشكلة:** Outstanding Pool Blocks at MemoryManager Destruction.  
  **التغيير الفعلي:** destructor يفحص in_use_blocks بعد اكتمال Shutdown/lease barrier وينهي العملية إذا بقيت blocks مستعارة. هذا يمنع إتلاف backing storage بصمت.  
  **الحالة:** التنفيذ موصول، لكن subprocess regression لهذا المسار لم يضف بعد.

- **الملف:** `include/GPlatform/Scene/WorldResourceOwnership.hpp` و`Tests/Integration/WorldResourceOwnershipTests.cpp`  
  **اسم المشكلة:** Failed Duplicate Registration Granting Borrower Capability.  
  **التغيير الفعلي:** نقل فحص duplicate resource key قبل إدراج هوية العالم في سجل المستعيرين. فشل محاولة RegisterOwner على مفتاح موجود لا يسجل العالم تلقائياً. أضيف اختبار لعالم ثان يحاول المطالبة بالمفتاح نفسه ثم يتحقق من رفض Acquire له.
  **الحالة:** التغيير والاختبار أضيفا ولم يُشغّلا بعد.

- **الملف:** `Tests/Unit/MemoryModuleTests.cpp`  
  **اسم المشكلة:** Lease Usability During Shutdown Wait Not Asserted.  
  **التغيير الفعلي:** توسيع اختبار حاجز الإغلاق ليتحقق من أن arena وpool يظلان قابلين للاستخدام عبر lease أثناء حالة Stopping، وأن Shutdown لا ينتهي قبل تحريرهما. كما يغطي الاختبار lookup فاشلاً لمورد غير موجود يتبعه Shutdown، للتحقق من عدم تسرب عداد العمليات.


### 2026-12-22 — ResourceManager default PMR governance

- **الملف:** `include/Engine/Memory/Resources/ResourceManager.hpp` و`Tests/Unit/MemoryModuleTests.cpp` و`README.md`.
- **المشكلة المرصودة:** كان `default_resource()` يعيد `std::pmr::get_default_resource()`، لذلك كانت ذاكرة slots و`allocate_shared` في ResourceManager تتجاوز EngineResourceGovernor ولا تخضع لحد ذاكرة.
- **التغيير الفعلي:** المسار الافتراضي يستخدم نطاقاً مشتركاً بميزانية 256 MiB وفئة `resource-registry` من EngineResourceGovernor، عبر GovernedAllocator وPmrMemoryResource. مسار MemoryConfig ينشئ نطاقاً بميزانية `global_budget`. يحافظ aliasing shared_ptr على عمر النطاق والـallocator والـgovernor. أضيفت `default_resource_snapshot()` للقياس.
- **الاختبارات المضافة:** التحقق من زيادة/انخفاض استخدام النطاق الافتراضي، ورفض تخصيص كبير يتجاوز ميزانية MemoryConfig ثم نجاح تخصيص أصغر. الاختبارات أضيفت ولم تُشغّل في هذه الجولة.
- **الحد المتبقي:** المورد PMR الذي يمرره المستهلك صراحة يظل مسؤولية المستهلك؛ لا يمكن فرض الحوكمة على مورد خارجي غير مملوك للنظام دون تغيير عقد الحقن.
- **الحالة:** Implemented; Integrated in ResourceManager constructors; tests added; NOT RUN. لا تعتبر الحوكمة Verified قبل تشغيل MemoryModuleTests على المنصات المستهدفة.


### 2026-12-22 — PMR memory_resource equality contract

- **الملف:** `include/Engine/Memory/PmrMemoryResource.hpp` و`Tests/Unit/MemoryModuleTests.cpp`.
- **المشكلة المرصودة:** `do_is_equal` كان يعيد true فقط عند تطابق عنوان wrapper. موردان PmrMemoryResource يستخدمان كائن IAllocator نفسه يستطيعان فعلياً تحرير تخصيصات بعضهما، لكن المقارنة كانت تعلن عدم المساواة، ما يمنع حاويات PMR من الاستفادة من عقد النقل/التحرير المشترك.
- **التغيير الفعلي:** المقارنة الآن تتحقق من نوع المورد الآخر ثم تقارن هوية مؤشر IAllocator؛ لا تُعلن موارد مختلفة متساوية لمجرد تشابه upstream.
- **الاختبار المضاف:** موردان فوق BudgetAllocator واحد يتساويان، ويخصص الأول كتلة ويحررها الثاني مع تحقق عودة live_bytes إلى الصفر؛ مورد فوق allocator مستقل لا يتساوى.
- **الحالة:** Implemented; test added; NOT RUN. لم تُنفذ ترجمة MemoryModuleTests أو CTest في هذه الجولة.
