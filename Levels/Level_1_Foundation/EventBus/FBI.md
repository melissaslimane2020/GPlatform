# FBI — التقرير الجنائي لنظام EventBus
**المستودع:** `melissaslimane2020/GPlatform`  
**الفرع المفحوص:** `main`  
**Commit المفحوص قبل مزامنة التقرير:** `dd73a0dbab5c1363690dc59df5451d49b0f44206`  
**مرجع المتطلبات:** [README.md الرسمي](./README.md)  
**نطاق التقرير:** مقارنة متطلبات README مع الشيفرة الفعلية التي أمكن فحصها داخل مجلد EventBus.  
**طبيعة التقرير:** تدقيق فجوات ومخاطر تنفيذية، وليس ادعاءً بأن كل بند يمثل عطلاً وقع فعلاً في بيئة تشغيل.

> صيغة كل ملاحظة: **الملف — اسم المشكلة — ما يجب إضافته/تصحيحه — المشكلة التي تواجه المستخدم.**  
> الأولوية: **P0** مانع موثوقية/أمان، **P1** نقص أساسي للإنتاج، **P2** تحسين مهم، **P3** نضج وتجربة تشغيل.

---

## 1. الاعتمادية والتسليم الموزع

- **P0 — `include/GPlatform/Events/EventOutbox.hpp` و`src/EventOutbox.cpp` — اسم المشكلة: غياب حالة إعادة المحاولة الدائمة (Durable Retry State).**  
  الموجود: Outbox يحفظ الحدث ووجهته ويزيله عند ACK. بنية `OutboxEvent` لا تحفظ عدد المحاولات، موعد المحاولة التالية، مهلة انتظار ACK، آخر خطأ، أو وقت آخر إرسال.  
  المطلوب: إضافة سجل append-only لتحديث حالة التسليم مع ترحيل متوافق لصيغ السجل القديمة، وعمليات ذرية منطقياً لتسجيل المحاولة والموعد والخطأ. يجب ألا تدخل بيانات المحاولة في مقارنة هوية الحدث/idempotency.  
  **المشكلة التي تواجهك:** إذا انقطع الاتصال أو ضاع ACK، لا توجد سياسة retry موزعة ذات حالة محفوظة يمكن استئنافها بدقة بعد إعادة تشغيل المرسل.

- **P0 — `include/GPlatform/Events/EventBus.hpp` — اسم المشكلة: إعادة تشغيل Outbox يدوية وليست دورة تسليم مستمرة.**  
  الموجود: `ReplayDistributedOutbox` يعيد إرسال العناصر المعلقة عند استدعائه؛ لا يظهر عامل دائم يراقب ACK timeout ويعيد جدولة الأحداث تلقائياً.  
  المطلوب: عامل Retry مستقل قابل للإيقاف والتصريف، يلتقط العناصر المستحقة، يمنع جدولة الحدث مرتين، يطبق backoff/jitter وحدود المحاولات، ويستيقظ عند ACK أو تغيير الحالة.  
  **المشكلة التي تواجهك:** قد يبقى الحدث محفوظاً في Outbox إلى أجل غير معلوم ما لم يستدعِ التطبيق replay بنفسه.

- **P0 — `include/GPlatform/Events/Distributed/DistributedEventTransport.hpp` — اسم المشكلة: لا يوجد ناقل إنتاجي ملموس ضمن واجهة النقل المفحوصة.**  
  الموجود: واجهة مجردة بثلاث عمليات `Send/Receive/Close` فقط.  
  المطلوب: توفير Adapter نقل فعلي مدعوم ومختبر (مثل TCP/TLS أو ناقل معتمد)، مع framing streaming، مهلات اتصال وقراءة وكتابة، reconnect، heartbeat، كشف انقطاع الاتصال، إغلاق آمن، وحدود buffers. لا يكفي Mock أو FailingTransport.  
  **المشكلة التي تواجهك:** لا يمكن تشغيل الاتصال الموزع فعلياً اعتماداً على هذه الواجهة وحدها؛ يجب أن يكتب التطبيق ناقله الخاص.

- **P1 — `include/GPlatform/Events/Distributed/DistributedEventNode.hpp` — اسم المشكلة: حالة التسلسل وإعادة التشغيل داخل Node غير دائمة.**  
  الموجود: خرائط `sent_` و`received_` داخل الذاكرة، مع حد أقصى لعدد حالات النظير.  
  المطلوب: ربط حواجز replay/sequence بحالة دائمة أو بمخزن النظير، وتحديد سلوك استعادة الجلسة بعد إعادة تشغيل العملية وتغيير الاتصال، مع تنظيف/انتهاء صلاحية حالات الأقران.  
  **المشكلة التي تواجهك:** قد تختلف قرارات قبول/رفض الإطارات بعد إعادة تشغيل Node، ولا توجد دورة حياة دائمة موحدة لحالة جلسة النقل.

- **P1 — `include/GPlatform/Events/EventBus.hpp` و`include/GPlatform/Events/EventCheckpointStore.hpp` و`include/GPlatform/Events/Distributed/PeerStateStore.hpp` — اسم المشكلة: فجوة ذرية بين callback وcheckpoint وحالة النظير.**  
  الموجود: تنفيذ callback ثم تثبيت checkpoint وحالة النظير ثم إرسال ACK؛ هذه عمليات منفصلة وليست معاملة واحدة.  
  المطلوب: توثيق ضمان at-least-once كما هو، وتوفير عقد idempotent consumer أو Transactional Consumer Adapter يربط أثر المستهلك وتقدمه ضمن معاملة يملكها المستهلك. أضف اختبارات قتل العملية بين كل حد من حدود الخطوات.  
  **المشكلة التي تواجهك:** قد ينفذ الأثر الخارجي ثم يفشل حفظ checkpoint، فيعاد الحدث وينفذ الأثر مرة أخرى.

- **P1 — `tests/DistributedReliabilityTests.cpp` — اسم المشكلة: اختبارات الاعتمادية لا تثبت دورة اتصال بين عمليتين حقيقيتين.**  
  الموجود: الاختبار يستخدم `FailingTransport` ويختبر مخزن النظير وOutbox وDLQ على مستوى وحدات.  
  المطلوب: اختبارات تكامل بمرسل ومستقبل منفصلين، مع فصل الشبكة، ضياع ACK، تأخير ACK، إعادة تشغيل كل طرف، تكرار الإطار، frame تالف، reconnect، وإثبات أن الحدث لا يحذف قبل ACK صالح.  
  **المشكلة التي تواجهك:** نجاح اختبارات الوحدات لا يضمن أن التسليم الموزع سيصمد أمام أعطال الاتصال والعمليات الحقيقية.

- **P1 — `src/EventJournal.cpp` — اسم المشكلة: نتيجة Append غير محسومة عند فشل fsync.**  
  الموجود: يتم تحديث `lastSequence_` بعد كتابة الملف وقبل التأكد من نجاح `fsync/FlushFileBuffers`. قد تعيد الدالة `false` بعد أن تكون bytes قد وصلت إلى الملف، بينما الذاكرة تعاملت مع التسلسل على أنه مستهلك.  
  المطلوب: تعريف نتيجة كتابة غير ملتبسة (committed / not committed / durability uncertain)، وإجراء recovery/refresh للحالة عند فشل flush، واختبار فشل flush بعد الكتابة وقبلها. لا تعِد استخدام sequence أو تسمح بإلحاق سجل متعارض.  
  **المشكلة التي تواجهك:** قد يظهر فشل حفظ رغم وجود السجل فعلياً، ثم تختلف حالة العملية عن الحالة بعد إعادة التشغيل.

- **P1 — `src/EventJournal.cpp` و`include/GPlatform/Events/EventJournal.hpp` — اسم المشكلة: لا توجد معالجة استرداد لذيل سجل ممزق أو تالف.**  
  الموجود: Replay يفشل عند header أو payload مبتور أو CRC غير صحيح، ما يمنع تحميل السجل كله.  
  المطلوب: سياسة recovery صريحة تميز التلف في الذيل الناتج عن انقطاع الكتابة عن التلف داخل سجل سابق؛ يمكن قص الذيل غير المكتمل فقط بعد تحقق آمن وتقرير recovery، مع عدم تخطي فساد داخلي بصمت. أضف أدوات فحص وإصلاح ونسخ احتياطي.  
  **المشكلة التي تواجهك:** سجل تالف جزئياً قد يمنع EventOutbox أو DLQ أو PeerStateStore من البدء، حتى لو كانت السجلات السابقة سليمة.

- **P1 — `src/EventJournal.cpp` و`include/GPlatform/Events/EventJournal.hpp` — اسم المشكلة: نمو السجل بلا تدوير أو compaction.**  
  الموجود: سجل append-only وإعادة تشغيله بقراءة السجلات المتتابعة.  
  المطلوب: segment rotation، compaction/checkpoint، سياسة retention، قياس مساحة القرص، حد أدنى للمساحة الحرة، واستعادة من snapshot مع المحافظة على ترتيب sequence وسلامة النسخ.  
  **المشكلة التي تواجهك:** زيادة زمن الإقلاع وحجم التخزين واستهلاك القرص تدريجياً في الاستخدام الطويل.

## 2. عقود الأحداث والمخططات

- **P1 — `include/GPlatform/Events/EventSchemaRegistry.hpp` — اسم المشكلة: سجل المخططات محلي داخل الذاكرة ولا يملك مخزناً مستديماً.**  
  الموجود: التسجيل والبحث وSnapshot ضمن خرائط داخلية.  
  المطلوب: Schema Registry مستديم أو مصدر مركزي versioned، مع تحميل الإصدارات التاريخية عند بدء التشغيل، ونسخ مخطط قابلة للتصدير والمراجعة.  
  **المشكلة التي تواجهك:** بعد إعادة تشغيل التطبيق أو تشغيل عقدة أخرى قد لا تتوفر نفس تعريفات المخططات التي اعتمدت عليها الأحداث المخزنة.

- **P1 — `include/GPlatform/Events/EventSchemaRegistry.hpp` و`include/GPlatform/Events/EventSchema.hpp` — اسم المشكلة: فحص التوافق ليس مقارنة بنيوية كاملة للمخطط.**  
  الموجود: قرار التوافق يعتمد على قيمة `SchemaCompatibility` المسجلة للإصدار الأعلى، وليس على مقارنة موثقة للحقول والأنواع والقيود والقيم الافتراضية.  
  المطلوب: Compatibility checker يفحص التغييرات البنيوية (إضافة/حذف/تغيير نوع حقل، required/optional، enum، constraints)، ويمنع breaking changes غير المصرح بها، مع اختبارات producer/consumer عبر الإصدارات.  
  **المشكلة التي تواجهك:** قد يقبل النظام إصداراً معلناً متوافقاً بينما لا يستطيع مستهلك قديم قراءة الحمولة الجديدة بشكل صحيح.

- **P1 — `include/GPlatform/Events/EventSchemaRegistry.hpp` — اسم المشكلة: هوية النوع مرتبطة بـ typeid داخل العملية.**  
  الموجود: التسجيل والربط الداخلي مبنيان على `std::type_index(typeid(T))`.  
  المطلوب: جعل الاسم المؤهل المستقر + namespace + schema version هو الهوية العابرة للعمليات، مع منع الاعتماد على `typeid(T).name()` كاسم عقد دائم، ودعم mapping صريح بين النوع المحلي والعقد المنشور.  
  **المشكلة التي تواجهك:** اختلاف أسماء الأنواع بين compiler أو plugin أو إصدار بناء قد يؤدي إلى فقدان التطابق أو صعوبة التوافق بين المكونات.

- **P2 — `include/GPlatform/Events/EventSchema.hpp` و`include/GPlatform/Events/EventContext.hpp` — اسم المشكلة: حوكمة مالك العقد وحقول الخصوصية والاحتفاظ تحتاج إنفاذاً وقت التشغيل.**  
  المطلوب: ربط كل schema بمالك واضح، وتصنيف حقولها، وقيود الحجم، وسياسة retention/deletion، ومستهلكين مسموحين؛ ثم تطبيق تلك السياسة في النشر والتخزين والتصدير والتشخيص.  
  **المشكلة التي تواجهك:** قد تنشر المكونات بيانات زائدة أو حساسة دون ضوابط موحدة يسهل تدقيقها.

## 3. التوجيه والعزل وإدارة الاشتراكات

- **P1 — `include/GPlatform/Events/EventRouter.hpp` — اسم المشكلة: التوجيه محدود إلى type + channel ولا يطبق سياسات النطاق.**  
  الموجود: قائمة قنوات نصية دقيقة لكل `type_index`.  
  المطلوب: قواعد versioned للتوجيه والتصفية حسب tenant/workspace/project/partition والحقول المسموح بها في schema، مع توضيح سبب المطابقة واختبار عزل المستأجرين.  
  **المشكلة التي تواجهك:** لا يمكن بناء توجيه مؤسسي دقيق بحسب المشروع أو المستأجر اعتماداً على القناة وحدها.

- **P1 — `include/GPlatform/Events/EventRouter.hpp` — اسم المشكلة: السماح الافتراضي عند عدم وجود route.**  
  الموجود: `Allows` تعيد true عندما لا توجد قواعد مسجلة لنوع الحدث.  
  المطلوب: سياسة صريحة قابلة للضبط: deny-by-default في المسارات المقيدة/الموزعة، مع opt-in واضح للأنواع المحلية العامة. أضف اختبارات تمنع تجاوز allowlist بسبب غياب route.  
  **المشكلة التي تواجهك:** قد يمر حدث موزع لنوع لم تُعرّف له قاعدة توجيه، خلافاً لتوقع المطور أن عدم التسجيل يعني المنع.

- **P1 — `include/GPlatform/Events/EventSubscription.hpp` و`include/GPlatform/Events/EventBus.hpp` — اسم المشكلة: Reset لا ينتظر انتهاء callbacks المقبولة مسبقاً.**  
  الموجود: التعليق البرمجي يصرح بأن callback الذي تم قبوله قبل Reset قد يستمر بعده؛ لا توجد واجهة Pause/Resume/WaitForIdle في EventSubscription.  
  المطلوب: توفير `Pause` و`Resume` و`ResetAndWait/WaitForIdle(timeout)` مع منع deadlock عند إلغاء الاشتراك من داخل callback، وتوثيق الفرق بين منع callbacks جديدة وانتظار callbacks الحالية.  
  **المشكلة التي تواجهك:** قد يُدمّر المالك كائناً أو مورداً بينما callback سابق ما زال يستخدمه بعد إلغاء الاشتراك.

- **P1 — `include/GPlatform/Events/EventSubscriptionOptions.hpp` و`include/GPlatform/Events/EventBus.hpp` — اسم المشكلة: غياب حصص وقيود مستقلة لكل مستهلك.**  
  المطلوب: حد أقصى للتزامن والمهام والطابور لكل consumer، timeout، سياسة retry مستقلة، وقياس slow-consumer؛ لا تجعل مستهلكاً واحداً يستهلك موارد الناقل كله.  
  **المشكلة التي تواجهك:** مستهلك بطيء أو عالق قد يضغط على بقية المكونات ويؤخر أحداثها.

- **P2 — `include/GPlatform/Events/EventBus.hpp` و`include/GPlatform/Events/EventQueue.hpp` — اسم المشكلة: عدالة الأولويات وحماية الأولوية المنخفضة غير مثبتتين.**  
  الموجود: تمييز critical وقياسات criticalDepth، لكن يجب إثبات سياسة منع starvation عبر جميع مستويات الأولوية.  
  المطلوب: جدولة عادلة/weighted aging أو quotas معلنة، واختبارات حمل مختلطة طويلة تثبت ألا تجوع الأحداث الأقل أولوية.  
  **المشكلة التي تواجهك:** تدفق أحداث حرجة مستمر قد يؤخر أحداثاً عادية إلى أجل غير معلوم.

## 4. الفشل وDead Letter وإعادة المعالجة

- **P1 — `include/GPlatform/Events/DeadLetterQueue.hpp` و`include/GPlatform/Events/EventDeadLetterStore.hpp` و`src/EventDeadLetterStore.cpp` — اسم المشكلة: سجل DLQ لا يحمل حوكمة إعادة المعالجة.**  
  الموجود في نموذج DeadLetter: معرف ونوع وسبب وعدد محاولات ووقت وحمولة.  
  المطلوب: إضافة هوية من أعاد المعالجة، وقت وسبب redrive، آخر نتيجة، مصدر العزل، سياسة retry المستخدمة، حالة العنصر، وربط سجل audit. يجب أن تكون إعادة المعالجة عملية ذات صلاحية وتأكيد ونتيجة قابلة للتدقيق.  
  **المشكلة التي تواجهك:** لا تستطيع معرفة من أعاد حدثاً معزولاً، ولماذا، وكم مرة، وما نتيجة كل محاولة.

- **P1 — `src/EventDeadLetterStore.cpp` — اسم المشكلة: Retry في DLQ ليس مسار redrive متكاملاً.**  
  الموجود: callback يعيد نتيجة bool، دون عقد ظاهر لجدولة retry أو إعادة الحدث إلى Outbox/Queue مع هوية محاولة وحالة قابلة للاستعادة.  
  المطلوب: Redrive service يطبق authorization، dry-run/preview، batch limits، rate limits، retry policy، منع التكرار، وربطاً واضحاً بمخزن الحدث الأصلي.  
  **المشكلة التي تواجهك:** إعادة الأحداث يدوياً قد تكون غير قابلة للتتبع أو تسبب تكراراً غير مقصود أو ضغطاً مفاجئاً على النظام.

- **P2 — `include/GPlatform/Events/EventDeliveryExecutor.hpp` و`src/EventDeliveryExecutor.cpp` و`include/GPlatform/Events/EventRetryPolicy.hpp` — اسم المشكلة: Retry المحلي منفصل عن Retry الموزع.**  
  الموجود: Scheduler لإعادة callback المحلي؛ لا توجد حالة مشتركة مع Outbox ACK timeout.  
  المطلوب: فصل سياستي retry بوضوح لكن توحيد إعداداتهما ومقاييسهما وعقود الإنهاء، مع حدود محاولات قابلة للتهيئة لكل consumer ولكل peer.  
  **المشكلة التي تواجهك:** قد يعمل retry المحلي بينما لا يعاد إرسال الحدث الموزع، أو لا تتطابق سياسة الفشل بين المسارين.

## 5. الأمان والخصوصية والتدقيق

- **P1 — `include/GPlatform/Events/EventBusConfig.hpp` و`include/GPlatform/Events/EventSecurity.hpp` و`include/GPlatform/Events/EventBus.hpp` — اسم المشكلة: التدقيق الأمني اختياري ولا يظهر كشرط قبول.**  
  الموجود: `auditSink` مؤشر اختياري في الإعدادات وواجهة `EventAuditSink`، بينما المصادقة/التفويض يمكن فرضهما بإعدادات أخرى.  
  المطلوب: سياسة توضح العمليات التي يجب تسجيلها، وتفرض audit sink في البيئات الإنتاجية الحساسة، وتسجل قرارات السماح والرفض وإدارة الاشتراكات وreplay وredrive دون كشف credentials أو payload الحساسة. تحقق من كل call site واختبر فشل التسجيل وفق سياسة fail-open/fail-closed محددة.  
  **المشكلة التي تواجهك:** قد تُنفذ عمليات حساسة دون أثر تدقيقي كافٍ لمعرفة من قام بها ولماذا.

- **P1 — `include/GPlatform/Events/Distributed/DistributedEventSecurity.hpp` و`include/GPlatform/Events/Distributed/DistributedEventTransport.hpp` — اسم المشكلة: أمن النقل الفعلي غير مثبت من الواجهة المجردة.**  
  المطلوب: إثبات تشفير النقل وإدارة الشهادات/المفاتيح وتدويرها والتحقق من هوية النظير وحماية replay في Adapter فعلي؛ لا تعتبر `SecurityProvider` وحده دليلاً على TLS أو حماية الشبكة.  
  **المشكلة التي تواجهك:** لا يمكن اعتبار الاتصال آمناً إنتاجياً قبل وجود تنفيذ نقل يطبق الحماية ويختبرها.

- **P1 — `include/GPlatform/Events/EventContext.hpp` و`include/GPlatform/Events/EventSerializer.hpp` و`include/GPlatform/Events/EventDiagnostics.hpp` — اسم المشكلة: سياسة تنقيح البيانات الحساسة تحتاج تطبيقاً شاملاً.**  
  المطلوب: redaction حسب schema classification وحقول الحساسية في السجلات وmetrics وDLQ وevent history وdebug export، مع اختبار يمنع ظهور الأسرار والبيانات الشخصية في diagnostics.  
  **المشكلة التي تواجهك:** قد تظهر بيانات الحمولة أو سياقها في سجلات التشخيص أو ملفات العزل دون قصد.

## 6. القياس والتشخيص وتجربة المطور

- **P1 — `include/GPlatform/Events/EventMetrics.hpp` — اسم المشكلة: المقاييس الأساسية لا تكفي لمراقبة نظام إنتاجي.**  
  الموجود: published/delivered/failed/rejected/queued/cancelled فقط.  
  المطلوب: latency histograms للانتظار والتسليم والمعالجة، queue age، retry counts، ACK latency، DLQ size/reasons، consumer lag، duplicate/stale/out-of-order، transport reconnect/errors، storage/fsync latency، memory/disk pressure.  
  **المشكلة التي تواجهك:** ترى أن هناك فشلاً أو طابوراً، لكن لا تعرف أين يتراكم التأخير ولا أي مستهلك أو نظير هو السبب.

- **P1 — `include/GPlatform/Events/EventDiagnostics.hpp` و`include/GPlatform/Events/EventBusSnapshot.hpp` — اسم المشكلة: التشخيص الحالي ملخص نصي وليس Event Explorer.**  
  الموجود: `Describe` يعرض الحالة وعدد الاشتراكات والطابور وبعض العدادات.  
  المطلوب: واجهة استعلام منظمة قابلة للربط بلوحة، مع بحث eventId/correlationId/traceId/consumer/peer، وتسلسل lifecycle timeline وأسباب الرفض وإعادة المحاولة.  
  **المشكلة التي تواجهك:** يصعب تتبع حدث بعينه من لحظة نشره حتى المعالجة أو الفشل.

- **P2 — `include/GPlatform/Events/EventHistory.hpp` و`include/GPlatform/Events/EventDiagnostics.hpp` — اسم المشكلة: تاريخ الأحداث ليس بديلاً عن سجل تتبع كامل.**  
  المطلوب: ربط history بالمخازن المستديمة عند الحاجة، وتحديد retention وحدود الذاكرة، وتمييز البيانات الحية عن المستعادة، وتوفير trace/span linkage عبر كل مراحل النقل.  
  **المشكلة التي تواجهك:** قد يختفي أثر الحدث من history المحدود أو لا تتوفر رحلة الحدث كاملة بعد إعادة التشغيل.

## 7. دورة الحياة والتكامل والجودة

- **P1 — `include/GPlatform/Events/EventBus.hpp` و`src/EventBus.cpp` — اسم المشكلة: عقد الإغلاق والتصريف يحتاج اختبارات سباقات وفشل شاملة.**  
  الموجود: حالات lifecycle وworkers وShutdown/Drain ضمن الناقل.  
  المطلوب: اختبارات concurrent publish مقابل shutdown، timeout أثناء drain، callback عالق، تكرار Shutdown، فشل إنشاء worker، إغلاق transport والمخازن، والتأكد من عدم فقد مهمة سبق قبولها وفق الضمان المعلن.  
  **المشكلة التي تواجهك:** قد يختلف سلوك إيقاف التطبيق حسب توقيت وصول الأحداث أو انتهاء callbacks.

- **P1 — `Levels/Level_1_Foundation/EventBus/tests/CMakeLists.txt` — اسم المشكلة: غياب اختبارات عقود التكامل مع مستويات GPlatform الأحد عشر.**  
  الموجود: مجموعة اختبارات خاصة بوحدة EventBus.  
  المطلوب: contract tests مستقلة لكل مستوى: تعريف مالك الحدث، schema compatibility، tenant/workspace isolation، lifecycle، versioning، ونتيجة التسليم. أضف اختبارات تمنع المستويات من نشر أنواع أو حقول غير معتمدة.  
  **المشكلة التي تواجهك:** قد تنجح اختبارات EventBus الداخلية بينما يفشل الربط الفعلي مع Level آخر أو تتباين عقود الأحداث بين المستويات.

- **P1 — `Levels/Level_1_Foundation/EventBus/tests/` — اسم المشكلة: تغطية Fault Injection والاختبارات طويلة الأمد غير مثبتة من قائمة الاختبارات.**  
  المطلوب: إضافة اختبارات سباقات زمنية وcrash points وdisk-full وpermission-denied وcorrupt journal وslow consumer وqueue saturation وmemory soak وlong-run recovery، مع قياس الموارد.  
  **المشكلة التي تواجهك:** تظهر أعطال نادرة فقط تحت الضغط أو بعد ساعات من التشغيل ولا تكشفها اختبارات callback التقليدية.

- **P2 — `Levels/Level_1_Foundation/EventBus/benchmarks/` و`CMakeLists.txt` — اسم المشكلة: أهداف الأداء غير مرتبطة بنتائج benchmark قابلة لإعادة الإنتاج.**  
  الموجود: خيار بناء benchmarks في CMake، لكن لا يكفي وجود الخيار لإثبات وجود قياسات منشورة.  
  المطلوب: benchmark scenarios موحدة للـ sync/async، أحجام payload، عدد المستهلكين، contention، queue pressure، serialization، journal fsync، وdistributed round-trip؛ وثّق الجهاز والمترجم والإعدادات وp50/p95/p99.  
  **المشكلة التي تواجهك:** لا تستطيع معرفة إن كان التغيير حسّن الأداء أو أضر به، ولا مقارنة الأداء بين الإصدارات بطريقة موثوقة.

- **P2 — `Levels/Level_1_Foundation/EventBus/README.md` وملفات `examples/` — اسم المشكلة: فجوة بين API الموثق وطريقة التشغيل الفعلية.**  
  المطلوب: أمثلة قابلة للبناء لكل نمط (local sync/async، schema registration، durable local، distributed durable، checkpointed consumer، DLQ redrive، security، shutdown)، مع توضيح نتائج Publish وStored وAccepted وACK.  
  **المشكلة التي تواجهك:** يضطر مطور المستوى المستهلك إلى تخمين ترتيب الاستدعاءات وحدود الضمانات، ما يسبب استخداماً خاطئاً للـ API.

---

## 8. ترتيب المعالجة المقترح

1. **P0:** استكمال retry الموزع الدائم والعامل التلقائي، وإثبات ناقل فعلي آمن، وإصلاح دلالة فشل Journal Append.
2. **P1:** recovery للسجل، حالة النظير بعد restart، اختبارات sender/receiver process crash، ومعاملة المستهلك/idempotency.
3. **P1:** Schema Registry مستديم وفحص توافق بنيوي، deny-by-default للتوجيه المقيد، وPause/Resume/WaitForIdle للاشتراكات.
4. **P1:** DLQ redrive governance والتدقيق الأمني والتنقيح ومقاييس latency/lag وEvent Explorer.
5. **P1:** contract tests للمستويات الأحد عشر واختبارات fault injection طويلة الأمد.
6. **P2:** compaction/retention، benchmarks موحدة، أمثلة تشغيل كاملة وتجربة إدارة للمطور.

## 9. حدود الفحص ودرجة الإثبات

- البنود التي تصف بنية ملف أو حقلاً غير موجود أو واجهة مجردة تستند إلى الملفات التي تمت قراءتها مباشرة في commit المذكور.
- عدم ظهور Adapter نقل فعلي في الملف المشار إليه لا يثبت وحده عدم وجود Adapter في مكان آخر من المستودع؛ يجب إجراء بحث شامل في بقية المستودع قبل اعتماد هذا البند كغياب نهائي على مستوى GPlatform كله.
- وجود خيار CMake أو اسم اختبار لا يثبت أن الاختبار نُفذ أو نجح.
- لم يتم في هذه الجولة تشغيل CMake أو compiler أو CTest، ولم يتم تشغيل GitHub Actions.
- هذا الملف تقرير فجوات وتوصيات إصلاح، وليس شهادة اكتمال أو ضماناً بأن كل معايير README قد تحققت.

**معيار إغلاق التقرير:** لا يُغلق أي بند إلا بعد تعديل الشيفرة الفعلية، وإضافة اختبار يمنع رجوع الخلل، وتشغيل الاختبار محلياً/في بيئة موثوقة، وتسجيل النتيجة. لا تُعتبر إضافة واجهة أو تحديث توثيق وحدهما إصلاحاً.


---

## 10. تحديث حالة تنفيذ بنود P0

تم تنفيذ تغييرات فعلية مرتبطة ببنود P0 التالية على `main` بعد إعداد هذا التقرير:

- **P0 — Durable Retry State: منفّذ في الشيفرة.** تمت إضافة حقول المحاولات والوقت والمهلة والموعد التالي وآخر خطأ إلى `OutboxEvent`، مع سجلات Journal مستقلة `OutboxRetry` و`OutboxRetryReset`. بقيت صيغتا Outbox القديمتان قابلتين للقراءة، واستُبعدت بيانات retry من دالة `Same` حتى لا تتغير هوية الحدث أو idempotency. تمت إضافة `RecordAttempt` و`ScheduleRetry` و`ResetRetry`.

- **P0 — Background Retry Worker: منفّذ ومربوط بدورة حياة EventBus.** تمت إضافة `DistributedOutboxRetryWorker` وربطه عبر `EventBus::StartDistributedOutboxRetry`. يحفظ العامل المحاولة قبل الإرسال، ويراعي ACK deadline وbackoff/jitter، ويستيقظ عند ACK الصحيح، ويتوقف عند إغلاق EventBus. لا يحذف الحدث عند استنفاد المحاولات؛ يحفظه في DLQ عبر callback ناجح أو يوقفه بموعد بعيد حتى redrive صريح. تمت إضافة `Distributed::SendOutboxEvent` لبناء envelope/frame من سجل Outbox دون إعادة تسلسل كائن الأعمال.

- **P0 — Concrete TCP Transport: منفّذ كناقل TCP فعلي.** تمت إضافة `Distributed::TcpTransport` مع length-prefix framing، وحدود frame، ومهلات connect/read/write، وإعادة اتصال، وTCP keepalive قابل للضبط، وTCP_NODELAY، وإغلاق آمن. تمت إضافة ربط Winsock على Windows. **حد أمني باقٍ يجب عدم إخفائه:** هذا adapter لا ينفذ TLS ولا يشفر البيانات بنفسه؛ يجب استخدام `SecurityProvider` تشفيري موثوق أو TLS tunnel موثوق. كما أن keepalive على مستوى نظام التشغيل ليس heartbeat على مستوى بروتوكول التطبيق.

- **اختبارات مضافة:** `DistributedOutboxRetryWorkerTests.cpp` تغطي استعادة حالة المحاولة بعد إعادة فتح Journal، وفشل الإرسال ثم الاستئناف، والاستنفاد والعزل، وReset/redrive. و`DistributedTcpTransportTests.cpp` تغطي framing والاتصال loopback وإعادة الاتصال بعد قطع النظير.

- **التحقق المنفذ في بيئة العمل:** تم بناء harness CMake معزول للمصادر الجديدة وتشغيل 4 اختبارات بنجاح (Outbox retry، TCP transport، Outbox sender adapter، توافق صيغة Outbox القديمة)، كما نجحت تشغيلات AddressSanitizer وUndefinedBehaviorSanitizer لهذه المسارات. هذا ليس بديلاً عن بناء كامل هدف GPlatform EventBus وتشغيل مجموعة CTest الكاملة؛ لم يتم الادعاء بتنفيذ ذلك هنا.



---

## تحديث تنفيذ بنود P1 — 2026-12-20

هذا تحديث لحالة الشيفرة بعد تنفيذ تغييرات على main. لا يعني أن كل البنود الأصلية أغلقت؛ البنود المتبقية مذكورة صراحة أدناه.

### تغييرات منفذة في المصدر

1. **DistributedEventNode / PeerStateStore**
   - أضيف حفظ دائم لحاجز التسلسل الصادر لكل peer/topic، ويحجز sequence قبل النقل حتى لا يعاد استخدامه بعد فشل الاتصال أو إعادة تشغيل Node.
   - أضيف حاجز استقبال دائم لا يثبت إلا عبر CommitReceivedSequence بعد أن يحفظ المستهلك أثر المعالجة. لذلك الانهيار قبل commit يسمح بإعادة التسليم بدلاً من إسقاط الحدث.
   - تم إصلاح فحص replay: يرفض sequence الأقدم دائماً، ويسمح بإعادة data frame بنفس sequence فقط لمعالجة فقد ACK. لا يكفي العلم غير الصفري لتجاوز حاجز التسلسل.
   - أضيف PeerForgotten tombstone وForgetPeer/ForgetPeerState لإزالة حالة نظير بصورة دائمة بعد إبطال اعتماده، مع احترام maxPeerStates على الحالة الدائمة والمرصودة.
   - أضيف CommitProcessedAndReceived/Node::CommitProcessedFrame لتثبيت هوية الحدث المعالج وحاجز استقبال sequence في سجل Journal واحد؛ كما لا يسمح Node بتثبيت sequence لم يُرصد على peer/topic المعني.
   - **غير مغلق بالكامل:** لا يوجد TTL آلي لحالة النظير. حذف high-water mark زمنياً دون session epoch أو تدوير اعتماد آمن يعيد قبول إطارات قديمة؛ لذلك المتاح حالياً retirement إداري صريح فقط.

2. **EventBus / checkpoint والمعاملات**
   - أضيف TransactionalEventConsumer<T> وSubscribeTransactional<T>. عقد التنفيذ يلزم التطبيق بدمج أثر العمل وتقدم المستهلك في معاملة واحدة يملكها.
   - أضيف مسار CommitProcessedFrame لدمج سجل event identity وحاجز النقل داخل PeerStateStore؛ هذا لا يجعل قاعدة بيانات الأعمال الخارجية جزءاً من Journal، لذلك يبقى adapter الخارجي ضرورياً عند وجود أثر خارج هذا المخزن.
   - SubscribeCheckpointed يظل at-least-once وليس exactly-once؛ لا يمكن للناقل جعل callback خارجي وملف checkpoint معاملة واحدة تلقائياً.
   - أضيف TransactionalConsumerTests لاختبار ربط واجهة EventBus بالمحول.
   - **غير مغلق بالكامل:** لم تُضف اختبارات process-kill مستقلة لكل حد داخل adapter يربط قاعدة بيانات فعلية؛ atomicity مسؤولية تنفيذ التطبيق/قاعدة بياناته.

3. **DistributedReliabilityTests / التكامل متعدد العمليات**
   - أضيف DistributedProcessIntegrationTests على POSIX باستخدام عمليات منفصلة وsocketpair: حفظ المستقبل ثم فقد ACK، إعادة تشغيل الطرفين، إعادة إرسال sequence نفسه، ACK متأخر، CRC تالف، وانقطاع اتصال مع بقاء Outbox حتى ACK صالح.
   - الاختبار يستخدم socketpair وليس TcpTransport كخادم TCP؛ تكامل TCP الفعلي ما زال منفصلاً في DistributedTcpTransportTests.

4. **EventJournal append/recovery**
   - أضيف AppendDetailed بنتائج Committed / NotCommitted / DurabilityUncertain، ولا يعاد استخدام sequence بعد فشل flush إذا كان السجل الكامل مرئياً.
   - بعد DurabilityUncertain يغلق الكائن أمام أي append جديد حتى يعاد فتحه وفحصه، لمنع اختلاف حالة الذاكرة عن السجل.
   - أضيف fault injection قبل الكتابة وبعد الكتابة وقبل flush.
   - أضيف استرداداً محدوداً لذيل نهائي مبتور فقط، مع نسخة احتياطية وflush بعد القص. لا يتم تجاوز CRC تالف أو header داخلي غير صالح.
   - جرى تسلسل Replay مع Append لمنع قراءة سجل أثناء كتابته.
   - **غير مغلق بالكامل:** لا يوجد segment rotation أو compaction/checkpoint أو retention أو حد أدنى للمساحة الحرة أو استعادة من snapshot. ما زال journal append-only.

5. **EventSchema / EventSchemaRegistry**
   - أضيفت حقول schema بنيوية (name/type/required/default/enum/min/max)، وفحص توافق backward/forward/full على مستوى الحقول والأنواع والحقول المطلوبة والافتراضيات وenum والحدود الرقمية.
   - أضيف EnablePersistence(path,error) لكتالوج مخططات دائم عبر EventJournal، مع استعادة الإصدارات التاريخية وSnapshotAll.
   - أضيف دعم Validate(value, version, error) حتى يتمكن التطبيق من ربط validator مختلف بكل إصدار تاريخي.
   - أزيل اعتماد الاسم الافتراضي على typeid(T).name؛ التسجيل يتطلب اسماً منشوراً ثابتاً، ويظل type_index للربط المحلي فقط.
   - أضيف EventSchemaRegistryPersistenceTests لتغطية الاستعادة وقبول/رفض التوافق البنيوي.
   - **حد متبقٍ:** استعادة metadata لا تنشئ تلقائياً validator تنفيذي لكل إصدار قديم؛ يجب على التطبيق تسجيل الإصدار/validator المحلي الذي يريد تنفيذه.

### حالة التحقق

- أضيفت الاختبارات إلى CMake، لكن لم يتم تنفيذ بناء EventBus الكامل أو CTest على المستودع في هذه الجولة. لذلك لا يوجد ادعاء بأن هذه التغييرات اجتازت البناء أو الاختبارات فعلياً.
- لم يتم تشغيل أو إعادة تشغيل أو تحفيز أي GitHub Actions أو workflow.
- لم تُنفذ بعد أعمال تدوير/ضغط EventJournal، TTL آمن لجلسات النظير، أو اختبارات TCP server/client متعددة العمليات مع fault injection على ACK عبر TCP.

### شروط الإغلاق المتبقية

- بناء كامل للهدف GPlatformLevel1EventBus وتشغيل كل اختبارات EventBus على بيئة Linux وWindows، دون تشغيل workflows تلقائياً.
- إضافة segment rotation وcompaction وretention وdisk-space guard إلى EventJournal مع اختبارات استعادة/انقطاع.
- اعتماد session epoch موثق قبل أي TTL آلي لحواجز replay، ثم اختبار تغيير الجلسة وإبطالها.
- تشغيل DistributedProcessIntegrationTests وDistributedTcpTransportTests فعلياً، وإضافة اختبارات قتل العملية حول حدود commit الخاصة بالمستهلكين.



---

## تحديث تنفيذ P2 وبنود التوجيه والاشتراكات والعدالة — 2026-12-20

### تغييرات منفذة على المصدر

1. **حوكمة EventSchema/EventContext**
   - أضيفت هوية مالك ثابتة للعقد، وحقول classification وretention لكل حقل، وallowedConsumers، وسياسة DeleteOnRequest/DeleteAfterRetention.
   - تمت إضافة serialization extension متوافق رجعياً لكتالوج SchemaRegistry؛ السجلات القديمة تقرأ بإعدادات metadata الافتراضية، لكن أي سجل قديم Confidential لا يملك allowlist يرفض عند التحقق بدلاً من منحه صلاحية ضمنية.
   - أصبح owner متاحاً لقرارات access controller في publish/subscribe/delivery/delete.
   - الأحداث Confidential/Restricted تتطلب schema مسجلاً وallowlist صريحاً، ولا تقبل classification أقل من سياسة schema.
   - EventHistory ينقح metadata وسبب الفشل للأحداث Confidential، وينقح نطاق المستأجر/المشروع/القناة للأحداث Restricted. EventAuditSink يطبق تنقيحاً مماثلاً بحسب classification. لا تخزن EventHistory payload bytes.
   - أضيف DeleteDurableEvent مع تحقق المصادقة والتفويض وسياسة DeleteOnRequest. DeleteAfterRetention يخزن expiresAtUnixMs داخل Outbox v5؛ وتستخدم مدد الاحتفاظ الخاصة بالحقول أقصر فترة معلنة. Pending/Replay/Size تطبق الانتهاء تلقائياً حسب ساعة النظام، ويعيد EventOutbox كتابة journal ذرياً لحذف payloads المنتهية والمؤكدة مع الاحتفاظ بـ ID tombstones؛ كما ينفذ compaction عند بدء الاستعادة قبل إظهار pending items.
   - **قيد معلن:** payload المخزن في Outbox لا يخضع تلقائياً لتنقيح field-by-field أو تشفير at-rest. الـserializer مسؤول عن صيغة payload، ويلزم توفير طبقة تخزين مشفرة إذا كانت متطلبات النشر تفرض تشفير journal.

2. **EventRouter**
   - أضيف EventRouteRule بإصدار monotonic ونطاق channel/tenant/workspace/project/partition prefix/schema version/allowed fields.
   - يطبق Router أحدث إصدار نشط فقط؛ لا يؤدي حذف قواعد الإصدار النشط إلى الرجوع الصامت لإصدار أقدم.
   - أضيف EventRouter::Explain لإرجاع قرار المطابقة، رقم الإصدار النشط وسبب الرفض؛ وعندما يحتوي المخطط حقولاً، فإن allowedFields الفارغة أو غير المكتملة ترفض المطابقة. أما المخططات التي لا تحتوي حقولاً فلا تتطلب allowlist حقول.
   - أصبحت الأحداث Confidential/Restricted تحتاج route صريحاً حتى في المسار المحلي، وليس فقط في النشر الموزع.
   - المسارات الموزعة تتطلب route صريحاً مطابقاً. فحص channel القديم لا يستطيع تجاوز قواعد scope.
   - أصبح deny-by-default هو السلوك الافتراضي للمسارات المحلية غير المسجلة. يجب على التطبيقات المحلية العامة/الداخلية تفعيل SetAllowUnregisteredLocal(true) صراحةً؛ ولا يتجاوز هذا الخيار متطلبات المسار الصريح للأحداث Confidential/Restricted أو الإرسال/الاستقبال الموزع. كما أن Add(type, channel) legacy لا يجيز المسارات الحساسة أو الموزعة.

3. **EventSubscription/EventBus**
   - أضيف Pause وResume وWaitForIdle وResetAndWait.
   - Reset يغلق القبول الجديد ولا ينتظر callbacks السابقة؛ ResetAndWait يغلق القبول ثم ينتظر callbacks والمنتظرين المقبولين.
   - استدعاء ResetAndWait من callback نفسه يعيد false بدلاً من deadlock.
   - أضيف maxPendingDeliveries وadmissionTimeout بجانب maxInFlight لتحديد عدد ناشري الأحداث المنتظرين. كل consumer مسمى يشترك في حصة in-flight وطابور FIFO واحد عبر أنواع الأحداث ضمن tenant/workspace/project نفسه؛ ويجب أن تتطابق إعدادات الحصص بين اشتراكاته. الاشتراكات بلا consumerId تملك حصصاً مستقلة. القيم الافتراضية: maxInFlight=16 وmaxPendingDeliveries=128 وadmissionTimeout=250ms.
   - أضيف retryPolicy مستقل لكل subscription، وقياس slowCallbackThreshold، ومؤشرا slowCallbacks وconsumerAdmissionRejected. أضيف EventBus::ConsumerMetrics لعرض in-flight/pending/delivered/failed/rejected/slow callbacks لكل consumer scope، مع حدود إعدادات maxInFlight/maxPendingDeliveries.
   - **حد التنفيذ:** admissionTimeout يحدد مدة انتظار توفر حصة callback، وليس آلية لإيقاف callback عالق بالقوة. كما أن pending quota تحجز ناشري الأحداث المنتظرين في مسار dispatch؛ لا تنشئ queue worker منفصلاً لكل consumer.

4. **EventQueue**
   - أصبحت queue تحمل المستويات الخمسة للأولوية.
   - أضيف weighted aging بترقية مستوى فعلي كل 250ms، مع أقدمية FIFO عند التعادل، كي لا تبقى عناصر Background/Low خلف تيار Critical مستمر. اختبار EventQueueTests يعيد ضخ Critical باستمرار ويتحقق من اختيار Background الأقدم بعد بلوغ ميزانية الترقية.
   - تستمر سياسة DropOldest والإغلاق غير المصرف في حماية Critical.

5. **الاختبارات**
   - تحديث EventRoutingContractTests وEventSubscriptionLifecycleTests وEventQueueTests وEventSchemaRegistryPersistenceTests وEventOutboxTests وEventSecurityTests.
   - تحديث DistributedEventTests لاستخدام route صريح للمرسل والمستقبل بعد تفعيل deny-by-default للمسارات الموزعة.
   - تحديث README بعقود الاستخدام وحدود التخزين والـtimeouts.

### التحقق وحدود الإغلاق

- **لم يتم تنفيذ build أو CTest للمستودع في هذه الجولة.** حاولت إنشاء clone محلي من GitHub، لكن بيئة التنفيذ لم تتمكن من حل github.com؛ لذلك لم أتمكن من تشغيل compiler أو الاختبارات على المصدر المرفوع.
- لا أدّعي نجاح اختبارات regression لمجرد إضافتها إلى الملفات.
- لم يتم تشغيل أو إعادة تشغيل أو تحفيز أي GitHub Actions أو workflow.
- يجب قبل الإغلاق الكامل تشغيل الهدف GPlatformLevel1EventBus ومجموعة CTest على Linux وWindows، مع التحقق من التوافق مع جميع المستويات التي تستخدم EventSchemaDescriptor/EventContext/EventSubscriptionOptions كـaggregate initializers.
- يلزم أيضاً قرار معماري مستقل لتشفير Outbox journal at-rest إذا كانت تصنيفات Confidential/Restricted تتطلب تشفيراً إلزامياً، واختبارات load/retention/authorization ضد هذا التخزين.



### مراجعة تكامل إضافية

- تم الحفاظ على ترتيب الحقول القديمة في EventContext وEventSchemaField وEventSchemaDescriptor وEventSubscriptionOptions وOutboxEvent وDistributed EventEnvelope؛ أضيفت الحقول الجديدة في نهاية التراكيب لتقليل كسر aggregate initializers القديمة.
- تم تفعيل Outbox v5 وDistributed envelope v2 مع قراءة صيغ Outbox v2/v3/v4 وenvelope v1.
- أضيفت اختبارات توضح أن confidential local event لا يمر دون route صريح، وأن route field allowlist يرفض schema غير المعروفة، وأن admission waiters تخدم FIFO، وأن انتظار إلغاء الاشتراك المتداخل لا يسبب deadlock.
- تحقق محلي معزول: أُنشئت harnesses مستقلة لواجهات وسلوك EventQueue وEventRouter وEventSubscription، وجُمعت بـ C++20 مع -Wall -Wextra -Wpedantic -Werror؛ نجحت سيناريوهات queue القديمة والجديدة وroute/field allowlist وsubscription lifecycle في هذه harnesses. هذه فحوصات مكونات معزولة وليست بناء GPlatformLevel1EventBus الكامل ولا CTest للمستودع.
- لا يزال بناء المستودع الكامل واختبارات EventBus المتكاملة غير منفذة؛ تعذر clone لأن DNS لم يتمكن من حل github.com. لم يتم استخدام workflows.



### تحديث تنفيذي إضافي — 2026-12-20

- أضيف maxContextBytes لكل EventSchemaDescriptor (افتراضي 16 KiB وحد أقصى 1 MiB) مع حفظه في كتالوج SchemaRegistry عبر marker جديد وقراءة marker القديم بإعداد افتراضي متوافق. يفرض EventContext سقف metadata إجمالياً 64 KiB، ويفرض EventBus ميزانية المخطط قبل dispatch/serialization/durable storage.
- حُدّدت أسماء schema المنشورة بحد 512 بايت لتتوافق مع EventContext.eventType، مع رفض embedded NUL في اسم العقد والمالك وأسماء/أنواع الحقول وقائمة المستهلكين.
- أصبح كل مسار distributed send/receive يتطلب EventRouteRule إصدارياً ذا tenant rule وtenant context؛ لا يمكن لمسار Add(type, channel) القديم تجاوز هذا الشرط. كما أن allowedFields الفارغة ترفض أي schema تحتوي حقولاً.
- أضيفت ميزانيات مشتركة لكل consumer scope عبر event types، مع FIFO tickets مشتركة، وحدود pending وin-flight، ورفض اختلاف quota declarations لنفس الهوية. أضيفت ConsumerMetrics للتشخيص.
- تم إصلاح إزالة route rule لتجنب استخدام مرجع vector بعد حذف map entry.
- أضيف EventJournal::Rewrite بكتابة snapshot إلى ملف مؤقت ثم استبداله ذرياً مع flush لملف/دليل النظام. يستخدمه EventOutbox لإزالة payloads المؤكدة والمنتهية من الملف النشط مع الاحتفاظ بمعرّفاتها لمنع إعادة استخدام EventId. هذه إزالة من الملف المنطقي الحالي وليست ضمان secure overwrite لقطاعات SSD أو backups.
- أضيفت اختبارات لرفض channel-only route في المسارات الحساسة، وعدم الرجوع إلى إصدار route أقدم بعد حذف الإصدار النشط، واشتراك local fallback صريح، وميزانيات metadata، وقيود quotas المشتركة، وauto-expiry/compaction، واستمرار Background تحت ضخ Critical.
- لا يوجد حتى الآن تشفير at-rest مدمج للـOutbox؛ يظل الـserializer/طبقة التخزين مسؤولين عن ذلك. كما لا توجد إسقاطات field-by-field للـpayload؛ يصنف الحدث كله وفق أعلى classification لحقوله.


- أصبحت Confidential/Restricted schemas تفشل مغلقة دون EventAccessController؛ ويُمرر schema owner إلى عمليات Publish/Subscribe/Deliver authorization، وتُرفض subscription أو durable/distributed publish قبل التخزين/الإرسال عند غياب controller.
- أضيفت حجوزات async لكل consumer قبل إدخال المهمة إلى EventQueue العام؛ تتشارك الحصة نفسها مع synchronous admission waiters، ويُحسب in-flight منفصلاً عن pending في ConsumerMetrics. يقتصر التنفيذ async المتزامن على callback واحد لكل consumer، وتعود ConsumerOverloaded عند الامتلاء بدلاً من حجز worker thread. عند امتلاء نطاق واحد مع وجود نطاقات أخرى متاحة، يستمر fan-out للنطاقات المتاحة وتظهر نتيجة partial delivered مع ConsumerOverloaded.
- أصبح EventOutbox::Acknowledge idempotent ويجري compaction فور تثبيت ACK؛ إذا فشل compaction لا يُدّعى اكتمال إزالة الحمولة، ويمكن إعادة المحاولة عبر Acknowledge أو CompactRetention أو صيانة Pending/Size. DeleteDurableEvent لا يعلن نجاح الحذف قبل نجاح compaction.
- Pending()/Replay() واجهتا تخزين منخفضتا المستوى وتكشفان payload bytes غير المنتهية؛ يجب معاملتهما كواجهات privileged وعدم تقديمهما كواجهة تصدير للمستخدم النهائي دون authorization من التطبيق.
- اختبارات إضافية مضافة إلى CMake: async worker isolation وpartial fan-out، حد async queue لكل consumer، FIFO shared quotas عبر أنواع الأحداث، EventOutbox compaction مع بقاء payload الحي وحذف payload المؤكد، والتحقق من حذف payload بعد DeleteDurableEvent.
- **التحقق لهذه الدفعة:** لم يُنفذ بناء GPlatformLevel1EventBus أو CTest بعد التغييرات الحالية؛ الاختبارات المذكورة مضافة إلى المصدر فقط ولا أزعم نجاح تشغيلها. لم يتم تشغيل أي GitHub Actions أو workflow.


### مراجعة جذرية إضافية وإصلاحات حوكمة/عزل — 2026-12-20

بعد مراجعة مسارات التنفيذ الفعلية، أضيفت إصلاحات تمنع حالات تجاوز لم تكن مغطاة في اختبارات البنود السابقة:

1. **حدود تعريف المخطط**
   - أصبح EventSchemaDescriptor::Valid() يفرض سقفاً إجمالياً قدره 4 MiB على metadata المخطط كله، وحداً أقصى 8,192 حقلاً و4,096 قيمة enum لكل حقل.
   - السبب الجذري: كانت الحدود السابقة تسمح بعدد كبير من الحقول والقيم، وكل منها قريب من الحد الأقصى، بما قد ينتج descriptor ضخماً يستهلك الذاكرة أو يملأ journal قبل وصول أي event.
   - أضيفت اختبارات رفض enum والـdescriptor المتجاوزين للميزانية.

2. **أولوية قواعد التوجيه المتداخلة**
   - كان EventRouter::Explain يقبل أول قاعدة مطابقة تسمح بالحقول. هذا جعل ترتيب إضافة القواعد قادراً على التأثير في القرار، كما كان يسمح لقاعدة عامة أن تتغلب على قاعدة أضيق.
   - أصبح القرار يختار القواعد الأكثر تحديداً حسب عدد أبعاد النطاق المقيدة، ثم طول partition prefix، ثم حدود schema version. وعند تعادل التحديد، يجب أن تسمح جميع القواعد المتطابقة بالحقول؛ أي تعارض allowlists يؤدي إلى الرفض.
   - أضيفت اختبارات تمنع القاعدة العامة أو القواعد المتعادلة المتعارضة من تمرير حقل غير مسموح.
   - أضيف حد 4,096 اسماً و1 MiB إجمالي لأسماء الحقول في route allowlist لمنع استنزاف الذاكرة بقاعدة واحدة.

3. **سياسة DropOldest**
   - كان DropOldest يحذف أول عنصر غير Critical فقط، حتى لو كان هناك عنصر Background أقل أولوية من High.
   - أصبح يحذف أقدم عنصر من أدنى أولوية غير حرجة أولاً، مع الحفاظ على Critical. أضيف اختبار يثبت بقاء High عند وصول Normal مع امتلاء الطابور بمهام High وBackground.

4. **دورة حياة الاشتراك**
   - أضيف اختبار صريح يثبت أن WaitForIdle لا يعلن الخمول أثناء callback جارٍ، وأن ResetAndWait من داخل callback نفسه يغلق الاشتراك دون deadlock ويعيد false بدلاً من انتظار نفسه.

### حالة الإغلاق والتحقق

- اختبارات regression الجديدة مضافة إلى ملفات الاختبارات التي يدرجها tests/CMakeLists.txt بالفعل.
- لم يتم تشغيل بناء المستودع أو CTest في هذه الدفعة؛ لذلك لا أدعي نجاح compilation أو runtime لهذه التعديلات.
- لم يتم تشغيل أو إعادة تشغيل أو تحفيز أي GitHub Actions أو workflow.
- ما زال timeout الخاص بالاشتراك هو admission timeout وليس وسيلة آمنة لقتل callback C++ عالق. كما أن EventRetryPolicy داخل callback المتزامن ينفذ backoff داخل مسار callback نفسه؛ لا ينبغي وصف ذلك بأنه عزل زمني أو preemption.


- **إصلاح إضافي في EventRouter:** أصبحت كل استعلامات Explain/Allows/AllowsFields تفرض explicit scoped route تلقائياً عندما يكون تصنيف EventContext Confidential أو Restricted؛ لم يعد fallback المحلي قابلاً للاستخدام عبر helper API عند نسيان requireExplicit.
- **حدود إضافية للسياسات:** أضيفت حدود aggregate لبيانات schema وroute allowlists لتفادي تضخم metadata. وأصبحت قواعد التوجيه المتداخلة تحسم بأكثر نطاق تحديداً، مع دمج متحفظ للقواعد المتعادلة.
- **التحقق:** أضيفت اختبارات لهذه الحالات، لكنها لم تُشغّل في هذه الجولة؛ لا يوجد ادعاء build/CTest ناجح. كما أن retry backoff لكل subscription ما زال يحدث داخل dispatch thread، وهو قيد موثق وليس timeout لإيقاف callback.

- **حماية استعادة Schema Registry:** طُبقت ميزانية 4 MiB أثناء فك سجلات الكتالوج نفسها، مع حد 8,192 descriptor fields و4,096 enum values لكل حقل و4,096 consumer entries، قبل reserve/الاحتفاظ بالمصفوفات؛ أي إن التحقق لا يعتمد فقط على EventSchemaDescriptor::Valid بعد فك سجل كبير بالفعل.

- **فحص مكونات معزول بعد الإصلاحات:** جُمعت نسخة مركزة من EventRouter/EventSchema/EventQueue بمترجم C++20 مع `-Wall -Wextra -Wpedantic -Werror` وASan/UBSan. نجحت اختبارات السلوك الخاصة بالـdeny للبيانات الحساسة، وأولوية النطاق الأكثر تحديداً وتعارض allowlists، وحدود schema metadata، وDropOldest حسب أدنى أولوية، وعدم تجويع Background تحت ضخ Critical. هذا harness مكوناتي معزول وليس بناء CMake الكامل للمستودع أو تشغيل CTest، كما أنه لا يغطي EventBus integration أو EventSchemaRegistry journal recovery.
