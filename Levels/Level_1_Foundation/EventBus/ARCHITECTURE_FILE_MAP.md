# الخريطة المعمارية التفصيلية لملفات GPlatform Events

> **نوع الوثيقة:** مواصفة بنية مستهدفة وخريطة ترحيل.  
> **النطاق:** مكتبة الأحداث الموحدة داخل مستودع GPlatform.  
> **الحالة عند كتابة الوثيقة:** المجلد يحتوي رؤوساً منقولة ووثائق تنظيمية، لكنه ليس بعد مكتبة مكتملة البناء والربط. أسماء الملفات المقترحة أدناه تحدد ما ينبغي إنشاؤه أو نقله أو إعادة تنظيمه؛ ولا تعني أن الملفات موجودة أو أن وظائفها منفذة.

---

## 1. الهدف وحدود المسؤولية

يجب أن تصبح `Levels/Level_1_Foundation/EventBus/` المالك الوحيد للبنية العامة للأحداث وآلية توزيعها وسياسات التسليم والتعافي. لا ينبغي أن يحتفظ `Core` أو `Engine` أو `World` أو أي نظام فرعي بحافلة أحداث عامة موازية.

المكتبة مسؤولة عن:

- تعريف عقود الأحداث العامة والأنواع المشتركة.
- الاشتراك، وإلغاء الاشتراك، والنشر، والتوجيه، والتصفية.
- التحقق من مخططات الأحداث وإصداراتها.
- تنفيذ Middleware بترتيب وسلوك فشل محددين.
- التسليم المتزامن وغير المتزامن، وحدود الطوابير والضغط العكسي.
- الأولويات، وإعادة المحاولة، وعزل فشل المستمعين، وDead Letter.
- التشخيص والمقاييس والتتبع.
- النقل الموزع الاختياري بعد تأمينه واختباره.

ولا ينبغي أن تصبح المكتبة مالكة لمنطق المجال. يظل `World` مالكاً للكيانات والمكونات، ويظل `ResourceManager` مالكاً للموارد، ويظل `EngineRuntime` مالكاً لدورة حياة المحرك. هذه الأنظمة تصدر أحداثاً أو تشترك فيها عبر API المكتبة.

**قاعدة تصميم:** الحدث إشعار بحقيقة وقعت، وليس أمراً يطلب تنفيذ فعل. عند الحاجة إلى نتيجة فورية أو ضمان تنفيذ عملية بعينها، تبقى واجهة الخدمة أو Command أنسب من Event.

## 2. الهيكل النهائي المقترح

هذا هو الهيكل المرجعي المستهدف لمكتبة C++20 مستقلة وقابلة للربط والاختبار والتغليف. يمكن تقسيم بعض الرؤوس إذا كشف التنفيذ عن حاجة فعلية، لكن لا يجوز إنشاء ملفات فارغة أو واجهات شكلية لمجرد مطابقة الشجرة.

```text
Levels/Level_1_Foundation/EventBus/
├── CMakeLists.txt
├── README.md
├── ARCHITECTURE_FILE_MAP.md
├── CHANGELOG.md
├── LICENSE
├── cmake/
│   ├── GPlatformEventsConfig.cmake.in
│   └── GPlatformEventsVersion.cmake.in
├── include/
│   └── GPlatform/
│       └── Events/
│           ├── Events.hpp
│           ├── Export.hpp
│           ├── Version.hpp
│           ├── Event.hpp
│           ├── EventId.hpp
│           ├── EventContext.hpp
│           ├── EventResult.hpp
│           ├── EventBus.hpp
│           ├── EventPublisher.hpp
│           ├── EventSubscriber.hpp
│           ├── EventSubscription.hpp
│           ├── EventSubscriptionOptions.hpp
│           ├── EventDispatcher.hpp
│           ├── EventRouter.hpp
│           ├── EventFilter.hpp
│           ├── EventMiddleware.hpp
│           ├── EventMiddlewarePipeline.hpp
│           ├── EventSchema.hpp
│           ├── EventSchemaRegistry.hpp
│           ├── EventSerializer.hpp
│           ├── EventQueue.hpp
│           ├── EventQueuePolicy.hpp
│           ├── EventPriority.hpp
│           ├── EventDeliveryPolicy.hpp
│           ├── EventRetryPolicy.hpp
│           ├── DeadLetterQueue.hpp
│           ├── EventError.hpp
│           ├── EventMetrics.hpp
│           ├── EventDiagnostics.hpp
│           ├── EventTrace.hpp
│           ├── EventBusConfig.hpp
│           ├── EventBusSnapshot.hpp
│           ├── EventBusLifecycle.hpp
│           ├── RuntimeEventOrchestrator.hpp
│           └── Distributed/
│               ├── DistributedEventNode.hpp
│               ├── DistributedEventTransport.hpp
│               ├── DistributedEventProtocol.hpp
│               ├── DistributedEventSecurity.hpp
│               └── DistributedEventConfig.hpp
├── src/
│   ├── EventBus.cpp
│   ├── EventDispatcher.cpp
│   ├── EventRouter.cpp
│   ├── EventSubscription.cpp
│   ├── EventMiddlewarePipeline.cpp
│   ├── EventSchemaRegistry.cpp
│   ├── EventSerializer.cpp
│   ├── EventQueue.cpp
│   ├── EventRetryPolicy.cpp
│   ├── DeadLetterQueue.cpp
│   ├── EventMetrics.cpp
│   ├── EventDiagnostics.cpp
│   ├── EventTrace.cpp
│   ├── EventBusLifecycle.cpp
│   ├── RuntimeEventOrchestrator.cpp
│   └── Distributed/
│       ├── DistributedEventNode.cpp
│       ├── DistributedEventTransport.cpp
│       ├── DistributedEventProtocol.cpp
│       └── DistributedEventSecurity.cpp
├── tests/
│   ├── CMakeLists.txt
│   ├── Support/
│   │   ├── EventTestFixtures.hpp
│   │   ├── TestEvents.hpp
│   │   ├── DeterministicExecutor.hpp
│   │   └── FaultInjection.hpp
│   ├── Unit/
│   │   ├── EventContractTests.cpp
│   │   ├── EventBusSubscriptionTests.cpp
│   │   ├── EventBusDispatchTests.cpp
│   │   ├── EventFilterTests.cpp
│   │   ├── EventMiddlewareTests.cpp
│   │   ├── EventSchemaTests.cpp
│   │   ├── EventSerializationTests.cpp
│   │   ├── EventQueueTests.cpp
│   │   ├── EventPriorityTests.cpp
│   │   ├── EventRetryTests.cpp
│   │   ├── DeadLetterQueueTests.cpp
│   │   └── EventLifecycleTests.cpp
│   ├── Integration/
│   │   ├── EventBusIntegrationTests.cpp
│   │   ├── WorldEventIntegrationTests.cpp
│   │   ├── ResourceEventIntegrationTests.cpp
│   │   ├── RuntimeEventIntegrationTests.cpp
│   │   └── EventPackageConsumerSmoke.cpp
│   ├── Concurrency/
│   │   ├── EventSubscriptionConcurrencyTests.cpp
│   │   ├── EventPublishConcurrencyTests.cpp
│   │   ├── EventUnsubscribeRaceTests.cpp
│   │   └── EventShutdownConcurrencyTests.cpp
│   ├── Stress/
│   │   ├── EventThroughputStressTests.cpp
│   │   ├── EventQueueBackpressureStressTests.cpp
│   │   └── EventLongRunningSoakTests.cpp
│   ├── FailureRecovery/
│   │   ├── EventListenerFailureTests.cpp
│   │   ├── EventRetryRecoveryTests.cpp
│   │   ├── DeadLetterRecoveryTests.cpp
│   │   └── EventShutdownRecoveryTests.cpp
│   ├── Security/
│   │   ├── EventPayloadValidationTests.cpp
│   │   ├── EventSerializationSecurityTests.cpp
│   │   └── DistributedEventSecurityTests.cpp
│   ├── Performance/
│   │   ├── EventDispatchBenchmarks.cpp
│   │   ├── EventQueueBenchmarks.cpp
│   │   └── EventAllocationBenchmarks.cpp
│   └── Fuzz/
│       ├── EventPayloadFuzzer.cpp
│       └── EventProtocolFuzzer.cpp
├── docs/
│   ├── ARCHITECTURE.md
│   ├── API_CONTRACTS.md
│   ├── THREADING_AND_LIFETIME.md
│   ├── DELIVERY_GUARANTEES.md
│   ├── SECURITY_MODEL.md
│   ├── FAILURE_RECOVERY.md
│   ├── PERFORMANCE.md
│   ├── INTEGRATION_GUIDE.md
│   └── MIGRATION.md
└── examples/
    ├── CMakeLists.txt
    ├── BasicPublishSubscribe.cpp
    ├── ScopedSubscription.cpp
    └── AsyncDispatch.cpp
```

### ما هو إلزامي وما هو مشروط؟

- **أساسي:** العقود العامة، EventBus، الاشتراكات، Dispatcher، Schema، Filters، Middleware، Queue، السياسات، lifecycle، الاختبارات الأساسية، وCMake.
- **مشروط بالحاجة الفعلية:** serialization إذا كان هناك تخزين أو نقل عبر حدود العمليات؛ distributed transport إذا كان هناك اتصال شبكي فعلي؛ fuzzers إذا كانت أداة البناء تدعمها؛ أمثلة مستقلة إذا كانت المكتبة ستوزع على مستهلكين خارجيين.
- لا يُنشأ ملف منفصل إذا كان سيكرر وظيفة ملف آخر بلا حد مسؤولية واضح. يجوز دمج وحدات صغيرة، بشرط أن يبقى العقد العام مفهوماً وأن لا تتحول الملفات إلى وحدات ضخمة غير قابلة للاختبار.

## 3. شرح ملفات الواجهة العامة

كل ملف داخل `include/Levels/Level_1_Foundation/EventBus/` هو جزء من API يمكن لمستهلكي المكتبة تضمينه. يجب أن يحتوي على تصريحات وعقود مستقرة، لا تفاصيل تنفيذ العمال والأقفال والطوابير الداخلية إلا عند الضرورة التقنية.

| الملف | ما يجب أن يحتويه | علاقته ببقية المشروع |
|---|---|---|
| `Events.hpp` | نقطة تضمين جامعة للرؤوس العامة المسموح بها، دون تضمين تفاصيل داخلية أو اعتماد دائري. | نقطة الدخول السهلة لـWorld وRuntime والأنظمة الفرعية والإضافات. |
| `Export.hpp` | تعريفات تصدير/استيراد الرموز عند بناء DLL، مع توافق static build. | يضمن إمكانية استهلاك المكتبة من أهداف GPlatform أو أدوات خارجية. |
| `Version.hpp` | ثوابت إصدار API وABI وسياسة التوافق. | يستخدمه CMake واختبارات توافق الإضافات والتغليف. |
| `Event.hpp` | مفهوم الحدث typed، ومتطلبات النوع، والحقول المشتركة أو traits عند الحاجة. | أساس عقود أحداث World والموارد وRuntime. |
| `EventId.hpp` | نوع معرف الحدث/الرسالة، وسياسة توليده وعدم إعادة استخدامه إذا كان معرفاً دائماً. | التشخيص والتتبع وDLQ ومنع الالتباس بين الرسائل. |
| `EventContext.hpp` | سياق التسليم: correlation ID، trace context، وقت النشر، المصدر، metadata غير حساسة. | يربط الأحداث بالتشخيص والأنظمة التي أصدرتها. |
| `EventResult.hpp` | نتيجة نشر/تسليم صريحة: قبول، رفض، فشل تحقق، امتلاء طابور، إيقاف. | يمنع إخفاء فشل النشر عن World وResourceManager وRuntime. |
| `EventBus.hpp` | API الحافلة الموحدة: Publish/Subscribe/Dispatch/Shutdown/Snapshot وفق تصميم واضح. | الواجهة المركزية التي يستخدمها المشروع كله؛ لا توجد حافلة عامة ثانية. |
| `EventPublisher.hpp` | واجهة نشر محدودة الصلاحية، دون منح كل مستهلك إدارة الاشتراكات أو الإيقاف. | تمنح الأنظمة المنتجة للأحداث أقل صلاحية لازمة. |
| `EventSubscriber.hpp` | عقد المستمع أو callback wrapper ونتيجة التنفيذ. | يحدد كيف تستقبل الأنظمة الحدث وكيف تعالج الاستثناءات. |
| `EventSubscription.hpp` | RAII token لإلغاء الاشتراك، move-only، بعمر وسلوك إلغاء موثقين. | يحمي عمر الاشتراكات عند إيقاف الأنظمة أو تدميرها. |
| `EventSubscriptionOptions.hpp` | خيارات الأولوية، once، weak/scoped ownership، ترتيب المستمعين، وربما executor. | تستخدمها أنظمة المحرك لتحديد سلوك الاشتراك دون معرفة التنفيذ. |
| `EventDispatcher.hpp` | عقد اختيار المستمعين وتنفيذ callbacks وعزل أخطاء كل مستمع. | يفصل قرار التوجيه عن التنفيذ الفعلي. |
| `EventRouter.hpp` | توجيه حسب النوع أو channel/target أو قواعد صريحة. | يسمح بتوزيع الحدث إلى Scene أو Resource أو Runtime دون اقتران مباشر. |
| `EventFilter.hpp` | شروط قبول/رفض الحدث وتركيب المرشحات. | يقلل التسليم غير المطلوب مع بقاء قرار الملكية في الناشر/المستهلك. |
| `EventMiddleware.hpp` | واجهة middleware واحدة: سياق، next/continue أو نتيجة رفض، وسياسة استثناء. | امتداد منضبط للتحقق والإثراء والقياس قبل/حول التسليم. |
| `EventMiddlewarePipeline.hpp` | ترتيب المراحل، التسجيل والإزالة، snapshots، وسياسة الفشل. | يضمن سلوكاً متسقاً لكل مسارات النشر. |
| `EventSchema.hpp` | تعريف schema ID وإصدار الحدث والتحقق من payload والقيود. | يحمي عقود الأحداث عند تغير الأنظمة أو الإصدارات. |
| `EventSchemaRegistry.hpp` | تسجيل المخططات، كشف التعارض، اختيار validator وmigration. | نقطة مركزية لمنع اختلاف تعريف الحدث بين Runtime وPlugins. |
| `EventSerializer.hpp` | تحويل payload إلى تمثيل محدد الإصدار والعكس، مع حدود أحجام وأخطاء واضحة. | يستخدم فقط للأرشفة أو النقل؛ لا تفرض كلفة serialization على dispatch المحلي بلا داعٍ. |
| `EventQueue.hpp` | واجهة طابور async، enqueue/dequeue، إيقاف، انتظار، snapshot. | تفصل التسليم غير المتزامن عن نظام المجال. |
| `EventQueuePolicy.hpp` | capacity، overflow، backpressure، fairness، وسياسة الحجب أو الرفض. | يحمي المحرك من نمو الطابور غير المحدود. |
| `EventPriority.hpp` | enum وترتيب الأولويات وقواعد منع starvation. | يربط الأولوية بسلوك الجدولة الحقيقي، لا ببيانات وصفية فقط. |
| `EventDeliveryPolicy.hpp` | دلالة التسليم لكل مسار: sync/async، at-most-once أو at-least-once، وسياسة التكرار. | يمنع وعوداً غير واقعية مثل exactly-once دون آلية مثبتة. |
| `EventRetryPolicy.hpp` | الحد الأقصى للمحاولات، backoff، jitter، تصنيف الأخطاء القابلة لإعادة المحاولة. | يعالج فشل المستمعين دون حلقات إعادة محاولة غير منتهية. |
| `DeadLetterQueue.hpp` | عقد الرسائل المنقولة إلى DLQ، سبب الفشل، عدد المحاولات، وقت الفشل، وإعادة التشغيل الآمنة. | يتيح التشخيص والتعافي دون فقدان سجل سبب الفشل. |
| `EventError.hpp` | أنواع أخطاء موحدة وقيم error codes ورسائل تشخيص لا تحتوي payload حساساً. | يوحد معالجة الأخطاء في جميع المستهلكين. |
| `EventMetrics.hpp` | واجهة عدادات ومقاييس: accepted/rejected/dispatched/failed/latency/depth. | يسمح لأدوات Diagnostics بمراقبة النظام دون لمس internals. |
| `EventDiagnostics.hpp` | snapshots وتقارير حالة المستمعين والطوابير والفشل. | تكامل مع Logger وRuntimeDiagnostics وأدوات المحرر. |
| `EventTrace.hpp` | واجهة ربط trace/correlation context مع حدث وتسليماته. | يربط نشر الحدث بالعملية الأصلية في سجل المحرك. |
| `EventBusConfig.hpp` | إعدادات موحدة مع تحقق من الحدود والقيم غير الصالحة. | يقرأها EngineRuntime من Configuration ويمررها عند إنشاء الخدمة. |
| `EventBusSnapshot.hpp` | لقطة immutable لحالة الحافلة والطوابير والمستمعين. | تستهلكها لوحة التشخيص والاختبارات دون تعديل الحالة الداخلية. |
| `EventBusLifecycle.hpp` | حالات Created/Running/Stopping/Stopped/Failed وقواعد انتقال صحيحة. | يضمن ترتيب بدء وإيقاف الخدمة مع Runtime والعمال. |
| `RuntimeEventOrchestrator.hpp` | واجهة تنسيق أحداث بدء/جاهزية/إيقاف/تعطل الأنظمة، مع عدم امتلاك Bus ثانية. | يربط دورة حياة Runtime بالحافلة الموحدة. |

### واجهات النقل الموزع

هذه الملفات امتداد اختياري منفصل، ولا يجوز أن تجعل الاستخدام المحلي يعتمد على الشبكة:

| الملف | المحتوى المطلوب | العلاقة |
|---|---|---|
| `Distributed/DistributedEventNode.hpp` | API لعقدة ترسل أو تستقبل أحداثاً موزعة، وحالة الاتصال والإيقاف. | يربط المحرك أو أداة خارجية بمسار النقل الموزع. |
| `Distributed/DistributedEventTransport.hpp` | واجهة transport قابلة للاستبدال مع connect/send/receive/close ونتائج واضحة. | يفصل البروتوكول عن TCP أو IPC أو أي ناقل آخر. |
| `Distributed/DistributedEventProtocol.hpp` | framing، version، sequence، message type، bounds، acknowledgment، deduplication. | يحدد صيغة الرسالة المتبادلة ويمنع parsing غير المحدود. |
| `Distributed/DistributedEventSecurity.hpp` | المصادقة، التفويض، integrity، replay protection، إدارة المفاتيح/الشهادات من مصدر آمن. | يحمي الأحداث العابرة للحدود؛ CRC وحده ليس مصادقة. |
| `Distributed/DistributedEventConfig.hpp` | حدود الاتصال، timeouts، أحجام الرسائل، retry، peer policy. | يقرأ من إعدادات المحرك مع defaults آمنة. |

## 4. شرح ملفات التنفيذ داخل src/

ملفات `src/` تملك التنفيذ الفعلي للتصريحات العامة. يجب ألا تحتوي ملفات README مكان التنفيذ، ويجب ألا يكون وجود رأس API دليلاً على اكتمال وظيفته.

| الملف | التنفيذ الفعلي المطلوب |
|---|---|
| `EventBus.cpp` | إدارة حالة الحافلة، تسجيل الأنواع والمستمعين، Publish، snapshots، ربط الوحدات، وضمان عدم تنفيذ callback تحت قفل عام. |
| `EventDispatcher.cpp` | أخذ snapshot آمن للمستمعين، تنفيذ callbacks، التعامل مع reentrancy والاستثناءات وترتيب التسليم. |
| `EventRouter.cpp` | مطابقة route/target/channel، وحل المستمعين المؤهلين ومنع التوجيه غير المصرح به. |
| `EventSubscription.cpp` | تنفيذ token وRAII والإلغاء المتزامن وسلوك callbacks الجاري تنفيذها عند Reset. |
| `EventMiddlewarePipeline.cpp` | تسجيل المراحل وترتيبها وتشغيلها وقياس زمنها وتحديد نتيجة فشل مرحلة. |
| `EventSchemaRegistry.cpp` | تخزين المخططات، منع التعارض، التحقق من الإصدارات، وربط migrations المعلنة. |
| `EventSerializer.cpp` | encoding/decoding آمن ومحدد الإصدار مع حدود bytes والتحقق من المدخلات. |
| `EventQueue.cpp` | سعة محدودة، enqueue/dequeue، wakeups، backpressure، إيقاف workers أو executor بالتكامل مع JobSystem. |
| `EventRetryPolicy.cpp` | حساب أوقات إعادة المحاولة وتطبيق سقف المحاولات وتصنيف الأخطاء. |
| `DeadLetterQueue.cpp` | تخزين الرسائل الفاشلة، استرجاعها، إعادة تشغيلها، وسياسة الاحتفاظ/التخلص. لا تدّعِ durability إذا كان التخزين ذاكرة فقط. |
| `EventMetrics.cpp` | تحديث counters/histograms دون سباقات بيانات، وتوفير snapshots متسقة. |
| `EventDiagnostics.cpp` | جمع معلومات قابلة للقراءة عن bus/queue/subscribers مع حجب البيانات الحساسة. |
| `EventTrace.cpp` | ربط correlation وtrace IDs عبر النشر والانتظار والتسليم وإعادة المحاولة. |
| `EventBusLifecycle.cpp` | بدء الخدمة، منع نشر جديد عند الإيقاف، drain/cancel policy، وانتظار العمال قبل تحرير الاعتماديات. |
| `RuntimeEventOrchestrator.cpp` | ترجمة انتقالات Runtime إلى أحداث typed، مع ترتيب يعتمد على نجاح/فشل التهيئة. |

ملفات `src/Distributed/` تنفذ واجهات النقل والبروتوكول والأمن. يجب أن تتضمن اختبارات malformed frames، أحجاماً مفرطة، peer غير مصادق، replay، disconnect/reconnect، وفشل الكتابة/القراءة. لا يوضع تنفيذ الشبكة داخل `EventBus.cpp`.

## 5. علاقة الأحداث بأنظمة GPlatform الأخرى

### 5.1 World وScene

المسارات التي يجب ترحيلها أو تعديلها بعد تدقيق الشجرة:

- `include/GPlatform/Scene/World.hpp`
- `src/Scene/World.cpp`
- أي ملفات Scene أخرى تنشر أو تشترك في أحداث الكيانات والمكونات.

المسؤوليات:
1. تعريف أحداث المجال مثل EntityCreated/Destroyed/Updated وComponentLifecycle.
2. نشر الحدث بعد أن تصبح حالة World في النقطة المتفق عليها من الاتساق.
3. استخدام `EventPublisher` أو مرجع إلى واجهة Events، لا امتلاك تنفيذ داخلي للحافلة.
4. إرسال handles/IDs أو snapshots آمنة بدلاً من مؤشرات خام إلى كائنات قد تنتهي حياتها أثناء async dispatch.
5. تحديد ترتيب أحداث تدمير الكيان والمكونات التابعة له، واختباره.

يجب أن تُنقل تعريفات أحداث المجال إلى ملف واضح مملوك للمجال، مثلاً `include/GPlatform/Scene/Events/WorldEvents.hpp`، إذا كان فصلها يقلل اعتماد `World.hpp` على تفاصيل الحافلة. هذا الملف **جزء من Scene وليس من مكتبة Events**؛ المكتبة لا تملك تعريفات كل أحداث اللعبة.

### 5.2 Core وEngineRuntime

المسارات المعروفة ذات الصلة:
- `src/Core/EngineRuntime.cpp`
- واجهة EngineRuntime الفعلية بعد تحديد مسارها الحالي في الشجرة.
- `include/GPlatform/Core/JobSystem.hpp` و`src/Core/JobSystem.cpp` بوصفهما خدمة مهام مستقلة.

المسؤوليات:
- إنشاء EventBus مرة واحدة في مالك Runtime واضح.
- تمرير واجهات نشر/اشتراك إلى الأنظمة التي تحتاجها.
- ربط async queue مع JobSystem بطريقة لا تنشئ دورة اعتماد.
- ضبط إعدادات الطابور والعمال من Configuration بعد التحقق منها.
- بدء Events قبل الأنظمة التي ستنشر أثناء التهيئة، وإيقاف قبول الأحداث قبل إيقاف الموارد والعمال التي تعتمد عليها callbacks.
- عدم وضع نسخة من JobSystem داخل مكتبة Events إذا كان JobSystem خدمة عامة مستقلة. يجب حقن executor أو واجهة جدولة مستقرة بدلاً من include لمسار Core قديم.

### 5.3 ResourceManager

يجب أن ينشر أحداثاً مثل ResourceLoadStarted/Loaded/Failed/Reloaded/Released وفق عقود مجال الموارد. ويجب ألا:
- يملك EventBus منفصلاً؛
- ينشر مؤشرات إلى موارد تم تحريرها؛
- يعلن Loaded قبل اكتمال صلاحية المورد؛
- يخلط بين حدث فشل التحميل ونتيجة استدعاء التحميل المتزامن.

يُحدد ملف `ResourceEvents.hpp` داخل مجلد Resource/Project المناسب بعد فحص مكان ResourceManager الفعلي، لا داخل Events.

### 5.4 الأنظمة الفرعية الأخرى

- **Rendering:** أحداث فقد/استعادة الجهاز، اكتمال تحميل shader/resource، وتغير حالة viewport عند الحاجة.
- **Audio:** أحداث تحميل الصوت، انتهاء التشغيل، وتعطل الجهاز؛ لا ترسل callbacks إلى كائنات صوتية منتهية العمر.
- **Input:** أحداث إدخال المجال أو إشعارات تبدل التركيز؛ لا تستبدل مسار الإدخال منخفض الكمون بحافلة عامة إذا كان ذلك يضيف latency.
- **Physics:** أحداث التصادم/تغير الجسم عند الحاجة، مع تحديد thread الذي يملك callback.
- **Editor:** يستقبل أحداث التغيير لتحديث الواجهات، ولا يجعل UI callback يوقف thread المحرك.
- **Plugins:** تعتمد على API مستقرة وإصدارات ABI وسياسات صلاحيات؛ لا يسمح لها بحقن middleware غير موثوق بلا حدود.

كل نظام يملك ملفات أحداث المجال الخاصة به، بينما تظل آلية النقل والتوزيع ملك Events.

## 6. ملفات الاختبارات وما يجب إثباته

كل ملف اختبار يجب أن يحتوي حالات قابلة للتشغيل وassertions على نتائج فعلية. لا تكفي أسماء الاختبارات أو README تصف ما ينبغي اختباره.

### Support
- `EventTestFixtures.hpp`: إنشاء Bus معزولة وتهيئة/تنظيف deterministic.
- `TestEvents.hpp`: أنواع أحداث اختبار typed، بما فيها payloads كبيرة أو غير صالحة.
- `DeterministicExecutor.hpp`: تحكم في ترتيب المهام والتوقيت دون sleeps عشوائية قدر الإمكان.
- `FaultInjection.hpp`: حقن فشل تخصيص/تنفيذ/تسلسل/نقل ضمن حدود الاختبار.

### Unit
- `EventContractTests.cpp`: صحة النوع والهوية والنتائج والعقود الأساسية.
- `EventBusSubscriptionTests.cpp`: subscribe/unsubscribe/RAII/once/scoped.
- `EventBusDispatchTests.cpp`: ترتيب callbacks، reentrancy، الاستثناءات، عدم تنفيذ callback تحت قفل.
- `EventFilterTests.cpp`: تركيب المرشحات ونتائج القبول والرفض.
- `EventMiddlewareTests.cpp`: ترتيب middleware والإلغاء والفشل والاستثناء.
- `EventSchemaTests.cpp`: التحقق من الحقول والإصدارات وmigration ورفض schema مجهول.
- `EventSerializationTests.cpp`: round-trip، حدود الحجم، بيانات مقطوعة/مشوهة.
- `EventQueueTests.cpp`: السعة والقبول والرفض والحجب والإيقاظ والإيقاف.
- `EventPriorityTests.cpp`: أولوية التنفيذ ومنع starvation.
- `EventRetryTests.cpp`: سقف المحاولات وbackoff وتصنيف الأخطاء.
- `DeadLetterQueueTests.cpp`: إدخال واسترجاع وإعادة معالجة وفشل DLQ.
- `EventLifecycleTests.cpp`: start/stop/restart والحالات غير القانونية.

### Integration
- `EventBusIntegrationTests.cpp`: مسار publish إلى subscriber مع filters وmiddleware وqueue.
- `WorldEventIntegrationTests.cpp`: أحداث إنشاء/تعديل/حذف الكيانات والمكونات.
- `ResourceEventIntegrationTests.cpp`: دورة حياة المورد ونتائج الفشل.
- `RuntimeEventIntegrationTests.cpp`: ترتيب التهيئة والإيقاف والأحداث أثناء failure.
- `EventPackageConsumerSmoke.cpp`: مشروع مستهلك مستقل يربط المكتبة المثبتة ويستخدم public API فقط.

### Concurrency وStress
يجب اختبار النشر المتزامن من عدة threads، وإضافة/إزالة الاشتراكات أثناء النشر، وسباق unsubscribe مع callback قيد التنفيذ، وshutdown أثناء وجود أعمال معلقة، وحدود الطابور تحت ضغط المنتجين، والعدالة وعدم starvation. اختبارات soak طويلة يجب أن تراقب نمو الذاكرة والـqueue والـlatency.

### FailureRecovery وSecurity
يجب اختبار استثناء مستمع، تعطل executor، نفاد السعة، فشل إعادة المحاولة، فشل DLQ، الإيقاف أثناء callback، وفساد البيانات. ويجب اختبار رفض payload غير صالح، وحدود الأحجام، وserialization hostile inputs، وdistributed authentication/authorization/replay إذا كان النقل الموزع مفعلاً.

### Performance وFuzz
- benchmarks قابلة لإعادة الإنتاج للنشر المتزامن وغير المتزامن، ووقت الانتظار، والتخصيصات، وتأثير عدد المستمعين.
- fuzzer لعقود payload/serializer والبروتوكول الموزع عند دعم toolchain.
- لا تُسجل نتيجة أداء بلا جهاز وإعدادات وبيانات تشغيل وعدد تكرارات موثقة.

## 7. CMake والتغليف

### `Levels/Level_1_Foundation/EventBus/CMakeLists.txt`
يجب أن:
- ينشئ target مستقلاً اسمه المقترح `GPlatformEvents` مع alias `GPlatform::Events`.
- يحدد C++20 وinclude directories للـbuild/install.
- يربط Threads عند الحاجة فقط.
- يحدد dependencies صراحة، خصوصاً JobSystem أو executor، دون اعتماد دائري على Runtime.
- يضبط warning flags وposition-independent code وvisibility بما يلائم المشروع.
- يضم ملفات `src/` الحقيقية فقط.
- يوفر install/export rules للـheaders والـtarget والـCMake package config.
- لا يضيف مصادر Engine القديمة بالتوازي مع مصادر Events الجديدة.

### `Levels/Level_1_Foundation/EventBus/tests/CMakeLists.txt`
ينشئ أهداف الاختبارات حسب التصنيفات، ويستخدم `enable_testing()` أو يتركه للجذر وفق نمط المشروع. يجب أن تكون اختبارات stress/fuzz/benchmarks اختيارية عند كلفتها العالية، مع بقاء unit/integration قابلة للتشغيل في إعداد الاختبارات الأساسي.

### تكامل CMake الجذري
يجب تعديل `CMakeLists.txt` الجذري لإضافة `add_subdirectory(Levels/Level_1_Foundation/EventBus)` قبل الأهداف التي تربط المكتبة، ثم ربط `GPlatform::Events` بالأهداف المستهلكة فقط. لا تضع قائمة مصادر Events في عدة أهداف مختلفة.

### تكامل `Engine/CMakeLists.txt`
المستودع يحتوي حالياً target مستقلاً باسم `Engine` ويضيف مصادر `Engine/src/Events/*.cpp` إلى ذلك الهدف. عند التوحيد:
- تزال مصادر التنفيذ القديمة من target Engine بعد ترحيلها أو استبدالها.
- لا تُربط حافلة Events ثانية داخل Engine.
- إذا احتاج Engine إلى أحداث GPlatform، يربط `GPlatform::Events` ويستخدم public API واحدة.
- لا تحذف مجلدات Engine القديمة قبل إثبات عدم وجود includes أو مصادر أو اختبارات تعتمد عليها.

## 8. مصفوفة الترحيل من الوضع الحالي

هذه الخطوات ضرورية لأن الشجرة الحالية تحتوي نسخاً من رؤوس Core وEngine في الوجهة الجديدة، لكن النقل لم يكتمل.

| المصدر/الوضع الحالي المعروف | الإجراء المطلوب | شرط الإنهاء |
|---|---|---|
| `Levels/Level_1_Foundation/EventBus/include/Levels/Level_1_Foundation/EventBus/EventBus.hpp` | فك الاعتماد على `GPlatform/Core/JobSystem.hpp` المحذوف، وتحويله إلى public API مستقرة، ونقل التنفيذ من header إلى src عند الحاجة. | لا توجد includes لمسارات محذوفة، والـAPI تُبنى من مستهلك مستقل. |
| `EventFilter.hpp` و`EventMiddlewarePipeline.hpp` و`EventSchema.hpp` | توحيد namespace والعقود، وإضافة registry/implementation واختبارات. | كل مسارات النشر تمر بالعقود نفسها. |
| `RuntimeEventOrchestrator.hpp` | حسم ملكية lifecycle وربطه بـEventBus واحدة. | لا يوجد orchestrator أو event bus موازٍ. |
| `AdvancedEventBus.hpp` | استخراج الأولويات وretry وDLQ والقدرات المفيدة إلى التصميم الموحد. | لا توجد AdvancedEventBus عامة مستقلة. |
| `AsyncEventQueue.hpp` | دمج queue behavior مع queue policy وexecutor واحد. | لا توجد طوابير عامة متنافسة أو سياسات overflow مختلفة بلا مبرر. |
| `DistributedEventNode.hpp` | فصل node عن transport/protocol/security وإضافة اختبارات. | النقل الموزع اختياري ومؤمن ومثبت، أو يبقى معطلاً بوضوح. |
| تنفيذ الأحداث القديم في Engine | أُزيلت ملفات التنفيذ القديمة وارتباطاتها من `Engine/CMakeLists.txt`؛ التنفيذ الوحيد أصبح داخل Level 1 EventBus. | لا توجد مكتبة EventBus ثانية في Engine. |
| `include/GPlatform/Scene/World.hpp` | تحديث include ونوع الحافلة وحقن الاعتماد. | World يبني ويستخدم Events دون Core::EventBus قديم. |
| `src/Scene/World.cpp` | تحويل عمليات النشر إلى API الموحدة. | اختبارات World event integration تمر. |
| `src/Core/EngineRuntime.cpp` | إنشاء الخدمة وربطها وإيقافها بترتيب آمن. | اختبار lifecycle يثبت عدم تسرب workers أو callbacks. |
| ResourceManager ومستهلكو المحرك الآخرون | جرد كل includes وPublish/Subscribe ثم ترحيلها. | لا توجد مراجع قديمة أو حافلات محلية موازية. |
| اختبارات Core وEngine القديمة | إعادة تنظيمها تحت Events أو تحويلها لاختبارات تكامل للمستهلكين. | كل test target يبني ويختبر المكتبة الموحدة فقط. |

**تنبيه مهم:** سبق حذف المسارين `include/GPlatform/Core/` و`Engine/include/Engine/Events/` بناءً على طلب المستخدم. لذلك يجب ألا تعتمد الخطة على استعادة تلك المسارات أو على افتراض وجود الرؤوس القديمة. يجب فحص كل include في الشجرة الحالية وإصلاح المراجع المكسورة من مصدرها.

## 9. قواعد الاعتماد والملكية

الاتجاه المسموح للاعتماد:

```text
Domain Systems (Scene / Resources / Runtime / Audio / ...)
                         |
                         v
             GPlatform::Events public API
                         |
             +-----------+-----------+
             |           |           |
          Schema     Middleware    Filters
             |           |           |
             +------ Dispatcher / Router
                         |
                  Sync / Async Queue
                         |
              Subscribers / Executors
                         |
             Metrics / Trace / DLQ
                         |
             Optional Distributed Layer
```

قواعد إلزامية:
1. Events لا تعتمد على Scene أو ResourceManager أو Editor.
2. World لا يعرف Queue internals ولا تفاصيل distributed transport.
3. Events لا تنشئ JobSystem خاصاً بها؛ تستخدم executor/JobSystem محقوناً بعقد واضح.
4. لا يوجد أكثر من EventBus عامة واحدة داخل عملية GPlatform، إلا إذا وُثقت عزلة مستقلة مقصودة (مثل Bus خاصة باختبار معزول).
5. لا تنفذ callbacks تحت قفل داخلي عام.
6. لا تستخدم مؤشرات خام إلى payloads غير مضمونة العمر في async queue.
7. كل queue محدودة السعة ولها overflow/backpressure policy.
8. كل retry محدود، وكل DLQ موثقة، ولا يوجد وعد exactly-once دون آلية مثبتة.
9. كل subscription لها مالك عمر واضح، وكل shutdown له ترتيب محدد.
10. لا يتم تضمين headers داخلية في public umbrella header.

## 10. شروط قبول المكتبة كمنظومة موحدة فعلية

لا تعتبر المكتبة مكتملة بمجرد إنشاء جميع الأسماء أعلاه. يلزم تحقق جميع النقاط التالية:

- [ ] جميع public headers موجودة ومترابطة دون include مكسور أو اعتماد دائري.
- [ ] لكل تصريح API تنفيذ حقيقي أو سبب موثق لكونه header-only.
- [ ] يوجد target مستقل `GPlatform::Events` ويُربط من المستهلكين الفعليين.
- [ ] لا توجد حافلة ثانية أو مصادر Events قديمة مضافة إلى targets أخرى.
- [ ] تم ترحيل World وRuntime وResourceManager وكل المستهلكين المكتشفين.
- [ ] subscription lifetime وunsubscribe race وreentrancy مختبرة.
- [ ] queue capacity وoverflow وbackpressure وshutdown مختبرة.
- [ ] retry وDLQ واختبارات failure recovery حقيقية.
- [ ] schema validation وversion migration وserialization bounds مختبرة.
- [ ] اختبارات Unit وIntegration وConcurrency وStress وSecurity وPerformance موجودة وقابلة للتشغيل.
- [ ] يوجد consumer smoke test باستخدام target المثبت.
- [ ] التوثيق يصف ضمانات التسليم وحدود الأداء والأمن بدقة.
- [ ] تم البناء والاختبار فعلياً على toolchains والمنصات المستهدفة، مع تسجيل النتائج دون ادعاء نتائج غير منفذة.

## 11. ترتيب التنفيذ المقترح

1. **جرد الاعتماديات:** بحث شامل عن EventBus وAdvancedEventBus وAsyncEventQueue وDistributedEventNode وRuntimeEventOrchestrator وكل includes والنشر والاشتراك في المشروع.
2. **حسم API:** اختيار namespace موحد (المقترح `GPlatform::Events`) وتثبيت أنواع النتائج والعمر والتزامن والتسليم.
3. **تنفيذ الأساس المحلي:** EventBus وsubscriptions وdispatcher وfilters وmiddleware وschema.
4. **دمج التنفيذ غير المتزامن:** queue محدودة السعة، executor محقون، priority، backpressure، shutdown.
5. **الاعتمادية والتشخيص:** retry وDLQ وmetrics وtrace وdiagnostics.
6. **ترحيل المستهلكين:** World ثم Runtime وResourceManager وبقية الأنظمة، مع اختبارات تكامل.
7. **النقل الموزع:** فقط بعد تثبيت المحلي، وبروتوكول وأمن واختبارات مستقلة.
8. **CMake والتغليف:** target مستقل واختبار مستهلك خارجي وإزالة مصادر التنفيذ القديمة بعد إثبات عدم استخدامها.
9. **حذف البقايا:** حذف الملفات القديمة أو الاختبارات المكررة فقط بعد اكتمال الجرد والربط والبناء والاختبارات.

## 12. سياسة الصدق في تقارير الحالة

يجب وصف كل ملف أو قدرة بإحدى الحالات التالية:
- **موجود:** الملف موجود في الشجرة.
- **منفذ:** الوظيفة موجودة فعلياً في كود قابل للاستدعاء.
- **مربوط:** target والمستهلكون يستخدمون التنفيذ الجديد فعلياً.
- **مختبر:** توجد اختبارات نُفذت فعلاً مع نتائج مسجلة.
- **مقترح:** ملف أو وظيفة مستهدفة لم تُنشأ بعد.
- **غير مكتمل/معطل:** توجد أجزاء لكن لا تحقق العقد المطلوب.

وجود ملف header لا يعني أن الوظيفة منفذة؛ ووجود test source لا يعني أن الاختبار بُني أو شُغّل؛ ووجود CMake target لا يعني أن كل المستهلكين يستخدمونه.

---

**الخلاصة:** `Levels/Level_1_Foundation/EventBus/` يجب أن يكون مكتبة مستقلة ذات API عامة واحدة وتنفيذ ومجموعة اختبارات وتغليف واضح. أما أحداث World والموارد وRuntime فهي عقود مجال يملكها كل نظام في مكانه، وتستخدم جميعها آلية النقل الموحدة. هذه الخريطة هي مواصفة تنفيذ وترحيل، وليست إعلاناً بأن النظام اكتمل.


---

## ملحق — حالة التنفيذ الفعلية في 2026-12-15

هذه الحالة تخص التنفيذ الذي أضيف بعد كتابة الخريطة الأصلية. وهي لا تعني اكتمال كل عناصر الشجرة المستهدفة.

### ملفات أصبحت لها وظائف فعلية
- نواة الحافلة typed: `include/Levels/Level_1_Foundation/EventBus/EventBus.hpp`، مع نشر متزامن وغير متزامن، اشتراكات RAII، إلغاء ينتظر انتهاء callback الجاري، مستمع one-shot، ترتيب أولوية المستمعين، middleware، schema validation، ومقاييس.
- الطابور المحدود: `include/Levels/Level_1_Foundation/EventBus/EventQueue.hpp` و`src/EventQueue.cpp`، مع reject أو block وسياسة drain عند الإغلاق.
- عقود الاشتراك والنتيجة والسياق والهوية والأولوية والإعدادات والمقاييس والمرشحات والمخططات.
- سياسات retry الحسابية وDead Letter Queue داخل الذاكرة، مع توضيح أنها ليست durable ولا retry تلقائياً.
- إطار موزع محدود الحجم بصيغة little-endian، وعقود Transport وSecurityProvider قابلة للحقن؛ لا توجد خدمة TCP أو تشفير أو حماية replay جاهزة.
- CMake target مستقل باسم `GPlatform::Events`، وخيارات اختبارات وأمثلة وتغليف install/export.
- اختبارات تشغيلية أولية للنواة والطابور والتزامن وفشل المستمعين، وثلاثة أمثلة ودليل عقود وتزامن وأمن وتعافٍ وترحيل.

### ملفات أو قدرات لم تكتمل بعد
- لم تُنشأ بعد كل ملفات `.cpp` المذكورة في الشجرة الأصلية؛ الوحدات الصغيرة التي تنفذ بالكامل في الرؤوس تبقى header-only، أما وحدات diagnostics/trace/serializer/dispatcher/router المنفصلة فتحتاج قراراً نهائياً حول فصل التنفيذ قبل إضافة مصادر شكلية.
- لم تُنشأ بعد مجموعات الاختبارات الكاملة لكل World وResourceManager وRuntime، ولا اختبارات fuzz أو benchmarks قابلة لإعادة الإنتاج.
- لم يكتمل ترحيل كل مستهلكي Engine المستقل أو حذف مصادره القديمة من `Engine/CMakeLists.txt`.
- لم يكتمل دمج EventBus داخل دورة حياة EngineRuntime أو ResourceManager، ولا يوجد ضمان durable delivery أو exactly-once أو retry/DLQ تلقائي.
- يجب إجراء build وCTest فعليين على MSVC/Windows وعلى أي toolchain مستقل معتمد قبل إعلان النواة صالحة للإنتاج.

### قاعدة التقرير
لا تعتبر الملفات الموجودة في هذه القائمة مكتملة لمجرد وجودها. الحالة المنفذة تخص فقط الوظائف الموصوفة أعلاه؛ بقية العناصر تظل قيد التنفيذ حتى تُربط وتُختبر فعلياً.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
