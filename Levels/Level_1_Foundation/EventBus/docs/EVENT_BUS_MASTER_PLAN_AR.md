# الخطة المرجعية الشاملة لنظام EventBus في GPlatform

> **النوع:** تدقيق معماري للمصدر + تعريف رسمي للنظام + تصميم مستهدف + خارطة تنفيذ وقبول.
>
> **المسار القانوني:** `Levels/Level_1_Foundation/EventBus/docs/EVENT_BUS_MASTER_PLAN_AR.md`
>
> **المستودع:** `https://github.com/melissaslimane2020/GPlatform`
>
> **الفرع:** `main`
>
> **نسخة المصدر التي تمت مراجعتها:** `93e52188003d73b616c40d40c1d527cdbac0a8a5`
>
> **حالة هذه الوثيقة:** تدقيق ثابت وخطة هندسية. لا تعني إضافة الوثيقة أن الثغرات المذكورة عولجت أو أن المكتبة اجتازت build أو tests.

---

## 1. الملخص التنفيذي

EventBus هو وسيط اتصال داخل العملية (in-process event transport) يسمح للأنظمة بنشر أحداث typed دون معرفة المستهلكين. يجب أن يوفر عقوداً واضحة لنوع الحدث وعمره وترتيبه وتسليمه وفشل مستهلكيه، مع عزل المنتجين عن تفاصيل المستهلكين. وهو جزء تأسيسي من Level 1، لذلك تؤثر واجهاته مباشرة في Scene وRuntime وResources وRenderer وAudio وEditor وTimeline وPlugins وغيرها.

**الوضع الحالي:** توجد نواة C++20 حقيقية وواسعة تشمل EventBus typed، اشتراكات RAII، نشر متزامن وغير متزامن، طابور محدود السعة، middleware، schema validation، metrics، retry scheduler/executor، dead-letter stores، event journal، recovery APIs، وعقود نقل موزع قابلة للحقن. توجد كذلك اختبارات وأمثلة ووثائق وCMake package.

**الحكم:** هذه نواة متقدمة من حيث عدد المكونات، لكنها ليست بعد منصة رسائل موحدة مكتملة. أخطر الفجوات ليست نقص أسماء classes؛ بل انفصال بعض المكونات عن مسار النشر الأساسي، وضمانات تسليم غير محددة بما يكفي، وخلل include ظاهر في public umbrella header، وعدم اكتمال التكامل مع الأنظمة المستهلكة، وحدود journal/security/distributed المعلنة.

الهدف الاحترافي ليس جعل EventBus مسؤولاً عن كل أشكال الاتصال. الهدف هو بناء **نظام أحداث محلي typed، deterministic حيث يمكن، محدود الموارد، قابل للمراقبة، آمن في دورة الحياة، وذو ضمانات صريحة**، مع إبقاء persistence وdistributed transport طبقات اختيارية مستقلة.

## 2. التعريف الرسمي والمسؤوليات

### 2.1 تعريف النظام

EventBus هو خدمة بنية تحتية لإدارة:
- تعريف ونشر أحداث immutable-by-contract.
- تسجيل اشتراكات typed وإلغاؤها بأمان.
- توجيه الحدث إلى المستمعين المطابقين.
- التحقق من صحة payload قبل التسليم.
- تطبيق filters وmiddleware بترتيب معروف.
- تسليم متزامن أو غير متزامن وفق سياسة معلنة.
- فرض حدود الذاكرة وbackpressure.
- عزل أخطاء المستمعين وتسجيلها.
- إتاحة metrics وtrace/correlation metadata.
- دعم retry وdead-letter عندما يختار المستهلك سياسة ذلك.
- توفير persistence/replay اختيارية لأحداث محددة عبر serialization contract صريح.
- توفير transport موزع اختياري بعد بناء أمن وبروتوكول فعليين.

### 2.2 ما لا ينبغي أن يكون EventBus

- ليس بديلاً عن استدعاء دالة مباشر عندما تكون العلاقة واضحة ومتزامنة ولا تستفيد من decoupling.
- ليس Job System؛ لا ينبغي أن يعيد بناء scheduler أو thread pool خاصاً بالمحرك دون مبرر.
- ليس مخزن الحالة الرئيسي أو قاعدة بيانات.
- ليس Event Sourcing تلقائياً؛ journal bytes لا يجعل النظام event-sourced.
- ليس message broker موزعاً لمجرد وجود Transport interface أو frame codec.
- ليس نظام RPC؛ الطلب/الرد له عقد منفصل.
- ليس قناة لتمرير أوامر تحكم حرجة في real-time دون ضمانات latency/order مناسبة.
- ليس Service Locator عالمياً ولا global mutable singleton إلزامياً.

### 2.3 الفرق بين Event وCommand وQuery

- **Event:** حقيقة حدثت بالفعل؛ لا يطلب من مستهلك معين تنفيذ أمر.
- **Command:** طلب تنفيذ فعل محدد وله مالك/مستقبل وسياسة نتيجة.
- **Query:** طلب قراءة نتيجة، وغالباً يكون الاستدعاء المباشر أو query API أوضح.
- **Job:** عمل مجدول للتنفيذ، وقد ينتج عنه Event عند اكتماله.

لا تحول كل function call إلى Event؛ الإفراط في الأحداث يخفي تدفق التحكم ويصعّب debugging.

## 3. موضع EventBus في مستويات GPlatform

- يملك Level 1 عقد EventBus العام وتنفيذه.
- لا يعتمد EventBus على Scene أو Renderer أو Audio أو Editor أو أي مستوى أعلى.
- يجوز له استخدام خدمات Level 1 أخرى من خلال عقود مستقرة وباتجاه اعتماد لا ينشئ دورة، مثل executor أو tracing، لكن يجب ألا يفرض اعتماداً دائرياً.
- كل نظام أعلى يملك أنواع أحداث المجال الخاصة به. مثال: Scene يملك `EntityCreated`، وResources يملك `AssetLoaded`؛ لا تنقل أنواع المجال إلى EventBus.
- الأنظمة الأعلى تعتمد على واجهة النقل الموحدة ولا تنشئ نسخاً متنافسة من EventBus.
- يجب أن يكون المسار القانوني الوحيد لتنفيذ النظام هو `Levels/Level_1_Foundation/EventBus/`.
- أي مستهلك أعلى لا يضيف منطق مجال داخل EventBus، بل يستخدم Adapter أو public API.

## 4. ما يحتويه المستودع فعلياً

تمت مراجعة شجرة المستودع وملفات المصدر والوثائق والاختبارات عند commit المشار إليه أعلى هذه الوثيقة. هذا تدقيق قراءة مصدر، وليس build أو runtime validation.

### 4.1 بناء المكتبة والتغليف

المسار: `Levels/Level_1_Foundation/EventBus/CMakeLists.txt`

الموجود:
- مكتبة static باسم `GPlatformLevel1EventBus`.
- aliases منها `GPlatform::Level1::EventBus` و`GPlatform::Events`.
- C++20 وربط Threads.
- include directories منفصلة للـbuild/install.
- خيارات بناء الاختبارات والأمثلة.
- إعداد install/export وCMake package config/version.

كما يضيف `Levels/Level_1_Foundation/CMakeLists.txt` مجلد EventBus ويربط الهدف ضمن `GPlatformLevel1Foundation`. وتربط واجهة Level 1 التجميعية targets التطبيق الموجودة مثل GPlatform وGPlatformPlayer وGPlatformCooker.

**حدود الإثبات:** هذا يثبت ربط هدف المكتبة ضمن تجميعة CMake عند وجود تلك targets؛ لكنه لا يثبت أن Runtime ينشئ EventBus واحدة ويحقنها في كل الأنظمة أو أن كل المستهلكين يستخدمون التنفيذ الموحد.

### 4.2 واجهات عامة

المجلد: `include/GPlatform/Events/`

أبرز العقود الموجودة:
- `EventBus.hpp`: النواة typed.
- `Event.hpp`, `EventId.hpp`, `EventContext.hpp`: تعريف الحدث والهوية والسياق.
- `EventResult.hpp`, `EventError.hpp`: نتائج وأخطاء.
- `EventSubscription.hpp`, `EventSubscriptionOptions.hpp`: عمر الاشتراك والخيارات.
- `EventQueue.hpp`, `EventQueuePolicy.hpp`: الطابور والسعة والـoverflow.
- `EventDispatcher.hpp`, `EventRouter.hpp`, `EventPublisher.hpp`, `EventSubscriber.hpp`: واجهات التوجيه/التوزيع.
- `EventFilter.hpp`, `EventMiddleware.hpp`, `EventMiddlewarePipeline.hpp`: المرشحات والوسائط.
- `EventSchema.hpp`, `EventSchemaRegistry.hpp`, `EventSerializer.hpp`: مخطط الحدث والتسجيل والتسلسل.
- `EventMetrics.hpp`, `EventDiagnostics.hpp`: القياسات والتشخيص.
- `EventRetryPolicy.hpp`, `EventRetryScheduler.hpp`, `EventDeliveryExecutor.hpp`, `EventFailureHandler.hpp`: retry/failure.
- `DeadLetterQueue.hpp`, `EventDeadLetterStore.hpp`: dead letter.
- `EventJournal.hpp`, `EventPersistenceStore.hpp`, `EventRecoveryManager.hpp`: التسجيل والاستعادة.
- `Distributed/`: frame protocol وtransport/security contracts.
- `RuntimeEventOrchestrator.hpp`, `EventBusLifecycle.hpp`, `AdvancedEventBus.hpp`, `AsyncEventQueue.hpp`: واجهات مساندة/متقدمة.
- `Events.hpp`: umbrella header يجمع الواجهات.

### 4.3 تنفيذ المصدر

المجلد: `src/`

الموجود فعلياً:
- `EventBus.cpp`: translation unit صغير يثبت API version؛ النواة الأساسية لـEventBus موجودة inline في `EventBus.hpp`.
- `EventQueue.cpp`: طابور محدود السعة.
- `EventMiddlewarePipeline.cpp`.
- `EventRetryPolicy.cpp`.
- `EventRetryScheduler.cpp`.
- `EventDeliveryExecutor.cpp`.
- `EventFailureHandler.cpp`.
- `EventJournal.cpp`.
- `EventRecoveryManager.cpp`.
- `EventDeadLetterStore.cpp`.
- `DeadLetterQueue.cpp`.
- `Distributed/DistributedEventProtocol.cpp`.

هذا تقسيم مقبول مرحلياً، لكن يجب حسم ملكية كل abstraction: هل هو API منفصل حقيقي، أم مجرد facade/نوع لا يستخدمه المسار الرئيسي؟ لا تضف ملفات source فارغة لتجميل الهيكل.

### 4.4 الاختبارات والأمثلة

الاختبارات الحالية:
- `EventCoreTests.cpp`
- `EventConcurrencyTests.cpp`
- `EventFailureRecoveryTests.cpp`
- `EventQueueTests.cpp`
- `EventRetrySchedulerTests.cpp`
- `EventDeliveryExecutorTests.cpp`
- `EventJournalTests.cpp`
- `EventDeadLetterStoreTests.cpp`

وتوجد أمثلة BasicPublishSubscribe وAsyncDispatch وScopedSubscription.

توجد مجلدات README مخصصة لاختبارات Unit وIntegration وConcurrency وStress وFailureRecovery وSecurity وPerformance، لكن أسماء المجلدات وملفات README لا تعني أن كل تلك الاختبارات موجودة كبرامج تنفيذية أو أنها شُغلت.

### 4.5 الوثائق الموجودة

- README وLEVEL_1_FOUNDATION وCHANGELOG وARCHITECTURE_FILE_MAP.
- API_CONTRACTS وARCHITECTURE وDELIVERY_GUARANTEES وFAILURE_RECOVERY.
- INTEGRATION_GUIDE وMIGRATION وPERFORMANCE وSECURITY_MODEL وTHREADING_AND_LIFETIME.

هذه قاعدة توثيق جيدة. لكن توجد اختلافات بين بعض الوثائق والواقع/الواجهة يجب توحيدها؛ أهمها حالة retry وDLQ، ومعنى async result، وحدود tracing وpublic umbrella header.

## 5. النتائج المؤكدة من التدقيق

### 5.1 نقاط قوة

1. أحداث typed بدلاً من void* API عام مكشوف للمستهلك.
2. اشتراك move-only مع RAII cancellation.
3. snapshots لمستمعي الحدث قبل استدعاء callbacks، وعدم الاحتفاظ بقفل registry أثناء callback.
4. gate لكل اشتراك لتنسيق callback والإلغاء.
5. one-shot listener.
6. نشر sync وasync.
7. queue ذات سعة محددة وسياسات overflow.
8. middleware وschema validation.
9. metrics وsnapshot.
10. retry scheduler/executor فعلي منفصل.
11. in-memory DeadLetterQueue وpersistent EventDeadLetterStore منفصلان.
12. EventJournal binary versioned records مع sequence وCRC32.
13. frame codec موزع وحدود حجم وعقود Transport/SecurityProvider.
14. وثائق صريحة تمنع الادعاء بـexactly-once أو distributed security غير المنفذة.

### 5.2 P0 — عيوب يجب إصلاحها قبل اعتماد المكتبة

#### P0-01: umbrella header يضمّن EventTrace.hpp غير الموجود في Events include tree

`include/GPlatform/Events/Events.hpp` يتضمن `EventTrace.hpp`، لكن لا يوجد ملف بهذا المسار داخل `include/GPlatform/Events/`. يوجد ملف مشابه في نظام TracingProfiling بمسار `GPlatform/Diagnostics/Tracing/EventTrace.hpp`، وليس ضمن include tree الخاص بـEventBus.

الاختبارات الأساسية والأمثلة التي تتضمن `Events.hpp` معرضة لفشل الترجمة بسبب هذا include ما لم يوجد include path خارجي غير ظاهر في هدف الاختبار. لا ينبغي الاعتماد على ذلك.

**الإصلاح المقترح:** قرر ملكية EventTrace:
- إن كانت مجرد metadata، اجعل EventContext يحمل TraceId/CorrelationId typed primitives ولا يضمّن ملفاً غير لازم.
- إن كانت واجهة trace مستقلة، فليكن هناك adapter واضح إلى TracingProfiling، دون جعل Events umbrella يتطلب رأساً غير معلن.
- إن كان المقصود تضمين TracingProfiling header، أضف dependency وinclude contract صريحاً واختبار package consumer.
لا تنشئ EventTrace placeholder.

#### P0-02: نتيجة PublishAsync تخلط قبول الطابور بالتسليم

`PublishAsync` يضيف task إلى queue ثم يرجع `EventStatus::Delivered` مع delivered=0 ورسالة "queued". هذه العملية تعني **Accepted/Queued** لا Delivered. المستهلك قد يفسر Delivered على أن callbacks نفذت بالفعل.

**الإصلاح:** أضف حالة صريحة مثل `Queued` أو `Accepted`، وافصل:
- enqueue result.
- dispatch result.
- per-subscriber delivery result.
- completion/failure notification.

يجب أن تظل `QueueFull` و`Stopped` واضحة.

#### P0-03: فشل async dispatch يُهمل

Worker ينفذ task، وداخل task يتم استدعاء `Dispatch` ثم تجاهل EventResult. لذلك فشل listener أو middleware في async path لا يعود للناشر، ولا يمر تلقائياً إلى retry أو dead-letter.

**الإصلاح:** أضف Completion/FailureSink أو EventDeliveryReceipt قابل للاستعلام، واربطه اختيارياً بـFailureHandler. لا تجعل publish thread ينتظر async callbacks.

#### P0-04: retry executor غير مربوط بمسار EventBus الأساسي

README يصرّح أن `EventDeliveryExecutor` ينفذ callback الذي يمرره المستهلك، لكنه غير مربوط تلقائياً بـ`Publish` أو `PublishAsync`. كما أن DeliveryExecutor يعيد تنفيذ callback كاملة؛ يجب أن تكون idempotent أو أن تملك deduplication key. لا يوجد ضمان exactly-once.

**الإصلاح:** عرّف نقطة ربط صريحة اختيارية:
- Retry per subscriber delivery، وليس إعادة نشر الحدث على كل subscribers.
- سجل لكل subscriber/event delivery attempt.
- retry classification: transient/permanent/cancelled.
- maximum attempts + backoff + jitter.
- completion result.
- DLQ عند exhaustion.
- deduplication/idempotency contract.
لا تضع retry افتراضياً على كل الأحداث؛ كثير من الأحداث العابرة لا ينبغي إعادة تشغيلها.

#### P0-05: غياب ترتيب async per-subscriber موثق ومضمون

الطابور FIFO، لكن عدة workers قد تسحب مهام متعاقبة وتصل إلى subscriber gates بترتيب مختلف حسب جدولة threads. gate يمنع التداخل على الاشتراك لكنه لا يثبت وحده FIFO event order لكل subscriber.

**الإصلاح:** اختر بوضوح:
- FIFO global: worker واحد.
- FIFO per subscriber: serial executor لكل اشتراك فوق pool مشترك.
- Partitioned ordering: key-based queues.
- unordered concurrent: سياسة معلنة.

يجب ألا يدّعي API ترتيباً لا يضمنه. أضف tests تنتج events متسلسلة من أكثر من producer.

#### P0-06: EventJournal ليس durable storage guarantee

الـjournal يستعمل `ofstream::flush`، لكنه لا ينفذ fsync/FlushFileBuffers. لا توجد compaction أو rotation أو transactional coupling بين journal وآثار callbacks. كما أن Replay يستدعي visitor أثناء الاحتفاظ بقفل journal، ما يجعل إعادة الدخول إلى Append/LastSequence من visitor معرضة للـdeadlock.

**الإصلاح:** 
- افصل parsing/IO عن callback: اقرأ record تحت القفل أو إلى snapshot ثم نفذ visitor خارجه.
- وثّق thread/process locking.
- أضف durable flush policy بمنصة محددة عند طلب durability.
- أضف torn-write recovery policy وtruncation/repair mode.
- أضف compaction/rotation وحدود حجم.
- اربط replay بالschema version وmigration.
- لا تستخدم journal كضمان exactly-once.

#### P0-07: Shutdown وbackpressure بحاجة إلى عقد نهائي

BlockProducer قد يحجب المنتج عند امتلاء queue. إذا نشر listener async أثناء عمل كل workers كمنتجين منتظرين على queue ممتلئ، قد يحدث توقف دائري/تعطل تقدم. الوثائق تحذر من هذه الحالة، لكن API تحتاج حماية أقوى.

كما أن Shutdown من worker يفصل worker الحالي (detach) حتى ينهي callback. يجب اختبار destruction/reentrancy وتعدد استدعاءات Shutdown، وتحديد متى يصبح state فعلاً Stopped ومتى تنتهي كل callbacks.

**الإصلاح:** 
- منع block policy من callback worker أو توفير TryPublishAsync غير حاجب.
- دعم timeout/cancellation للـenqueue.
- فصل BeginShutdown عن WaitStopped.
- shutdown report يوضح queued/dropped/failed/in-flight.
- اختبارات shutdown من داخل callback، ومن عدة threads، مع queue ممتلئ.

### 5.3 P1 — فجوات الاعتمادية والتصميم

1. **Event payload immutability:** `const T&` يمنع تعديل الكائن من callback لكنه لا يمنع T من احتواء pointers أو shared mutable state. يجب أن يكون عقد الملكية واضحاً، خصوصاً async.
2. **Event identity:** `EventContext` يولد ID تلقائياً. ينبغي أن يكون للحدث ID ثابت عند إعادة المحاولة/replay، لا ID جديد لكل محاولة.
3. **Schema versioning:** يوجد EventSchema<T> وVersion، لكن لا توجد منظومة مكتملة لإدارة evolution/migration لكل payload محفوظ أو منقول.
4. **Serialization:** EventJournal يخزن bytes يوفرها المستهلك؛ وجود EventSerializer header لا يثبت وجود codec registry متكامل لكل الأنواع.
5. **No subscriber semantics:** يجب توثيق هل event بلا subscribers يعد نجاحاً، تحذيراً، أو خطأ وفق نوع الحدث.
6. **Priority semantics:** أولوية المستمعين داخل نفس event type ليست أولوية jobs في queue. يجب عدم الخلط بينهما.
7. **Subscription lifetime:** gate يحمي callback الجاري، لكن يلزم contract واضح عند Reset من داخل callback، destruction، move assignment، وshutdown.
8. **Reentrancy:** listener قد ينشر event آخر بشكل متداخل. يجب تعريف recursion/depth limits أو breadth-first dispatch mode.
9. **Worker exceptions:** يجب ضمان أن كل task exception isolated مع diagnostic event لا يقتل worker.
10. **Worker count:** إعداد عدد العمال يجب أن يراعي CPU affinity وmobile constraints؛ لا تستخدم قيمة ثابتة غير موثقة.
11. **Queue fairness:** block mode لا يحدد عدالة المنتجين أو starvation.
12. **Queue memory budget:** capacity بعدد المهام فقط؛ event payload sizes قد تكون ضخمة. أضف byte budget أو max payload size.
13. **Metrics:** أضف queue high-water mark، queue wait time، callback duration، dropped count، retry count، dead-letter count، oldest pending age.
14. **Observer/diagnostic recursion:** لا تنشر diagnostics عبر نفس bus بطريقة تسبب recursion لا نهائية.
15. **EventBus lifecycle:** حالة Created/Running/Stopping/Stopped موجودة، لكن restart semantics غير واضحة؛ الأفضل منع restart أو تصميمه ككائن جديد.
16. **Concurrent Shutdown:** يجب ألا يرجع استدعاء ثانٍ مبكراً ويجعل caller يظن أن shutdown اكتمل قبل انتهاء الاستدعاء الأول.
17. **EventJournal multi-instance/process:** mutex محلي للكائن لا يحمي عدة instances أو عمليات تكتب الملف نفسه. يلزم ownership/lock policy.
18. **EventDeadLetterStore:** مخزن منفصل جيد، لكن يلزم retention, replay authorization, corruption handling, max bytes, deduplication.
19. **Distributed node:** العقود لا تنفذ TLS أو sockets أو replay protection أو key management أو rate limiting. لا تعرضه كخدمة شبكة جاهزة.
20. **API namespace:** توجد آثار قديمة/توثيقية خارج مجلد Level 1؛ يجب تحديد المصدر القانوني وعدم بناء consumers على مسارات غير معتمدة.

### 5.4 P2 — ميزات احترافية لاحقة

- event catalog مركزي يوثق الاسم والمالك والنسخة والخصوصية والretention.
- event graph يوضح publisher/subscriber وتأثير التغيير.
- trace spans وcorrelation propagation.
- deterministic event capture/replay للاختبارات.
- event inspector في Editor/Developer Console.
- sampling وrate limiting حسب نوع الحدث.
- schema compatibility checker في CMake/CI (يُشغله المستخدم وفق قواعد المشروع).
- queue partitions حسب world/session/scene.
- thread-affinity policies: MainThread, RenderThread, AudioThread, WorkerPool.
- priority classes مع starvation prevention.
- event batching للـhigh-volume systems.
- allocation-free/fixed-capacity mode للأحداث الحرجة.
- serialization codecs versioned.
- optional durable outbox/inbox عند وجود حاجة فعلية.
- distributed transport implementation منفصلة، بعد مراجعة أمنية واختبارات interoperability.

## 6. التصميم المعماري المستهدف

### 6.1 الطبقات

1. **Event Contracts:** EventId, EventTypeId, SchemaVersion, EventContext, EventMetadata, EventResult.
2. **Subscription Registry:** typed subscriptions، filters، owner/lifetime، generation token، snapshot.
3. **Validation & Middleware:** schema validation، authorization hooks عند الحاجة، middleware chain محدودة.
4. **Dispatcher:** matching، deterministic priority، dispatch result aggregation، reentrancy policy.
5. **Delivery Modes:** synchronous direct dispatch وqueued async dispatch.
6. **Execution Backend:** injected executor/JobSystem أو worker pool owned by bus وفق config، دون تكرار غير ضروري.
7. **Queue & Backpressure:** bounded queue، byte budget، timeout، cancellation، overflow policy.
8. **Failure Pipeline:** classify error، retry policy، dead-letter policy، completion receipt.
9. **Persistence Adapter:** serialization registry + journal/store + recovery + schema migration.
10. **Observability:** metrics, trace, diagnostics, audit.
11. **Transport Adapter:** optional IPC/network bridge with authenticated protocol.
12. **Integration Adapters:** Scene/Runtime/Resources/Audio/Editor adapters owned by their systems.

### 6.2 مسار الحدث المتزامن

```text
Producer
  -> EventContext / EventId
  -> Schema Validation
  -> Middleware / Filters
  -> Subscriber Snapshot
  -> Ordered Callback Dispatch
  -> Per-Subscriber Results
  -> Metrics / Diagnostics / Trace
```

### 6.3 مسار الحدث غير المتزامن

```text
Producer
  -> Validate basic envelope
  -> Bounded Queue (capacity + byte budget)
  -> Executor / Worker
  -> Schema Validation (if policy requires at execution)
  -> Middleware / Router
  -> Per-Subscriber delivery
  -> Completion Receipt
  -> Failure Classification
  -> Optional Retry
  -> Optional Dead Letter
  -> Metrics / Trace
```

يجب أن يكون واضحاً متى يتم schema validation: قبل enqueue لتفادي تخزين payload غير صالح، وعند dispatch إذا كانت schema registration تتغير أو هناك trust boundary. لا تكرر validation دون مبرر.

### 6.4 سياسة ترتيب delivery

اعتمد مستويات ترتيب معلنة:
- **No ordering:** أسرع وأكثر قابلية للتوازي، لا يستخدم إلا إذا كان المستهلك idempotent ولا يعتمد على sequence.
- **FIFO per subscriber:** الخيار الافتراضي الموصى به للأحداث async التي تتطلب ترتيباً محلياً.
- **FIFO per partition/key:** مناسب لأحداث World/Entity/Asset حيث نحتاج ترتيباً داخل كيان أو جلسة دون serializing النظام كله.
- **Global FIFO:** مكلف ويقلل throughput؛ لا تجعله default.

يجب أن يتضمن event metadata sequence أو partition key عندما يكون الترتيب مطلوباً.

## 7. نموذج الأحداث والعقود

كل Event envelope أو metadata ينبغي أن يدعم:

- EventId ثابتاً وفريداً.
- EventTypeId ثابتاً لا يعتمد فقط على compiler-specific type_index.
- SchemaVersion.
- Timestamp monotonic للقياس وwall-clock عند الحاجة.
- CorrelationId وTraceId وCausationId.
- SourceSubsystemId.
- PartitionKey اختيارياً.
- Priority class عند وجود عقد.
- Expiration/deadline للأحداث التي تفقد صلاحيتها.
- Security classification/data sensitivity.
- Payload ownership/serialization contract.

### 7.1 تطور المخططات

- أضف حقولاً اختيارية backward-compatible قدر الإمكان.
- لا تعِد استخدام حقل بمعنى مختلف.
- وثّق breaking changes بنسخ schema جديدة.
- وفر migration functions للأحداث المخزنة أو المرسلة عبر حدود الإصدار.
- ارفض unknown major schema عند الحاجة؛ لا تتجاهل بصمت.
- لا تجعل C++ type name وحده protocol identifier ثابتاً.

### 7.2 Event Catalog

اقترح سجلاً لكل event type يوضح:
- الاسم والمالك والمستوى.
- الوصف والدلالة.
- schema version.
- المنتجون المعروفون.
- المستهلكون المعروفون.
- حجم payload المتوقع والحد الأقصى.
- delivery mode/order requirement.
- retry/retention policy.
- data sensitivity.
- deprecation plan.

## 8. الملكية والأمان والتزامن

### 8.1 ملكية payload

- Sync: payload صالح طوال callback فقط ما لم تنسخ البيانات.
- Async: queue تملك event object، لكن pointers داخل payload تظل مسؤولية المنتج.
- الأفضل استخدام value types أو immutable shared ownership للبيانات الكبيرة.
- لا تمرر raw pointer إلى Scene/World object قد يُحذف قبل callback.
- لا تخزن references من event بعد callback.

### 8.2 دورة حياة الاشتراك

- subscription token move-only وRAII.
- Reset يجب أن يمنع callbacks المستقبلية وينتظر callback الجاري وفق عقد موثق.
- لا يحتفظ callback بمؤشر إلى subscriber object دون lifetime token/weak ownership.
- one-shot يجب أن يُعطل قبل الاستدعاء لمنع التنفيذ المكرر.
- يجب اختبار self-unsubscribe وunsubscribe من thread آخر وdestructor أثناء dispatch.

### 8.3 قواعد الأقفال

- لا تستدعِ callbacks أو middleware خارجية تحت registry lock.
- تجنب الاحتفاظ بأكثر من lock عند الانتقال بين queue/registry/subscription.
- لا تنفذ logging/diagnostics callbacks تحت locks الداخلية.
- حدد lock ordering إن تعددت الأقفال.
- استخدم TSAN/ASAN حيثما يدعم toolchain ذلك.

### 8.4 الأمن

- EventBus المحلية ليست security sandbox.
- لا تمرر secrets في event payload أو logs إلا عند وجود حاجة وسياسة تشفير/إخفاء.
- تحقق من payload limits قبل allocation.
- لا تقبل serialized event من شبكة دون schema validation ومصادقة وتفويض.
- distributed transport يحتاج TLS أو قناة موثوقة، peer identity، authorization، replay protection، rate limits، size limits، key lifecycle.
- لا تفعّل remote event publishing كميزة عامة قبل security review.

## 9. Retry وDead Letter وPersistence

### 9.1 Retry

- retry على مستوى subscriber delivery، وليس إعادة بث الحدث إلى الجميع.
- صنف الأخطاء: transient/permanent/cancelled/invalid payload.
- استخدم bounded exponential backoff مع jitter.
- أضف max attempts وmax elapsed time.
- لا retry للأخطاء الدائمة مثل schema invalid.
- callback الذي يعاد يجب أن يكون idempotent أو يستخدم idempotency key.
- احتفظ بالـEventId نفسه عبر كل المحاولات.

### 9.2 Dead Letter

- سجل event ID/type/schema/consumer/error/attempts/time/correlation.
- حدّد retention وعدد bytes والـredaction.
- إعادة التشغيل اليدوية تحتاج authorization وaudit.
- لا تعاود إرسال poison event بلا حد.
- افصل memory-only DLQ عن journal-backed persistent store.

### 9.3 Journal

- journal يسجل serialized bytes لا كائنات C++ عامة.
- كل record يحتاج type ID/schema version/sequence/checksum/length bounds.
- ضع recovery policy للـtruncated tail.
- أضف fsync/FlushFileBuffers عند اختيار durable mode.
- أضف compaction/rotation/retention.
- لا تعد بـexactly-once: side effects الخارجية قد تتكرر عند crash بين التنفيذ وتسجيل acknowledgement.
- إذا احتاج نظام ما atomic state+event، استخدم outbox/inbox transaction يملكه ذلك النظام، لا EventBus عامة تدعي atomicity.

## 10. الأداء وreal-time

- لا تفترض أن event bus أسرع من direct call؛ استخدمها لتقليل coupling أو fan-out حيث يكون ذلك مفيداً.
- استخدم type-index lookup أو compile-time dispatch وفق قياس حقيقي.
- تجنب stable_sort لكل event إذا كان ترتيب الاشتراكات يمكن تخزينه عند التسجيل وإعادة بنائه فقط عند mutation.
- قلل heap allocations في hot path.
- استخدم fixed-capacity ring buffer فقط عند وجود متطلبات ثابتة واختبارات overflow.
- قس throughput وp50/p95/p99 latency وqueue wait وcallback time وallocations.
- لا تستخدم async queue للأحداث التي تتطلب نتيجة فورية.
- لا تشغل callbacks طويلة على Render/Audio critical threads.
- وفّر affinity policy واضحة عند ربط RenderThread/AudioThread/MainThread.
- batch high-volume events بدلاً من callback لكل عنصر عند الحاجة.

## 11. التكامل الفعلي مع GPlatform

### 11.1 إنشاء الحافلة

يجب أن ينشئ Runtime host خدمة EventBus واحدة لكل process أو لكل runtime context معزول عمداً، ثم يحقن reference/handle إلى الأنظمة التي تحتاجها. تجنب global singleton غير قابل للاختبار.

### 11.2 ترتيب بدء التشغيل والإيقاف

Startup:
1. تهيئة logging/diagnostics الأساسية.
2. إنشاء EventBus وتهيئة config.
3. تسجيل schemas وmiddleware.
4. تهيئة أنظمة المنتجين والمستهلكين.
5. تسجيل subscriptions.
6. بدء قبول async publications.
7. بدء الأنظمة التي تنتج الأحداث.

Shutdown:
1. منع منتجين جدد.
2. إيقاف الأنظمة التي تنشر.
3. إغلاق queue حسب drain/discard policy.
4. انتظار in-flight callbacks.
5. معالجة retry/DLQ أو إلغاء المتبقي وفق deadline.
6. إلغاء الاشتراكات.
7. تحرير EventBus/executor.
8. تسجيل تقرير shutdown.

### 11.3 ملكية domain events

- Scene يملك Scene events.
- Resources يملك Asset/Resource events.
- Runtime يملك lifecycle events.
- Renderer يملك GPU/device/render events.
- Audio يملك audio device/playback events.
- Editor يملك editor interaction events.
- Timeline يملك timeline events.
- EventBus لا يحتوي structs لهذه المجالات.

### 11.4 التحقق من التكامل

يجب جرد كل call site:
- includes القديمة والجديدة.
- Publish/PublishAsync/Subscribe.
- bus construction/destruction.
- event structs.
- CMake target links.
- tests والمشاريع المستهلكة.

يجب التأكد من أن المسارات القديمة `GPlatform/Events/` خارج Levels لا تتحول إلى نسخة تنفيذ ثانية. الشجرة الحالية تظهر هناك ملفات توثيقية/README فقط، بينما التنفيذ القانوني في `Levels/Level_1_Foundation/EventBus/`. انقل أي وثائق مطلوبة أو اجعلها روابط انتقالية واضحة، ولا تنشئ implementation موازياً.

## 12. بنية ملفات مستهدفة مقترحة

هذه البنية **اقتراح تنظيمي** وليست ادعاءً بأن كل الملفات موجودة. أنشئ الملفات عندما يكون لها كود أو عقد أو اختبار حقيقي؛ لا تنشئ placeholders.

```text
EventBus/
├── CMakeLists.txt
├── include/GPlatform/Events/
│   ├── Events.hpp
│   ├── Core/
│   │   ├── Event.hpp
│   │   ├── EventId.hpp
│   │   ├── EventTypeId.hpp
│   │   ├── EventContext.hpp
│   │   ├── EventMetadata.hpp
│   │   └── EventResult.hpp
│   ├── Subscription/
│   │   ├── EventSubscription.hpp
│   │   ├── EventSubscriptionOptions.hpp
│   │   ├── SubscriptionRegistry.hpp
│   │   └── SubscriptionToken.hpp
│   ├── Dispatch/
│   │   ├── EventBus.hpp
│   │   ├── EventDispatcher.hpp
│   │   ├── EventRouter.hpp
│   │   ├── EventFilter.hpp
│   │   └── EventPriority.hpp
│   ├── Async/
│   │   ├── EventQueue.hpp
│   │   ├── EventQueuePolicy.hpp
│   │   ├── EventExecutor.hpp
│   │   ├── EventDeliveryReceipt.hpp
│   │   └── ThreadAffinity.hpp
│   ├── Pipeline/
│   │   ├── EventMiddleware.hpp
│   │   ├── EventMiddlewarePipeline.hpp
│   │   ├── EventSchema.hpp
│   │   ├── EventSchemaRegistry.hpp
│   │   └── EventSerializer.hpp
│   ├── Reliability/
│   │   ├── EventRetryPolicy.hpp
│   │   ├── EventRetryScheduler.hpp
│   │   ├── EventFailureHandler.hpp
│   │   ├── DeadLetterQueue.hpp
│   │   └── EventDeliveryExecutor.hpp
│   ├── Persistence/
│   │   ├── EventJournal.hpp
│   │   ├── EventPersistenceStore.hpp
│   │   ├── EventRecoveryManager.hpp
│   │   └── EventSchemaMigration.hpp
│   ├── Diagnostics/
│   │   ├── EventMetrics.hpp
│   │   ├── EventDiagnostics.hpp
│   │   ├── EventTraceContext.hpp
│   │   └── EventCatalog.hpp
│   └── Distributed/
│       ├── DistributedEventProtocol.hpp
│       ├── DistributedEventTransport.hpp
│       ├── DistributedEventSecurity.hpp
│       └── DistributedEventNode.hpp
├── src/
│   ├── Core/
│   ├── Subscription/
│   ├── Dispatch/
│   ├── Async/
│   ├── Pipeline/
│   ├── Reliability/
│   ├── Persistence/
│   ├── Diagnostics/
│   └── Distributed/
├── integrations/
│   ├── CMakeLists.txt
│   ├── CoreRuntime/
│   ├── JobSystem/
│   ├── TracingProfiling/
│   ├── Scene/
│   ├── Resources/
│   ├── Renderer/
│   ├── Audio/
│   └── Plugins/
├── tests/
│   ├── Unit/
│   ├── Contract/
│   ├── Integration/
│   ├── Concurrency/
│   ├── FailureInjection/
│   ├── Persistence/
│   ├── Security/
│   ├── Stress/
│   ├── Fuzz/
│   └── Performance/
├── examples/
├── tools/
│   └── event_catalog_validator/
└── docs/
    ├── API_CONTRACTS.md
    ├── ARCHITECTURE.md
    ├── DELIVERY_GUARANTEES.md
    ├── FAILURE_RECOVERY.md
    ├── INTEGRATION_GUIDE.md
    ├── MIGRATION.md
    ├── PERFORMANCE.md
    ├── SECURITY_MODEL.md
    ├── THREADING_AND_LIFETIME.md
    └── EVENT_BUS_MASTER_PLAN_AR.md
```

### 12.1 ملفات ذات أولوية فعلية

- `EventDeliveryReceipt.hpp`: يفصل accepted/queued عن delivered/completed.
- `EventTypeId.hpp`: معرف ثابت للأحداث خارج حدود compiler process.
- `EventSchemaMigration.hpp`: تحويل schema versions للأحداث المحفوظة.
- `SubscriptionRegistry.hpp`: يفصل registry عن dispatch عندما يكبر implementation.
- `EventExecutor.hpp`: عقد executor محقون بدلاً من ازدواج worker pool وJobSystem.
- `EventTraceContext.hpp`: metadata بسيطة وadapter واضح مع TracingProfiling دون include مكسور.
- `EventCatalog`: وصف المنتجين والمستهلكين والضمانات والretention.
- `EventQueueBudget`: byte limits وليس عدد العناصر فقط.
- `EventShutdownReport`: توثيق ما تم drain/drop/cancel/fail.

لا تنشئ هذه الملفات كلها قبل الحاجة؛ أصلح العقود الأساسية أولاً.

## 13. استراتيجية الاختبارات

### 13.1 Unit tests

- typed subscribe/publish لكل الأنواع.
- no subscribers semantics.
- priority order.
- filters/middleware order، next called once، middleware exception.
- schema valid/invalid/unknown/version mismatch.
- one-shot and RAII.
- move/reset/destructor.
- self-unsubscribe وcross-thread unsubscribe.
- sync listener exceptions مع استمرار بقية المستمعين.
- async queue accepted/full/stopped.
- Queue capacity وbyte budget وblock timeout.
- event ID/correlation/causation.

### 13.2 Async ordering/concurrency

- multi-producer order.
- FIFO per subscriber إذا تم اعتماده.
- independent subscribers parallelism.
- no callback after reset returns.
- queue close drain/discard.
- shutdown أثناء callback.
- shutdown من worker callback.
- repeated/concurrent shutdown.
- worker exception containment.
- producer blocked ثم wake on close.
- nested publish/reentrancy/depth.
- no deadlocks under TSan.

### 13.3 Reliability/persistence

- retry transient فقط.
- permanent error لا يعاد.
- max attempts وbackoff/jitter.
- same EventId across retries.
- idempotency contract.
- dead-letter retention/overflow/replay.
- journal round-trip and version.
- truncated tail and bad CRC.
- visitor reentrancy.
- concurrent writers/multiple instances.
- process restart/recovery.
- crash durability tests على كل منصة مدعومة إذا ادعي ضمانها.

### 13.4 Integration

- Runtime creates and owns one bus.
- Scene/Resources/Renderer/Audio subscriptions are injected.
- producer shutdown precedes bus shutdown.
- event delivery from actual World changes.
- resource load/failure events.
- editor/timeline events.
- installed package consumer smoke test.
- no legacy bus sources or parallel targets.

### 13.5 Performance/Security/Fuzz

- benchmark sync publish 0/1/10/100 subscribers.
- async throughput with different payload sizes and worker counts.
- p50/p95/p99 latency and queue wait.
- allocation count and memory high-water.
- large payload rejection.
- fuzz binary journal and distributed frame parser.
- malformed schema and hostile lengths.
- distributed auth/authorization/replay/rate-limit tests if transport enabled.

**لا تعتبر README أو test skeleton أو أسماء ملفات دليلاً على تنفيذ الاختبار.** يجب تسجيل compiler/build type/platform/command/results لكل run.

## 14. خارطة التنفيذ P0–P5

### P0 — صحة API والنواة
1. إصلاح EventTrace include mismatch.
2. جعل Async status يميز Queued عن Delivered.
3. إرجاع/تسجيل async completion failures.
4. تعريف ordering semantics واختبارها.
5. تحديد reentrancy وshutdown semantics.
6. اختبارات umbrella header وconsumer compile.

**بوابة الخروج:** كل public headers تبني في consumer مستقل، ونتائج sync/async صادقة وغير ملتبسة.

### P1 — دورة الحياة والتزامن
1. فصل BeginShutdown/WaitStopped أو عقد مكافئ.
2. ضمان سلامة repeated/concurrent shutdown.
3. queue timeout/cancellation وsafe nonblocking publish.
4. منع deadlock مع BlockProducer من workers.
5. subscription stress/lifetime tests.
6. thread affinity/executor contract.

**بوابة الخروج:** لا callbacks بعد إلغاء الاشتراك المكتمل، ولا worker leaks/deadlocks في حالات shutdown المعلنة.

### P2 — موثوقية التسليم
1. per-subscriber completion receipt.
2. retry integration مع subscriber delivery.
3. failure classification وidempotency.
4. DLQ routing/replay policy.
5. queue byte budget وmetrics.
6. event ID/sequence stable across retries.

**بوابة الخروج:** يمكن معرفة مصير كل تسليم، ولا تختلط queue acceptance بنجاح callback.

### P3 — persistence/schema
1. serializer registry حقيقي.
2. schema version migration.
3. journal reentrancy fix.
4. durability modes/repair/rotation/compaction.
5. persistent DLQ retention and replay.
6. tests crash/corruption/concurrent writers.

**بوابة الخروج:** persistence guarantees محددة ومختبرة، ولا ادعاء exactly-once.

### P4 — تكامل GPlatform
1. جرد كل bus implementations/call sites.
2. اعتماد API قانوني واحد.
3. Runtime ownership/injection.
4. ترحيل Scene/Resources/Renderer/Audio/Editor.
5. إزالة التنفيذ الموازي بعد إثبات عدم الاستخدام.
6. end-to-end tests.

**بوابة الخروج:** أحداث الأنظمة الفعلية تمر عبر الحافلة الموحدة، وليس مجرد target مرتبط في CMake.

### P5 — توسع اختياري
1. Event catalog tooling.
2. inspector and replay UI.
3. partitioned queues and batching.
4. distributed transport with security review.
5. benchmarks and allocation-free mode.
6. advanced tracing and sampling.

**بوابة الخروج:** الميزات المتقدمة لا تضعف البساطة والوضوح والضمانات الأساسية.

## 15. معايير الجاهزية للإنتاج

- [ ] public umbrella header لا يحتوي includes مكسورة.
- [ ] public API واحدة ومصدر ملكية واحد.
- [ ] sync result semantics واضحة.
- [ ] async enqueue/delivery/completion منفصلة.
- [ ] ترتيب الأحداث موثق ومختبر.
- [ ] subscription lifetime وcancellation آمنان.
- [ ] queue bounded by count and bytes أو مبرر عدم الحاجة للbyte budget.
- [ ] backpressure لا يسبب deadlock.
- [ ] shutdown/drain/discard موثق ومختبر.
- [ ] middleware/schema failures مرئية.
- [ ] async listener failures مرئية.
- [ ] retry محدود وper-subscriber ومصنف.
- [ ] DLQ policy موثقة مع retention/replay.
- [ ] journal serialization/schema/durability محددة.
- [ ] distributed layer غير مفعلة قبل الأمن الحقيقي.
- [ ] Runtime يملك bus واحدة ويحقنها.
- [ ] كل المستهلكين الفعليين يستخدمون API القانوني.
- [ ] لا توجد implementations موازية أو مصادر legacy مرتبطة.
- [ ] tests Unit/Contract/Integration/Concurrency/Failure/Persistence/Security/Performance تمر.
- [ ] CMake install/export وconsumer smoke test ينجحان.
- [ ] وثائق الأداء والأمن والتسليم تطابق التنفيذ الفعلي.

## 16. المراجع الهندسية

- Microsoft Azure Architecture Center — Publisher/Subscriber pattern، مع توضيح ordering وdelivery guarantees وduplicate handling وschema evolution وbackpressure: https://learn.microsoft.com/en-us/azure/architecture/patterns/publisher-subscriber
- Open 3D Engine — Event messaging systems في محرك ألعاب، والتمييز بين Event Bus وEvent/Interface: https://www.docs.o3de.org/docs/user-guide/programming/messaging/overview/
- AWS Prescriptive Guidance — Publish/Subscribe وdead-letter queues: https://docs.aws.amazon.com/prescriptive-guidance/latest/cloud-design-patterns/publish-subscribe.html
- SEI — Publish-Subscribe architectural style ومقايضات coupling والتشغيل: https://insights.sei.cmu.edu/documents/1288/2020_005_001_650490.pdf

## 17. حدود هذا التدقيق

لم يتم ضمن هذا العمل:
- تشغيل CMake أو compiler.
- تشغيل CTest أو أي اختبار.
- تشغيل GPlatform Runtime أو أي تطبيق.
- اختبار Windows/Android/Linux فعلياً.
- تشغيل sanitizers أو fuzzers أو benchmarks.
- إثبات أن كل مستهلك في المستويات الأعلى يستخدم EventBus الجديدة.

الملاحظات أعلاه ناتجة عن فحص الشجرة والملفات المتاحة. include المفقود ملاحظة source-level مباشرة، لكن لم يتم إجراء build لإثبات أثره في كل إعدادات المشروع. لا تعتبر حالة أي اختبار Passed ما لم يُشغّل فعلياً.

## 18. قواعد الحوكمة

1. لا تضف EventBus ثانية لأي subsystem.
2. لا تضع domain event types في مجلد EventBus.
3. لا تعد بـexactly-once أو durable delivery أو secure distributed transport دون تنفيذ واختبار.
4. لا تخلط queue accepted مع event delivered.
5. لا تخفِ listener failures في async path.
6. لا تجعل EventBus تعتمد على المستويات الأعلى.
7. لا تستدعِ callbacks تحت registry locks.
8. لا تنشئ ملفات placeholder لتبدو البنية مكتملة.
9. كل تغيير في Event schema يحتاج compatibility/versioning review.
10. كل إضافة إلى API تحتاج unit + contract + consumer compile test.
11. أي حذف legacy يتطلب inventory يثبت عدم وجود consumers.
12. تقارير الإنجاز تفصل بين موجود، منفذ، مربوط، مختبر، ومقترح.

---

**الخلاصة النهائية:** أفضل EventBus لـGPlatform ليست الأكبر بعدد الملفات أو الميزات. إنها خدمة محلية typed واحدة، ذات عقود دقيقة، تسليم واضح، lifetime آمن، backpressure مضبوط، تشخيص قابل للتتبع، وتكامل حقيقي مع Runtime والمستهلكين. أصلح P0 أولاً، ثم أكمل lifecycle والاعتمادية، ثم التكامل الفعلي، وبعدها فقط أضف persistence المتقدمة أو distributed messaging.
