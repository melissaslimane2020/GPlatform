# FBI — التقرير الجنائي لنظام EventBus

- **المستودع:** https://github.com/melissaslimane2020/GPlatform
- **الفرع محل الفحص:** `main`
- **المسار:** `Levels/Level_1_Foundation/EventBus/`
- **تاريخ الفحص:** 2026-12-20
- **المرجع المعماري:** `README.md` (70,060 بايت وفق بيانات GitHub وقت الفحص).
- **طبيعة التقرير:** مقارنة ثابتة بين العقد المعماري المعلن وبين ملفات التنفيذ والاختبارات وCMake الموجودة فعلياً.

## 1. خلاصة تنفيذية

النظام ليس هيكلاً فارغاً؛ يحتوي فعلياً على EventBus محلي، اشتراكات متزامنة وغير متزامنة، طابور محدود، سجل Journal، Outbox، مخططات، توجيه، صلاحيات، Dead Letter، نقاط Checkpoint، وبروتوكول موزع وناقل TCP من جهة العميل. كما يحتوي على مجموعة اختبارات وأمثلة وBenchmark.

لكن توجد فجوات مؤثرة تمنع اعتبار التنفيذ مكتملاً إنتاجياً وفق الرؤية الواسعة في README. أخطر ما ظهر في قراءة المصدر:

- مسار `PublishAsync` يمرر لقطة المشتركين إلى `Dispatch`، لكن `Dispatch` لا يستخدمها؛ وهذا يبطل عملياً عزل المشتركين المشبعين وحدود الحصص التي حُسبت قبل إدخال الحدث إلى الطابور.
- حالة التسلسل داخل `Distributed::Node` تحفظ في الذاكرة حسب النظير فقط، بينما الحالة الدائمة حسب النظير والموضوع؛ وقد يؤدي ذلك إلى رفض أحداث صحيحة على موضوع مختلف.
- إعادة محاولة callback تنفذ `sleep_for` داخل مسار التسليم نفسه، فتحتل عامل EventBus أثناء الانتظار وتؤخر أحداثاً لا علاقة لها بالمستهلك الفاشل.
- مهلة `ShutdownFor` لا تشمل وقت إيقاف عمال Outbox الموزعين، لأن `StopRetryWorkers` ينفذ join قبل بدء انتظار المهلة.
- سجلات Journal غير المحدودة تُقرأ كاملة إلى الذاكرة عند الفتح أو Replay، كما أن عدة مخازن دائمة لا تملك سياسة compaction أو retention.
- ناقل TCP لا يقدم مستمع Server، ولا توجد في المجلد آلية TLS/SecurityProvider إنتاجية جاهزة؛ الموجود هو واجهات تكامل فقط.

الأولويات أدناه تصف المخاطر والفجوات التي يجب معالجتها، ولا تعني أن كل ميزة مذكورة في README غائبة بالكامل.

## 2. عيوب صحة التنفيذ والتزامن

- **المشكلة: تجاهل لقطة المشتركين في التسليم غير المتزامن — P1.** **الملف:** `include/GPlatform/Events/EventBus.hpp` — `PublishAsync` يبني `slotSnapshot` ويحذف منه نطاقات المستهلكين المشبعة، ثم يمررها إلى `Dispatch`؛ لكن وسيط `selectedSlots` لا يُستخدم داخل `Dispatch`، الذي يعيد قراءة جميع المشتركين من `state_->slots`. النتيجة المحتملة: إعادة إدخال المستهلك المشبع، تجاوز حجز الحصة، وتسليم الحدث إلى اشتراك أُضيف بعد النشر. **التصحيح:** اجعل `Dispatch` يعتمد على اللقطة الممررة عند وجودها، مع تعريف ثابت لدلالة snapshot وقت النشر، واختبار overload وإضافة/إلغاء الاشتراك أثناء وجود الحدث في الطابور.

- **المشكلة: إعادة المحاولة تحجز عامل التسليم — P1.** **الملف:** `include/GPlatform/Events/EventBus.hpp` — حلقة retry داخل `Dispatch` تنفذ `std::this_thread::sleep_for` على خيط الناشر المتزامن أو عامل EventBus/عامل EventDeliveryExecutor. في الوضع غير المتزامن قد يحتجز مستهلك بطيء العامل طوال backoff ويؤخر أحداث مستهلكين مستقلين؛ والافتراضي `workerCount=1` يزيد الأثر. **التصحيح:** نقل مواعيد الإعادة إلى Retry Scheduler/Delayed Queue غير حاجز، وإعادة إدراج المهمة عند موعدها، مع فصل ميزانية retry عن عدد عمال تنفيذ callbacks.

- **المشكلة: Checkpoint مشترك بين تدفقات غير متجانسة — P1.** **الملفان:** `include/GPlatform/Events/EventBus.hpp` و`src/EventCheckpointStore.cpp` — `SubscribeCheckpointed` يستعمل `consumerId` وحده مفتاحاً لـ `Get/Commit`. لا يدخل نوع الحدث أو tenant/workspace/project/partition في المفتاح. إذا استعمل المستهلك نفسه مع أكثر من نوع حدث أو نطاق، فقد يجعل sequence مرتفع في تدفق أحدها أحداث التدفق الآخر تُتخطى باعتبارها قديمة. **التصحيح:** إنشاء CheckpointKey موحد ومتحقق يضم consumer + event type + نطاق العزل + partition/stream، وتحديد هل التسلسل عالمي أم محلي لكل تدفق.

- **المشكلة: عمر مخزن Checkpoint غير محمي — P1.** **الملف:** `include/GPlatform/Events/EventBus.hpp` — callback الخاص بـ `SubscribeCheckpointed` يلتقط `EventCheckpointStore&` بالمرجع. إذا انتهى عمر المخزن قبل إلغاء الاشتراك وتصريف callbacks يصبح المرجع معلقاً. **التصحيح:** استخدام ملكية مشتركة أو handle بعمر مضمون، أو إضافة عقد عمر صريح قابل للتحقق مع إلغاء وتصريف إلزاميين قبل تدمير المخزن.

- **المشكلة: مهلة الإغلاق لا تحد زمن الإغلاق — P1.** **الملفان:** `include/GPlatform/Events/EventBus.hpp` و`src/DistributedOutboxRetryWorker.cpp` — `ShutdownFor(timeout)` يستدعي `StopRetryWorkers`، وهذه تستدعي `worker->Stop()` التي تنفذ join قبل الوصول إلى `wait_for(timeout)`. إذا بقي Sender محجوباً أو لم يحترم مهلة النقل، يمكن أن يتجاوز الإغلاق المهلة المحددة. **التصحيح:** جعل إيقاف العمال قابلاً للانتظار بمهلة واحدة شاملة، وفرض cancellation/deadline على Sender والنقل، وإرجاع حالة واضحة إذا تعذر التصريف دون detach غير مضبوط.

- **المشكلة: سباق إغلاق Socket مع القراءة والكتابة — P1.** **الملفان:** `include/GPlatform/Events/Distributed/TcpTransport.hpp` و`src/Distributed/TcpTransport.cpp` — `Close` يحمي نفسه بـ `connectMutex_` فقط، بينما `Send` و`Receive` يستخدمان `sendMutex_` و`receiveMutex_` منفصلين. يمكن إغلاق المقبس أثناء عملية I/O جارية، ما يسبب فشلاً غير حتمي أو تداخلاً مع إعادة استعمال واصف المقبس. **التصحيح:** تعريف بروتوكول إغلاق متزامن واضح (حالة closing + إيقاظ I/O + انتظار العمليات النشطة)، واختبار Close المتزامن مع Send/Receive وإعادة الاتصال.

- **المشكلة: تسلسل الذاكرة يخلط الموضوعات — P1.** **الملف:** `include/GPlatform/Events/Distributed/DistributedEventNode.hpp` — `sent_` و`received_` من نوع map مفتاحه peer فقط، ثم تؤخذ قيمة هذا المفتاح كحد أعلى إلى جانب `PeerStateStore` الذي يخزن التسلسل حسب (peer, topic). لذلك تسلسل مرتفع في Topic A قد يرفض تسلسلاً صحيحاً أصغر في Topic B للنظير نفسه. **التصحيح:** جعل الحالة المؤقتة keyed by (peer, topic) مثل الحالة الدائمة، وتوحيد قواعد التسلسل في الذاكرة والتخزين، وإضافة اختبار موضوعين بتسلسلات مستقلة.

- **المشكلة: حدود TCP لا تضمن مهلة كلية — P2.** **الملف:** `src/Distributed/TcpTransport.cpp` — نتائج `setsockopt(SO_RCVTIMEO/SO_SNDTIMEO)` لا تُفحص، و`getaddrinfo` متزامن خارج مهلة الاتصال، كما أن المهلة تطبق على عمليات I/O متكررة لا على deadline شامل للعملية. قد لا تطبق المهلة أو تتجاوز العملية الزمن المتوقع. **التصحيح:** فحص كل إعداد Socket وإرجاع خطأ عند فشله، واستخدام DNS/Connect deadline موحد وعمليات I/O غير حاجزة أو deadline مطلق.

- **المشكلة: إغلاق Outbox worker يعتمد على مراجع خارجية — P1.** **الملفان:** `include/GPlatform/Events/EventBus.hpp` و`include/GPlatform/Events/DistributedOutboxRetryWorker.hpp` — العامل يحتفظ بـ `EventOutbox&` وSender callbacks قد تحتفظ بمراجع Node أو SecurityProvider خارجية. README يحذر من ضرورة بقاء هذه الكائنات حية، لكن API لا يفرض ذلك. **التصحيح:** اعتماد shared ownership أو worker handle يربط عمر الاعتمادات، والتحقق من إيقاف العامل قبل تحرير أي مورد تابع له.

## 3. الاستمرارية والتخزين والاستعادة

- **المشكلة: Replay يحمّل ملف Journal كاملاً إلى الذاكرة — P1.** **الملف:** `src/EventJournal.cpp` — `Scan` ينشئ vector من كامل محتوى الملف باستخدام iterators قبل تحليل السجلات. مع Journal كبير قد يتضاعف استهلاك الذاكرة أثناء فك السجلات، ولا يوجد حد لحجم الملف الكامل. **التصحيح:** Streaming parser يقرأ Header ثم payload bounded record-by-record، مع حد أقصى لحجم السجل والملف، وقياس peak memory واختبار ملفات ضخمة/تالفة.

- **المشكلة: مخازن دائمة بلا Compaction أو Retention — P1.** **الملفات:** `src/EventCheckpointStore.cpp`، `src/Distributed/PeerStateStore.cpp`، `src/EventDeadLetterStore.cpp`، و`include/GPlatform/Events/EventSchemaRegistry.hpp` — هذه المخازن تستخدم Journal متزايداً ولا يظهر لها مسار compaction/retention مماثل لمسار Outbox. مع الزمن تتضخم الملفات وعمليات الاستعادة والذاكرة. **التصحيح:** إضافة سياسات retention حسب نوع البيانات، وعمليات compaction ذرية، ونسخ احتياطي/استعادة، ومقاييس مساحة القرص وعمر أقدم سجل.

- **المشكلة: سجل PeerState يحتفظ بهويات الأحداث بلا حد زمني — P1.** **الملفان:** `src/Distributed/PeerStateStore.cpp` و`include/GPlatform/Events/Distributed/PeerStateStore.hpp` — `processed_` يحتفظ بمعرفات الأحداث المعالجة لكل scope، و`ForgetPeer` يحذف النظير كاملاً فقط. `maxPeerStates` يحد عدد النظائر في Node ولا يحد عدد الأحداث أو partitions أو consumers لكل نظير. **التصحيح:** سياسة احتفاظ آمنة لدفتر إزالة التكرار، حدود per-peer/per-partition/bytes، compaction، وآلية checkpoint/high-watermark لا تسمح بإعادة تنفيذ حدث قديم بعد حذف هويته.

- **المشكلة: Outbox يعيد كتابة السجل كاملاً عند كل ACK — P1.** **الملفان:** `src/EventOutbox.cpp` و`src/EventJournal.cpp` — `Acknowledge` يستدعي `CompactLocked` مباشرة، و`CompactLocked` يعيد بناء snapshot لكل pending وseen ثم ينفذ Rewrite. هذا يسبب write amplification وزمن ACK يتزايد مع عدد الأحداث التاريخية. **التصحيح:** compaction على دفعات أو عند عتبة حجم/نسبة tombstones، مع segments وعمليات snapshot incremental، وBenchmark لأحمال durable مرتفعة.

- **المشكلة: Tombstones غير محدودة — P1.** **الملف:** `src/EventOutbox.cpp` — `seen_` يحتفظ بمعرفات الأحداث، وعمليات compaction تبقي tombstone لكل حدث تمت معالجته أو انتهت صلاحيته. هذا يمنع إعادة استخدام EventId لكنه يجعل الذاكرة وملف Journal ينموان مع عمر المنتج. **التصحيح:** تحديد نطاق idempotency ومدة الاحتفاظ به صراحةً، مع عدم إسقاط حماية التكرار قبل انقضاء نافذة إعادة الإرسال المضمونة، واختبار إعادة التشغيل بعد compaction.

- **المشكلة: Dead Letter Store غير محكوم تشغيلياً — P1.** **الملفات:** `include/GPlatform/Events/EventDeadLetterStore.hpp` و`src/EventDeadLetterStore.cpp` — الواجهة المتاحة هي Put/Erase/Retry/Snapshot/Size فقط؛ لا توجد pagination أو filters أو حدود سعة أو retention/compaction أو سجل محاولات redrive مفصل. كما أن السجل يخزن payload وقد يصل إلى 64 MiB لكل رسالة. **التصحيح:** واجهة إدارة DLQ محدودة ومفهرسة، paging/filtering، quotas، retention، audit لكل إعادة تشغيل/حذف، وسجل redrive منفصل لا يمحو أصل الفشل قبل نجاح الإجراء.

- **المشكلة: بيانات Dead Letter لا تكفي للتحقيق — P2.** **الملفات:** `include/GPlatform/Events/DeadLetterQueue.hpp` و`src/EventDeadLetterStore.cpp` — DeadLetter يحمل id/type/reason/attempts/time/payload فقط، ويفتقد source وschema version وtenant/workspace/project وpartition وtrace/correlation وسبب التصنيف وسياسة إعادة المحاولة الأصلية. **التصحيح:** حفظ metadata اللازمة للتشخيص وإعادة التوجيه مع تطبيق redaction بحسب DataClassification.

- **المشكلة: تاريخ الأحداث يفقد عند إعادة التشغيل — P1.** **الملف:** `include/GPlatform/Events/EventHistory.hpp` — EventHistory مخزن in-memory بسعة افتراضية 4096، ويحذف أقدم سجل عند الامتلاء؛ لا توجد استمرارية أو أرشفة أو cursor تاريخي. **التصحيح:** فصل History التشخيصي المؤقت عن Audit الدائم، وتوفير backend دائم اختياري مع retention وفهرسة وصلاحيات وredaction.

- **المشكلة: فهرسة تاريخ الأحداث مكلفة — P2.** **الملف:** `include/GPlatform/Events/EventHistory.hpp` — عند بلوغ السعة ينفذ `records_.erase(records_.begin())`، والبحث Query يمر خطياً على السجلات. **التصحيح:** استخدام ring buffer/deque أو بنية دائرية ثابتة، وإضافة فهارس للحقول الأكثر استخداماً إذا أثبت القياس الحاجة.

- **المشكلة: تعدد العمليات على Journal غير محمي — P1.** **الملف:** `src/EventJournal.cpp` — الحماية الظاهرة هي mutex داخل كائن EventJournal؛ لا يظهر قفل نظام تشغيل يمنع عمليتين من فتح المسار نفسه والكتابة بتسلسلات محلية متضاربة أو تنفيذ Rewrite أثناء كتابة أخرى. **التصحيح:** فرض single-writer lock بين العمليات أو تصميم writer service، ورفض فتح المسار إذا كان مملوكاً لعملية أخرى، واختبار التنافس متعدد العمليات.

- **المشكلة: استعادة Outbox بعد Restart تعتمد على المستدعي — P2.** **الملف:** `include/GPlatform/Events/EventBus.hpp` — توجد `ReplayDurable` وواجهات إعادة المحاولة، لكن لا يظهر من EventBus منسق Startup Recovery يربط تلقائياً كل Outbox بالمخططات والـ serializers والمستهلكين ثم يعيد تشغيل pending events. README يطلب استدعاء ReplayDurable بعد الاستعادة. **التصحيح:** توفير Recovery Coordinator صريح يملك ترتيب التهيئة، ويعرض تقريراً عن الأحداث غير القابلة للفك أو المخطط غير المتوافق، دون تشغيل إعادة تشغيل غير مصرح بها.

## 4. الأمن والتوجيه والحوكمة

- **المشكلة: لا يوجد SecurityProvider إنتاجي جاهز — P1.** **الملف:** `include/GPlatform/Events/Distributed/DistributedEventSecurity.hpp` — الموجود واجهة مجردة؛ `ProtectFrame` و`VerifyFrame` الافتراضيان يفشلان مغلقاً، ولا يظهر تطبيق TLS/mTLS أو إدارة شهادات ومفاتيح داخل EventBus. README يقر بأن TCP ليس TLS. **التصحيح:** إضافة تكامل إنتاجي موثق مع TLS 1.3/mTLS أو Provider تشفيري معتمد، والتحقق من هوية النظير والوجهة، ودوران الشهادات والمفاتيح والإبطال، واختبارات tampering/replay/certificate expiry. لا تعتبر TCP keepalive حماية تشفيرية.

- **المشكلة: ناقل TCP عميل فقط — P1.** **الملفان:** `include/GPlatform/Events/Distributed/TcpTransport.hpp` و`src/Distributed/TcpTransport.cpp` — TcpTransport يتصل بـ host/port ويرسل/يستقبل على اتصال صادر؛ لا توجد واجهة Listen/Accept أو إدارة جلسات inbound في هذا النظام. **التصحيح:** إضافة ServerTransport/Listener مع قبول اتصالات متعددة، ومصادقة كل جلسة، وحدود اتصالات ومهل وإغلاق graceful، أو توثيق أن الاستقبال يتطلب خدمة خارجية منفصلة.

- **المشكلة: سجل التدقيق لا يغطي دورة الإدارة كاملة — P2.** **الملفات:** `include/GPlatform/Events/EventBus.hpp` و`include/GPlatform/Events/EventSecurity.hpp` — نقاط Audit الظاهرة تغطي Publish/Deliver/Subscribe/Delete، ولا يظهر تسجيل مكافئ لعمليات Replay وDLQ redrive وForgetPeer وتغيير قواعد Router وإدارة middleware وعمليات lifecycle مثل Pause/Resume/Reset. **التصحيح:** تعريف أحداث تدقيق لكل عملية إدارية وحساسة، مع actor/resource/result/reason/time/correlation، وتخزين append-only محمي وسياسة صلاحيات واحتفاظ.

- **المشكلة: قواعد التوجيه غير مرتبطة بمخزن سياسة دائم — P2.** **الملف:** `include/GPlatform/Events/EventRouter.hpp` — القواعد والإصدار النشط محفوظة في الذاكرة داخل Router؛ لا يظهر persistence أو تحميل policy version موثوق عند إعادة التشغيل. **التصحيح:** توفير Policy Store أو bootstrap contract يتحقق من نسخة السياسة قبل قبول الأحداث الحساسة/الموزعة، مع سجل تغييرات وتراجع محكوم دون إعادة تفعيل قاعدة قديمة تلقائياً.

- **المشكلة: Middleware بلا عقد إصدار ومراحل — P2.** **الملفات:** `include/GPlatform/Events/EventMiddleware.hpp`، `include/GPlatform/Events/EventMiddlewarePipeline.hpp`، `src/EventMiddlewarePipeline.cpp` — الوسيط مجرد function callback ويضاف إلى قائمة مرتبة؛ لا توجد هوية/نسخة/مرحلة (قبل التخزين أو بعده أو قبل التسليم)، ولا سياسة timeout أو capability أو فحص ترتيب. **التصحيح:** تعريف MiddlewareDescriptor بهوية وإصدار ومرحلة وصلاحيات، والتحقق من ترتيب المراحل، واختبارات تمنع تغيير دلالة الحدث أو تجاوز حدود الثقة.

- **المشكلة: غياب Rate Limiting أصلي على المنتج والنطاق — P2.** **الملفات:** `include/GPlatform/Events/EventBusConfig.hpp` و`include/GPlatform/Events/EventSubscriptionOptions.hpp` — توجد حدود طابور وحصص مستهلك، لكن لا يظهر حد معدل publish per producer/tenant/topic أو token-bucket موحد. **التصحيح:** إضافة rate limits قابلة للتهيئة مع نتيجة رفض واضحة ومقاييس، مع إبقاء إمكانية تنفيذ سياسة خاصة عبر Middleware.

## 5. الرصد والأداء وجودة الاختبارات

- **المشكلة: المقاييس لا تحقق مستوى الرصد المعلن — P2.** **الملف:** `include/GPlatform/Events/EventMetrics.hpp` — المتاح عدادات إجمالية فقط (published/delivered/failed/rejected/queued/cancelled/slowCallbacks/admissionRejected). لا توجد latency histograms أو زمن انتظار الطابور أو عمر أقدم حدث أو معدلات حسب consumer/type/tenant أو صحة التخزين والنقل. **التصحيح:** إضافة gauges وhistograms وأبعاد محدودة cardinality، وواجهات exporter، وقياس enqueue-to-dispatch وcallback وretry وACK وstorage flush.

- **المشكلة: لا توجد واجهة Health/Readiness تشغيلية مكتملة — P2.** **الملفات:** `include/GPlatform/Events/EventBus.hpp` و`include/GPlatform/Events/EventMetrics.hpp` و`src/DistributedOutboxRetryWorker.cpp` — Snapshot يقدم حالة أساسية وعدد العمال والطابور، لكنه لا يجمع صحة Journal/Outbox compaction أو DLQ أو schema persistence أو آخر نجاح اتصال/ACK أو retry backlog في تقرير صحة موحد. **التصحيح:** HealthReport تفصيلي يميز Healthy/Degraded/Unhealthy ويعرض السبب والحدود دون تسريب بيانات حساسة.

- **المشكلة: Benchmark لا يمثل أحمال المنتج — P2.** **الملف:** `benchmarks/EventBusBenchmarks.cpp` — الاختبار يقيس Publish متزامناً لحدث صغير ومستمع واحد فقط؛ لا يقيس PublishAsync أو تعدد المستهلكين أو contention أو backpressure أو durable Outbox/Journal أو TCP أو retry أو زمن p99 طويل الأمد. **التصحيح:** إضافة مجموعات benchmark مستقلة لكل مسار مع أحجام payload وأعداد producers/consumers وأحمال ثابتة وbursty، وإظهار p50/p95/p99 وthroughput وCPU/RSS/I/O.

- **المشكلة: تغطية TCP لا تعمل على Windows — P1.** **الملف:** `tests/CMakeLists.txt` — `DistributedTcpTransportTests` مضاف داخل `if(NOT WIN32)` فقط، مع أن `TcpTransport.cpp` يحتوي فرع Winsock إنتاجياً. **التصحيح:** إضافة اختبار Windows Winsock فعلي أو suite مشتركة متعددة المنصات تغطي connect/send/receive/timeout/close/reconnect، وعدم اعتبار اختبار POSIX دليلاً على صحة فرع Windows.

- **المشكلة: اختبار العمليات المتعددة محصور في UNIX — P2.** **الملف:** `tests/CMakeLists.txt` — `DistributedProcessIntegrationTests` لا يبنى إلا داخل `if(UNIX)`. **التصحيح:** توفير بديل Windows باستخدام named pipes أو loopback TCP/Windows process APIs، لأن Windows هو منصة التطبيق الأساسية في المستودع.

- **المشكلة: غياب اختبارات سباقات محددة للعيوب المكتشفة — P1.** **الملفات:** `tests/EventCoreTests.cpp`، `tests/EventConcurrencyTests.cpp`، `tests/EventSubscriptionLifecycleTests.cpp`، `tests/DistributedEventTests.cpp`، `tests/DistributedTcpTransportTests.cpp` — وجود اختبارات لهذه المجالات لا يثبت تغطية تجاهل `selectedSlots` أو استقلال sequence بين topics أو checkpoint namespace أو ShutdownFor timeout أو Close أثناء I/O. **التصحيح:** إضافة regression tests مخصصة لكل حالة مذكورة، مع stress repetitions وtimeouts حتمية وfault injection.

- **المشكلة: غياب اختبارات Fuzz/Property للمدخلات الثنائية — P2.** **الملفات:** `tests/EventJournalTests.cpp`، `tests/EventOutboxTests.cpp`، `tests/DistributedEventTests.cpp`، `tests/DistributedTcpTransportTests.cpp` — توجد اختبارات parsing وcorruption، لكن لا يظهر target fuzzing أو property-based suite لمولدات Journal/Envelope/ACK/Outbox العشوائية. **التصحيح:** إضافة fuzz harnesses للـ decoders والـ journal scanner واختبارات invariants للأحجام والحدود والـ truncation والـ CRC والنسخ القديمة.

- **المشكلة: صعوبة صيانة الواجهة المركزية — P2.** **الملف:** `include/GPlatform/Events/EventBus.hpp` — حجمه نحو 75,944 بايت ويجمع API الاشتراك والنشر والتخزين وإعادة التشغيل والتوزيع والأمان والإغلاق والقياسات في class/template واحد، مع أسطر شديدة الكثافة. هذا يرفع كلفة المراجعة ويزيد مخاطر regression وتضارب المسؤوليات. **التصحيح:** إبقاء EventBus facade صغيراً وتقسيم التنفيذ إلى وحدات داخلية واضحة: SubscriptionRegistry، DispatchEngine، DurableDelivery، DistributedGateway، LifecycleCoordinator، مع الحفاظ على API العام واختبارات توافق.

- **المشكلة: CMake لا يقدم خيارات اختبار/تحليل مستقلة خاصة بـ EventBus — P2.** **الملف:** `CMakeLists.txt` داخل EventBus — الاختبارات تتبع `GPLATFORM_EVENTS_BUILD_TESTS` المشتق افتراضياً من `GPLATFORM_BUILD_TESTS`، ولا تظهر خيارات محلية مستقلة لتشغيل stress/fuzz/sanitizer/benchmark في مصفوفة بناء واضحة. **التصحيح:** تنظيم خيارات منفصلة واختبار أن تعطيل الاختبارات لا يغير target الإنتاجي، وأن خيارات الاختبار لا تسحب اعتماديات غير لازمة.

## 6. خطة المعالجة المقترحة

1. **P1 — صحة التسليم أولاً:** إصلاح `selectedSlots`، عزل retries عن worker threads، تصحيح checkpoint keys، تصحيح sequence maps حسب topic، وإصلاح مهلة Shutdown/سباق TCP Close.
2. **P1 — سلامة الاستمرارية:** Streaming Journal، قفل writer بين العمليات، compaction/retention للمخازن، وتقليل write amplification واحتواء tombstones.
3. **P1 — جاهزية النقل الموزع:** Server transport، TLS/mTLS Provider، واختبارات Windows فعلية.
4. **P1/P2 — التشغيل والحوكمة:** DLQ قابلة للإدارة، History/Audit دائم حسب السياسة، HealthReport ومقاييس زمنية، وسياسات Router/Middleware قابلة للتدقيق.
5. **P2 — الأداء والصيانة:** تفكيك EventBus داخلياً، توسيع Benchmark، وإضافة fuzz/stress/regression tests.

## 7. حدود الفحص

- تمت قراءة README ومقارنة ادعاءاته مع شجرة EventBus وملفات CMake والواجهات والتنفيذ والاختبارات ذات الصلة في الفرع `main`.
- هذا تقرير مراجعة مصدر ثابتة (Static Forensic Review). لم يتم تشغيل build أو الاختبارات أو Benchmark في هذه المراجعة؛ لذلك لا أدعي نجاح تشغيلها أو فشلها.
- النقاط التي تصف سلوكاً مباشراً في المصدر مثل تجاهل `selectedSlots` ومفاتيح sequence والـ `sleep_for` وترتيب Shutdown مدعومة بقراءة التنفيذ. أما الأداء تحت حمل إنتاجي وحجم النمو الفعلي فيحتاج قياساً واختبارات ضغط قبل تثبيت أرقام كمية.
- لا يتضمن هذا التقرير تغييراً في كود EventBus نفسه؛ الغرض منه تسجيل العيوب والتعديلات المطلوبة في الملف الجنائي المطلوب.

**معيار الإغلاق:** لا تُغلق أي نقطة إلا بعد تعديل الملف المحدد، وإضافة اختبار Regression يثبت الإصلاح، وتشغيل الاختبارات ذات الصلة محلياً، ثم مراجعة التوافق مع README وعقود EventBus.
