# المستوى الأول — نظام تتبع الأداء (Tracing & Profiling Infrastructure)

> **تصنيف إلزامي: Level 1 — Foundational Infrastructure.**
>
> تحتاج المستويات اللاحقة إلى قياسات موثوقة قبل تحسينها أو اعتمادها للإنتاج. لا يجوز اعتبار الأداء جيداً اعتماداً على الانطباع أو قياس معزول لا يوضح أين صُرف الزمن.

## لماذا هو ضروري؟

يوفر Tracing تسلسلاً زمنياً مترابطاً للعمل عبر الأنظمة والخيوط، بينما يوفر Profiling قياسات مجمعة لمواضع التنفيذ وأزمنتها. من دونهما يصعب تحديد سبب بطء الإطار أو تأخر استيراد أصل أو ازدحام الطوابير أو انتظار مورد. كما أن وجود قياس موحد يسمح بمقارنة الأداء قبل التغيير وبعده، ورصد التراجعات مع نمو المشروع.

## تأثيره في المستويات اللاحقة

- **Runtime:** قياس زمن التهيئة والتحديث والإيقاف ومراحل دورة الحياة.
- **Job System:** فصل زمن الانتظار في الطابور عن زمن التنفيذ، ورصد Work-Stealing والازدحام.
- **Event Bus:** قياس زمن النشر والتوجيه والتسليم والتأخير والإسقاط.
- **Memory/Resources:** رصد الاستهلاك والذروة والتخصيصات؛ يجب عدم الخلط بين counters الذاكرة وCPU profiling.
- **Rendering:** قياس CPU stages ومراحل إعداد المشهد؛ قياس GPU يحتاج أدوات/timers مدعومة ولا ينتج تلقائياً من CPU wall-clock profiler.
- **Video/Audio:** تحديد اختناقات decode/mix/encode ومواعيد التأخير.
- **Editor/Character Creator:** قياس زمن الاستيراد والبناء والعمليات التفاعلية لضمان الاستجابة.

## المسؤوليات والعقود

1. Trace IDs وسياق parent/child وربط spans عبر حدود الأنظمة والخيوط.
2. قياس monotonic clock مع timestamps/مدة لا تتأثر بتغيير ساعة النظام.
3. RAII scopes أو آلية مضمونة لإنهاء span حتى عند مسارات الفشل.
4. قياسات CPU scopes ومجاميع count/total/min/max/mean، مع تعريف واضح لما تقيسه.
5. Sampling وحدود ذاكرة/حجم بيانات trace لتجنب تأثير الرصد نفسه.
6. Export بصيغة قابلة للتحليل مثل Chrome Trace، مع المحافظة على أسماء وحقول مستقرة.
7. فصل قياس CPU عن GPU وعن memory allocations وعن زمن I/O.
8. قياسات إطار ومشهد متخصصة مثل SceneProfiler مع بيان دقة القياس وحدوده.
9. إتاحة تعطيل أو تخفيض مستوى القياس في الإنتاج دون تغيير سلوك النظام الوظيفي.
10. عدم السماح لخطأ في tracing بأن يعطل العملية المقاسة.

## موضع التنفيذ وحدود القياس

المكتبة العامة هي `GPlatform/Diagnostics/`، وتضم واجهات Tracing وProfiling وتصدير Chrome Trace. يذكر README أن Profiler الحالي يقيس CPU wall-clock duration؛ ولا يثبت ذلك وجود GPU timer أو hardware-counter profiler أو memory-allocation profiler.

توجد كذلك واجهات `Engine/include/Engine/Diagnostics/Trace.hpp` و`Profiler.hpp`، كما يوجد `SceneProfiler` ضمن `include/GPlatform/Scene/`. يجب توثيق أي تكامل بينها فعلياً وعدم دمج نتائجها أو افتراض وحدة الساعة/المعنى دون عقد واضح.

## علاقته ببقية أنظمة المستوى الأول

Runtime يحدد lifecycle لخدمات القياس. Job System يوفر نقاط instrumentation حول الطوابير والتنفيذ. Event Bus يمرر trace context أو EventTrace عند التكامل. Memory يوفر أرقام تخصيص موثوقة. Configuration يحدد sampling والسياسات. Logging يربط الأخطاء بسياق trace عند توفره. Dependency Graph يسمح بقياس مراحل startup حسب ترتيب الاعتماد.

## قواعد إلزامية للمستويات الأعلى

- لا تسمِّ CPU timing قياساً للـGPU.
- لا تعتبر الذاكرة التقديرية قياساً فعلياً لكل موارد النظام أو VRAM.
- لا تجمع spans من ساعات أو وحدات مختلفة دون تحويل موثق.
- لا تسجل بيانات شخصية أو أسراراً ضمن trace attributes.
- يجب أن يكون overhead معروفاً وقابلاً للقياس، وأن تكون الطوابير محدودة.
- كل نظام جديد يجب أن يحدد نقاط القياس المهمة ومعنى كل metric.

## بوابة الجاهزية

اختبر nesting والـparent-child، والتزامن بين الخيوط، وsampling، وحدود الذاكرة، وصحة export، ودقة الساعة، وتأثير overhead، وارتباط الأخطاء بالسياق. يجب قياس GPU/VRAM بأدوات GPU المناسبة لا باستنتاجات CPU profiler.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
