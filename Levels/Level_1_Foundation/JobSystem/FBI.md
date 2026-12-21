# FBI.md
# التقرير الجنائي لفجوات JobSystem بين العقد الرسمي والتنفيذ الفعلي

> **نطاق الفحص:** مراجعة ملف `README.md` الرسمي وجرد ملفات `JobSystem` على الفرع `main`، ثم مطابقة الواجهات العامة والتنفيذ ومصادر البناء والاختبارات.
>
> **المسار:** `Levels/Level_1_Foundation/JobSystem/FBI.md`
>
> **منهج التصنيف:**
> - **حرج:** قد يسبب تعليقاً أو فساد دورة حياة أو يجعل مساراً معلناً غير قابل للبناء/الاستخدام.
> - **عالٍ:** فجوة مباشرة في متطلبات المنتج أو عزل الموارد أو صحة التنفيذ.
> - **متوسط:** نقص في التشخيص أو قابلية الاستخدام أو التغطية أو قابلية الصيانة.
> - **غير مثبت:** يحتاج إلى اختبار تشغيلي أو قياس قبل اعتباره ضماناً متحققاً.
>
> هذا التقرير لا يعتبر وجود ملف أو اختبار باسم معين دليلاً على اكتمال الميزة. معيار الاكتمال هو أن تكون الميزة مرتبطة بهدف البناء، ومتصلة بالواجهة المعتمدة، ومغطاة باختبارات قابلة للتشغيل.

---

## A. عيوب معمارية وحدود الملكية

- **[حرج] `JobSystem/CMakeLists.txt` + `JobSystem/EngineRuntime/StandaloneEngine/` — ازدواج محرك التنفيذ:** توجد نواة `GPlatform::Core::JobSystem` داخل `Public/Source`، وبجانبها تنفيذ مستقل باسم `Engine::ThreadPool` و`Engine::RealTimeTaskScheduler` و`Engine::TaskGraph`. التنفيذ الثاني غير مضاف إلى مكتبة `GPlatformJobSystem` ولا يظهر له هدف CMake مستقل داخل هذا المجلد. يجب تحديد تنفيذ إنتاجي واحد أو تعريف حدود واضحة بينهما، ثم ربط كل واجهة بمسار بناء واختبار وتثبيت موثق. **المشكلة: ازدواج مصدر الحقيقة وتباين السلوك بين واجهات التنفيذ.**

- **[عالٍ] `JobSystem/README.md` + `JobSystem/EngineRuntime/StandaloneEngine/` — غموض الملكية المعمارية:** لا يحدد العقد أيّاً من `GPlatform::Core` أو `Engine::` هو API الرسمي الذي يجب أن تستخدمه مستويات GPlatform. يجب إضافة قرار معماري صريح يحدد المالك، والواجهات المدعومة، وما إذا كان التنفيذ الآخر نموذجاً تجريبياً أو Backend داخلياً، وخطة إزالة/ترحيل التكرار. **المشكلة: اقتران المستويات بواجهات متنافسة وغير مستقرة.**

- **[عالٍ] `JobSystem/EngineRuntime/StandaloneEngine/` — غياب مسار بناء مستقل:** يحتوي المجلد على Headers وSources فعلية، لكنه لا يحتوي `CMakeLists.txt` خاصاً به ولا يعرّف هدفاً مستقلاً في `JobSystem/CMakeLists.txt`. يجب إضافة هدف بناء واضح إذا تقرر الاحتفاظ به، أو دمج التنفيذ المعتمد في المكتبة الرسمية، أو إزالة النموذج القديم بعد نقل الاختبارات والميزات. **المشكلة: كود موجود في المستودع لكنه خارج عقد البناء والإصدار.**

- **[عالٍ] `JobSystem/Public/GPlatform/Core/JobSystem.hpp` + ملفات API الجديدة المطلوبة — غياب نموذج وصف موحد للمهمة:** الإرسال الحالي يمرر callable وaffinity وpriority فقط. لا يوجد Descriptor موحد يحمل Tenant وServiceClass وDeadline وCancellation وResourceClass وTrace Context وRetry Policy وملكية المدخلات. يجب إضافة `JobSubmissionOptions` أو عقد مكافئ مع تحقق مركزي قبل القبول. **المشكلة: لا يمكن التعبير عن عقد المهمة الإنتاجي أو فرض سياساته بصورة موحدة.**

## B. الجدولة والعدالة والمواعيد النهائية

- **[عالٍ] `JobSystem/Public/GPlatform/Core/JobTypes.hpp` + `JobSystem/Public/GPlatform/Core/JobSystem.hpp` — غياب Tenant Identity:** لا تحتوي المهمة أو الطوابير على معرف مستأجر/مشروع/مكوّن. يجب إضافة Tenant/Workload identity وربطها بالإرسال والجدولة والقياسات. **المشكلة: مكوّن واحد يستطيع استهلاك قدرة التنفيذ على حساب بقية المشاريع دون عدالة قابلة للفرض.**

- **[عالٍ] `JobSystem/Source/JobSystem.cpp` — غياب Fair Scheduling حسب Tenant:** توزيع المهام على طوابير العمال يتم عبر `m_nextQueue`، والاختيار يعتمد على الأولوية وaffinity فقط. لا توجد حصص زمنية أو Weighted Fair Queuing أو Deficit Round Robin بين المستأجرين. يجب إدخال طبقة اختيار عادلة قبل/ضمن طوابير العمال، مع المحافظة على affinity وسرقة العمل. **المشكلة: احتكار الموارد بين المستأجرين وعدم وجود عزل حمل فعلي.**

- **[عالٍ] `JobSystem/Public/GPlatform/Core/JobTypes.hpp` — غياب Service Class:** لا توجد فئات خدمة مثل Interactive وProduction وBackground وMaintenance، رغم أن README يجعلها جزءاً من عقد الجدولة. يجب تعريف ServiceClass مستقلة عن JobPriority وربطها بسياسات السعة والعمال والقياس. **المشكلة: خلط أولوية المهمة بطبيعة الخدمة وزمن الاستجابة المطلوب.**

- **[عالٍ] `JobSystem/Source/JobSystem.cpp` — تناوب الأولويات ليس Aging:** `m_nextPriority` يدوّر نقطة بداية فحص مستويات الأولوية الخمسة، لكنه لا يحسب عمر المهمة ولا يرفع فعاليتها بمرور الانتظار. يجب تنفيذ Aging زمني محدد بمعادلة وحدود قصوى، وإضافة اختبار يثبت الحد الأعلى لزمن انتظار Background تحت تدفق مستمر من Critical/High. **المشكلة: منع محدود للاحتكار اللحظي دون ضمان ضد التجويع طويل الأمد.**

- **[عالٍ] `JobSystem/Source/JobSystem.cpp` — LIFO محلي قد يؤخر الأعمال القديمة:** العامل المالك يبحث من نهاية deque إلى بدايتها، أي يفضل أحدث مهمة داخل مستوى الأولوية نفسه، بينما السارق يبدأ من البداية. يجب توثيق سبب هذا الاختيار وقياسه، وإضافة سياسة عمر/تناوب تمنع تراكم مهام قديمة خلف تدفق مستمر من مهام أحدث. **المشكلة: عدم عدالة FIFO داخل طابور العامل واحتمال تأخير المهام القديمة.**

- **[عالٍ] `JobSystem/Public/GPlatform/Core/JobSystem.hpp` + `JobSystem/Source/JobSystem.cpp` — غياب Deadline API في النواة المعتمدة:** لا يقبل `Submit/TrySubmit` موعداً نهائياً ولا يميز Expired أو DeadlineMissed. دعم الموعد النهائي موجود فقط في `Engine::RealTimeTaskScheduler` و`Engine::ThreadPool` المنفصلين. يجب توحيد deadline ووقت الإصدار وسياسة انتهاء الصلاحية في API المعتمد، مع تحديد هل المهمة المتأخرة تُرفض قبل التشغيل أم تنفذ مع تصنيفها. **المشكلة: المهام الحساسة للوقت لا تستطيع طلب أو إثبات احترام موعدها عبر JobSystem الرسمي.**

- **[عالٍ] `JobSystem/EngineRuntime/StandaloneEngine/src/Tasks/RealTimeTaskScheduler.cpp` — اسم RealTime لا يثبت ضمانات الزمن الحقيقي:** المجدول يقيس التأخير والميزانية بعد التنفيذ ويختار أقرب deadline، لكنه لا يضمن زمناً حتمياً ولا يفرض حد تنفيذ أو إيقافاً تعاونياً عند تجاوز الميزانية. يجب وصفه كمجدول deadline-aware إن لم تتوفر ضمانات RT، وتعريف آلية cooperative budget enforcement وقياس jitter وmiss ratio. **المشكلة: احتمال فهم تصنيف تجاوز الميزانية على أنه منع فعلي للتجاوز أو ضمان real-time.**

- **[متوسط] `JobSystem/EngineRuntime/StandaloneEngine/include/Engine/Threading/ThreadPool.hpp` — Aging خاص بتنفيذ غير معتمد:** يطبق ThreadPool تدرجاً محدوداً للأولوية كل 250ms، لكن هذا السلوك غير موجود في `GPlatform::Core::JobSystem` ولا يصل إلى واجهته. يجب نقل السياسة المختبرة إلى المجدول المعتمد أو إزالة التناقض وتوضيح أن التنفيذ المنفصل تجريبي. **المشكلة: اختلاف سلوك العدالة حسب API المستخدم.**

- **[عالٍ] `JobSystem/EngineRuntime/StandaloneEngine/src/Tasks/RealTimeTaskScheduler.cpp` — تنفيذ الأعمال بعد موعد الإصدار عند الإغلاق:** عند تفعيل `stopping_` يتوقف شرط استبعاد المهام التي لم يحن `release` لها، فتُسحب المهام المستقبلية وتنفذ فوراً أثناء shutdown. يجب تحديد سياسة الإغلاق صراحة: Drain بعد وقت الإصدار، أو Cancel/Expire، أو Drain فوراً مع نتيجة مميزة، وعدم تغيير دلالة release بصمت. **المشكلة: تنفيذ مبكر لمهام مجدولة زمنياً عند الإغلاق.**

## C. دورة الحياة والإلغاء والانتظار

- **[حرج] `JobSystem/Public/GPlatform/Core/JobSystem.hpp` — لا توجد آلة حالات موحدة للمهمة:** المستقبل `future` هو وسيلة النتيجة الوحيدة تقريباً، ولا توجد حالات Created/Submitted/WaitingForDependencies/Queued/Running/CancellationRequested/Completed/Failed/Cancelled/Rejected/Expired ولا انتقالات ذرية موثقة. يجب إضافة TaskControlBlock/TaskState مع انتقالات محددة ومالك واحد للانتقال النهائي. **المشكلة: لا يمكن الاستعلام عن الحالة التشغيلية أو حسم السباقات بين الإلغاء والإكمال والمهلة.**

- **[عالٍ] `JobSystem/Public/GPlatform/Core/JobSystem.hpp` — غياب إلغاء المهمة العادية:** `Submit` و`TrySubmit` لا يستقبلان `std::stop_token` أو Cancellation Context. الإلغاء موجود فقط داخل JobGroup أو ThreadPool المنفصل. يجب توفير Submit cancellable موحد، مع فحص قبل التشغيل وسياق تعاوني أثناء التشغيل، وحالة نهائية واضحة. **المشكلة: لا يستطيع المستدعي إلغاء مهمة مستقلة أو معرفة هل أُلغي التنفيذ أم اكتمل.**

- **[عالٍ] `JobSystem/Public/GPlatform/Core/JobGroup.hpp` — تصنيف نتيجة المجموعة قد يخلط الإكمال بالإلغاء:** بعد طلب إلغاء المجموعة، تُحسب المهمة التي تعود بنجاح على أنها cancelled لمجرد أن stop token أصبح مفعلاً قبل تحديث الإحصاءات، حتى لو لم تتوقف المهمة فعلياً. وفي مسار الاستثناء يمكن زيادة failed وcancelled معاً. يجب فصل `CancellationRequested` عن النتيجة الفعلية، وتعريف حالات مثل CompletedAfterCancellationRequest وCancelledCooperatively. **المشكلة: تقارير المجموعة لا تعكس بدقة النتيجة الفعلية لكل مهمة.**

- **[حرج] `JobSystem/Public/GPlatform/Core/JobGroup.hpp` — Wait قد يحجب آخر عامل:** `Wait()` ينتظر condition_variable مباشرة ولا يميز الاستدعاء من عامل تابع لنفس JobSystem. إذا انتظر عامل المجموعة بينما المهام المتبقية تحتاج العامل نفسه، يمكن أن يحدث deadlock. يجب توفير worker-aware wait/help أو رفض الانتظار من العامل بعقد واضح، مع اختبار عامل واحد وكل العمال ينتظرون مجموعاتهم. **المشكلة: deadlock بسبب الانتظار المتداخل داخل مجموعة أعمال.**

- **[حرج] `JobSystem/Source/RuntimeTaskCoordinator.cpp` — Execute قد يحجب عاملاً ينتظر أعمالاً أرسلها بنفسه:** المنسق يرسل دفعة ثم ينتظر كل futures، ولا يتحقق من `CurrentWorkerIndex()`. استدعاؤه من عامل JobSystem، خصوصاً مع عامل واحد، قد يمنع تنفيذ الدفعة. يجب إضافة worker-aware execution أو رفض الاستدعاء من العامل قبل تغيير حالة المنسق. **المشكلة: deadlock عند تشغيل RuntimeTaskCoordinator من داخل مهمة.**

- **[عالٍ] `JobSystem/Source/RuntimeTaskCoordinator.cpp` — حالة m_executing لا تتمتع بضمان استثناء آمن عند نسخ المهام:** يتم ضبط `m_executing=true` ثم نسخ `m_tasks` قبل إنشاء RAII Reset. إذا فشل النسخ بتخصيص الذاكرة، لا ينشأ Reset وتظل الحالة true إلى الأبد. يجب إنشاء حارس الحالة قبل أي عملية قد ترمي، أو استخدام نسخ آمن خارج القفل مع انتقال حالة ذري. **المشكلة: المنسق يبقى عالقاً في حالة Executing بعد فشل تخصيص/نسخ.**

- **[عالٍ] `JobSystem/Source/RuntimeTaskCoordinator.cpp` — سياسة فشل الدفعة لا تقدم نتيجة جزئية:** عند فشل مهمة في الدفعة، ينتظر المنسق بقية futures ثم يرمي أول استثناء، ولا يعيد تقريراً يحدد حالة كل مهمة أو الفروع التي لم تبدأ. يجب توفير ExecutionReport يحوي نتائج العقد وأسباب التخطي والفشل والاعتماديات المتأثرة. **المشكلة: فقدان تشخيص موضع الفشل والأعمال التي لم تنفذ.**

- **[متوسط] `JobSystem/Public/GPlatform/Core/JobGroup.hpp` + `JobSystem/Source/JobGroup.cpp` — SubmitBatch لا يقدم عقد نتائج كافياً:** يعيد فقط futures للمهام التي قُبلت وعلماً `fullySubmitted`، ولا يعيد سبب توقف الإرسال أو فهرس المهمة المرفوضة أو سياسة إلغاء بقية الدفعة. يجب إضافة BatchSubmissionReport يتضمن accepted/rejected counts وسبب الرفض ومصير الجزء المقبول. **المشكلة: صعوبة استرداد الدفعات المقبولة جزئياً دون تخمين.**

- **[متوسط] `JobSystem/Public/GPlatform/Core/JobSynchronization.hpp` — انتظار stop_token يعتمد polling:** `JobEvent::Wait(stop_token)` و`JobSemaphore::Acquire(stop_token)` يستخدمان دورات `wait_for(2ms)` بدلاً من إيقاظ مرتبط بطلب الإلغاء. يجب استخدام stop_callback أو primitive مناسب يوقظ المنتظر فور طلب الإلغاء، مع الحفاظ على عدم فقدان الإشارة. **المشكلة: تأخير إلغاء غير ضروري واستيقاظ دوري متكرر.**

- **[عالٍ] `JobSystem/Source/JobSystem.cpp` — Shutdown من عامل لا يكمل الانضمام:** عند استدعاء Shutdown من أحد العمال، يعيد التقرير دون join ويترك إكمال الإغلاق لنداء خارجي لاحق. يجب توثيق ذلك كطلب إغلاق غير نهائي أو توفير فصل بين RequestShutdown وJoinShutdown، ومنع تدمير JobSystem من داخل عامله. **المشكلة: التباس بين طلب الإغلاق واكتماله واحتمال تدمير كائن ما زال العامل يستخدمه.**

- **[حرج] `JobSystem/EngineRuntime/StandaloneEngine/src/Tasks/RealTimeTaskScheduler.cpp` — shutdown غير آمن للاستدعاءات المتزامنة ومن العامل:** لا يوجد mutex لتسلسل عمليات join؛ المستدعي الثاني يرى `stopping_` ويعود فوراً بينما الأول قد لا يزال ينضم إلى العمال، كما أن استدعاء shutdown من عامل قد يحاول join لنفس الخيط. يجب اعتماد نمط shutdown مماثل لقفل `shutdown_mutex_` في ThreadPool، مع فصل طلب الإيقاف عن الانضمام واختبارات متعددة المستدعين واستدعاء worker. **المشكلة: سباق shutdown واحتمال self-join أو تدمير المجدول قبل انتهاء العمال.**

## D. الاعتماديات وTaskGraph

- **[عالٍ] `JobSystem/Public/GPlatform/Core/TaskGraph.hpp` — Execute ليس ذا ضمان Exception Safety عند فشل Submit داخل دفعة:** إذا نجح إرسال بعض العقد ثم رمى `jobs.Submit` عند عقدة لاحقة، تكون مهام سابقة قد بدأت، وتكون دوالها قد أزيلت من الرسم، بينما لا تجمع الدالة futures التي أرسلتها قبل الاستثناء. يجب وضع كل future مقبول في سجل RAII وجمعه حتى عند فشل الإرسال، ثم إصدار تقرير جزئي يحدد ما قُبل وما لم يقبل. **المشكلة: تنفيذ جزئي غير قابل للتتبع عند امتلاء الطابور أو فشل الإرسال.**

- **[متوسط] `JobSystem/Public/GPlatform/Core/TaskGraph.hpp` — CriticalPath يفقد عقداً عند تساوي الأوزان:** تحديث `previous` لا يحدث إلا عندما تكون مسافة dependency أكبر من صفر/أفضل مسافة حالية. إذا كانت التقديرات صفراً أو متساوية، قد يعيد المسار عقدة واحدة بدلاً من السلسلة الفعلية. يجب اعتماد tie-breaking ثابت واختبار سلاسل وفروع ذات تقديرات صفرية ومتساوية. **المشكلة: تشخيص مسار حرج ناقص أو غير صحيح في الرسوم ذات الأوزان المتساوية.**

- **[متوسط] `JobSystem/Public/GPlatform/Core/TaskGraph.hpp` — فشل TopologicalOrder يجعل الرسم مستهلكاً:** يتم ضبط `m_executed=true` قبل التحقق من الرسم داخل Execute؛ لذلك إذا اكتُشفت دورة، لا يستطيع المالك تعديل الرسم أو إعادة المحاولة بعد تصحيحها. يجب إجراء validation أولاً ثم تثبيت حالة التنفيذ عند بدء أول إرسال فعلي، أو تعريف حالة FailedValidation مستقلة. **المشكلة: رسم غير صالح يصبح غير قابل للإصلاح بعد محاولة تنفيذ لم تطلق أي مهمة.**

- **[متوسط] `JobSystem/Public/GPlatform/Core/TaskGraph.hpp` — هوية المقبض تعتمد على عنوان الرسم الخام:** يحتفظ TaskHandle بمؤشر `const TaskGraph*` للتحقق من الملكية. بعد تدمير رسم وإنشاء رسم جديد في العنوان نفسه، يمكن نظرياً إعادة استخدام المؤشر مع رقم عقدة مطابق. يجب استخدام GraphId فريد أو shared ownership token لا يعتمد على عنوان الذاكرة. **المشكلة: احتمال قبول handle قديم تابع لرسم انتهى عمره.**

- **[عالٍ] `JobSystem/Public/GPlatform/Core/TaskGraph.hpp` — DAG لا يملك سياسات المهمة:** لا يدعم العقدة نفسها Priority/ServiceClass/Deadline/Cancellation/ResourceClass/Retry/Timeout ولا سياسة dependency success-vs-completion، كما أن الفشل يوقف الدفعات التابعة بالكامل. يجب إضافة TaskOptions وسياسة فشل لكل حافة/فرع ونتائج لكل عقدة. **المشكلة: TaskGraph typed لكنه لا يمثل خطة تشغيل إنتاجية مكتملة.**

- **[متوسط] `JobSystem/Public/GPlatform/Core/TaskGraph.hpp` — CriticalPath تقديري فقط ولا يقيس المسار الفعلي:** يعتمد على estimates التي يمررها المستدعي ولا يسجل queue wait أو execution duration الفعلي لكل عقدة. يجب ربطه بمقاييس التنفيذ وإرجاع estimated وobserved critical path منفصلين. **المشكلة: لا يمكن استخدام التقرير لتحديد الاختناق الفعلي أو مقارنة التقدير بالواقع.**

- **[عالٍ] `JobSystem/Source/RuntimeTaskCoordinator.cpp` — Resource hazards مبنية على ترتيب التسجيل:** تعارضات Read/Write تضيف حافة من المهمة ذات فهرس التسجيل الأقل إلى الأعلى، وليس وفق أولوية أو عقد مورد مستقل. يجب توثيق ترتيب التسجيل كجزء من العقد أو إدخال ResourceAccessScheduler يحدد الملكية والنسخ والقراءة والكتابة بصورة صريحة، مع اختبارات الاعتماد العكسي والتعارضات المتعددة. **المشكلة: ترتيب تنفيذ ضمني قد يصطدم باعتماديات صريحة ويولد دورة غير متوقعة.**

- **[عالٍ] `JobSystem/EngineRuntime/StandaloneEngine/src/Tasks/TaskGraph.cpp` — أولوية TaskGraphOptions لا تصل إلى ThreadPool:** يتم ترتيب قائمة العقد حسب `options.priority` ثم إرسال كل callable باستخدام `pool.submit` الافتراضي، دون تمرير الأولوية. لذلك لا تصبح أولوية العقدة بيانات جدولة فعلية، وقد ينعكس ترتيب التنفيذ بسبب LIFO المحلي. يجب تمرير TaskOptions إلى ThreadPool أو حذف الحقل حتى يصبح مدعوماً واختباره. **المشكلة: أولوية DAG معلنة لكنها غير مطبقة في المجدول.**

## E. عزل الموارد وفئات التنفيذ

- **[عالٍ] `JobSystem/Public/GPlatform/Core/JobTypes.hpp` + `JobSystem/Source/JobSystem.cpp` — Affinity ليست Resource Class:** القناع الحالي يربط المهمة بأرقام عمال ثابتة ضمن 32 بت، ولا يصف CPU/I/O/GPU/UI/Audio أو قدرات العامل. يجب استبدال/توسيع القناع بوصف موارد وقدرات، مع إبقاء pinning خياراً متقدماً لا بديلاً عن تصنيف الأحمال. **المشكلة: توجيه المهمة حسب رقم العامل بدلاً من نوع المورد الذي تحتاجه.**

- **[عالٍ] `JobSystem/Source/JobSystem.cpp` + ملفات Backend جديدة مطلوبة — لا يوجد فصل CPU وI/O:** جميع الأعمال المقبولة تدخل طوابير العمال نفسها. يجب إنشاء I/O execution lane أو دمج completion-based I/O backend، كي لا تحتجز عمليات الانتظار عمال CPU. **المشكلة: استنزاف عمال الحساب بمهام انتظار I/O.**

- **[عالٍ] `JobSystem/Source/JobSystem.cpp` + ملفات Backend جديدة مطلوبة — لا يوجد GPU submission lane:** لا يوجد مسار مملوك لخيط/سياق الرسوم ولا تكامل مع queue ownership أو fence completion. يجب توفير واجهة تسليم إلى مالك Graphics API، لا تشغيل أوامر GPU على عامل عام. **المشكلة: احتمال تنفيذ أعمال GPU من سياق غير مخول وعدم وجود دورة حياة لمزامنة GPU.**

- **[عالٍ] `JobSystem/Source/JobSystem.cpp` + ملفات Dispatch جديدة مطلوبة — لا يوجد Main/UI dispatch lane:** لا توجد آلية عامة لتسليم callback إلى خيط الواجهة والتحقق من thread affinity. يجب توفير dispatcher بملكية صريحة لخيط UI، مع رفض التنفيذ المباشر من العمال عند الحاجة. **المشكلة: صعوبة حماية واجهة المستخدم من الوصول المتزامن من خيوط الخلفية.**

- **[عالٍ] `JobSystem/Source/JobSystem.cpp` + تكامل Level 7 — لا يوجد Audio real-time lane:** لا توجد قيود تمنع الحجب أو التخصيص أو الأقفال في audio callback، ولا يوجد فصل بين معالجة صوت real-time وأعمال التحليل/التصدير. يجب أن يبقى callback الصوت خارج طوابير العمال العامة، مع قناة أوامر lock-free أو آلية يملكها Audio Engine. **المشكلة: خطر underrun وتقطيع الصوت عند مشاركة العمال العامة مع مسار الصوت الحساس للزمن.**

- **[عالٍ] `JobSystem/Source/JobSystem.cpp` — Worker scaling لا يراعي نوع الحمل:** قرار التوسع مبني على عدد المهام المعلقة لكل عامل، دون تقدير CPU saturation أو blocked I/O أو حدود الذاكرة أو أولوية الخدمة. يجب ربط التوسع بقياسات الحمل وفئات التنفيذ وميزانية الموارد، مع حدود للطاقة على الأجهزة المحمولة. **المشكلة: إضافة عمال لا تعالج الاختناق الصحيح وقد تزيد التنافس واستهلاك الطاقة.**

## F. الضغط الخلفي والحصص والقياسات

- **[عالٍ] `JobSystem/Source/JobSystem.cpp` — Backpressure عالمي فقط:** `m_maxPendingJobs` يحد عدد المهام المعلقة للمحرك كله، ولا توجد حدود لكل Tenant أو ServiceClass أو ResourceClass أو JobGroup. يجب إضافة hierarchical quotas مع سياسة رفض/انتظار/إبطاء لكل مالك. **المشكلة: حد عالمي لا يمنع مستأجراً واحداً من استهلاك الحصة كلها.**

- **[متوسط] `JobSystem/Public/GPlatform/Core/JobTypes.hpp` — QueueBackpressureSnapshot فقير تشخيصياً:** يعرض pending/capacity/blocked/rejected فقط، ولا يعرض عمر أقدم مهمة أو معدل الوصول/الإنجاز أو الرفض حسب المالك أو زمن الحجب. يجب توسيع snapshot بمقاييس قابلة لأخذ العينات ودون قفل طويل على العمال. **المشكلة: معرفة أن الطابور ممتلئ دون معرفة مصدر الضغط أو مدته أو سببه.**

- **[عالٍ] `JobSystem/Public/GPlatform/Core/JobSystem.hpp` + `JobSystem/Source/JobSystem.cpp` — نقص المقاييس التشغيلية الأساسية:** لا توجد في API المعتمد قياسات queue wait وexecution time وتوزيعات P50/P95/P99 ومعدل throughput أو زمن الإكمال حسب priority/tenant/service class. يجب إضافة counters/histograms وTrace spans منخفضة الكلفة، مع اختبار صحة العدادات تحت التزامن. **المشكلة: لا يمكن إثبات الأداء أو تحديد موضع الاختناق في الإنتاج.**

- **[متوسط] `JobSystem/Public/GPlatform/Core/JobTypes.hpp` — JobFailure لا يحمل سياقاً كافياً:** يحتوي jobId وpriority وworkerIndex وexception فقط. يجب إضافة اسم/نوع المهمة وTenant وServiceClass ووقت الفشل وسبب الإلغاء/deadline وTrace/Correlation IDs، مع حجب البيانات الحساسة. **المشكلة: سجلات الفشل غير كافية لربط الخطأ بالمشروع أو العملية المالكة.**

- **[متوسط] `JobSystem/Source/JobSystem.cpp` — FailureHandler ينفذ على عامل التنفيذ:** callback التشخيصي يُستدعى inline أثناء معالجة الاستثناء. إذا نفذ عملاً بطيئاً أو حجباً فقد يعطل العامل ويقلل الإنتاجية. يجب نقل إشعارات الفشل إلى قناة تشخيص غير حاجبة أو فرض عقد callback سريع وغير حاجب وقياس زمنه. **المشكلة: نظام التشخيص نفسه قد يصبح سبباً في اختناق المجدول.**

## G. الاختبارات والبناء والتحقق

- **[حرج] `JobSystem/CMakeLists.txt` + `JobSystem/EngineRuntime/StandaloneEngine/` — تنفيذ Standalone غير مبني:** هدف `GPlatformJobSystem` يضم فقط `Source/JobSystem.cpp` و`JobGroup.cpp` و`JobSynchronization.cpp` و`RuntimeTaskCoordinator.cpp`. لا يضم `ThreadPool.cpp` أو `RealTimeTaskScheduler.cpp` أو `TaskGraph.cpp` المنفصلة. يجب عدم احتساب ميزاتها كجزء من المكتبة المنتجة قبل ربطها بهدف واختبارها. **المشكلة: ميزات موثقة/موجودة في الشجرة لا تدخل المنتج المبني.**

- **[عالٍ] `CMakeLists.txt` في جذر المستودع — اختبارات ThreadPool وRealTimeTaskScheduler وEngine TaskGraph غير مربوطة:** توجد ملفات اختبار في `Tests/Unit` و`Concurrency` و`FailureRecovery` و`Integration` و`Stress` تستخدم `Engine/...`، لكن أهداف CMake الخاصة بـ JobSystem لا تنشئ لها executables ولا تسجلها في CTest. يجب إما ربطها بهدف Standalone رسمي أو نقلها إلى API المعتمد، وإزالة الاختبارات اليتيمة بعد ترحيل تغطيتها. **المشكلة: اختبارات موجودة شكلياً لكنها لا تدخل بوابة التحقق الفعلية.**

- **[عالٍ] `CMakeLists.txt` في جذر المستودع — تغطية JobSystem لا تشمل جميع ملفات الاختبار:** الأهداف الحالية تربط أساساً `JobSystemTests.cpp` و`JobSynchronizationTests.cpp` و`JobContinuationTests.cpp` واختبارات فشل/ضغط محدودة. لا يظهر هدف لـ `TaskGraphTests.cpp` أو اختبارات ThreadScheduling وRealTimeTaskScheduler. يجب إنشاء أهداف مستقلة بأسماء واضحة وتسجيلها في CTest، مع timeouts وlabels. **المشكلة: فجوة بين حجم شجرة الاختبارات وما يتم بناؤه وتشغيله فعلياً.**

- **[عالٍ] `JobSystem/Tests/Stress/JobSystemStressTests.cpp` — اختبار الضغط ليس اختبار تحمل/أداء شاملاً:** الاختبار يرسل 12,000 مهمة من المنتج الرئيسي ويتحقق من العداد، لكنه لا يقيس throughput أو latency أو الذاكرة ولا يختبر عدة منتجين أو خليط أحمال أو ضغطاً ممتداً. يجب إضافة benchmark قابل لإعادة الإنتاج واختبارات multi-producer/soak ومقارنة سياسات الجدولة. **المشكلة: نجاح دفعة مهام لا يثبت الاستقرار أو الأداء تحت حمل إنتاجي.**

- **[عالٍ] `JobSystem/Tests/FailureRecovery/JobSystemFailureRecoveryTests.cpp` — تغطية التعافي ضيقة:** الاختبار يغطي استثناء مهمة واستمرار عامل واحد، ولا يغطي استثناء FailureHandler أو فشل إنشاء worker أو فشل allocation أو shutdown المتزامن أو المهمة غير المتعاونة مع الإلغاء. يجب إضافة اختبارات حقن أعطال deterministically لكل نقطة فشل. **المشكلة: ضمانات التعافي الأساسية غير مثبتة في الحالات الحدية.**

- **[متوسط] `JobSystem/Tests/Unit/TaskGraphTests.cpp` — الاختبار يختبر TaskGraph المنفصل لا الواجهة العامة:** الملف يضم `Engine/Tasks/TaskGraph.hpp`، بينما API العام الجديد هو `GPlatform/Core/TaskGraph.hpp`. يجب استبدال الاختبار أو تقسيمه بحيث يغطي كل API معتمد بصورة صريحة، وربط الهدف في CMake. **المشكلة: اسم الاختبار يوحي بتغطية TaskGraph بينما يغطي تنفيذاً مختلفاً.**

- **[عالٍ] `JobSystem/Tests/Concurrency/ThreadSchedulingConcurrencyTests.cpp` و`Tests/Unit/ThreadSchedulingTests.cpp` — اختبارات التزامن خارج المنتج الرسمي:** هذه الملفات تختبر `Engine::ThreadPool` وتحتوي حالات مفيدة مثل nested waits وshutdown المتزامن وسباق الإرسال، لكنها لا تختبر `GPlatform::Core::JobSystem`. يجب نقل السيناريوهات إلى النواة المعتمدة أو ربط ThreadPool كمنتج رسمي منفصل. **المشكلة: وجود اختبارات قوية لا يثبت سلامة التنفيذ الذي تستخدمه مستويات GPlatform.**

- **[عالٍ] `JobSystem/Tests/Concurrency/` — نقص اختبارات deadlock والانتظار المتداخل للنواة المعتمدة:** يجب إضافة اختبارات لكل العمال ينتظرون JobGroup/TaskGraph/RuntimeTaskCoordinator، والانتظار مع affinity مقيد، والضغط الخلفي مع عدة منتجين وعمال. **المشكلة: أخطر حالات التزامن لا تغطيها الاختبارات الحالية بصورة شاملة.**

- **[عالٍ] `JobSystem/Tests/` + إعدادات CMake/Sanitizer — غياب إثبات ThreadSanitizer للنواة:** README يشترط اختبار سباقات البيانات حيث تتاح، لكن لا يظهر في إعدادات JobSystem هدف TSAN مخصص أو سجل نتائج مثبت. يجب إضافة profile مدعوم لـ Clang/GCC على المنصات المتاحة، وتشغيله على اختبارات التزامن الأساسية. **المشكلة: لا يوجد دليل آلي مستمر على غياب data races.**

- **[متوسط] `JobSystem/CMakeLists.txt` — سياسة Sanitizer غير متوازنة مع دعم المترجمات:** الملف يعلن دعم MSVC وClang وGCC، لكن ملف ADDRESS يرفض كل مترجم غير MSVC. يجب تعريف مصفوفة دعم sanitizer لكل compiler/platform، وعدم تقديم profile عام يوحي بدعم غير متاح. **المشكلة: اختلاف بين ادعاء قابلية البناء وخيارات التحقق الفعلية.**

- **[متوسط] `JobSystem/README.md` — معايير القبول لا ترتبط بحالة التنفيذ:** الأقسام 1 إلى 27 تصف رؤية واسعة، بينما الأقسام 28 إلى 30 تسجل بعض القيود والتنفيذ الجزئي فقط. يجب إضافة مصفوفة Requirement → API → Source → Test → CMake Target → Status لكل متطلب، مع فصل Implemented/Partial/Missing/Unverified. **المشكلة: صعوبة معرفة ما هو منجز فعلاً وما هو مجرد هدف معماري.**

## H. أولويات المعالجة المقترحة

1. **P0:** حسم ازدواج التنفيذ، وربط API واحد معتمد بالبناء والاختبارات.
2. **P0:** إصلاح مسارات deadlock وexception safety في `RuntimeTaskCoordinator` و`JobGroup` و`TaskGraph` و`RealTimeTaskScheduler`.
3. **P1:** إضافة نموذج المهمة الموحد وآلة الحالات والإلغاء والمهل الزمنية.
4. **P1:** تنفيذ Tenant/ServiceClass fair scheduling وaging وdeadline scheduling وحصص الموارد.
5. **P1:** فصل CPU وI/O وGPU وUI وAudio عبر عقود dispatch وownership واضحة.
6. **P1:** إضافة القياسات التشغيلية والنتائج التفصيلية وسياسات الفشل والتعافي.
7. **P2:** استكمال اختبارات التزامن والفشل والتحمل والقياس وربط كل الاختبارات بأهداف CMake.
8. **P2:** تحديث README بمصفوفة تتبع تربط كل وعد معماري بملف تنفيذ واختبار وهدف بناء.

---

## حدود هذا التقرير

- هذا التقرير مبني على مراجعة الملفات ومصادر CMake والاختبارات الموجودة على `main`.
- لم يتم تشغيل CMake أو CTest أو Sanitizers في هذه المراجعة؛ لذلك لا يدعي التقرير نجاح أو فشل ترجمة لم يتم اختبارها.
- أي نقطة تصف خطراً ناتجاً عن مسار كود محدد يجب تحويلها إلى اختبار إعادة إنتاج قبل إغلاقها.
- لا يعني وجود تنفيذ منفصل تحت `EngineRuntime/StandaloneEngine` أنه جزء من `GPlatformJobSystem`؛ يجب إثبات ذلك من هدف البناء والتكامل قبل اعتباره منتجاً.


---

## I. سجل المعالجة التنفيذية

تم تنفيذ إصلاحات فعلية على `main` بعد إنشاء التقرير. هذه الإصلاحات تغلق بعض العيوب المحددة فقط، ولا تعني اكتمال جميع متطلبات النظام.

- **[تم الإصلاح] `Public/GPlatform/Core/TaskGraph.hpp` — CriticalPath للأوزان الصفرية والمتساوية:** اختيار predecessor لا يعتمد بعد الآن على كون وزن المسار أكبر من صفر؛ يختار أول اعتماد صالح بصورة حتمية. اختبار التكامل يغطي سلسلة كاملة ذات تقديرات صفرية.
- **[تم الإصلاح] `Public/GPlatform/Core/TaskGraph.hpp` — Exception Safety عند إرسال الدفعة:** يجمع التنفيذ futures التي قُبلت قبل فشل Submit، ولا يترك المهام المقبولة دون انتظار. يصبح الرسم single-use بعد أول قبول فعلي، ويمكن إعادة المحاولة إذا لم تُقبل أي عقدة.
- **[تم الإصلاح] `Public/GPlatform/Core/TaskGraph.hpp` — هوية المقابض واتساق الاعتماديات:** تستخدم المقابض GraphId فريداً، ويحجز AddDependency سعة قائمتي adjacency قبل تعديلهما، وأضيف RemoveDependency لإزالة الحافة بصورة متسقة. اختبار التكامل يغطي إصلاح رسم دوري وإعادة تنفيذه.
- **[تم الإصلاح] `Source/RuntimeTaskCoordinator.cpp` — worker deadlock وexception safety:** يرفض Execute من عامل JobSystem قبل تغيير الحالة، ويعيد m_executing إلى false حتى إذا فشل نسخ قائمة المهام، كما يجمع futures المقبولة إذا فشل تغليف/إرسال لاحق.
- **[تم الإصلاح] `Public/GPlatform/Core/JobGroup.hpp` — انتظار عامل المجموعة:** يرفض Wait حجب عامل JobSystem عندما توجد أعمال معلقة. أضيف اختبار عامل واحد يثبت أن الاستدعاء يرفض بدلاً من التعليق.
- **[تم الإصلاح] `Public/GPlatform/Core/JobGroup.hpp` — احتساب الفشل والإلغاء:** لم يعد الاستثناء بعد طلب الإلغاء يرفع عدادي failed وcancelled معاً؛ يغطي الاختبار حالة فشل بعد طلب الإلغاء.
- **[تم تحديثه] `Tests/Integration/JobSystemTests.cpp` — اختبارات الانحدار:** أضيفت اختبارات للانتظار من العامل، وExecute من العامل، وفشل بعد طلب الإلغاء، والمسار الحرج الصفري، وإصلاح دورة TaskGraph.

**Commits المعالجة:**
- `bc949d788d8971b163f8074a042716602ff1f54c`
- `4a5d1f59acd293c0170de221c2a01df691ad11dd`
- `651ed12c7efd28a4814ef21a992504de29918a17`
- `87d2157250f614411717eb96d6ad2cbee638f61a`
- `1bf6a860d6395a04a73bdef09519c1f29da554db`
- `c50d0e8a5999220b9d169828ded9c3beacc27235`
- `819f96fc3b88edd44b78f0406981943218c540bf`
- `1698b51214565fdaba3a59e1ba60db6e87420920`
- `d56f4c98b3073fbbfdbaa1eb47f390f799cb4b8c`
- `c85794f604e54a00f5e38ab8b0a1ab4e97e63266`
- `d6e20f4aa97cf473837f8d7de56ff26e6e61777e`
- `dad3052c6b836c4c84cfdbad0b2b44472df6937b`

**المتبقي دون إغلاق:** توحيد التنفيذين، Tenant/ServiceClass fair scheduling، aging فعلي، deadline API، آلة حالات موحدة، إلغاء ومهل end-to-end، عزل CPU/I/O/GPU/UI/Audio، حصص الموارد والقياسات التفصيلية، وربط/توسيع اختبارات الضغط والفشل وSanitizers. لم يتم إغلاق هذه البنود بمجرد إضافة الإصلاحات أعلاه.


- **[تم الإصلاح جزئياً] `Public/GPlatform/Core/JobSystem.hpp` + `Source/JobSystem.cpp` — Aging فعلي بين مستويات الأولوية:** أضيفت `ConfigurePriorityAging(interval)` ووقت إدراج لكل مهمة، وترتفع الأولوية الفعالة درجة واحدة لكل فترة انتظار حتى Critical، مع FIFO عند تساوي الأولوية الفعالة. أضيف اختبار يضع Background قديماً قبل دفعة Critical أحدث. هذا يعالج تجويع الأولويات زمنياً، لكنه لا يحقق عدالة Tenant أو ServiceClass ولا حصص الموارد.


- **[تم تنفيذه جزئياً] `Public/GPlatform/Core/JobTypes.hpp` + `Public/GPlatform/Core/JobSystem.hpp` — مهلة بدء التنفيذ:** أضيف `SubmitWithStartDeadline` مع استثناء `JobDeadlineExceeded` وفحص deadline عند بدء callable. اختبار التكامل يحجز العامل حتى انتهاء المهلة ويتحقق من عدم استدعاء callable ومن ظهور الاستثناء في future. هذه ليست مهلة لإنهاء المهمة، ولا تتضمن بعدُ إسقاطاً مبكراً من الطابور أو جدولة EDF أو إلغاءً تعاونياً أثناء التشغيل.


- **[تم تنفيذه جزئياً] `Public/GPlatform/Core/JobSystem.hpp` + `Source/JobSystem.cpp` — عدالة Tenant الأساسية:** أضيف `SubmitForTenant(tenantId, ...)`، وعداد خدمة لكل Tenant، واختيار الأقل خدمة عند تساوي الأولوية الفعالة، مع FIFO لكسر التعادل واحترام affinity في السحب المحلي والسرقة. أضيف اختبار يثبت تناوب الخدمة بين Tenant يرسل دفعة كبيرة وTenant آخر يرسل مهمة واحدة. لا تزال ServiceClass والأوزان وحصص الطوابير والقياسات حسب Tenant غير منفذة.


- **[تم تنفيذه جزئياً] `Public/GPlatform/Core/JobSystem.hpp` + `Source/JobSystem.cpp` — عدالة Tenant ضمن الأولوية الفعالة:** توسعت آلية الاختيار لتقارن عدد المهام المخدومة لكل Tenant عند تساوي الأولوية الفعالة، ثم وقت الإدراج. يحافظ ذلك على عدالة دورية حسب عدد المهام وليس تكلفة CPU، ويظل tenant 0 نطاقاً افتراضياً للأعمال غير المسماة. اختبار التكامل يثبت أن Tenant ثانياً لا ينتظر استنفاد دفعة Tenant أول.
- **[تم تنفيذه جزئياً] `Public/GPlatform/Core/JobTypes.hpp` + `Public/GPlatform/Core/JobSystem.hpp` — Start Deadline:** المهمة التي لا تبدأ قبل الموعد ترمي `JobDeadlineExceeded` من خلال future. لا توجد حتى الآن مهلة تنفيذ أو إلغاء قسري أو EDF queue removal.


- **[تم تنفيذه جزئياً] `Public/GPlatform/Core/JobSystem.hpp` + `Source/JobSystem.cpp` — حصة الطابور لكل Tenant:** أضيف `ConfigureTenantQueueQuota(maxPendingPerTenant)` قبل Start. يرفض Submit عند تجاوز عدد المهام المعلقة للطابور الخاص بالـTenant، ويعيد TrySubmit الرفض عبر مساره غير الحاجب. تنخفض الحصة عند سحب المهمة من الطابور، لذلك لا تمثل حد المهام الجارية أو حصة CPU/ذاكرة. اختبار التكامل يثبت رفض المهمة الثالثة عند ضبط الحد إلى اثنتين.


- **[تم تنفيذه جزئياً] `Public/GPlatform/Core/JobTypes.hpp` + `Public/GPlatform/Core/JobSystem.hpp` + `Source/JobSystem.cpp` — ServiceClass مع Aging:** أضيفت فئات `Interactive` و`Production` و`Background` و`Maintenance` إلى إرسال Tenant، وتُرقّى الفئة الفعالة مع الانتظار باستخدام فترة aging نفسها. أضيف اختبار يثبت أن Maintenance قديمة لا تُتجاوز بواسطة Interactive أحدث من Tenant نفسه. لا تزال الأوزان القابلة للضبط، الحصص، والقياسات حسب الفئة غير موجودة.


- **[تم تنفيذه جزئياً] `Public/GPlatform/Core/JobTypes.hpp` + `Public/GPlatform/Core/JobSystem.hpp` + `Source/JobSystem.cpp` — Tenant Queue Snapshot:** أضيف `TenantSnapshots()` لإرجاع قائمة مرتبة بعدد المهام المعلقة وعداد المهام المسحوبة لكل Tenant، مع اختبار يثبت ظهور حد الطابور الفعلي. لا تزال المقاييس الزمنية وP50/P95/P99 ومقاييس CPU/ServiceClass غير متاحة.


- **[تم تنفيذه جزئياً] `Public/GPlatform/Core/JobTypes.hpp` + `Public/GPlatform/Core/JobSystem.hpp` + `Source/JobSystem.cpp` — سياق فشل Tenant/ServiceClass:** أضيف TenantId وServiceClass إلى `JobFailure`، وتنتقل القيم من `SubmitImpl` إلى FailureHandler. أضيف اختبار يفشل مهمة ضمن Tenant مسمى وفئة Background ويتحقق من وصول السياق. لا تزال بيانات Trace/Correlation وProject/Workspace والتصنيف الأمني وتوقيتات الفشل غير مضافة.


- **[تم تنفيذه جزئياً] `Public/GPlatform/Core/JobSystem.hpp` + `Source/JobSystem.cpp` — Deadline-aware dispatch:** أصبح Start Deadline جزءاً من بيانات الطابور، وتُقدّم المهمة ذات الموعد الأقرب بين المهام ذات الأولوية الفعالة نفسها، مع اختبار يثبت اختيار الموعد الأقرب حتى لو أُرسل لاحقاً. لا يزال هذا الترتيب محدوداً داخل الأولوية الفعالة، ولا توجد إزالة مبكرة للمهام المنتهية أو ضمان وقت إكمال.


- **[تم الإصلاح] `Source/JobSystem.cpp` + `Public/GPlatform/Core/JobSystem.hpp` — worker shutdown deadlock:** أضيف `RequestShutdown()` غير الحاجب، وأصبح `Shutdown()` عند استدعائه من عامل يطلب الإغلاق ويعود دون انتظار lifecycle mutex. أضيف اختبار يبدأ Shutdown خارجياً ثم يجعل العامل يستدعي Shutdown قبل الخروج، ويتحقق من اكتمال join الخارجي. يظل تدمير JobSystem من داخل عامله ممنوعاً ويجب أن يتم بعد الإغلاق الخارجي.


- **[تم التحقق بإضافة اختبار انحدار] `Tests/Integration/JobSystemTests.cpp` — TaskGraph partial submission:** أضيف سيناريو يملأ الطابور ثم يبدأ الإغلاق أثناء إرسال دفعة DAG متعددة العقد. يتحقق الاختبار من أن العقدة التي قُبلت تُنتظر وتكتمل، وأن العقدة التي رُفضت لا تعمل، وأن الرسم يصبح مستهلكاً بعد أول قبول.
- **[تم التحقق بإضافة اختبار انحدار] `Tests/Integration/JobSystemTests.cpp` — TaskGraph worker guard:** أضيف اختبار يثبت أن محاولة Execute من عامل ترفض دون استهلاك الرسم، ثم ينجح تنفيذه من الخيط الخارجي.


- **[تم الإصلاح] `Public/GPlatform/Core/TaskGraph.hpp` — overflow في CriticalPath estimates:** أضيف SaturatingAdd لتجميع تقديرات المدد دون overflow، مع اختبار سلسلة تتجاوز مجموعها الحد الأقصى لـ nanoseconds والتحقق من تشبع النتيجة.
