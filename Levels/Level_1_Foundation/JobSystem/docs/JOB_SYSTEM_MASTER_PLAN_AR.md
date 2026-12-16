# الخطة المعمارية الرئيسية — GPlatform Job System
## تدقيق رسمي، تحليل الفجوات، التصميم المستهدف، وخارطة التطوير

> **المستوى:** Level 1 — Foundation  
> **النظام:** JobSystem  
> **المرجع:** `Levels/Level_1_Foundation/JobSystem/`  
> **لغة الوثيقة:** العربية  
> **حالة الوثيقة:** تدقيق ساكن لمصدر المستودع وخطة هندسية؛ ليست شهادة اجتياز بناء أو اختبارات.  
> **قاعدة الملكية:** هذا المسار هو المالك الوحيد للتنفيذ الرسمي لنظام المهام. لا تنشأ نسخة موازية في مستوى آخر.

---

## 1. الملخص التنفيذي

JobSystem هو البنية التحتية المسؤولة عن تشغيل الأعمال المتوازية في GPlatform. يجب أن يوفّر واجهة موحدة وآمنة لإرسال المهام، ترتيبها، توزيعها على العمال، ربطها بالتبعيات، مراقبة نتائجها، إلغائها تعاونيًا، والتحكم في عمر العمال والضغط على الطوابير.

الموجود حاليًا ليس مجرد واجهة شكلية؛ توجد نواة تنفيذ فعلية في C++20. ومن أبرز قدراتها الحالية:

- إنشاء وإدارة مجموعة عمال Worker Pool.
- طوابير محلية لكل عامل مع خمس درجات أولوية.
- Work Stealing مع احترام قناع Affinity.
- تغيير عدد العمال تلقائيًا ضمن الحدود المضبوطة.
- Backpressure لطابور المهام المعلّقة.
- إرجاع `std::future` من Submit، وإظهار استثناءات المهمة عبر النتيجة ومعالج الإخفاق.
- JobGroup مع عدادات ومؤشر إلغاء تعاوني `std::stop_token`.
- JobSynchronization: Event وSemaphore وLatch وBarrier.
- RuntimeTaskCoordinator لبناء دفعات تنفيذ من التبعيات وتعارضات الوصول إلى الموارد.
- اختبارات مسجلة في CMake للنواة والمزامنة والاستمرارية/Continuation والإخفاق والضغط.

**التقييم العام:** أساس واعد ومتقدم نسبيًا، لكنه لم يصل بعد إلى مستوى محرك مهام إنتاجي مكتمل. أكبر المخاطر ليست غياب ThreadPool، بل وضوح العقود، تجنب التعليق الذاتي تحت الضغط، عدالة الأولويات، إدارة العمر والإلغاء، توحيد التنفيذ القديم والجديد، وقياس الأداء والتحقق منه على مستوى النظام.

### أهم أولويات الإصلاح

| الأولوية | الموضوع | لماذا هو مهم |
|---|---|---|
| P0 | إزالة ازدواجية التنفيذ القديم والجديد | منع وجود مصدرين للحقيقة وسلوكين مختلفين |
| P0 | منع Deadlock عند امتلاء الطابور | قد تتوقف جميع العمال إذا حاولت مهامها إرسال مهام جديدة |
| P0 | عقد Shutdown واضح وقابل للتحقق | لا يجوز أن يتوقف Runtime إلى الأبد بسبب مهمة عالقة |
| P0 | تعريف دقيق لدلالات الإلغاء والنتائج | لا تخلط بين طلب الإلغاء والإلغاء الفعلي |
| P1 | عدالة الأولويات وقيود Affinity | منع تجويع المهام وضمان تقدم المهام المقيدة |
| P1 | جدولة التبعيات وTask Graph | جعل الرسم البياني قابلاً للتنفيذ التزايدي وليس دفعات متزامنة فقط |
| P1 | Observability وBenchmarking | لا يمكن ادعاء الأداء دون قياسات قابلة للتكرار |
| P2 | واجهات Executor وواجهات خيوط الملكية | فصل السياسة عن التنفيذ وربط الأنظمة العليا بأمان |
| P2 | تحسينات NUMA وCache وMemory | تُنفذ بعد إثبات الحاجة بالقياس |

---

## 2. الدور الرسمي للنظام داخل GPlatform

### 2.1 لماذا يوجد في Level 1؟

لأن معظم الأنظمة العليا تحتاج إلى تنفيذ أعمال خارج الخيط الرئيسي، مثل:

- استيراد الأصول وفك ترميز الصور والصوت والفيديو.
- قراءة الملفات وتحليل البيانات وتحضير المشاهد.
- بناء Mesh وبيانات Animation وعمليات Character Creator.
- حسابات الفيزياء وECS وعمليات العالم.
- تجهيز بيانات Renderer على CPU قبل تسليمها إلى Render Thread.
- عمليات التحرير والحفظ والفهرسة والبحث.
- أعمال Plugins والخدمات الخلفية.

يجب أن يوفر Level 1 هذه القدرة دون أن يعرف تفاصيل Rendering أو Editor أو Audio أو Asset Pipeline.

### 2.2 حدود المسؤولية

**JobSystem مسؤول عن:**

1. قبول المهام ورفضها وفق حالة التشغيل والسعة والسياسة.
2. جدولة مهام CPU على العمال.
3. الأولويات وAffinity والتوازن بين الأحمال.
4. التبعيات ومجموعات المهام والانتظار.
5. الإلغاء التعاوني والمهل الزمنية وفق عقود محددة.
6. تمرير النتائج والاستثناءات وتقارير الفشل.
7. إدارة بدء العمال وإيقافهم وإعادة تشغيل النظام.
8. القياسات والتشخيص والضغط العكسي.

**ليس مسؤولاً عن:**

- تنفيذ أوامر GPU أو ضمان صلاحية استدعاء Graphics API من أي عامل.
- امتلاك دورة حياة Editor أو Runtime كاملة.
- حماية البيانات المشتركة تلقائيًا من Data Races.
- فرض إلغاء قسري لمهمة داخل كود لا يتعاون مع الإلغاء.
- استبدال EventBus أو DependencyGraph أو MemoryResources.
- تشغيل أعمال I/O غير المحدودة داخل CPU Worker Pool دون سياسة منفصلة.

### 2.3 قواعد الاعتماد

- JobSystem في Level 1 ولا يعتمد على أي Level أعلى.
- الأنظمة العليا تعتمد على واجهاته العامة ولا تصل إلى تفاصيل WorkerQueue الداخلية.
- Runtime يملك دورة حياة JobSystem ويبدأه ويوقفه وفق ترتيب الخدمات.
- EventBus ينقل أحداث الاكتمال أو الفشل عند الحاجة؛ لا يصبح JobSystem تابعًا له كي يعمل.
- TracingProfiling وLoggingDiagnostics يقدمان adapters اختيارية، مع منع الاعتماد الدائري.
- MemoryResources يمكن أن يوفّر Allocator/Pool مخصصًا لاحقًا، لكن لا يُفرض قبل قياس فائدة ذلك.

---

## 3. جرد ما هو موجود فعليًا

يعتمد هذا الجرد على الملفات التي كانت موجودة في شجرة `main` وقت التدقيق. وجود الملف أو اسمه لا يثبت أن كل حالة تشغيلية صحيحة أو أن الاختبارات اجتازت التنفيذ.

### 3.1 البناء والتوزيع

- `CMakeLists.txt` يبني مكتبة ثابتة `GPlatformJobSystem`.
- توجد أسماء Targets: `GPlatform::JobSystem` و`GPlatform::Level1::JobSystem`.
- الواجهة العامة منشورة من مجلد `Public`.
- الربط مع Threads واشتراط C++20 موجودان.
- Level 1 يضم Target النظام في `GPlatformLevel1Foundation`.
- يوجد Install rule لملفات الواجهة العامة.

**ملاحظة منصة:** CMake الخاص بالنظام يوقف الإعداد برسالة Fatal Error عند عدم استخدام MSVC. هذا قيد منصة فعلي في إعداد البناء الحالي، وليس دعمًا متعدد المنصات. يجب إما توثيق Windows/MSVC كهدف حصري مرحليًا، أو إزالة الحاجز وإضافة تطبيقات واختبارات حقيقية لكل منصة مستهدفة.

### 3.2 الواجهة العامة الحالية

| الملف | المسؤولية الحالية |
|---|---|
| `JobSystem.hpp` | Submit، دورة حياة العمال، الطوابير، Affinity، Scaling، Backpressure، Failure Handler |
| `JobTypes.hpp` | JobPriority وJobAffinity وتقارير الإخفاق والإيقاف والضغط |
| `JobGroup.hpp` | تجميع المهام والعدادات والإلغاء التعاوني والانتظار |
| `JobContinuation.hpp` | ربط Callable بمراحل لاحقة ضمن تنفيذ مهمة |
| `JobSynchronization.hpp` | Mutex وSharedMutex وEvent وSemaphore وLatch وBarrier |
| `RuntimeTaskCoordinator.hpp` | تسجيل مهام Runtime وتبعياتها ومواردها وتنفيذها على دفعات |

### 3.3 ملفات التنفيذ الحالية

- `Source/JobSystem.cpp`: إنشاء العمال، قبول المهام، الطوابير، Work Stealing، Scaling، Backpressure، Failure Handler، وShutdown.
- `Source/JobGroup.cpp`: إرسال دفعات المهام إلى JobGroup.
- `Source/JobSynchronization.cpp`: وحدة ترجمة للمزامنة؛ معظم التنفيذ الحالي داخل Header.
- `Source/RuntimeTaskCoordinator.cpp`: بناء DAG مبسط، كشف التبعيات غير المعروفة والدورات، وإنشاء حواف تعارض الموارد.

### 3.4 الاختبارات الموجودة

توجد ملفات اختبار ضمن:

- `Tests/Integration/JobSystemTests.cpp`
- `Tests/Concurrency/JobSynchronizationTests.cpp`
- `Tests/Unit/JobContinuationTests.cpp`
- `Tests/FailureRecovery/JobSystemFailureRecoveryTests.cpp`
- `Tests/Stress/JobSystemStressTests.cpp`

كما توجد ملفات إضافية تحت `Tests/Unit` و`Tests/Concurrency` و`Tests/Stress` و`Tests/FailureRecovery` تخص واجهات `Engine::ThreadPool` و`Engine::TaskGraph` القديمة. لا ينبغي اعتبارها اختبارات للواجهة الرسمية الجديدة قبل توحيد الملكية وربطها بعقودها الصحيحة.

الاختبارات المسجلة في الجذر لا تغطي كل الملفات الموجودة داخل مجلد Tests. يجب إنشاء مصفوفة تربط كل Test Source بهدف CMake واسم CTest وطبقة الاختبار، ثم إزالة الاختبارات اليتيمة أو نقلها بعد قرار توحيد التنفيذ.

---

## 4. نتائج التدقيق: الفجوات والمخاطر

التصنيفات التالية ناتجة عن مراجعة ساكنة للكود والعقود. يجب تحويل كل نقطة إلى اختبار قابل للتكرار قبل اعتبارها عيبًا مثبتًا أثناء التشغيل.

### 4.1 P0 — ازدواجية التنفيذ والملكية

يوجد تنفيذ أقدم منفصل تحت:

`EngineRuntime/StandaloneEngine/include/Engine/Threading`  
`EngineRuntime/StandaloneEngine/include/Engine/Tasks`  
`EngineRuntime/StandaloneEngine/src`

ويتضمن ThreadPool وTaskGraph وTaskScheduler وRealTimeTaskScheduler. هذا المسار يملك واجهات وخصائص تختلف عن الواجهة الرسمية `GPlatform::Core`، مثل بعض سياسات deadlines وretry وstats.

**المشكلة:** يمكن أن يستمر مطور في إضافة ميزة إلى نسخة دون الأخرى، أو أن يستورد نظام أعلى الواجهة القديمة ويترك النظام الرسمي بلا مستخدمين.

**القرار المطلوب:**

1. اعتماد `GPlatform::Core::JobSystem` وواجهاته داخل `Public/GPlatform/Core` بوصفها المصدر الرسمي الوحيد.
2. إعداد جرد لكل استخدامات `Engine::ThreadPool` و`Engine::TaskGraph` و`Engine::TaskScheduler`.
3. ترحيل المستهلكين إلى واجهات GPlatform الرسمية.
4. نقل السلوك المفيد من التنفيذ القديم عبر تصميم ومراجعة واختبارات، لا عبر نسخ عشوائي.
5. بعد انتهاء الترحيل، حذف التنفيذ القديم أو إبقاؤه Adapter مؤقتًا محدد العمر مع تحذير إزالة وموعد نهائي.
6. منع أي Target جديد من ربط المسار القديم.

لا تحذف النسخة القديمة قبل إثبات عدم وجود مستهلكين لها.

### 4.2 P0 — Deadlock محتمل في Backpressure

الطابور محدود اختياريًا، و`Enqueue` ينتظر على `m_spaceCondition` عندما يبلغ عدد المهام المعلّقة السعة القصوى.

إذا كان كل Worker ينفذ مهمة تحاول إرسال مهمة أخرى، والطابور ممتلئ، فقد تنتظر جميع العمال مساحة في الطابور بينما لا يوجد عامل متاح لسحب مهمة وتحرير المساحة.

**المطلوب:**

- منع الحجب غير المحدود عند الإرسال من Worker إلى النظام نفسه.
- إضافة سياسات قبول واضحة: Reject، TrySubmit، WaitFor(timeout)، CallerRuns/Inline وفق شروط آمنة، أو مسار Local Queue مضبوط.
- دعم StopToken للإرسال المنتظر.
- تمييز `QueueFull` و`SchedulerStopped` و`SubmissionCancelled` كأسباب مستقلة.
- اختبار N workers ترسل مهامًا فرعية إلى طابور ممتلئ، مع إثبات عدم التعليق.
- وضع حد زمني لاختبارات Deadlock، لا الاكتفاء بانتظار غير محدود.

### 4.3 P0 — دلالات Shutdown والمهام العالقة

العقد الحالي يذكر أن مهلة Shutdown تشخيصية وأن العمال يتم Join لها للحفاظ على العمر. هذا يعني أن المهلة لا تضمن عودة الدالة في وقت محدد إذا كانت مهمة عاملة عالقة أو لا تستجيب.

**المطلوب تعريفه صراحةً:**

- `StopAccepting`: منع أي إرسال جديد.
- `RequestStop`: طلب إيقاف تعاوني لكل المجموعات والمهام التي تدعم ذلك.
- `Drain`: السماح بإكمال الأعمال المقبولة.
- `CancelPending`: إسقاط الأعمال التي لم تبدأ وفق سياسة محددة وإكمال Futures بحالة Cancelled.
- `WaitStopped(timeout)`: انتظار محدود يعيد تقريرًا حقيقيًا دون الادعاء بإيقاف قسري.
- `Join`: تحرير موارد الخيوط بعد إثبات انتهاء عملها.

يجب توضيح ما يحدث عند استدعاء Shutdown من Worker، ومن Failure Handler، ومن خيطين خارجيين بالتزامن، وعند تكرار الاستدعاء، وعند Start بعد Shutdown.

**قاعدة:** لا تستخدم Thread Detach لتجاوز مشكلة العمر. إذا انتهت مهلة الانتظار، يجب أن تبقى ملكية النظام وموارده سليمة وأن يعود تقرير واضح بأن الإيقاف لم يكتمل.

### 4.4 P0 — حدود الإلغاء والنتائج

JobGroup يمرر `std::stop_token`، وهذا إلغاء تعاوني. المهمة التي لا تفحص الرمز لا يمكن إيقافها بأمان.

توجد نقطة دلالية تحتاج إلى توثيق: إذا طُلب الإلغاء أثناء تنفيذ المهمة ثم أكملت المهمة بنجاح لأنها لم تتوقف، فلا ينبغي أن يخلط التقرير بين نجاح التنفيذ وطلب الإلغاء.

**التصميم المطلوب:**

- حالات منفصلة: Created، Queued، Running، Succeeded، Failed، CancellationRequested، Cancelled، DeadlineExceeded.
- `CancellationRequested` حدث/إشارة، أما `Cancelled` فهي نتيجة نهائية فقط عندما تتوقف المهمة وفق العقد.
- نتائج Future تحمل قيمة أو استثناء أو حالة إلغاء واضحة.
- تعريف سلوك المهمة التي تقبل StopToken وتختار تجاهله.
- اختبار الإلغاء قبل البدء وأثناء التشغيل وبعد الاكتمال، واختبار Race بين الإلغاء والاكتمال.

### 4.5 P1 — عدالة الأولويات ومنع Starvation

الواجهة الحالية تعرف خمس أولويات. التنفيذ يفحص طوابير الأولويات بالترتيب الثابت من Critical إلى Background. لا يظهر في مسار التنفيذ الرسمي نظام Aging أو Budget أو Quota يضمن تقدم الأولويات الأدنى.

**المخاطر:** استمرار وصول Critical/High قد يؤخر Low/Background إلى أجل غير محدد.

**المطلوب:**

- Aging مضبوط بالزمن أو عدد عمليات السحب.
- حصص تنفيذ أو Weighted Fair Scheduling.
- حد أقصى لسلسلة المهام الحرجة قبل خدمة مستوى أدنى.
- أولوية Deadline لا تتجاوز دائمًا العدالة.
- تعريف سياسة FIFO/LIFO لكل Queue.
- قياس P50/P95/P99 لزمن الانتظار حسب الأولوية.
- اختبارات Starvation طويلة مع تدفق مستمر من المهام عالية الأولوية.

### 4.6 P1 — Affinity وقيود عدد العمال

`JobAffinity` يعتمد على قناع 32-bit، وتهيئة Scaling تحدد سقفًا لا يتجاوز 32 عاملًا.

هذا قرار تنفيذي مفهوم كبداية لكنه قيد تصميمي ينبغي ألا يصبح قيدًا غير موثق لكل الأجهزة. كما يجب ضمان عدم تعليق مهمة إذا اختفى العامل الوحيد المسموح له بها أو تغيرت مجموعة العمال.

**المطلوب:**

- تعريف WorkerId ثابت مستقل عن عدد العمال النشطين.
- دعم Affinity ديناميكي أو توثيق الحد 32 كقيد مقصود.
- رفض الأقنعة التي لا تطابق WorkerId موجودًا برسالة خطأ محددة.
- اختبار Scale-up/Scale-down مع مهام مثبتة على Worker بعينه.
- منع تقليص عامل عليه مهام Affinity غير قابلة للنقل قبل تصريفها.
- فصل CPU Affinity الحقيقي الخاص بنظام التشغيل عن Scheduler Affinity الداخلي؛ لا تدّعِ تثبيت الخيط على CPU Core ما لم يتم تطبيق ذلك فعلًا.

### 4.7 P1 — RuntimeTaskCoordinator وTask Graph

المنسق الحالي يبني حوافًا من dependencies، ثم يضيف ترتيبًا بين المهام المسجلة التي تتعارض على مورد: Read/Read متوافق، وأي Write يفرض حافة وفق ترتيب التسجيل.

هذه بداية مفيدة لكنها ليست بعد Task Graph عامًّا عالي الأداء.

**الفجوات:**

- تنفيذ دفعات متزامنة والانتظار على كل Future قبل الانتقال إلى الدفعة التالية.
- لا يوجد إطلاق فوري للعقدة بمجرد اكتمال أسلافها؛ وهذا يقلل التوازي في الرسوم غير المتوازنة.
- لا يوجد تعريف غني لنتائج كل عقدة عند فشل سلفها.
- لا توجد سياسات واضحة لإلغاء بقية الرسم أو مواصلة الفروع المستقلة.
- لا توجد Priority/Deadline/TaskClass على عقد الرسم الرسمي.
- لا توجد عقد موارد typed أو ResourceId ثابت؛ الموارد ممثلة بأسماء نصية.
- لا توجد حدود صريحة لدورة حياة Graph أو إعادة استخدامه أو تحديثه.
- لا توجد واجهة لتتبع المسار الحرج Critical Path.

**المطلوب:** Graph immutable بعد Compile، مع كشف أخطاء مبكر، وحالة مستقلة لكل عقدة، وجدولة جاهزيات incrementally، وسياسة Failure Propagation معلنة.

### 4.8 P1 — Continuations ليست بعد نموذج Async Continuations كاملًا

`JobContinuation.hpp` ينفذ Work ثم Next داخل Callable واحد على Worker واحد. هذا مفيد لتسلسل مراحل صغيرة، لكنه لا يساوي Continuation مستقلة تُجدول عند اكتمال Future، ولا يساوي Task Graph.

يجب توضيح الاسم والعقد أو تطوير API يتيح:

- Continuation تُجدول بعد اكتمال المهمة السابقة.
- عدم حجب Worker بانتظار Future من Worker آخر.
- تمرير نتيجة المرحلة السابقة أو الاستثناء.
- نقل Cancellation Scope والـ Deadline والـ Trace Context.
- منع Continuation من استخدام كائنات انتهى عمرها.
- اختبار سلسلة طويلة وفشل منتصف السلسلة وإلغاءها.

### 4.9 P1 — Synchronization Primitives

توجد Event وSemaphore وLatch وBarrier، لكنها تحتاج عقودًا أدق:

- بعض الانتظارات القابلة للإلغاء تستخدم polling بفواصل زمنية قصيرة؛ الأفضل استخدام Stop Callback أو آلية إشعار تستيقظ فور طلب الإلغاء.
- لا توجد نسخة Timed/Cancelable من كل Primitive.
- يجب تعريف سلوك Signal المتكرر في Auto-reset Event.
- يجب اختبار Release/Wait races وReset/Signal races.
- Barrier تحتاج توثيق سلوك ArriveAndDrop وماذا يحدث عند فشل مشارك أو خروجه.
- يجب إضافة اختبارات ضغط وتنافس وThreadSanitizer حيث تدعم المنصة ذلك.

### 4.10 P1 — Observability غير كافية في الواجهة الرسمية

توجد عدادات Pending وWorkerCount وStealCount وFailureCount وBackpressure Snapshot، لكنها لا تعطي صورة أداء كاملة.

**المقاييس المقترحة:**

- submitted / accepted / rejected / started / completed / failed / cancelled.
- pending وactive حسب الأولوية.
- queue wait وexecution duration: min/mean/max وP50/P95/P99.
- worker utilization وidle time وsteal attempts/success/failure.
- backpressure duration وblocked producer time.
- scale-up/down events.
- deadline misses وcancellation latency.
- task graph critical path وready-node count.
- أسباب الفشل حسب النوع.
- قياسات per-subsystem مع عدم كشف بيانات حساسة.

يجب أن تكون القياسات منخفضة الكلفة وقابلة للإيقاف، وألا يؤدي Failure Handler أو Tracing إلى Recursion أو Deadlock.

### 4.11 P1 — الاعتماد على منصة واحدة

CMake الحالي يفرض MSVC. إن كان Windows هو الهدف الأول، وثّق ذلك كقرار إصدار. أما إذا كان GPlatform يستهدف Windows/Linux/macOS أو Android، فيجب بناء طبقة Platform مستقلة وإضافة اختبارات لكل Toolchain. لا يكفي إزالة رسالة Fatal Error دون التحقق من الكود والـ atomics والـ threading والـ build flags على المنصات الأخرى.

### 4.12 P2 — غياب واجهات تشغيل متخصصة

لا توجد في الواجهة الرسمية الحالية عقود واضحة منفصلة لـ:

- CPU Worker Executor.
- Main/Game Thread Executor.
- Render Thread Executor.
- I/O Background Executor.
- Long-running service tasks.

ليس المطلوب جعل كل نوع Thread Pool مستقلًا؛ المطلوب توفير Scheduling Domains أو Executors بحدود ملكية واضحة، بحيث لا تُنفذ أعمال الواجهة أو Graphics API على عامل عشوائي.

---

## 5. التصميم المستهدف المقترح

### 5.1 المبادئ

1. **Single Source of Truth:** تنفيذ رسمي واحد وواجهات عامة واحدة.
2. **Structured Concurrency:** كل مهمة تابعة لها Scope/Group واضح يملك عمرها ونتيجتها.
3. **No Silent Failure:** كل فشل قابل للرصد من Future أو Receipt أو Failure Sink.
4. **No Unsafe Cancellation:** الإلغاء تعاوني ومحدد الحدود، لا إنهاء قسري للخيوط.
5. **Bounded Resources:** حدود للمهام والذاكرة والانتظار والضغط.
6. **Explicit Scheduling Policy:** الأولوية والعدالة وAffinity وDeadline عقود لا تفاصيل مخفية.
7. **No Blocking Worker Dependency:** تجنب انتظار Worker لمهمة لا يمكن أن تتقدم إلا على Worker آخر.
8. **Observable by Design:** Trace/Stats متاحة دون تكلفة غير مقبولة.
9. **Platform Abstraction:** لا تتسرب تفاصيل OS إلى واجهة النظام العامة.
10. **Evidence-Based Performance:** أي تحسين يجب أن تدعمه Benchmarks قابلة للتكرار.

### 5.2 الطبقات

```text
Higher-Level Systems
  Asset / Scene / ECS / Rendering / Audio / Video / Editor / Plugins
                         |
                 JobSystem Public API
                         |
       Submission + JobHandle + JobGroup + TaskScope
                         |
           Scheduler Policy / Admission Control
                         |
       Ready Queues + Priority + Affinity + Fairness
                         |
          Worker Pool + Work-Stealing Scheduler
                         |
       Task Graph / Dependencies / Continuations
                         |
    Cancellation + Deadline + Failure + Completion
                         |
        Metrics + Tracing + Diagnostics Adapters
                         |
          Platform Threading / Clock / Atomics
```

### 5.3 أنواع المهام

يجب أن يميز النظام على الأقل بين:

- **Short CPU Job:** مهمة قصيرة قابلة للسحب بين العمال.
- **Long CPU Job:** مهمة طويلة، يجب تقسيمها أو إعطاؤها سياسة واضحة حتى لا تحتجز Worker.
- **I/O Task:** انتظار I/O لا يستهلك CPU Worker طوال مدة الانتظار؛ يمكن أن يستخدم I/O executor منفصلًا.
- **Pinned Task:** مهمة تحتاج Scheduler Worker محددًا لسبب موثق.
- **Main-thread Task:** مهمة تُنفذ في خيط التطبيق الرئيسي عبر Queue/Executor يفرغه Runtime.
- **Render-thread Task:** مهمة تُرسل إلى مالك Render Thread ولا تنفذ على CPU Worker عشوائي.
- **Deadline Task:** مهمة لها موعد نهائي ونتيجة واضحة عند تجاوزه؛ ليس ضمانًا لنظام Real-Time Hard Deadline.

### 5.4 عقود JobHandle وJobResult

يُوصى بواجهة typed handle تدير الحالة والنتيجة بدل الاعتماد على Future منفرد في كل تكامل.

مفاهيم مقترحة:

- `JobId`: هوية فريدة.
- `JobState`: حالة دورة الحياة.
- `JobResult<T>`: قيمة أو خطأ أو إلغاء أو انتهاء مهلة.
- `JobHandle<T>`: مراقبة المهمة وانتظارها وإرفاق Continuation.
- `JobOptions`: Priority وAffinity وDeadline وCancellation وTraceContext.
- `JobReceipt`: معلومات القبول والتوقيت والرفض.
- `JobContext`: StopToken وDeadline وJobId وTraceId وResourceBudget.

لا يجب تثبيت أسماء الملفات أو الأنواع قبل مراجعة API الحالي والتوافق الخلفي؛ هذه عقود مستهدفة مقترحة وليست ملفات موجودة.

### 5.5 Scheduler وQueue Model

التوصية هي تطوير النموذج الحالي تدريجيًا بدل إعادة كتابة Work-Stealing من الصفر:

- Local deque لكل Worker.
- Global injection queue لإرسال الأعمال من الخيوط الخارجية.
- سياسة واضحة لمهام Affinity.
- Steal من الطرف المقابل للـ deque.
- Aging/Quota لمنع Starvation.
- مسار خاص للمهام التي لا يمكن نقلها.
- Backpressure لا يحبس كل العمال.
- Batch submission لتقليل كلفة ملايين المهام الصغيرة.
- دعم grain-size/ParallelFor في طبقة أعلى من النواة بعد قياس overhead.

لا تنتقل إلى Lock-free Chase-Lev أو NUMA-aware scheduling إلا بعد قياس أن الأقفال الحالية أصبحت عنق زجاجة. صحة الخوارزمية أهم من ادعاء lock-free.

### 5.6 Task Graph Compiler/Executor

اقترح فصل الرسم إلى مرحلتين:

**Compile:**
- التحقق من IDs والتبعيات.
- كشف التكرار والدورات.
- تحويل الموارد إلى IDs typed.
- بناء adjacency/indegree.
- حساب العقد الجاهزة والمستويات والمسار الحرج.
- تجميد Graph Definition.

**Execute:**
- جدولة العقد الجاهزة فورًا.
- عند اكتمال عقدة، تحديث عدد التبعيات المتبقية للعقد التابعة.
- نشر العقد الجديدة مباشرة دون انتظار دفعة كاملة.
- تطبيق سياسة فشل: CancelDescendants أو ContinueIndependentBranches أو FailFast.
- إنتاج GraphExecutionReport مع حالة كل عقدة.
- احترام Cancellation Scope وDeadline وPriority.

### 5.7 Failure Model

يجب أن تكون هناك طبقة موحدة:

- التقاط الاستثناءات داخل حدود المهمة.
- حفظ الاستثناء الأصلي دون فقد نوعه.
- إكمال JobHandle دائمًا بحالة نهائية.
- Failure Handler لا يُستدعى تحت أقفال داخلية.
- لا يسمح لمعالج الفشل بإسقاط Worker.
- Retry اختياري فقط للمهام التي صرّحت بأنها قابلة لإعادة التنفيذ؛ لا تعِد تلقائيًا تنفيذ Side Effects.
- Retry Policy تتضمن حدًا أقصى، Backoff، Jitter، وتصنيف أخطاء.
- Dead-letter queue ليست ضرورية لكل CPU Job، لكن يمكن إضافة Failure Archive/Diagnostic Ring Buffer للأخطاء غير المعالجة.

---

## 6. هيكل الملفات المستهدف

الهيكل أدناه **مقترح للتطوير**؛ لا يعني أن الملفات موجودة حاليًا. يجب إضافة كل ملف عندما توجد له مسؤولية فعلية واستخدام واختبار.

```text
JobSystem/
├── CMakeLists.txt
├── README.md
├── ARCHITECTURE.md
├── THREADING_MODEL.md
├── docs/
│   ├── JOB_SYSTEM_MASTER_PLAN_AR.md
│   ├── API_CONTRACTS.md
│   ├── SCHEDULING_POLICIES.md
│   ├── CANCELLATION_AND_SHUTDOWN.md
│   ├── TASK_GRAPH.md
│   ├── PERFORMANCE_AND_BENCHMARKS.md
│   ├── PLATFORM_SUPPORT.md
│   └── INTEGRATION_GUIDE.md
├── Public/GPlatform/Core/
│   ├── JobSystem.hpp
│   ├── JobTypes.hpp
│   ├── JobOptions.hpp
│   ├── JobHandle.hpp
│   ├── JobResult.hpp
│   ├── JobContext.hpp
│   ├── JobGroup.hpp
│   ├── JobScope.hpp
│   ├── JobContinuation.hpp
│   ├── JobExecutor.hpp
│   ├── JobScheduler.hpp
│   ├── JobAffinity.hpp
│   ├── JobPriority.hpp
│   ├── JobQueuePolicy.hpp
│   ├── JobFailure.hpp
│   ├── JobMetrics.hpp
│   ├── JobDiagnostics.hpp
│   ├── JobSynchronization.hpp
│   ├── TaskGraph.hpp
│   ├── TaskGraphBuilder.hpp
│   ├── TaskGraphResult.hpp
│   └── RuntimeTaskCoordinator.hpp
├── Source/
│   ├── JobSystem.cpp
│   ├── JobGroup.cpp
│   ├── JobSynchronization.cpp
│   ├── RuntimeTaskCoordinator.cpp
│   ├── Scheduler/
│   │   ├── Worker.cpp
│   │   ├── WorkerPool.cpp
│   │   ├── WorkStealing.cpp
│   │   ├── PriorityPolicy.cpp
│   │   ├── AffinityPolicy.cpp
│   │   └── QueueAdmission.cpp
│   ├── TaskGraph/
│   │   ├── TaskGraphCompiler.cpp
│   │   ├── TaskGraphExecutor.cpp
│   │   └── DependencyTracker.cpp
│   ├── Lifecycle/
│   │   ├── JobSystemLifecycle.cpp
│   │   └── ShutdownCoordinator.cpp
│   └── Diagnostics/
│       ├── JobMetrics.cpp
│       └── JobFailureReporter.cpp
├── Platform/
│   ├── Windows/
│   ├── Linux/
│   ├── Apple/
│   └── Android/
├── Tests/
│   ├── Unit/
│   ├── Concurrency/
│   ├── Integration/
│   ├── FailureRecovery/
│   ├── Lifecycle/
│   ├── TaskGraph/
│   ├── Stress/
│   ├── Fuzz/
│   └── Performance/
└── Benchmarks/
    ├── SubmissionThroughput.cpp
    ├── WorkStealing.cpp
    ├── PriorityFairness.cpp
    ├── QueueContention.cpp
    └── TaskGraphScheduling.cpp
```

### ملفات ذات أولوية عالية

1. `JobOptions.hpp`: توحيد سياسة المهمة بدل تمرير خيارات متفرقة.
2. `JobHandle.hpp` و`JobResult.hpp`: فصل حالة المهمة عن Future implementation.
3. `JobScope.hpp`: ملكية مهام الأبناء وإكمالها وإلغاؤها.
4. `QueueAdmission.cpp`: سياسات Reject/Wait/Timeout/CallerRuns بشكل آمن.
5. `ShutdownCoordinator.cpp`: إيقاف مرحلي وتقرير حقيقي.
6. `TaskGraphCompiler.cpp` و`TaskGraphExecutor.cpp`: فصل بناء DAG عن تشغيله.
7. `JobMetrics.hpp`: واجهة موحدة للقياسات.
8. `Platform/*`: فقط عند بدء دعم منصات متعددة فعليًا.

---

## 7. التكامل الصحيح مع بقية GPlatform

### 7.1 Runtime

Runtime هو مالك JobSystem. يجب أن ينشئه مرة واحدة ضمن Runtime Context، ويحقن واجهته إلى الأنظمة المحتاجة. تجنب Singleton عالمي مخفي يصعب اختباره أو إيقافه.

ترتيب بدء مقترح:
1. تحميل Configuration والتحقق منها.
2. تهيئة Logging/Diagnostics.
3. تهيئة Tracing.
4. إنشاء JobSystem وإعداد Worker Count وQueue Budgets.
5. بدء العمال.
6. تهيئة الأنظمة التي تعتمد عليه.
7. فتح قبول المهام للأنظمة العليا.

ترتيب الإيقاف:
1. منع الأنظمة العليا من إنشاء أعمال جديدة.
2. إيقاف Producers.
3. إغلاق قبول JobSystem.
4. طلب الإلغاء التعاوني حسب السياسة.
5. تصريف الأعمال المقبولة أو إلغاء المعلّق.
6. انتظار المهام العاملة ضمن مهلة مراقبة.
7. إصدار Shutdown Report.
8. تحرير الأنظمة التابعة ثم JobSystem.

### 7.2 EventBus

- JobSystem لا يحتاج EventBus كي يرسل مهمة.
- يمكن نشر JobCompleted/JobFailed كإشعار اختياري عبر Adapter.
- لا تنشر كل مهمة حدثًا افتراضيًا؛ ذلك قد يخلق حملًا زائدًا.
- يجب أن تكون الإشعارات خارج الأقفال الداخلية.

### 7.3 MemoryResources

- استخدم Allocator/Pool للمهام فقط بعد Benchmark.
- عالج عمر البيانات الملتقطة داخل Callable.
- لا تسمح بمراجع إلى stack objects تتجاوز عمرها.
- وضح ownership لـ payload وshared buffers.
- ضع حدًا للذاكرة الملتقطة والمهام المتراكمة، لا لعدد المهام فقط.

### 7.4 TracingProfiling وLoggingDiagnostics

كل مهمة مهمة يجب أن تحمل:
- JobId.
- ParentJobId أو GroupId.
- TraceId/SpanId.
- SubsystemId.
- Priority وQueue Class.
- زمن القبول والبدء والانتهاء.
- النتيجة النهائية وسبب الفشل.

لا تسجل كل مهمة قصيرة على مستوى Info افتراضيًا؛ استخدم sampling أو counters لتجنب إغراق السجلات.

### 7.5 Rendering

- لا تنفذ Graphics API على Worker عشوائي.
- Workers تحضر CPU-side command/data.
- Render Thread يملك إرسال الأوامر إلى Graphics Context.
- أي Upload له حدود واضحة للـ staging buffer والـ synchronization.
- لا تنتظر GPU من Worker بطريقة تستهلك كل العمال.

### 7.6 Asset/Video/Audio/Character Creator

- استخدم JobGroup لكل عملية Import/Build/Export ذات عمر واضح.
- إلغاء عملية المستخدم يلغي المهام التابعة التي لم تعد مطلوبة.
- لا تستخدم Retry تلقائيًا لعمليات كتابة أو تعديل غير idempotent.
- النتائج النهائية تُعاد إلى الخيط المالك للواجهة/المشهد.
- يجب أن تبقى موارد المشروع/المشهد حية حتى انتهاء المهام التي تستخدمها.

---

## 8. خطة التطوير المرحلية

### P0 — توحيد المصدر وسلامة النواة

- حسم النسخة الرسمية وإيقاف التوسع في EngineRuntime/StandaloneEngine.
- جرد المستهلكين ونقلهم تدريجيًا.
- إصلاح Backpressure deadlock ومنع Worker self-blocking.
- توحيد حالات Job ونتائج الإلغاء.
- تصميم Shutdown state machine وتقرير إيقاف صادق.
- إضافة اختبارات Lifecycle وRace وNested Submission.
- إضافة اختبارات Worker failure وFailure Handler reentrancy.

**بوابة القبول:** لا يوجد مساران رسميان، ولا تعليق عند امتلاء الطابور في nested submission، ولا تسرب أو استخدام بعد Shutdown، وكل مهمة مقبولة تنتهي بحالة قابلة للرصد.

### P1 — جودة الجدولة والعدالة

- Aging أو Quota للأولويات.
- سياسة Affinity ثابتة وآمنة مع Scaling.
- قياسات زمن الانتظار والتنفيذ.
- Batch Submit وTrySubmit وSubmitFor.
- اختبار Starvation وQueue saturation وScale-up/down.
- توثيق FIFO/LIFO لكل مسار.

**بوابة القبول:** لا تجويع غير محدود في الحمل المختبر، ولا تضارب بين Affinity وScaling، وتظهر القياسات زمن الانتظار لكل فئة.

### P2 — Structured Concurrency وTask Graph

- JobScope/JobGroup متكامل.
- Cancellation propagation.
- JobHandle/JobResult.
- TaskGraph compile/execute منفصلان.
- جدولة العقد فور جاهزيتها.
- سياسة فشل الفروع المستقلة والتابعة.
- Continuations مجدولة بشكل صحيح.

**بوابة القبول:** DAGs الكبيرة تعمل دون انتظار دفعات غير ضرورية، وفشل عقدة يعطي نتائج حتمية لكل عقدة تابعة ومستقلة.

### P3 — Observability وPerformance

- JobMetrics وTrace adapters.
- Benchmarks قابلة للتكرار.
- قياس contention وcache misses عند الإمكان.
- مقارنة Work-Stealing مع Global Queue كمرجع.
- تحديد grain size الموصى به.
- حدود الذاكرة والـ Queue Budget.
- Dashboard/Profiler integration اختياري.

**بوابة القبول:** كل ادعاء أداء مرفق بإعداد الجهاز، workload، عدد العمال، المتوسط وP95/P99، والنتائج الخام.

### P4 — Platform & Runtime Integration

- فصل Platform Threading/Clock primitives.
- إضافة Windows أولًا ثم منصات GPlatform المستهدفة وفق مصفوفة رسمية.
- حقن JobSystem في Runtime Context.
- ترحيل المستهلكين وإزالة الـ ThreadPools المحلية غير المبررة.
- اختبار Startup/Shutdown للنظام الكامل.

**بوابة القبول:** لا توجد خيوط طويلة العمر غير مملوكة بوضوح، ولا تعتمد الأنظمة العليا على مسار Engine القديم.

### P5 — تحسينات متقدمة اختيارية

- NUMA-aware scheduling.
- Cache-aware task placement.
- Lock-free deque إذا أثبت القياس الحاجة.
- I/O executor مستقل.
- CPU/GPU heterogeneous task graph عبر واجهات منفصلة.
- Dynamic workload hints وadaptive grain size.

هذه تحسينات لاحقة وليست شروطًا لإعلان نواة سليمة.

---

## 9. مصفوفة الاختبارات المطلوبة

### 9.1 Unit

- Start/Shutdown/Restart.
- Submit return types: void/value/reference restrictions.
- Invalid priority/affinity.
- Empty/closed JobGroup.
- JobEvent manual/auto reset.
- Semaphore bounds.
- Latch over-arrival.
- Barrier phases/drop.
- Continuation success/failure.
- TaskGraph duplicate/missing dependency/cycle.

### 9.2 Concurrency & Race

- آلاف Producers مع عدة Workers.
- Submit أثناء Shutdown.
- Shutdown من Worker ومن Failure Handler.
- Shutdown متزامن من أكثر من خيط.
- Scale-up/down أثناء ضغط Queue.
- Affinity مع Worker retirement.
- Failure Handler يتسبب في إرسال مهمة.
- Stop request متزامن مع Completion.
- JobGroup Submit مقابل CloseAndWait.
- Event Signal/Reset/Wait races.

### 9.3 Deadlock & Liveness

- كل Worker يرسل Child Job والطابور ممتلئ.
- Parent ينتظر Child على Pool صغير.
- مهمة تنتظر Group يحتويها.
- Failure Handler ينتظر مهمة أخرى.
- Barrier مع مشارك لا يصل.
- إيقاف أثناء مهمة I/O أو مهمة طويلة.
- Queue saturation مع StopToken وTimeout.

كل اختبار liveness يجب أن يمتلك watchdog وحدًا زمنيًا، وأن يخرج تقريرًا عند الفشل بدل تعليق CI.

### 9.4 Failure Recovery

- استثناء من Callable.
- استثناء من Failure Handler.
- فشل إنشاء Worker.
- فشل تخصيص Queue.
- فشل Submit بسبب Backpressure.
- إلغاء قبل التشغيل وأثناء التشغيل.
- انتهاء Deadline قبل التنفيذ وأثناء التنفيذ.
- فشل Dependency في TaskGraph.
- Retry لمهمة idempotent فقط.
- ضمان إكمال كل Promise/Handle مرة واحدة.

### 9.5 Stress & Soak

- 1M مهمة صغيرة، مع قياس overhead.
- أحمال مختلطة قصيرة وطويلة.
- توزيع Zipf وغير متوازن.
- 1/2/4/8/16/32 عاملًا حسب الجهاز.
- Queue capacities صغيرة وكبيرة.
- 30–60 دقيقة Soak.
- مراقبة نمو الذاكرة وThread count وPending count.
- تشغيل متكرر Start/Stop.

### 9.6 Sanitizers & Static Analysis

- AddressSanitizer.
- ThreadSanitizer على Toolchains التي تدعمه.
- UndefinedBehaviorSanitizer حيث يتاح.
- MSVC static analysis / clang-tidy بحسب بيئة البناء.
- فحص تسرب الموارد وDeadlock.
- لا تعتبر عدم توفر Sanitizer على منصة ما نجاحًا؛ سجّل الحالة كـ Not Available.

### 9.7 Benchmarks

قِس على الأقل:
- Submit throughput.
- Submit-to-start latency.
- Task execution overhead.
- Work-steal success ratio.
- Queue contention.
- Fairness per priority.
- Scale-up/down latency.
- TaskGraph scheduling overhead.
- Memory per pending task.

لا تعتمد رقمًا مستهدفًا مطلقًا قبل جمع Baseline على الأجهزة المعتمدة. حدّد Regression Budget لكل منصة بعد توفر بيانات حقيقية.

---

## 10. معايير القبول النهائية

لا يُعلن JobSystem جاهزًا للإنتاج إلا عند تحقق جميع البنود الحرجة:

- [ ] مصدر تنفيذ رسمي واحد.
- [ ] لا توجد واجهات عامة تعتمد على مسار Legacy.
- [ ] CMake targets مستقلة وقابلة للاستهلاك والتثبيت.
- [ ] دعم المنصات موثق ومثبت بالبناء الفعلي.
- [ ] لا يوجد Deadlock في nested submission تحت Backpressure.
- [ ] Submit/Reject/Wait/Timeout حالات منفصلة.
- [ ] Shutdown لا يدّعي اكتمالًا قبل انتهاء العمال.
- [ ] إعادة التشغيل بعد الإيقاف لها عقد واختبار.
- [ ] إلغاء تعاوني بنتائج دقيقة.
- [ ] كل Future/Handle ينتهي مرة واحدة فقط.
- [ ] لا تجويع غير محدود للأولويات.
- [ ] Affinity لا تضيع عند Scaling.
- [ ] TaskGraph يكشف الدورات والتبعيات غير المعروفة.
- [ ] TaskGraph ينشر العقد الجاهزة فورًا.
- [ ] Failure propagation موثق ومختبر.
- [ ] Metrics تشمل queue wait وexecution وP95/P99.
- [ ] Tests مسجلة في CTest ومتصلة بالـ Target الصحيح.
- [ ] Stress/Soak/Sanitizer تقاريرها محفوظة.
- [ ] Runtime يملك دورة الحياة ويحقن الخدمة.
- [ ] Rendering وUI وI/O لها Execution Domains مناسبة.
- [ ] لا توجد ادعاءات Hard Real-Time أو Lock-Free دون إثبات.

---

## 11. قرارات يجب عدم اتخاذها مبكرًا

1. **لا تعِد كتابة المجدول بالكامل** قبل وجود Benchmark يثبت قصور التنفيذ الحالي.
2. **لا تجعل كل شيء Lock-Free**؛ correctness ووضوح الملكية أهم من ذلك.
3. **لا تدمج I/O وCPU وRender Thread في Queue واحدة**.
4. **لا تضف Retry تلقائيًا لكل مهمة**؛ قد يكرر آثارًا جانبية.
5. **لا تعتبر StopToken إلغاءً قسريًا**.
6. **لا تعتبر Timeout حدًا زمنيًا مضمونًا لإيقاف كود غير متعاون**.
7. **لا تنشئ Global Singleton** يربط كل الأنظمة بعمر غير قابل للتحكم.
8. **لا تنشئ ملفات واجهة فارغة أو Stubs** لتبدو البنية مكتملة.
9. **لا تحذف Legacy قبل جرد مستهلكيه وإثبات ترحيلهم**.
10. **لا تعلن الأداء أو الاستقرار قبل تشغيل الاختبارات والـ Benchmarks فعليًا**.

---

## 12. مراجع تصميمية

هذه المراجع تدعم المبادئ العامة ولا تعني أن GPlatform يطابق تنفيذها:

- Microsoft Learn — Task Parallelism / Task Groups: تنظيم العمل في مجموعات، الانتظار، الإلغاء، وتمرير الاستثناءات:  
  https://learn.microsoft.com/en-us/cpp/parallel/concrt/task-parallelism-concurrency-runtime
- Modern C++ in Practice — Structured Concurrency, Cancellation, and Backpressure: ملكية عمر المهام، انتشار الإلغاء، وإدارة الضغط:  
  https://unliftedq.github.io/modern-cpp-in-practice/en/14-structured-concurrency-cancellation-and-backpressure.html
- C++26 Execution Control — مفاهيم Scheduler/Sender/Receiver وStructured Concurrency:  
  https://www.cppreference.com/w/cpp/experimental/execution
- Taskflow — Task Graph and Work-Stealing research:  
  https://taskflow.github.io/

---

## 13. سجل التدقيق وحدود الإثبات

- تمت مراجعة شجرة `main` والملفات العامة والتنفيذ وCMake والاختبارات والوثائق المتاحة.
- المراجعة ساكنة لمصدر الكود؛ لم يتم تشغيل Build أو CTest أو Sanitizers أو Benchmarks في هذا التدقيق.
- وجود Test Source أو تسجيله في CMake لا يثبت نجاحه.
- لا تعتبر الميزات المقترحة في الأقسام السابقة منفذة.
- لا تعتبر واجهات `Engine::` القديمة جزءًا من الواجهة الرسمية الجديدة دون قرار ترحيل موثق.
- يجب تحديث هذه الوثيقة مع كل تغيير معماري يؤثر على العقود أو التوافق.

**النتيجة:** لدى GPlatform أساس حقيقي لنظام مهام متوازي. الخطوة الاحترافية التالية ليست إضافة عشرات الواجهات، بل توحيد التنفيذ، إغلاق مخاطر Backpressure وShutdown، تثبيت دلالات Job/Group/Graph، ثم بناء القياس والتكامل على عقود قابلة للاختبار.
