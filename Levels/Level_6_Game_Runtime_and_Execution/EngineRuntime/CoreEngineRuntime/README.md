# المستوى الأول — نظام النواة والمحرك الأساسي (Core & Engine Runtime)

> **تصنيف إلزامي: Level 1 — Foundational Infrastructure.**
>
> هذا النظام شرط تأسيسي لتشغيل بقية مستويات GPlatform. لا يجوز اعتبار أي مستوى أعلى مستقلاً عنه أو إنشاء دورة تشغيل بديلة تتجاوز عقود النواة.

## لماذا هذا النظام ضروري؟

يمثل Runtime نقطة التجميع التي تحول المكتبات والخدمات المنفصلة إلى تطبيق يعمل بدورة حياة محددة. فهو يحدد متى تُنشأ الأنظمة، ومتى تتهيأ، ومتى تبدأ، وكيف تتلقى التحديثات، وكيف تتوقف وتُحرر مواردها. من دون مالك واضح لدورة الحياة تصبح تهيئة الأنظمة وترتيبها وإيقافها مسؤولية موزعة قد تؤدي إلى استخدام خدمة قبل جاهزيتها أو تحرير مورد ما زال مستخدماً.

## تأثيره في المستويات اللاحقة

- **المحرك والأنظمة التشغيلية:** يوفّر نقطة بدء وتحديث وإيقاف موحدة، وحالة تشغيل يمكن مراقبتها.
- **المحررات وأدوات التأليف:** تعتمد على تهيئة الخدمات المشتركة قبل فتح واجهاتها، وعلى إيقاف منظم يحفظ البيانات ويحرر الموارد.
- **أنظمة المشاهد والعالم والمحاكاة:** تحتاج إلى دورة تحديث مستقرة وترتيب تنفيذ معلوم، وإلى معالجة فشل الأنظمة التابعة.
- **الرسم والصوت والفيزياء والفيديو:** تحتاج إلى أن تكون مواردها وخدماتها جاهزة قبل بدء العمل، وأن تتوقف قبل تحرير الخدمات التي تعتمد عليها.
- **الإضافات:** تحتاج إلى نقطة تسجيل وتهيئة وإيقاف تحكم ملكية الإضافة ومكتباتها الديناميكية.

## المسؤوليات والعقود

1. إدارة حالات دورة الحياة ومنع الانتقالات غير الصالحة.
2. تسجيل الأنظمة وتحديد اعتمادياتها وترتيب تهيئتها وتشغيلها.
3. تنفيذ التحديثات وفق عقد زمني واضح، مع دعم نمط زمني حتمي عندما يكون مفعلاً.
4. التراجع المنظم عند فشل التهيئة، وإيقاف الأنظمة بترتيب عكسي مناسب.
5. توفير الخدمات الأساسية عبر واجهات معلنة، لا عبر وصول عالمي غير مضبوط.
6. توفير سياسة واضحة لعزل الفشل أو إيقاف المحرك، مع تقارير قابلة للفحص.
7. حفظ واستعادة الحالة فقط للأنظمة التي تنفذ عقود الالتقاط والتحقق والاستعادة فعلياً.

## علاقته ببقية أنظمة المستوى الأول

- **Job System:** لتشغيل الأعمال المتوازية وإدارة إيقاف العمال قبل إتلاف الخدمات.
- **Event Bus:** لنقل الإشعارات والأحداث بين الأنظمة دون ربطها مباشرة.
- **Memory & Resources:** لتوفير الذاكرة وإدارة أعمار الموارد.
- **Configuration:** لتحميل الإعدادات والتحقق منها قبل تهيئة الأنظمة.
- **Logging & Diagnostics:** لتسجيل أخطاء التهيئة والتشغيل والإيقاف.
- **Tracing & Profiling:** لقياس مراحل دورة الحياة والتحديث.
- **Subsystem Dependency Graph:** لتحديد ترتيب الاعتماد ومنع بدء نظام قبل متطلباته.

## موضع التنفيذ وحدود التكامل

يتضمن المستودع مكتبة مستقلة تحت `Engine/`، وعقد المحرك في `Engine/include/Engine/Runtime/Engine.hpp` وتنفيذه تحت `Engine/src/Runtime/`. كما توجد طبقة Runtime خاصة بتطبيق GPlatform تحت `src/Core/EngineRuntime.cpp` وواجهات التطبيق تحت `include/GPlatform/Runtime/`. هاتان الطبقتان ليستا اسماً واحداً لتنفيذ واحد؛ يجب توثيق جسر التكامل بينهما صراحةً وعدم افتراض أن وجود إحداهما يعني أن الأخرى تستخدمها.

## قواعد إلزامية للمستويات الأعلى

- لا تنشئ مستوى أعلى حلقة تشغيل أو مدير دورة حياة موازياً يتجاوز Runtime دون قرار معماري موثق.
- لا تستخدم خدمة قبل نجاح تهيئتها.
- لا تحتفظ بمؤشر أو مرجع إلى خدمة بعد انتهاء عمرها.
- لا تتجاهل أخطاء التهيئة أو الإيقاف ولا تعلن نجاحاً شكلياً.
- أي نظام جديد يجب أن يعلن اعتمادياته، وعقد التهيئة والتحديث والإيقاف، وسلوك الفشل.

## بوابة الجاهزية

قبل اعتماد أي مستوى أعلى، يجب إثبات: ترتيب التهيئة، rollback عند الفشل، التحديث، الإيقاف العكسي، عدم تسرب الموارد، والتكامل الحقيقي مع الخدمات التي يعلن Runtime توفيرها. وجود ملف أو واجهة API وحده لا يثبت اكتمال التكامل.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 6 may depend on systems in Level 6 and all lower levels (Levels 1 through 5). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
