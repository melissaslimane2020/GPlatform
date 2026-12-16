# المستوى الأول — نظام الاعتماديات (Subsystem Dependency Graph)

> **تصنيف إلزامي: Level 1 — Foundational Infrastructure.**
>
> هذا النظام هو مرجع ترتيب الاعتماد بين الأنظمة. لا يجوز للمستويات الأعلى افتراض ترتيب تشغيل ضمني أو بدء خدمة قبل تهيئة كل متطلب إلزامي لها.

## لماذا هو ضروري؟

مع توسع GPlatform، لا تكفي قائمة تسجيل الأنظمة أو ترتيب إنشائها يدوياً. فمثلاً يحتاج Renderer إلى موارد ونافذة/سياق منصة، وقد يحتاج Editor إلى Runtime وProject Services، وقد تحتاج أنظمة التصدير إلى Timeline وCodec وStorage. إذا لم تُعرّف هذه العلاقات صراحةً، تظهر أخطاء startup متقطعة يصعب إعادة إنتاجها، أو shutdown يحرر dependency قبل المستهلك.

يحوّل Dependency Graph هذه العلاقات إلى بيانات قابلة للتحقق، ويحسب ترتيباً صالحاً للتشغيل، ويكشف الدورات والتبعيات المفقودة أو غير المتوافقة قبل بدء الأنظمة.

## تأثيره في المستويات اللاحقة

- **Rendering/Audio/Physics:** يمنع تشغيلها قبل خدمات المنصة والموارد المطلوبة.
- **Scene/World:** يحدد اعتماد أنظمة المشهد على Runtime وMemory وEvents.
- **Video/Timeline:** يفرض جاهزية التخزين والـcodecs والجدولة قبل التشغيل أو التصدير.
- **Editor/Character Creator:** يحدد ترتيب خدمات المشروع والأصول والمشهد والواجهة.
- **Plugins:** يتحقق من وجود واجهات وإصدارات ومتطلبات قبل تحميل الإضافة.
- **أنظمة المستوى الأعلى المستقبلية:** يتيح إضافة وحدات جديدة دون كتابة ترتيب تشغيل خاص بها في عدة أماكن.

## المسؤوليات والعقود

1. تعريف subsystem identity ونسخته وقيود المنصة والميزات.
2. تعريف required وoptional dependencies بوضوح، مع شروط التوافق.
3. التحقق من التبعيات المفقودة وغير الصالحة وتعارض الإصدارات.
4. اكتشاف الدورات (cycles) ورفض graph غير صالح برسالة مفهومة.
5. إنتاج ترتيب طوبولوجي deterministic عند تساوي المدخلات.
6. تشغيل الأنظمة بترتيب الاعتماد، وإيقافها بالترتيب العكسي.
7. rollback للأنظمة التي نجح تشغيلها عند فشل مرحلة لاحقة.
8. دعم snapshots/diagnostics تبين حالة كل subsystem وسبب عدم جاهزيته.
9. منع التغيير غير المنضبط في graph بعد بدء التشغيل، أو تطبيقه عبر transaction محددة.
10. ربط graph بعقد Runtime؛ فوجود resolver وحده لا يعني أن كل الأنظمة الفعلية مسجلة فيه.

## موضع التنفيذ الحالي

المكتبة المستقلة هي `GPlatform/Subsystems/`. تحتوي الواجهات على DependencyGraphBuilder وDependencyResolver وDependencyValidator وTopologicalSorter وLifecycleOrchestrator وShutdownCoordinator وStartupTransaction، كما يصف README التحقق من الاعتماديات المطلوبة وترتيب التشغيل طوبولوجياً والإيقاف العكسي.

توجد أيضاً آلية اعتماد داخل `Engine/include/Engine/Runtime/Engine.hpp` و`Engine/src/Runtime/`، إضافة إلى أنظمة اعتماد خاصة بالمشهد/الأوامر في التطبيق. هذه الرسوم ليست متطابقة بالضرورة: يجب تحديد نطاق كل Graph، وتوثيق adapter أو دمجها عند الحاجة، وعدم افتراض أن كل subsystem في المستودع مسجل تلقائياً في graph واحد.

## علاقته ببقية أنظمة المستوى الأول

Runtime يستهلك ترتيب التشغيل والإيقاف. Job System لا يبدأ قبل إعداد موارده. Event Bus يجب أن يكون جاهزاً قبل الأنظمة التي تنشر/تستهلك. Memory يسبق الأنظمة التي تخصص منه. Configuration يسبق الأنظمة التي تعتمد على قيمه. Logging وTracing يجب أن يكونا متاحين مبكراً بما يكفي لتسجيل startup والفشل.

## قواعد إلزامية للمستويات الأعلى

- كل نظام جديد يجب أن يعلن dependencies المطلوبة والاختيارية وإصداراتها.
- لا تستخدم ترتيب التسجيل كبديل عن عقد اعتماد صريح.
- لا تتجاهل cycle أو missing dependency أو platform constraint.
- لا تبدأ نظاماً تابعاً قبل نجاح تهيئة متطلباته.
- لا توقف dependency قبل إيقاف جميع الأنظمة التي تعتمد عليها.
- لا تدّعِ أن graph يحكم النظام ما لم يكن مسار startup الفعلي يستدعيه.

## بوابة الجاهزية

اختبر missing dependencies، والدورات، وترتيباً حتمياً، والتبعيات الاختيارية، وفشل startup والrollback، والإيقاف العكسي، وتعارض الإصدارات وقيود المنصة، والتكامل الفعلي مع Runtime. يجب أن تكون هناك قائمة بالأنظمة المسجلة فعلياً، لا مجرد قائمة معمارية مستقبلية.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
