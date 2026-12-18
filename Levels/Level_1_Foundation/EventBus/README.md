# GPlatform Events

مكتبة C++20 مستقلة لتمرير الأحداث typed داخل GPlatform.

## الوظائف المنفذة في هذه المرحلة
- اشتراكات typed آمنة تحت قفل سجل الاشتراكات، مع RAII cancellation ومستمع one-shot.
- نشر متزامن، ونشر غير متزامن بطابور محدود السعة وعمّال مملوكين للحافلة.
- سياسة overflow صريحة: RejectNewest لرفض الحدث الجديد، DropOldest لإسقاط أقدم حدث معلّق، أو BlockProducer لحجب المنتج حتى تتوفر سعة.
- مقاييس للطابور: العمق الحالي، السعة، الذروة، المقبول والمرفوض والمسقط، عدد المنتجين الذين انتظروا، وحالة الإغلاق.
- نقاط تحقق schema قابلة للتخصيص، وMiddleware مرتب، ونتائج تسليم صريحة.
- Metrics ذرية ولقطة تشخيصية وحالة إيقاف/drain.
- جدولة إعادة المحاولة الفعلية بمهل متزايدة، مع إلغاء المهام ومؤشرات التنفيذ.
- منفذ تسليم يعيد المحاولة حتى الحد المحدد، ثم يسجل الفشل في Dead Letter؛ يمكن اختيار مخزن داخل الذاكرة أو مخزن دائم.
- سجل أحداث append-only على القرص بصيغة ثنائية وإصدار وسلامة CRC32، مع إعادة تشغيل مرتبة.
- صيغة frame موزعة محدودة الحجم وعقود Transport/Security قابلة للحقن.

## سياسة الضغط الخلفي
تحدد EventBusConfig::queue السعة وسياسة التجاوز. السعة موجبة دائماً، والافتراضي 4096 حدثاً مع RejectNewest.

| السياسة | السلوك عند الامتلاء | النتيجة |
|---|---|---|
| RejectNewest | يحافظ على الموجود ويرفض الحدث الجديد | Push يعيد false ويزداد rejected |
| DropOldest | يزيل أقدم مهمة لم يبدأ تنفيذها ثم يقبل الجديدة | يزداد dropped |
| BlockProducer | ينتظر المنتج حتى تتوفر سعة أو يغلق الطابور | يزداد blockedProducers؛ الإغلاق يوقظ المنتج ويرفضه |

EventQueue::Metrics() لقطة متسقة تحت قفل الطابور. depth وhighWatermark يحسبان المهام المنتظرة فقط ولا يشملان المهام التي سحبها العمال وبدأ تنفيذها. dropped يشمل المهام التي أزيلت بسياسة DropOldest أو ألغيت عند Close(false). الإغلاق مع Close(true) يمنع إدخالات جديدة ويترك العمال يفرغون المهام الموجودة.

## البناء المستقل
```sh
cmake -S Levels/Level_1_Foundation/EventBus -B build/events -DGPLATFORM_EVENTS_BUILD_TESTS=ON
cmake --build build/events
ctest --test-dir build/events --output-on-failure
```

## حدود معلنة
- DeadLetterQueue هي النسخة المحدودة داخل الذاكرة؛ EventDeadLetterStore يقدم تخزيناً دائماً منفصلاً عبر ملف journal مخصص.
- EventDeliveryExecutor ينفذ إعادة المحاولة للـ callback الذي يمرره المستهلك؛ لم يتم ربطه تلقائياً بدورة EventBus::Publish أو PublishAsync بعد.
- EventJournal يسجل بايتات يوفرها المستهلك ولا يقوم وحده بترميز كل أنواع الأحداث أو ترحيل إصدارات المخططات. كما أن flush لا يعادل ضمان الكتابة على وسيط التخزين عند انقطاع الطاقة.
- النقل الموزع لا يحتوي TCP/IPC implementation ولا تشفيراً أو مصادقة جاهزة؛ يلزم حقن Transport وSecurityProvider موثوقين.
- لا يوجد ضمان exactly-once.
- تكامل World وEngineRuntime وResourceManager واختباراتهم يجب أن يكتمل بعد هذه النواة؛ وجود target مستقل لا يثبت أن كل مستهلك في التطبيق يستخدمه.

## GPlatform level architecture and canonical placement
- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within Levels/, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.


## عقد ترتيب الأحداث ودورة حياة الاشتراكات

- يلتقط كل استدعاء `Publish` لقطة مستقلة للاشتراكات الموجودة عند بدء التوزيع. الاشتراك الذي يُنشأ داخل callback لا يستقبل الحدث الجاري، لكنه يصبح مرئياً للنشر المتداخل أو اللاحق.
- يرتب التوزيع المستمعين حسب `EventPriority` تصاعدياً؛ ويحافظ على ترتيب التسجيل عند تساوي الأولوية. لا يفرض النشر المتزامن ترتيب اكتمال عالمياً بين عمليات النشر المستقلة.
- `EventSubscription::Reset` يمنع قبول استدعاءات جديدة فوراً، ولا ينتظر callback سبق قبوله؛ لذلك قد ينتهي callback جارٍ بعد عودة `Reset`.
- يُستهلك مستمع `once` عند قبول استدعائه، لا بعد انتهائه، لمنع استدعائه مرتين عند تزامن الناشرين.
- الإيقاف الخارجي ينتظر callbacks المقبولة مسبقاً حتى تنتهي. إذا استُدعي `Shutdown` من داخل callback، فإنه يعطّل الاشتراكات ويتجاوز انتظار الخمول لتجنب انتظار callback لنفسه؛ وقد تنتهي callbacks المقبولة مسبقاً بعد عودته.
- تنفذ callbacks خارج قفل سجل الاشتراكات وقفل قبول الاستدعاء. ويمنع ذلك عكس ترتيب الأقفال عندما يعيد callback الاشتراك أو يلغي اشتراكاً أو يتفاعل مع الإيقاف.
