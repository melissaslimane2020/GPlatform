# FBI — التقرير الجنائي لنظام DependencyGraph

> **نوع الوثيقة:** تقرير فحص جنائي ساكن (Static Forensic Audit)  
> **النظام:** `Levels/Level_1_Foundation/DependencyGraph`  
> **مرجع العقد:** `README.md` في المجلد نفسه  
> **الفرع المفحوص:** `main`  
> **Commit المفحوص:** `357267a44006c14a598ac8632ee0b22278592d4e`  
> **تاريخ الفحص:** 2026-12-20  
> **حالة التقرير:** نتائج مبنية على قراءة الملفات الفعلية وشجرة المستودع ومقارنة التنفيذ بالعقد. لم يُشغّل Build أو CTest في هذه الجولة؛ لذلك لا تُفهم أي نتيجة هنا على أنها إثبات نجاح تشغيل.

---

## 1. الحكم التنفيذي

يحتوي المجلد على تنفيذ فعلي لبعض وظائف إدارة اعتماديات وحدات النظام ودورة حياتها: تسجيل الوحدات، التحقق الأساسي من الاعتماديات المطلوبة والاختيارية، التحقق من إصدار ثلاثي رقمي، تصفية المنصات والقدرات، اكتشاف الدورات عبر فشل الترتيب الطوبولوجي، إنشاء ترتيب بدء/إيقاف، وتشغيل callbacks مع تشخيصات وقياسات زمنية محدودة.

لكن التنفيذ الحالي **لا يحقق بعد الرؤية التي يحددها README لمحرك DependencyGraph موحد وشامل**. الموجود فعلياً أقرب إلى **Subsystem Lifecycle Dependency Manager**؛ أي مدير اعتماديات وحدات النظام ودورة حياتها. أما قدرات محرك الاعتماديات العام — أنواع العلاقات المتعددة، تحليل الأثر، المسارات، المكونات شديدة الاتصال، حل البدائل ومزودي القدرات، السياقات المتعددة، اللقطات التاريخية، التحديث التزايدي، المقارنة، الأحداث ذات الهوية والإصدارات، والتفسير التفصيلي — فلا تظهر في النموذج والتنفيذ المفحوصين.

توجد كذلك مشكلة تكامل بنيوية مؤكدة في قائمة مصادر CMake الخاصة بالـAdapters: المسارات المدرجة لبعض ملفات المصدر لا تطابق مواضع الملفات الموجودة فعلياً في المستودع. كما أن عدداً من الـAdapters المسماة Resource وPlatform وRenderer وScene وAudio وPlugin لا تنفذ تكاملاً مجالياً؛ واجهاتها الحالية تمرر `SubsystemDescriptor` عاماً مباشرة إلى Registry.

**النتيجة:** لا يجوز وصف هذا المجلد حالياً بأنه محرك DependencyGraph المكتمل وفق العقد الرسمي، ولا يجوز اعتماد تكاملاته على أنها جميعاً حقيقية لمجرد وجود أسماء الملفات أو أصناف Adapter.

## 2. نطاق الفحص ومنهجيته

تمت مراجعة:

- العقد الرسمي كاملاً من حيث الرؤية، نموذج البيانات، دورة حياة الرسم، التحليل، الدورات، الحل، الترتيب، التحديث التزايدي، اللقطات، APIs، الأحداث، التكامل مع المستويات، الواجهة، الأمان، الأداء، الاعتمادية، التشخيص، الاختبار ومعايير القبول.
- شجرة الملفات الفعلية تحت `Levels/Level_1_Foundation/DependencyGraph`.
- `DependencyGraph/CMakeLists.txt` وملفات CMake التابعة.
- `Subsystems.hpp` و`Subsystems.cpp`.
- اختبارات Core واختبارات Adapters.
- ملفات Runtime وPlayer وCooker adapters.
- ملفات Resource وPlatform وRenderer وScene وAudio وPlugin adapters.
- مواضع استدعاء CMake من `src/CMakeLists.txt` و`Levels/Level_1_Foundation/CMakeLists.txt`.

تم التفريق بين:
1. **عيب مثبت من الشيفرة أو شجرة الملفات:** توجد قرينة مباشرة في التنفيذ الحالي.
2. **قدرة غير موجودة في النطاق المفحوص:** لم يظهر لها نموذج أو API أو تنفيذ في هذا النظام.
3. **نقص في الإثبات:** يوجد كود أو اختبار اسمي، لكن لا يوجد تشغيل فعلي موثق في هذه الجولة.

لا يتضمن هذا التقرير افتراض أن وجود نظام متخصص آخر في مستوى مختلف يعوض تلقائياً غياب العقد الموحد أو تكامله مع DependencyGraph.

---

## 3. النتائج الجنائية

### DG-01 — خلل مسارات مصادر CMake الخاصة بالتكاملات

**الأولوية: P0 — مانع بناء عند تفعيل هدف Adapters**

**الدليل الفعلي:**

ملف:
`Subsystems/integrations/CMakeLists.txt`

يعلن الهدف `GPlatformSubsystemAdapters` مع ملفات مصدر نسبية تتضمن:

- `ResourceSubsystemAdapter.cpp`
- `AudioSubsystemAdapter.cpp`

لكن شجرة المستودع لا تحتوي هذين الملفين في مجلد `Subsystems/integrations` نفسه:

- ملف Resource موجود تحت `Subsystems/integrations/MemoryResources/ResourceSubsystemAdapter.cpp`.
- ملف Audio الموجود في المستودع يقع تحت `Levels/Level_7_Audio_Engine_and_Audio_Workstation/Integrations/Foundation/AudioSubsystemAdapter.cpp`.

وفي المقابل، يقوم `src/CMakeLists.txt` فعلياً بإضافة مجلد التكاملات إلى البناء عبر `add_subdirectory(.../DependencyGraph/Subsystems/integrations .../SubsystemAdapters)`.

**الأثر:**

عند معالجة CMake لقائمة مصادر الهدف، تكون المسارات النسبية غير المطابقة لمواضع الملفات سبباً مباشراً لفشل إنشاء الهدف/مرحلة التهيئة، ما لم تُصحح المسارات أو تُنقل الملفات أو يُعاد تنظيم الهدف. لم يتم تشغيل CMake في هذه الجولة، لذلك هذا استنتاج ساكن من تطابق المسارات وليس ادعاءً بأن سجل فشل بناء قد تم التقاطه.

**الإصلاح المطلوب:**

1. اعتماد مصدر واحد واضح لكل Adapter وعدم نسخ ملفات شكلية بين المستويات.
2. تصحيح مسار Resource إلى موقعه الفعلي أو نقل ملكيته إلى مجلد التكاملات بقرار معماري صريح.
3. ربط Audio من موقعه الفعلي بعقد موحد، أو إبقاء تكامله خارج الهدف إلى أن يصبح جاهزاً.
4. إضافة تحقق CMake يمنع الإشارة إلى مصدر غير موجود.
5. تشغيل configure/build للهدف الفعلي على بيئة Windows المعتمدة، ثم تشغيل اختبار Adapters.

**شرط الإغلاق:** نجاح CMake configure وBuild للهدف `GPlatformSubsystemAdapters` في البيئة المدعومة، ونجاح اختبار التكامل بعد إصلاح المسارات.

---

### DG-02 — فجوة جوهرية بين هوية المنتج في README والنموذج المنفذ

**الأولوية: P0 — قصور في تحقيق المنتج الأساسي**

**الدليل الفعلي:**

النموذج المركزي في:
- `Subsystems/include/GPlatform/Subsystems/Subsystems.hpp`
- `Subsystems/src/Subsystems.cpp`

يرتكز على:
- `SubsystemDescriptor`
- `SubsystemDependency`
- `SubsystemRegistry`
- `SubsystemDependencyGraph`
- `DependencyGraphBuilder`
- `DependencyValidator`
- `DependencyResolver`
- `TopologicalSorter`
- `LifecycleOrchestrator`

العلاقة الفعلية لا تتجاوز `DependencyKind::Required` و`DependencyKind::Optional`، مع حد أدنى وحد أقصى لإصدار مزود محدد بالـID.

بينما يعرّف README محركاً عاماً يشمل كيانات أصول وملفات وحزم وإضافات وخدمات ومهام ومراحل إنتاج، وعلاقات متعددة الدلالة مثل Requires وUses وBuildsOn وLoadsAfter وInitializesAfter وReferences وContains وConflictsWith وProvides وOptionalRequires وReplaces.

**القدرات غير الموجودة في التنفيذ المفحوص:**

- نموذج عام مستقل للـNode والـEdge ومعرفات مستقرة لكل منهما.
- أنواع علاقات متعددة مستقلة عن دورة حياة Subsystem.
- خصائص ومخططات وقيود قابلة للتركيب والتحقق.
- سياق متعدد الأبعاد للمشروع والمنصة ونوع البناء والملف الشخصي والبيئة.
- علاقات بديلة ومزودو قدرات متعددون.
- تحليل اعتماديات الأصول والملفات والموارد والمكتبات والإضافات.
- API موحد تستعمله بقية المستويات دون تحويل كل مجال إلى Subsystem lifecycle descriptor.

**الأثر:**

النظام لا يستطيع تمثيل المجال الذي يعلنه README تمثيلاً أصلياً. تحويل كل شيء إلى Subsystem يخلط بين مفهوم الاعتماد البنيوي وبين تسجيل وحدة قابلة للتهيئة والتشغيل والإيقاف.

**الإصلاح المطلوب:**

إنشاء طبقة Graph Domain مستقلة عن Lifecycle:
- Node/Edge/Constraint/Context/Source/VersionedSnapshot.
- علاقات typed ومحددة الدلالة.
- فصل Dependency Analysis عن Subsystem Lifecycle Orchestration.
- جعل Subsystems أحد المستهلكين أو adapters فوق المحرك العام، لا أن يكون هو المحرك العام كله.

**شرط الإغلاق:** اختبارات عقود تثبت تمثيل كل أنواع الكيانات والعلاقات التي يفرضها README، مع مستهلك فعلي واحد على الأقل من مجال غير دورة حياة الوحدات.

---

### DG-03 — الـAdapters العامة لا تمثل تكاملات حقيقية مع الأنظمة المالكة

**الأولوية: P1 — تكاملات شكلية**

**الدليل الفعلي:**

الملفات التالية تنفذ نمطاً واحداً مختصراً: تمرير Descriptor جاهز إلى Registry دون ربطه بخدمة المجال المعلن:

- `Subsystems/integrations/MemoryResources/ResourceSubsystemAdapter.hpp`
- `Subsystems/integrations/PlatformSubsystemAdapter.hpp`
- `Subsystems/integrations/RendererSubsystemAdapter.hpp`
- `Subsystems/integrations/SceneSubsystemAdapter.hpp`
- `Levels/Level_7_Audio_Engine_and_Audio_Workstation/Integrations/Foundation/AudioSubsystemAdapter.hpp`
- `Levels/Level_6_Game_Runtime_and_Execution/RuntimePluginArchitecture/GPlatform/integrations/DependencyGraph/PluginSubsystemAdapter.hpp`

تحتوي هذه الملفات على دالة `Register(SubsystemRegistry&, SubsystemDescriptor)` تعيد نتيجة `registry.Register(std::move(d))) فقط. ملفات CPP المقابلة لا تضيف منطق تكامل.

في المقابل، Runtime وPlayer وCooker adapters تحتوي ربطاً فعلياً بخدماتها:
- Runtime يهيئ GameRuntime ويحمل Scene/Project/Package.
- Player يربط PlayerHost بخدمات Runtime وInput.
- Cooker يشغّل ProjectExportService ويعرض حالة المهمة.

**الأثر:**

تسمية Adapter باسم Resource أو Renderer أو Audio لا تجعل التكامل قائماً. لا يوجد في هذه الـAdapters تحقق من حالة المورد أو renderer أو audio engine، ولا ربط lifecycle الحقيقي أو تتبع موارد النظام المالك. وهي تسمح بتسجيل Descriptor عام لا يضمن حتى أن callbacks تخص المجال المسمى.

**الإصلاح المطلوب:**

لكل Adapter:
1. استقبال handle/واجهة الخدمة الفعلية المملوكة للنظام المتخصص.
2. إنشاء dependency descriptors من الحالة الفعلية للخدمة، لا من بيانات يمررها المستدعي بلا تحقق.
3. ربط initialize/start/stop/shutdown بدورة حياة الخدمة الحقيقية.
4. ترجمة أخطاء المجال إلى أخطاء معيارية مع مصدر وتشخيص.
5. اختبار أثر حقيقي قابل للرصد على النظام المالك، بما يشمل الفشل والتوقف وإعادة التشغيل.

**شرط الإغلاق:** اختبار تكامل لكل Adapter يثبت أن تشغيل LifecycleOrchestrator يغير حالة النظام المالك فعلياً، وأن الفشل والـshutdown يعيدان الحالة إلى وضع سليم.

---

### DG-04 — Recover يسرّب Registry lifecycle lease وقد يضاعف القفل

**الأولوية: P1 — عيب صحة دورة حياة**

**الدليل الفعلي:**

في `LifecycleOrchestrator::Recover`:
- يتم رفض Recover فقط عندما تكون `running_` true.
- عند نجاح Reset يتم تعيين `initialized_ = false`.
- لا يتم تحرير `registry_lease_` ولا استدعاء `registry_.EndLifecycle()`.

ثم في `LifecycleOrchestrator::Initialize` يتم استدعاء `registry_.BeginLifecycle()` من جديد دون التحقق مما إذا كان هذا الكائن يحتفظ أصلاً بـlease.

**سيناريو الفشل:**

1. Initialize ناجح؛ فيصبح `registry_lease_` صحيحاً.
2. Start أو Stop يفشل ويصبح subsystem في حالة Failed، بينما قد يبقى orchestrator محتفظاً بالـlease.
3. Recover ينجح ويعيد `initialized_` إلى false، لكنه يترك lease القديم.
4. Initialize التالي يزيد عداد `lifecycle_leases_` مرة أخرى.
5. Shutdown يحرر lease واحداً فقط.
6. يبقى Registry مجمداً، وتفشل عمليات Register/Unregister/Clear برسالة Busy حتى بعد انتهاء دورة الحياة.

**الإصلاح المطلوب:**

- تحديد invariant واضح: كل Orchestrator يملك صفراً أو lease واحداً فقط.
- منع BeginLifecycle إذا كان `registry_lease_` مملوكاً بالفعل.
- جعل Recover عملية منسقة: إيقاف/تنظيف كل ما يلزم، تحرير أو الاحتفاظ بالـlease وفق حالة صريحة، وإعادة تهيئة الوحدات المتأثرة فقط.
- إضافة اختبار يكرر: Initialize → فشل Start/Stop → Recover → Initialize → Shutdown → Register، ويتحقق أن Register ينجح.

---

### DG-05 — Recover يعيد تهيئة وحدات سبق تهيئتها دون تنظيفها أولاً

**الأولوية: P1 — خطر ازدواج الموارد والحالة**

**الدليل الفعلي:**

عند فشل Start، يقوم `Start()` بإيقاف الوحدات التي بدأت بنجاح، لكنه يترك `initialized_` صحيحاً والوحدات السابقة في حالة Initialized. ثم يسمح `Recover()` بإعادة ضبط الوحدة الفاشلة فقط ويجعل orchestrator غير مهيأ. عند استدعاء Initialize مجدداً، يعيد المرور على كامل `plan_.startup_order` ويستدعي initialize لجميع الوحدات، بما فيها الوحدات التي سبق تهيئتها ولم تُنفذ لها shutdown.

**الأثر:**

قد تتكرر عمليات فتح الملفات أو إنشاء موارد GPU أو التسجيل أو إنشاء threads أو حجز منافذ/مقابض، وقد تتسرب الموارد أو تدخل الخدمة في حالة مزدوجة. لا يوجد عقد يضمن أن initialize idempotent.

**الإصلاح المطلوب:**

- اعتماد Recovery Plan يحدد حالة كل وحدة وما إذا كانت تحتاج stop أو shutdown أو reinitialize.
- إما إعادة الوحدات كلها إلى Registered بعد تنظيف عكسي كامل، أو إعادة تهيئة الجزء الفاشل وحده مع إثبات سلامة التبعيات.
- فرض عقد idempotency صريح إذا كان تكرار initialize مقصوداً.
- اختبارات callbacks ذات عدادات وموارد فعلية تثبت عدم تكرار الإنشاء أو التسرب.

---

### DG-06 — فشل Start لا يضمن تعويضاً للوحدة التي فشل بدء تشغيلها

**الأولوية: P1 — عدم اكتمال rollback**

**الدليل الفعلي:**

في `LifecycleOrchestrator::Start`، إذا أعاد callback الخاص بوحدة ما فشلاً:
- يتم تنفيذ stop على الوحدات التي سبق نجاح Start لها.
- يتم تغيير حالة الوحدات السابقة إلى Initialized.
- يتم وضع الوحدة التي فشل Start الخاص بها في Failed.
- لا يتم استدعاء stop أو shutdown تعويضي على الوحدة نفسها.

قد يكون callback قد أنشأ جزءاً من موارده قبل إرجاع الفشل. لا يضمن العقد الحالي تنظيف هذه الحالة الجزئية.

**الإصلاح المطلوب:**

- إضافة callback صريح لـ`rollbackStart` أو ضمان cleanup محدد عند فشل start.
- توثيق ما إذا كان callback الفاشل مسؤولاً عن تنظيف نفسه أم أن Orchestrator يتولى ذلك.
- اختبار فشل بعد تخصيص جزئي لمورد، والتحقق من تحريره.
- عدم وصف rollback بأنه ذري قبل إثبات ذلك.

---

### DG-07 — لا يوجد تحرير RAII للـlease عند تدمير LifecycleOrchestrator

**الأولوية: P1 — خطر تجميد Registry**

**الدليل الفعلي:**

يحتفظ `LifecycleOrchestrator` بمؤشر `registry_lease_` ويحرر lease في مسارات Shutdown أو فشل Initialize، لكن لا يظهر destructor يضمن تحريره عند تدمير الكائن دون استدعاء Shutdown.

**الأثر:**

إذا انتهى عمر Orchestrator بصورة غير متوقعة أو نسي المستهلك استدعاء Shutdown، يبقى `lifecycle_leases_` داخل Registry موجباً، فتظل عمليات التعديل محظورة.

**الإصلاح المطلوب:**

- استخدام RAII lease object يحرر نفسه تلقائياً.
- إضافة destructor آمن لا يرمي exceptions، مع سياسة واضحة لإيقاف callbacks أو منع تدمير Orchestrator أثناء نشاط callbacks.
- اختبار تدمير Orchestrator بعد Initialize ثم محاولة تعديل Registry.

---

### DG-08 — كشف الدورات لا يقدم تفسيراً أو مساراً أو SCC

**الأولوية: P1 — نقص تشخيصي أساسي**

**الدليل الفعلي:**

`TopologicalSorter::Sort` يعيد خطأ عاماً `Dependency cycle` إذا لم يكتمل ترتيب جميع العقد. لا يعيد:
- العقد المشاركة في الدورة.
- العلاقات التي شكلتها.
- مسار الدورة.
- المكونات شديدة الاتصال SCC.
- تمييز الدورات حسب نوع العلاقة أو سياقها.

**المقارنة بالعقد:**

README يطلب اكتشاف SCC، وإرجاع مسار مفهوم للدورة، وتمييز الدورات الممنوعة من الدورات المسموح بها بحسب دلالة العلاقة والسياق، وشرح القاعدة التي جعلتها غير مقبولة.

**الإصلاح المطلوب:**

- تنفيذ SCC algorithm مناسب مثل Tarjan أو Kosaraju.
- استخراج cycle witness ومساراتها وروابطها.
- ربط cycle policy بنوع العلاقة والسياق.
- إرجاع تشخيص structured يحتوي IDs والمصادر والقيود ذات الصلة.

---

### DG-09 — Resolver ليس Dependency Solver عاماً ولا يدعم اختيار البدائل

**الأولوية: P1 — قصور في الحل**

**الدليل الفعلي:**

`SubsystemDependency` يحتوي ID لمزود محدد، ونوع Required/Optional، وحداً أدنى وأقصى لإصدار رقمي. `DependencyValidator::Validate` يتحقق من وجود ذلك الـID ومن إصدار Descriptor واحد.

لا يظهر في النموذج:
- أكثر من مزود يحقق Capability واحدة.
- اختيار أفضل مزود وفق سياسة مفاضلة.
- بدائل واستبدال Replaces.
- تعارضات ConflictsWith.
- قيود انتقالية مركبة أو مجموعات متبادلة.
- تفضيلات مصدر الحزمة أو الثقة أو الاستقرار.
- تفسير مجموعة القيود غير القابلة للحل أو Minimal conflict set.

**الإصلاح المطلوب:**

بناء Solver مستقل عن الترتيب الطوبولوجي، مع قواعد اختيار قابلة للإصدار والتفسير، وإرجاع سبب الاختيار وأسباب استبعاد البدائل، واختبارات حالات حل متعددة وعدم وجود حل.

---

### DG-10 — نموذج المنصة والسياق أضيق من العقد

**الأولوية: P1**

**الدليل الفعلي:**

`SubsystemPlatformConstraints` يحتوي `allowed_platforms` و`required_capabilities` فقط. لا يوجد تمثيل مستقل للمعمارية، نوع البناء، ملف الإعداد، بيئة التشغيل، الميزات، نطاق المشروع أو صلاحية العلاقة ضمن سياق مركب.

**الأثر:**

قد يتعامل النظام مع وحدتين على أنهما متوافقتان لأن اسم المنصة والقدرات متوافقة، رغم اختلاف architecture أو build configuration أو profile أو project scope. كما لا يوجد نموذج يمنع تسرب العلاقات بين سياقات مشاريع مختلفة.

**الإصلاح المطلوب:**

- Context object typed بإصدارات وحقول صريحة.
- فصل platform عن architecture وbuild profile وruntime environment وproject scope.
- تعريف قواعد تطابق/وراثة السياق ومنع التسرب.
- اختبارات cross-context isolation وcross-architecture constraints.

---

### DG-11 — لا توجد لقطات رسم بياني تاريخية أو مقارنة أو استعادة

**الأولوية: P1**

**الدليل الفعلي:**

`SubsystemSnapshotStore::Capture` ينتج قائمة آنية من ID وVersion وLifecycleState. هذه ليست Graph Snapshot immutable ولا تتضمن عقداً وعلاقات وقيوداً وسياسات ومصادر قابلة لإعادة التحليل.

`DependencyPlan` يحمل `registry_revision` فقط؛ ولا توجد خدمة حفظ تاريخي أو مقارنة أو استعادة أو سجل تغيير في هذا النظام.

**الإصلاح المطلوب:**

- Snapshot immutable بمعرف فريد وإصدار schema وسياسة ومصدر.
- حفظ ذري وإرجاع snapshot ID لكل تحليل.
- Graph diff بنيوي ودلالي.
- إعادة تحليل snapshot تاريخية.
- rollback محكوم بالصلاحيات.
- retention policy واختبارات corruption/recovery.

---

### DG-12 — الأحداث الحالية ليست Event Contract للرسم البياني

**الأولوية: P1/P2**

**الدليل الفعلي:**

`LifecycleOrchestrator` يتيح observer callbacks لتغير حالة الوحدة والفشل. هذه callbacks محلية لدورة الحياة، ولا تمثل أحداثاً عامة عن اعتماد لقطة الرسم البياني أو إضافة/حذف علاقة أو تغير نطاق الأثر أو إبطال نتيجة تحليل.

لا يظهر في event payload الحالي عقد يتضمن event ID فريداً، snapshot revision، source، logical time، أو آلية deduplication/replay.

**الإصلاح المطلوب:**

- Event envelope موحد بإصدار.
- أحداث لا تنشر إلا بعد اعتماد snapshot.
- معرف idempotency ومفتاح ترتيب.
- retry/dead-letter أو آلية تعافٍ مكافئة.
- عزل المستهلك البطيء أو الفاشل عن سلامة المحرك.
- اختبار duplicate delivery وconsumer crash وreplay.

---

### DG-13 — APIs المعلنة في README غير متوفرة كمجموعة عامة

**الأولوية: P1**

**الدليل الفعلي:**

الواجهات الحالية توفر Registry وResolver وGraph وLifecycle. لا تظهر واجهات عامة مستقلة لـ:
- ancestors/descendants.
- connected components.
- path queries.
- impact analysis.
- compare snapshots.
- incremental invalidation.
- query by entity type/source/tags/context.
- export/import graph formats.
- explain decision.
- graph diagnostics.

**الإصلاح المطلوب:**

إضافة واجهات عامة ذات عقود إدخال وإخراج وإصدارات وأخطاء معيارية، مع فصل read-only queries عن mutation APIs.

---

### DG-14 — لا يوجد تحديث تزايدي أو إثبات تكافؤه مع إعادة البناء الكامل

**الأولوية: P1**

**الدليل الفعلي:**

التنفيذ يبني graph من Snapshot كامل للـRegistry عند Resolve. لا توجد آلية ظاهرة لتحديد الجزء المتأثر، إبطال caches أو إعادة حساب نتائج جزئية. كما لا يوجد اختبار تكافؤ بين incremental update وfull rebuild.

**الإصلاح المطلوب:**

- Graph revision وchange set لكل mutation.
- dependency invalidation index.
- إعادة تحليل النطاق المتأثر مع fallback إلى full rebuild.
- property-based tests تقارن نتائج incremental/full على نفس المدخلات.

---

### DG-15 — Factory وConfiguration غير آمنين للتزامن

**الأولوية: P1/P2**

**الدليل الفعلي:**

- `SubsystemFactory::Register` و`Create` يقرآن ويعدلان `creators_` دون mutex.
- `SubsystemConfiguration::Set` و`Get` و`Values` تتعامل مع `values_` دون أي حماية تزامن.

على النقيض، Registry وDiagnostics وMetrics وبعض observer state تحتوي أقفالاً.

**الأثر:**

استخدام Factory أو Configuration من أكثر من thread بالتزامن مع التسجيل/القراءة قد يؤدي إلى data race وسلوك غير معرّف في C++.

**الإصلاح المطلوب:**

- إما جعل هذه الكائنات thread-confined بعقد موثق ومفروض، أو إضافة synchronization.
- تجنب إرجاع reference إلى map قابلة للتعديل دون lifetime/locking contract.
- ThreadSanitizer أو اختبارات تزامن فعلية على الأدوات المدعومة.

---

### DG-16 — اختبارات Core قابلة للتحول إلى اختبارات بلا assertions في Release

**الأولوية: P1**

**الدليل الفعلي:**

`Subsystems/CMakeLists.txt` ينشئ `gplatform_subsystems_tests` دون فرض تعطيل `NDEBUG` على target الاختبار. ملف `SubsystemsTests.cpp` يضع عمليات الاختبار نفسها داخل `assert(...) `.

في بناء Release الذي يعرّف `NDEBUG`، تزال تعبيرات assert بالكامل، بما فيها استدعاءات Register/Initialize/Start وغيرها الموجودة داخلها. وعندها قد يعمل executable دون تنفيذ معظم سيناريوهات الاختبار.

**الإصلاح المطلوب:**

- عدم وضع side effects داخل assert.
- استخدام test framework أو دوال CHECK لا تختفي في Release.
- إذا استُخدمت assert مؤقتاً، فرض إعداد compile واضح يبقيها فعالة لكل configurations.
- اختبار أن Release test ينفذ نفس عدد الحالات والعمليات الأساسية.

---

### DG-17 — تغطية اختبارات Lifecycle لا تغلق مسارات Recovery والفشل الحرجة

**الأولوية: P1**

**الموجود فعلياً:**

اختبارات Core تغطي ترتيباً بسيطاً، dependency مفقوداً، cycle، optional dependency، platform filtering، registry freeze، stop failure، observer callbacks، قراءة State/Snapshot بالتزامن، وفشل initialize مع rollback.

**النواقص الملحوظة:**

- لا يوجد اختبار Recover بعد فشل Start أو Stop.
- لا يوجد اختبار lease count بعد Recover وإعادة Initialize.
- لا يوجد اختبار تدمير Orchestrator دون Shutdown.
- لا يوجد اختبار partial Start callback failure يثبت تنظيف الوحدة الفاشلة.
- لا توجد اختبارات Factory/Configuration المتزامنة.
- لا توجد اختبارات مستقلة لحدود version parsing ونسخ القيود.
- لا توجد اختبارات graph paths أو SCC أو impact أو incremental/full equivalence لأنها غير منفذة.
- لا توجد اختبارات أداء أو fuzzing أو stress واسعة للرسوم البيانية العامة.

**الإصلاح المطلوب:**

تحويل كل عيب lifecycle في هذا التقرير إلى اختبار انحدار قابل للتشغيل، ثم توسيع الاختبارات حسب مصفوفة العقد في README.

---

### DG-18 — اختبارات Adapters تغطي ثلاثة تكاملات فقط ولا تثبت بقية أسماء التكامل

**الأولوية: P1**

**الدليل الفعلي:**

`SubsystemAdaptersTests.cpp` يختبر Runtime وPlayer وCooker، ويثبت مسار تصدير Package ثم تحميله في Runtime. هذه تغطية مفيدة وحقيقية لهذه الثلاثة.

لكن لا توجد في الاختبار نفسه دورة حياة فعلية لـResource أو Renderer أو Audio أو Platform أو Scene أو Plugin adapters، كما أن هذه الـAdapters في معظمها wrappers عامة لا تتصل بالخدمة المالكة.

**الإصلاح المطلوب:**

- اختبار domain-specific لكل Adapter.
- اختبار consumer حقيقي من كل مستوى يعلن التكامل.
- إثبات أن adapter يقرأ الحالة الفعلية للخدمة، لا مجرد تسجيل Descriptor.
- عدم احتساب adapter عام كتكامل مكتمل.

---

### DG-19 — التشخيص والقياس أقل من متطلبات المنتج

**الأولوية: P2**

**الدليل الفعلي:**

- Diagnostics يحتفظ بقائمة failures فقط دون severity موحد أو source chain أو snapshot ID أو retention.
- Metrics تجمع أزمنة initialize/start/stop/shutdown وعدد failures، ولا تقدم CPU أو memory أو graph size أو query latency أو cache hit ratio.
- لا توجد مؤشرات لصحة الخدمة أو حدود استهلاك الموارد أو تنبيهات.
- لا يظهر redaction contract لتقارير المصدر أو metadata الحساسة.

**الإصلاح المطلوب:**

Structured diagnostics مع severity وcorrelation IDs وsnapshot revision وcause chain، وسياسة احتفاظ وحدود حجم. إضافة metrics المطلوبة في README واختبارات تحقق من دقتها.

---

### DG-20 — غياب اختبارات الأداء والتحمل والفَزّ

**الأولوية: P2**

**الدليل الفعلي:**

شجرة هذا النظام تحتوي اختبارات Core وAdapters، لكنها لا تحتوي benchmark suite أو fuzz targets أو stress datasets للرسوم الكبيرة. ولا توجد أهداف معلنة لزمن التحليل أو الذاكرة بحسب حجم العقد والعلاقات.

**الإصلاح المطلوب:**

- Benchmarks بأحجام معلنة ومتدرجة.
- قياس build/resolve/topological sort/query latency والذاكرة.
- stress/concurrency tests.
- fuzzing للـIDs والنسخ والقيود والـgraph mutations.
- حدود أداء قابلة لإعادة الإنتاج لا مجرد أرقام تقديرية.

---

### DG-21 — API مركزي ضخم وملفات تنفيذ مضغوطة تقلل قابلية الصيانة

**الأولوية: P2**

**الدليل الفعلي:**

معظم الأنواع العامة مجمعة في `Subsystems.hpp`، والتنفيذ في `Subsystems.cpp`، بينما الملفات المسماة مثل `DependencyGraphBuilder.hpp` و`SubsystemRegistry.hpp` وغيرها هي forwarding headers قصيرة تعيد تضمين `Subsystems.hpp`.

كما أن أجزاء كبيرة من `Subsystems.cpp` مكتوبة في أسطر طويلة مضغوطة، بما يصعب المراجعة الدقيقة وتحديد مواضع الفشل.

**ملاحظة:** forwarding headers ليست بذاتها خطأ وظيفياً؛ لكنها لا تحقق modularity فعلية، وتؤدي إلى اعتماد واسع على umbrella header.

**الإصلاح المطلوب:**

- تقسيم headers حسب مسؤولية مستقلة مع الحفاظ على API compatibility.
- فصل Registry وGraph Algorithms وResolver وLifecycle وDiagnostics وMetrics وAdapters.
- تنسيق source وفق معيار ثابت وإضافة documentation للعقود والـinvariants.
- منع cyclic dependencies وتقليل include fan-out.

---

### DG-22 — ترتيب التنفيذ لا يقدم مراحل توازٍ أو خطة تشغيل غنية

**الأولوية: P2**

**الدليل الفعلي:**

`DependencyPlan` يحتوي قائمتين فقط: `startup_order` و`shutdown_order`، بالإضافة إلى diagnostics وregistry revision. لا توجد مراحل parallel-ready أو execution groups أو سبب ترتيب كل عنصر أو dependency path الذي فرضه.

**الإصلاح المطلوب:**

- Plan stages أو batches قابلة للتوازي.
- توضيح القيود التي تمنع التوازي.
- ربط كل خطوة بعلاقاتها ومصادرها.
- تحديد صلاحية الخطة وsnapshot revision الذي بنيت عليه.
- إبقاء التنفيذ نفسه لدى النظام المختص كما ينص README.

---

## 4. ما هو موجود فعلياً ويجب الحفاظ عليه

حتى لا يتحول التقرير إلى إلغاء غير منصف للعمل المنفذ، توجد نقاط جيدة يجب الحفاظ عليها وتطويرها:

1. Registry يستخدم mutex ويمنع التعديل أثناء lifecycle lease.
2. Registry يقدم revision وSnapshotWithRevision.
3. Topological sorting حتمي بالنسبة لترتيب IDs لأنه يستخدم ordered maps/sets.
4. التحقق الأساسي من required/optional dependencies ومنصات التشغيل وإصدارات المزود موجود.
5. دورة حياة Orchestrator تلتقط exceptions من callbacks بدلاً من تركها تعبر دون معالجة.
6. ObserverSubscription يستخدم RAII لإلغاء الاشتراك.
7. Diagnostics وMetrics محميان بأقفال.
8. Runtime وPlayer وCooker adapters تتصل بخدمات حقيقية، واختبار Cooker→Package→Runtime يثبت مسار تكامل مفيداً.
9. اختبارات Core تتضمن بعض حالات الفشل والـrollback والتزامن، ولا تقتصر على happy path.

هذه نقاط أساس قابلة للبناء عليها، لكنها لا تعوض العيوب المذكورة ولا تحقق معايير المنتج النهائي وحدها.

## 5. خطة الإصلاح المقترحة حسب الأولوية

### المرحلة P0 — إزالة مانع البناء وتثبيت هوية المنتج

1. إصلاح مسارات CMake غير المطابقة والتحقق من وجود كل مصدر قبل إنشاء الهدف.
2. تشغيل configure/build للهدف `GPlatformSubsystemAdapters` على بيئة Windows المدعومة.
3. فصل Graph Domain العام عن Subsystem Lifecycle.
4. وضع مصفوفة مطابقة بندية بين أقسام README والـAPI والاختبار الفعلي.
5. منع الإعلان عن اكتمال أي capability لا يوجد لها implementation وconsumer واختبار تشغيل.

### المرحلة P1 — إصلاح صحة Lifecycle والتكامل

1. إصلاح lease ownership في Recover ومنع تضاعف BeginLifecycle.
2. اعتماد RAII lease يحرر نفسه عند كل مسار خروج وتدمير.
3. إعادة تصميم Recover ليضمن cleanup قبل إعادة التهيئة.
4. إضافة compensation لمسار فشل Start الجزئي.
5. تحويل Resource/Renderer/Audio/Platform/Scene/Plugin adapters إلى تكاملات مجال حقيقية أو إزالتها من قائمة التكاملات المعلنة مؤقتاً.
6. تنفيذ SCC ومسار الدورة وتشخيصها.
7. بناء Solver يدعم البدائل والقدرات والتعارضات والسياسات.
8. إضافة Context model حقيقي.
9. تنفيذ snapshots/history/diff/incremental invalidation/events.
10. إصلاح الاختبارات لتعمل بفاعلية في Release وإضافة حالات الانحدار المذكورة.

### المرحلة P2 — إكمال المنتج المؤسسي

1. Structured diagnostics وmetrics وretention.
2. Parallel execution planning.
3. Benchmarks وstress/fuzz/concurrency suites.
4. API modularization.
5. أمثلة استخدام فعلية لكل consumer، مع مشروع خارجي نظيف يستهلك الحزمة المثبتة.
6. وثائق عقود لكل Adapter ولكل علاقة وقيد وسياسة.

---

## 6. مصفوفة إغلاق النتائج

لا تغلق أي نتيجة بمجرد تعديل الملف أو إضافة اختبار لم يتم تشغيله.

| النتيجة | دليل الإغلاق الإلزامي |
|---|---|
| DG-01 CMake paths | Configure + Build فعلي لهدف Adapters في Windows |
| DG-02 Graph Domain | اختبارات نموذج/علاقات/قيود + consumer غير Lifecycle |
| DG-03 Adapters | دورة حياة فعلية لكل خدمة مالكة واختبارات فشل/تنظيف |
| DG-04 Recover lease | اختبار Recover وإعادة Initialize ثم نجاح Register بعد Shutdown |
| DG-05 double initialization | عدادات موارد واختبارات تمنع init المكرر أو تثبت idempotency |
| DG-06 Start compensation | fault injection بعد تخصيص جزئي والتحقق من cleanup |
| DG-07 RAII lease | اختبار تدمير Orchestrator دون Shutdown وعدم بقاء Registry مجمداً |
| DG-08 Cycle diagnostics | SCC + cycle witness + اختبار دورات حسب النوع والسياق |
| DG-09 Solver | بدائل متعددة، تعارضات، قيود انتقالية، تفسير اختيار/فشل |
| DG-10 Context | اختبارات platform/architecture/profile/project isolation |
| DG-11 Snapshots | immutable snapshots + diff + restore + crash/recovery |
| DG-12 Events | duplicate delivery/replay/consumer failure/idempotency |
| DG-13 APIs | contract tests لجميع الاستعلامات والواجهات المعلنة |
| DG-14 Incremental | مقارنة incremental results مع full rebuild على مجموعات بيانات مولدة |
| DG-15 Thread safety | اختبارات تزامن وTSan حيث تدعمه البيئة |
| DG-16 Release tests | إثبات أن Release ينفذ assertions/checks وكل حالات الاختبار |
| DG-17 Lifecycle tests | تشغيل كل مسارات الفشل وRecovery والتدمير |
| DG-18 Adapter tests | اختبار فعلي لكل Adapter مع نظامه المالك |
| DG-19 Diagnostics/metrics | اختبارات schema والدقة والحدود وretention/redaction |
| DG-20 Performance | benchmark/stress/fuzz بنتائج قابلة لإعادة الإنتاج |
| DG-21 Modularity | بناء مستهلك خارجي باستخدام public headers والحزمة المثبتة |
| DG-22 Execution plan | اختبار صحة batches والتوازي وإصدار الخطة |

## 7. حدود هذا التقرير

- هذا فحص ساكن للمصدر الموجود على commit المحدد أعلاه.
- لم يتم تشغيل CMake أو compiler أو CTest أو integration tests في هذه الجولة.
- لم يتم إجراء Windows runtime testing أو قياس أداء أو fuzzing.
- لم يتم تعديل منطق DependencyGraph في هذه المهمة؛ التغيير المقصود هو إضافة هذا التقرير الجنائي فقط.
- وجود اختبار في المستودع لا يعني أنه نجح، ووجود Adapter أو API لا يعني أن تكامله اكتمل.
- أي نتيجة تتطلب إثباتاً تشغيلياً تظل مفتوحة حتى تقديم سجل تشغيل فعلي من البيئة المستهدفة.

## 8. الحكم النهائي

DependencyGraph يحتوي نواة عملية لإدارة اعتماديات وحدات النظام وترتيب دورة حياتها، مع تكاملات فعلية مفيدة لـRuntime وPlayer وCooker. لكنه لا يزال بعيداً عن تحقيق العقد الكامل لمحرك الاعتماديات الموحد الذي يصفه README.

أخطر النقاط الحالية هي:
1. مسارات مصادر Adapters غير المتطابقة في CMake.
2. غياب Graph Domain العام واستبداله بنموذج Subsystem lifecycle محدود.
3. Adapters مجالّية شكلية لا تتصل بالخدمات التي تحمل أسماءها.
4. أخطاء Recover التي قد تسرّب Registry lease وتعيد تهيئة موارد قائمة.
5. غياب اللقطات التاريخية والتحليل التزايدي والأحداث والتشخيص التفسيري المطلوب.
6. فجوات اختبار Release ومسارات الفشل والتكامل.

**لا يُوصى باعتماد DependencyGraph حالياً بوصفه محرك الاعتماديات المركزي المكتمل لـGPlatform.** يمكن اعتباره نواة Subsystem Dependency/Lifecycle قيد التطوير، إلى أن تُنفذ الإصلاحات وتُثبت باختبارات تشغيل حقيقية وفق مصفوفة الإغلاق أعلاه.
