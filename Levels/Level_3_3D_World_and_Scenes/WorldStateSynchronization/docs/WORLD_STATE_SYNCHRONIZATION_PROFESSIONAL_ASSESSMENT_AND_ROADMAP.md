# التقييم الهندسي والخطة الاحترافية لنظام World State Synchronization

> **الحالة:** وثيقة تقييم وتصميم وخارطة طريق — وليست ادعاءً بأن التحسينات المقترحة قد نُفذت.
>
> **المستودع:** `melissaslimane2020/GPlatform`  
> **المستوى:** `Levels/Level_3_3D_World_and_Scenes`  
> **النظام:** `WorldStateSynchronization`  
> **الفرع المستهدف لهذه الوثيقة:** `main`

---

## 1. الملخص التنفيذي

نظام **World State Synchronization** هو طبقة تنسيق بين خيوط التنفيذ (threads) وعالم ECS الحي. هدفه منع خيوط العمل الخلفية من تعديل العالم مباشرة، وتمرير طلبات التغيير إلى خيط امتلاك العالم، ثم نشر لقطة immutable يستطيع القراء استهلاكها بأمان.

التصميم الحالي أساس جيد ومفيد: طابور محدود للطلبات، تنفيذ على خيط واحد، تحقق تفاؤلي من الإصدار، لقطات ذرية، نتائج معاملات، وإدماج مع `SystemScheduler`.

لكنه **ليس بعد نظام مزامنة عالمي production-grade مكتملًا**. أخطر فجوة هي أن تنفيذ mutation يسبق التقاط اللقطة؛ فإذا فشل الالتقاط، تكون حالة العالم قد تغيرت بالفعل، بينما تُسجل العملية `Failed` ولا توجد آلية rollback أو recovery. كذلك فإن طابور النتائج غير محدود، ولا توجد حدود زمنية/ذاكرية كاملة، ولا سياسة موحدة للذرية أو الإلغاء أو الإغلاق أو backpressure، ولا ضمان ظاهر بأن كل mutation جزئية مستحيلة.

الهدف الصحيح ليس إضافة مزيد من mutexes، بل بناء **معاملة عالم محددة الدلالات**، مع نقطة commit واضحة، ولقطات ذات إصدارات متسقة، وإدارة دورة حياة، ومراقبة قابلة للقياس، واختبارات ضغط وأعطال وتكامل.

## 2. ما يحتويه النظام حاليًا

### 2.1 الواجهة العامة والتنفيذ

الملف الأساسي:

`include/GPlatform/Scene/WorldStateSynchronization.hpp`

يحتوي حاليًا على:

- `WorldSyncStatus`: الحالات `Applied`, `Conflict`, `Rejected`, `Failed`.
- `WorldSyncResult`: معرّف المعاملة، إصدار العالم، الحالة، ورسالة الخطأ.
- `WorldStateSynchronizedEvent`: حدث نجاح المزامنة.
- `WorldSyncStats`: عدادات submitted/applied/conflicts/rejected وعدد الطلبات المنتظرة.
- `WorldStateSynchronization<Snapshot>`: القالب الرئيسي.
- `Submit`: استقبال mutation من أي producer thread، مع optional expected version.
- `Drain`: سحب الطلبات وتنفيذها على خيط العالم، بميزانية عددية.
- `RegisterWith`: تسجيل drain داخل `SystemScheduler`.
- `ReadSnapshot`: قراءة لقطة immutable عبر atomic shared pointer.
- `Version`: قراءة الإصدار الحالي.
- `Stats` و`TakeResult`: التشخيص واسترجاع النتائج.
- تثبيت خيط المالك عند أول `Drain`، ورفض drain من خيط مختلف.
- منع الاستدعاء recursive لـ `Drain` على الخيط نفسه.
- حد أقصى لطابور الطلبات الافتراضي: 4096، وميزانية drain الافتراضية: 256.

### 2.2 الاختبارات الحالية

الملف:

`tests/WorldStateSynchronizationTests.cpp`

يغطي:

1. أربعة producer threads وإرسال 100 طلب.
2. تنفيذ الطلبات من خيط العالم ونشر snapshot.
3. زيادة الإصدار بعد العمليات الناجحة.
4. تعارض expected version ورفض mutation.
5. إدماج النظام مع scheduler.
6. رفض تجاوز سعة الطابور.
7. رفض drain من خيط غير المالك.

### 2.3 التوثيق الحالي

- `README.md`: المسؤوليات، الملفات الأساسية، وقواعد تبعية المستويات.
- `docs/WORLD_STATE_SYNCHRONIZATION.md`: عقد الخيوط، الإصدارات، snapshots، مثال الدمج، والتشخيص.

### 2.4 إعداد CMake الذي تمت مراجعته

`CMakeLists.txt` يعرّف حاليًا target من نوع `INTERFACE` باسم `GPlatformWorldStateSynchronization`، ويحدد C++20 ومسارات include. لا يظهر في هذا الملف نفسه تعريف executable للاختبارات أو ربطه بـ CTest؛ يجب التحقق من تسجيل الاختبار على مستوى البناء الأعلى وعدم افتراض أنه غير موجود في مكان آخر.

---

## 3. التقييم الصريح: ما هو جيد وما الذي ينقص

| المجال | الموجود الآن | التقييم والفجوة |
|---|---|---|
| عزل خيط العالم | mutation تنفذ داخل Drain | أساس صحيح؛ يلزم عقد lifecycle وامتلاك واضح |
| استقبال متزامن | mutex + deque | صحيح وظيفيًا، لكن لا توجد قياسات contention أو سياسة fairness |
| حدود queue | حد أقصى للطلبات | جيد، لكن نتائج المعاملات تتراكم في deque غير محدود |
| optimistic concurrency | expectedVersion | موجود، لكن لا توجد سياسة retry/rebase أو أنواع تعارض أدق |
| snapshot publication | atomic shared_ptr<const Snapshot> | نشر آمن للمؤشر؛ يلزم ضمان اتساق محتوى snapshot وإصدارها |
| ذرية المعاملة | callback تعيد bool | غير مضمونة؛ callback قد تغير العالم جزئيًا ثم تفشل |
| فشل snapshot | يسجل Failed | لا يوجد rollback؛ العالم قد تغير والsnapshot المنشورة قديمة |
| الإصدار | atomic counter | يزداد قبل نجاح snapshot capture؛ يلزم تعريف commit point موحد |
| النتائج | TakeResult | لا يوجد حد أقصى أو overflow policy أو انتظار/إشعار أو ربط lifetime |
| إغلاق النظام | غير ظاهر | لا توجد close/drain policy أو رفض مضمون بعد shutdown |
| الإلغاء | غير موجود | لا توجد cancellation قبل التنفيذ أو deadline |
| ترتيب الطلبات | FIFO بحسب ترتيب إدخال mutex | لا توجد priorities أو fairness contract موثق |
| جدولة الميزانية | عدد عمليات لكل update | لا توجد ميزانية زمنية أو telemetry للوقت/التأخير |
| exception safety | catches حول التنفيذ | لا تضمن إعادة العالم إلى حالة سليمة بعد استثناء mutation |
| snapshots الأولية | لا يظهر initial capture عند الإنشاء | ReadSnapshot قد يرجع null قبل أول نجاح |
| event integration | ينشر حدثًا بعد snapshot | الاستثناءات تُبتلع؛ لا توجد diagnostics لحدث فشل |
| lifecycle مع scheduler | RegisterWith يلتقط this | يجب إثبات أن synchronization يعيش أطول من callback وإزالة التسجيل عند الإغلاق |
| observability | عدادات أساسية | ينقص latency, high-water marks, failures, queue saturation, age |
| الاختبارات | اختبارات أساسية | ينقص stress, fault injection, reentrancy, shutdown, snapshot failure, fuzzing |
| التوثيق | عقد أساسي | ينقص invariants، state machine، failure matrix، limits، versioning |

### 3.1 عيوب عالية الخطورة يجب علاجها أولًا

**A. لا توجد ذرية حقيقية للمعاملة**

الـ callback يستطيع تعديل عدة كيانات ثم إرجاع `false` أو رمي exception. التوثيق يطلب من المستدعي ألا يفعل ذلك، لكن هذا التزام تعاقدي غير مفروض تقنيًا. الحل الاحترافي هو ألا يُسمح للـ callback بتعديل العالم الحي مباشرة دون transaction boundary.

**B. فشل snapshot بعد mutation**

التنفيذ الحالي يزيد `m_version` بعد نجاح mutation، ثم يلتقط snapshot. إذا فشل الالتقاط، لا تُنشر snapshot جديدة رغم أن العالم تغير، ويظل الإصدار قد تقدم. هذه حالة divergence بين live world وpublished snapshot. يجب جعل commit state + version + snapshot عملية منسقة، أو اعتماد recovery صريح يعيد بناء snapshot قبل قبول أي معاملات لاحقة.

**C. نتائج غير محدودة**

الطلبات لها حد، لكن `m_results` لا يملك حدًا. إذا لم يستدع المستهلك `TakeResult()` باستمرار، يمكن أن تنمو الذاكرة بلا حد. أضف result capacity وسياسة موثقة: backpressure، أو bounded retention مع عداد dropped/expired، أو consumer channels مستقلة. لا تحذف نتائج بصمت.

**D. غياب lifecycle state**

يجب أن تكون حالات النظام صريحة: `Accepting`, `Closing`, `Closed`, وربما `Faulted`. يلزم تعريف ما يحدث للطلبات المقبولة عند shutdown، ومنع callbacks من استخدام كائن انتهى عمره.

**E. غياب snapshot version داخل snapshot**

ينبغي أن تحمل كل snapshot رقم الإصدار الذي تمثله، ووقت/رقم tick إن كان ذلك مطلوبًا، كي لا يعتمد المستهلك على قراءة منفصلة قد تتسابق مع تحديث آخر.

### 3.2 نقاط تدقيق إضافية في الكود

- `RegisterWith` يلتقط `this` في scheduler callback؛ يجب توفير ضمان lifetime أو token/registration RAII وإلغاء التسجيل قبل تدمير النظام.
- أول `Drain` يثبت owner thread حتى لو لم توجد معاملات؛ ينبغي توثيق هذا السلوك أو ربط الملكية صراحةً بمرحلة تهيئة العالم.
- لا توجد لقطة أولية ظاهرة عند إنشاء النظام؛ يجب تحديد هل null مسموح أم يجب نشر initial snapshot قبل قبول القراء.
- فشل snapshot capture يسجل في المسار الحالي ضمن عداد `rejected` رغم أن mutation قد نُفذت؛ العدادات والحالات تحتاج فصلًا دقيقًا بين mutation rejection وcommit/publication failure.
- `WorldSyncStatus::Failed` موجود، لكن الإحصاءات لا تعرض عدادًا مستقلًا للفشل.
- نشر الحدث يبتلع جميع الاستثناءات دون تسجيل تشخيصي.
- `std::function` قد يحمل captures كبيرة أو مراجع غير صالحة؛ يلزم توثيق ownership وعدم السماح بمراجع عابرة غير آمنة.
- يلزم تحديد سياسة overflow لمعرّفات المعاملات والإصدار وعدادات الإحصاءات.
- يلزم التحقق من سلوك `budget = 0`، ووقت تنفيذ callback الطويل، وطلبات تنتج طلبات أخرى أثناء drain.
- يجب توحيد مسار التوثيق: المسار المذكور في docs الحالي يحتوي اسم مستوى مختلفًا `Level_3D_World_and_Scenes` عن المسار الفعلي `Level_3_3D_World_and_Scenes`.

---

## 4. الرؤية المستهدفة: معمارية احترافية

### 4.1 المبادئ غير القابلة للتفاوض

1. **Single-writer world ownership:** كاتب واحد فقط يغيّر ECS world في كل لحظة.
2. **No raw cross-thread world access:** producer threads لا تحصل على مؤشرات/مراجع إلى مكونات العالم الحي بغرض القراءة أو الكتابة غير المتزامنة.
3. **Transactional commit:** لا تُعلن المعاملة ناجحة إلا بعد تحقق شروط commit المحددة.
4. **Versioned immutable snapshots:** كل snapshot مرتبطة بإصدار ثابت ومعلن.
5. **Bounded memory everywhere:** حدود للطوابير والنتائج والذاكرة المؤقتة والـ payloads.
6. **Deterministic ordering contract:** ترتيب محدد وقابل للاختبار، لا يعتمد على افتراضات غير موثقة.
7. **Explicit lifecycle:** إغلاق آمن، وإلغاء، وتسوية الطلبات المتبقية.
8. **Observable behavior:** قياسات قابلة للاستخدام في profiler وlogs وtelemetry.
9. **No silent data loss:** كل رفض أو إسقاط أو انتهاء مهلة يظهر بوضوح.
10. **Portable core:** لا تعتمد طبقة المزامنة الأساسية على OpenGL أو renderer أو platform-specific threading APIs.

### 4.2 طبقات التصميم المقترحة

```text
Worker / IO / AI / Network / Editor Threads
                  |
                  v
        Submission API + Validation
                  |
                  v
      Bounded Command Ingress Queue
      (capacity / backpressure / priority)
                  |
                  v
       World Sync Coordinator
       - sequence numbers
       - expected-version checks
       - deadlines / cancellation
       - deterministic scheduling
                  |
                  v
       Transaction Execution Layer
       - validate
       - prepare/stage
       - commit or rollback
                  |
                  v
       World Owner Thread / ECS
                  |
                  v
       Snapshot Builder + Validator
                  |
                  v
       Atomic Versioned Snapshot Store
                  |
          +-------+--------+
          |                |
          v                v
   Read-only systems   Event/Change Feed
   tools / UI / AI     scheduler / observers
          |
          v
     Metrics + Diagnostics + Trace
```

هذه خريطة منطقية مقترحة؛ لا تعني أن جميع المكونات موجودة حاليًا.

### 4.3 تصميم المعاملة

بدل الاعتماد على callback حر يغير العالم مباشرة، يوصى بأحد نمطين:

**النمط المفضل: Command + Prepared Change Set**

- الأمر يصف النية والبيانات المطلوبة، لا يحمل مؤشرات إلى ECS.
- مرحلة validation تقرأ الحالة من خيط العالم وتتحقق من القيود.
- مرحلة prepare تبني ChangeSet/undo data دون نشر التغييرات.
- مرحلة commit تطبق التغييرات ضمن نقطة commit واحدة.
- إذا فشل prepare فلا يتغير العالم.
- إذا كان commit لا يمكن أن يفشل بعد prepare، يوثق هذا invariant وتفرضه واجهة التنفيذ.
- إذا كان commit قد يفشل، يجب توفير rollback موثوق أو استعادة من journal/checkpoint.

**النمط البديل: Scoped Transaction**

واجهة RAII تملك undo log أو نسخة تغييرات محدودة. لا يصبح التغيير مرئيًا حتى `Commit()`. تدمير المعاملة دون commit يلغي التغييرات. يجب تجنب نسخ العالم كاملًا لكل طلب.

### 4.4 Snapshot architecture

يجب أن تتضمن snapshot metadata موحدة، مثل:

- `worldVersion`
- `simulationTick`
- `schemaVersion`
- `capturedAt` أو monotonic timestamp لأغراض القياس
- payload immutable
- optional content/hash للتحقق من replay أو cache

قواعد النشر:

1. التقاط snapshot من حالة committed فقط.
2. التحقق من اكتمالها وصحتها قبل النشر.
3. نشر object واحد يجمع metadata والpayload معًا.
4. لا يرى القارئ snapshot جزئية.
5. لا يتم إرجاع الإصدار المنشور إلى الخلف.
6. إذا فشل البناء، لا يعلن commit ناجحًا إلا إذا كان النظام يملك recovery contract صريحًا يحافظ على اتساق الحالة.

**مهم:** لا ينبغي أن تُنسخ كل مكونات ECS تلقائيًا إلى snapshot. يجب تعريف read model حسب المستهلكين، وفصل البيانات الساخنة عن البيانات الثقيلة، واستخدام incremental/delta snapshots عند إثبات الحاجة بالقياس.

### 4.5 الطوابير والضغط العكسي

صمم حدودًا مستقلة لـ:

- ingress command queue
- completion/result queue
- event/change feed
- snapshot memory/retention
- maximum command payload
- maximum commands/time per frame

سياسات ممكنة يجب اختيارها صراحةً لكل قناة:

- Reject-newest مع status واضح.
- Block producer بمهلة محددة، فقط في سياقات تسمح بذلك.
- Drop-oldest فقط للبيانات القابلة للاستبدال، وليس لأوامر world mutation.
- Coalesce للأوامر المتكررة القابلة للدمج، بعد تعريف semantics.
- Priority lanes مع منع starvation.

لا تجعل producer thread ينتظر بلا حد، ولا تنفذ backpressure blocking من خيط UI أو خيط العالم.

### 4.6 دورة الحياة والتسجيل

أضف عقدًا واضحًا:

- `Start/Initialize`: تحديد owner thread وإنشاء snapshot أولية.
- `Submit`: يقبل فقط أثناء Accepting.
- `Drain/Update`: ينفذ على owner thread.
- `BeginShutdown`: يرفض طلبات جديدة ويحدد مصير المقبول.
- `Flush` اختياري بمهلة، فقط عندما يكون ذلك آمنًا.
- `Close`: إنهاء القنوات وتحرير الموارد.
- scheduler registration RAII token يضمن إلغاء callback قبل تدمير synchronization object.

لا تسمح للـ scheduler بالاحتفاظ بـ `this` بعد انتهاء عمر النظام.

---

## 5. الملفات المقترحة لاستكمال النظام

تُضاف تدريجيًا داخل هذا الموديول فقط، بعد التحقق من عدم وجود بدائل معتمدة:

| الملف المقترح | المسؤولية |
|---|---|
| `include/GPlatform/Scene/WorldSyncCommand.hpp` | نوع الأمر، metadata، sequence، expected version، deadline |
| `include/GPlatform/Scene/WorldSyncTransaction.hpp` | transaction state وprepare/commit/rollback contract |
| `include/GPlatform/Scene/WorldSyncSnapshot.hpp` | versioned immutable snapshot envelope |
| `include/GPlatform/Scene/WorldSyncQueue.hpp` | bounded queue والسياسات والقياسات |
| `include/GPlatform/Scene/WorldSyncLifecycle.hpp` | states, shutdown, cancellation, registration lifetime |
| `include/GPlatform/Scene/WorldSyncDiagnostics.hpp` | metrics, counters, latency, high-water marks |
| `src/WorldStateSynchronization.cpp` | implementation غير القالب إذا كان الفصل مناسبًا |
| `tests/WorldSyncTransactionTests.cpp` | ذرية commit وrollback |
| `tests/WorldSyncSnapshotTests.cpp` | initial snapshot، version consistency، publication failures |
| `tests/WorldSyncLifecycleTests.cpp` | close, shutdown, scheduler lifetime |
| `tests/WorldSyncStressTests.cpp` | ضغط متعدد المنتجين وقياس contention |
| `tests/WorldSyncFaultInjectionTests.cpp` | فشل allocator/capture/callback/event |
| `tests/WorldSyncDeterminismTests.cpp` | ترتيب ثابت وإعادة تشغيل |
| `benchmarks/WorldSyncBenchmarks.cpp` | throughput، p50/p95/p99، queue wait، drain time |
| `docs/ARCHITECTURE.md` | المعمارية والحدود والمسؤوليات |
| `docs/INVARIANTS.md` | invariants التي يجب ألا تنكسر |
| `docs/FAILURE_AND_RECOVERY.md` | failure matrix وسياسات الاسترداد |
| `docs/PERFORMANCE_BUDGETS.md` | budgets والقياسات على الأجهزة المستهدفة |
| `docs/INTEGRATION_GUIDE.md` | دمج ECS وscheduler والأنظمة الأعلى |
| `docs/ADR/` | قرارات التصميم المؤرخة والمبررة |

هذه قائمة تصميمية وليست تصريحًا بإنشاء ملفات فارغة أو stubs. لا يضاف أي ملف إلا مع تنفيذ حقيقي أو وثيقة مكتملة تملك قيمة واضحة.

---

## 6. خطة التنفيذ المرحلية

### المرحلة 0 — تثبيت العقد وتصحيح المخاطر الحرجة

- توحيد المسارات المرجعية في docs.
- تعريف semantics الدقيقة لـ Applied/Rejected/Conflict/Failed/Cancelled/TimedOut.
- إصلاح divergence بين live world وsnapshot عند فشل capture.
- إضافة result queue capacity وسياسة overflow معلنة.
- إضافة failed counter وqueue high-water mark.
- تحديد initial snapshot contract.
- إضافة tests تفشل على السلوكيات الخطرة الحالية قبل تعديل التنفيذ.

**بوابة القبول:** لا يمكن أن تنجح أو تفشل معاملة بطريقة تترك الإصدار والsnapshot والعالم في حالة متناقضة دون recovery معلن.

### المرحلة 1 — Transactional mutation

- تقديم Command/ChangeSet أو Scoped Transaction.
- validation قبل mutation.
- commit point واحد.
- rollback أو guarantee موثق بأن commit لا يفشل بعد prepare.
- منع callbacks من partial mutation غير القابلة للاسترجاع.
- اختبارات فشل في كل خطوة.

**بوابة القبول:** كل معاملة إما committed بالكامل أو لم تغير العالم.

### المرحلة 2 — Versioned snapshot pipeline

- initial snapshot.
- snapshot envelope يحمل worldVersion وtick وschemaVersion.
- consistency validation قبل النشر.
- نشر ذري للـ envelope كاملًا.
- snapshot failure recovery.
- optional incremental snapshots بعد profiling.

**بوابة القبول:** كل قارئ يحصل على snapshot مكتملة ذات إصدار معروف، ولا يقرأ payload قيد التعديل.

### المرحلة 3 — Queue, flow control, lifecycle

- bounded completion queue.
- backpressure policies لكل قناة.
- cancellation/deadlines.
- shutdown/flush/close contract.
- RAII scheduler registration.
- fairness/priority إن أثبتت متطلبات الاستخدام الحاجة إليها.

**بوابة القبول:** لا نمو غير محدود للذاكرة، ولا callback بعد destruction، ولا قبول صامت بعد الإغلاق.

### المرحلة 4 — Diagnostics and observability

أضف على الأقل:

- submitted, accepted, applied, rejected, conflicts, failed, cancelled, timedOut.
- pending count وhigh-water mark.
- queue wait time وexecution time وsnapshot build time.
- oldest pending age.
- per-frame processed count/time.
- failure reason/category.
- optional transaction tracing وربطها بـ simulation tick.

**بوابة القبول:** يمكن تشخيص queue saturation أو latency spikes أو snapshot failures دون debugger.

### المرحلة 5 — الأداء والتوسع

- قياس mutex contention أولًا؛ لا تستبدل queue بخوارزمية lock-free دون benchmark يثبت الحاجة.
- قياس تكلفة `std::function` وallocation وshared_ptr.
- تقليل allocations عبر pools فقط عند ثبوت فائدتها.
- batch commands عندما تسمح semantics.
- فصل snapshots الكبيرة إلى read models أو pages.
- قياس Desktop وAndroid/الأجهزة الأضعف، إن كان النظام سيستخدم على كليهما.

**بوابة القبول:** أهداف latency وthroughput موثقة بنتائج قياس قابلة لإعادة الإنتاج.

### المرحلة 6 — التكامل على مستوى GPlatform

- توثيق الأنظمة التي ترسل commands والأنظمة التي تقرأ snapshots.
- توحيد integration مع ECSWorld وSystemScheduler وEventBus.
- منع اعتماد المستويات الأدنى على هذا المستوى.
- إضافة integration tests مع world lifecycle والتحميل والحفظ وأي نظام streaming يستخدم world state.
- مراجعة جميع المستهلكين قبل تغيير public API.

**بوابة القبول:** لا توجد نسخ موازية للمسؤولية نفسها، ولا اعتماد عكسي بين المستويات.

---

## 7. مصفوفة الاختبارات المطلوبة

| المجال | الاختبار المطلوب |
|---|---|
| Concurrency | عشرات/مئات producers مع أحمال متفاوتة |
| Ordering | التحقق من ترتيب sequence وفق العقد المعلن |
| Atomicity | فشل بعد prepare وقبل commit لا يغير العالم |
| Rollback | فشل commit يعيد الحالة بدقة |
| Snapshot | فشل capture لا ينتج snapshot جزئية أو version مضلل |
| Initial state | قراءة snapshot قبل أول command |
| Versioning | stale version، overflow، وتزامن القراءة |
| Queue | ingress/result capacity وbackpressure وكل overflow policy |
| Lifecycle | submit أثناء shutdown وبعد close |
| Scheduler | unregister قبل destruction ومنع use-after-free |
| Reentrancy | callback تحاول Submit/Drain أو التسبب في recursion |
| Exceptions | std::exception وunknown exception من mutation/capture/event |
| Cancellation | إلغاء قبل التنفيذ، وتحديد مصير الإلغاء أثناء التنفيذ |
| Deadlines | timeout قبل drain وقياس الطلبات المتأخرة |
| Memory | آلاف/ملايين النتائج مع مستهلك بطيء دون نمو غير محدود |
| Determinism | replay لنفس command stream ينتج الحالة نفسها حيث تكون المدخلات deterministic |
| Stress | تشغيل طويل مع producers تتوقف وتعود |
| Fuzzing | توليد sequences عشوائية من submit/drain/cancel/close |
| Sanitizers | ThreadSanitizer وAddressSanitizer وUndefinedBehaviorSanitizer حيث تدعمها البيئة |
| Performance | throughput وp50/p95/p99 وmemory footprint |

يجب ألا تُسجل أي نتيجة اختبار على أنها ناجحة إلا بعد تشغيلها فعليًا وتوثيق البيئة والنتيجة.

---

## 8. مؤشرات الجودة والأهداف القابلة للقياس

لا توجد قيمة أداء واحدة مناسبة لكل الأجهزة. لذلك تعتمد الأهداف النهائية بعد benchmark على الأجهزة المرجعية. يجب أن يحتوي التقرير على:

- Throughput: عدد المعاملات committed في الثانية.
- Queue wait: p50/p95/p99.
- Mutation execution: p50/p95/p99.
- Snapshot capture/publication: p50/p95/p99.
- Max queue depth وmax pending age.
- Bytes allocated per transaction.
- Memory retained by snapshots/results.
- Frame-time budget consumed by Drain.
- نسبة conflict/reject/failure لكل workload.

أي هدف رقمي يضاف لاحقًا يجب أن يرتبط بجهاز/CPU وعدد producers وحجم snapshot ونوع build حتى لا يكون رقمًا تسويقيًا غير قابل للمقارنة.

---

## 9. الأمن والسلامة التشغيلية

- لا تقبل command payload غير موثوق دون validation وحدود للحجم.
- لا تسمح للـ callbacks بالاحتفاظ بمراجع إلى كائنات مؤقتة.
- افصل صلاحيات أو مصادر الأوامر إذا كانت الشبكة أو scripting أو editor tools ترسل mutations.
- ضع حدودًا على عدد الأوامر لكل producer لمنع producer واحد من احتكار queue.
- سجّل مصدر الأمر وسبب الرفض دون تخزين بيانات حساسة.
- لا تنفذ callbacks عشوائية أو عمليات I/O طويلة على خيط العالم.
- عرّف سلوك world reset/load/unload: هل يتم flush أم cancel أم تبديل generation ID؟
- أضف generation/epoch للعالم لمنع تنفيذ أمر قديم على World جديد بعد إعادة التحميل.

---

## 10. التوافق وإدارة الإصدارات

- لا تكسر public API دون migration plan.
- أضف schemaVersion للـ snapshots إذا تم حفظها أو تبادلها.
- ميّز بين API compatibility وsnapshot schema compatibility.
- وثّق تغيير semantics لكل status.
- احتفظ باختبارات contract للمستهلكين الأعلى.
- أي تغيير في ترتيب التنفيذ أو expectedVersion يجب أن يصدر كقرار معماري ADR.

---

## 11. تعريف الإنجاز النهائي (Definition of Done)

لا يُعلن النظام بمستوى production-ready إلا عندما تتحقق جميع النقاط التالية:

- [ ] معاملة ذرية أو rollback مضمون ومختبر.
- [ ] لا divergence غير معالجة بين live world وpublished snapshot.
- [ ] initial snapshot وversion envelope.
- [ ] bounded ingress وcompletion/event channels.
- [ ] lifecycle كامل وإغلاق آمن.
- [ ] scheduler registration لا ينتج dangling callback.
- [ ] cancellation/deadline semantics موثقة ومختبرة إذا كانت ضمن المتطلبات.
- [ ] metrics كاملة وlatency histograms.
- [ ] اختبارات stress/fault/determinism والتكامل.
- [ ] benchmarks على الأجهزة المستهدفة.
- [ ] توثيق invariants وfailure recovery وintegration.
- [ ] لا توجد stubs أو ادعاءات عن وظائف غير متصلة.
- [ ] مراجعة تبعيات Level 3 وعدم إنشاء نسخة authoritative موازية.
- [ ] جميع التغييرات موثقة في commits صغيرة وواضحة على `main` فقط وفق سياسة المشروع.

---

## 12. التوصية النهائية

أفضل مسار لهذا النظام هو **Transactional Single-Writer + Versioned Immutable Snapshots + Bounded Channels + Explicit Lifecycle + Measurable Diagnostics**.

لا أوصي بالانتقال مباشرة إلى lock-free queues أو distributed synchronization أو نسخ العالم كاملًا لكل transaction. هذه حلول مكلفة وقد تزيد التعقيد دون فائدة مثبتة. ابدأ بإصلاح الذرية واتساق الإصدار والsnapshot وحدود الذاكرة ودورة الحياة، ثم قِس الأداء، وبعدها اختر التحسينات بناءً على البيانات.

التميّز الاحترافي لا يتحقق بكثرة الملفات أو المصطلحات؛ يتحقق بعقود دقيقة، وفشل آمن، ونتائج قابلة لإعادة الإنتاج، وقياسات على الأجهزة المستهدفة، وتكامل حقيقي مع بقية المحرك.

## 13. المراجع الداخلية التي تمت مراجعتها

- `README.md`
- `CMakeLists.txt`
- `include/GPlatform/Scene/WorldStateSynchronization.hpp`
- `tests/WorldStateSynchronizationTests.cpp`
- `docs/WORLD_STATE_SYNCHRONIZATION.md`

**حدود هذا التقييم:** يستند هذا التقرير إلى الملفات الخمسة المذكورة في الموديول. لم يُجرِ هذا التقييم بناءً أو تشغيلًا للاختبارات، ولم يفحص كل مستهلكي النظام في المستودع؛ لذلك فإن نقاط التكامل الأعلى تحتاج تدقيقًا منفصلًا قبل تنفيذ تغييرات API.
