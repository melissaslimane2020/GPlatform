# المستوى الأول — نظام الذاكرة والموارد (Memory & Resource Management)

> **تصنيف إلزامي: Level 1 — Foundational Infrastructure.**
>
> لا يمكن للمستويات الأعلى أن تعمل بأمان أو على نطاق واسع من دون سياسة موحدة لتخصيص الذاكرة، وملكية الموارد، وأعمارها، وحدود استهلاكها.

## لماذا هو ضروري؟

كل نظام ينشئ بيانات أو يحتفظ بموارد: meshes، textures، audio buffers، video frames، scene objects، ملفات مستوردة، caches، وبيانات مؤقتة. إذا أدارت كل وحدة الذاكرة والملكية بطريقتها، تظهر تسريبات واستخدام بعد التحرير وتضارب في الميزانيات وصعوبة في معرفة الجهة المسؤولة عن مورد ما. يوفر هذا النظام عقوداً مشتركة للتخصيص والتتبع والحدود وإعادة الاستخدام وإدارة العمر.

## تأثيره في المستويات اللاحقة

- **Rendering:** إدارة textures وbuffers والموارد المرحلية مع التنسيق الصريح مع عمر GPU؛ لا يعني تحرير CPU memory أن GPU انتهى من استخدام المورد.
- **Scene/World:** ملكية واضحة للكيانات والمكونات والموارد المشتركة، ومراجع قوية/ضعيفة أو handles ذات صلاحية يمكن التحقق منها.
- **Character Creator:** إدارة mesh وmorph data ومواد الشخصية وعمليات النسخ والتراجع دون تحرير بيانات ما زالت مستخدمة.
- **Audio/Video:** إدارة buffers والإطارات والذاكرة المؤقتة ضمن ميزانيات لتجنب التوقف أو الاستهلاك غير المحدود.
- **Asset Pipeline:** إعادة استخدام الموارد، والتحقق من صلاحية المراجع، وإدارة cache وعمليات التحميل والإخلاء.
- **Plugins:** تحديد من يخصص ومن يحرر، ومنع عبور حدود ABI بملكية غير متوافقة.

## المسؤوليات والعقود

1. تخصيص aligned ومراقبة الاستهلاك والذروة والتسريبات.
2. ميزانيات عامة وفئوية، ورفض/فشل واضح عند تجاوز الحدود.
3. Arenas خطية ومؤقتة وframe-scoped مع قواعد reset/rewind صريحة.
4. ResourceManager لإدارة التسجيل والمراجع والـhandles وأجيال المعرفات.
5. RAII leases أو آلية ملكية صريحة تمنع الإبطال أثناء الاستخدام.
6. تكامل مع PMR أو allocator adapters عند الحاجة.
7. قواعد thread-safety وthread confinement لكل allocator.
8. فصل عمر موارد CPU عن GPU/driver/decoder، وعدم إعادة استخدام الذاكرة قبل اكتمال المستهلك.
9. تشخيص allocation failures والميزانيات والموارد غير المحررة.

## موضع التنفيذ الحالي

توجد مكتبة EngineMemory المستقلة في `Levels/Level_1_Foundation/MemoryResources/`، وتضم allocators وarenas وResourceManager وhandles/references. كما يحتوي Engine على MemoryManager في `Levels/Level_1_Foundation/MemoryResources/include/Levels/Level_1_Foundation/MemoryResources/` و`Levels/Level_1_Foundation/MemoryResources/src/Memory/`. ويوجد تكامل موارد على مستوى GPlatform Subsystems عبر `GPlatform/Subsystems/integrations/ResourceSubsystemAdapter.*`. هذه نقاط تنفيذ وتكامل مختلفة؛ يجب توثيق المسار الفعلي الذي يستخدمه كل مستهلك وعدم افتراض أن كل نظام يستخدم المكتبة المستقلة تلقائياً.

## علاقته ببقية أنظمة المستوى الأول

Runtime يحدد عمر مدير الذاكرة وترتيب تحريره. Job System يحتاج تخصيصاً آمناً لكل عامل. Event Bus يحتاج إدارة عمر الطوابير والحمولات. Configuration يحتاج تخزين snapshots والقيم. Diagnostics يحتاج buffers محدودة وآمنة. Dependency Graph يحدد متى يجوز إنشاء الموارد التابعة ومتى تحرر.

## قواعد إلزامية للمستويات الأعلى

- لا تستخدم raw pointer كعقد ملكية طويل العمر دون توثيق المالك والعمر.
- لا تحرر مورداً بينما توجد handles/leases أو أعمال غير متزامنة تستخدمه.
- لا تنفذ reset لـArena قبل انتهاء كل المستهلكين من بياناتها.
- لا تفترض أن DoubleBufferedArena يزامن تلقائياً مع GPU fences؛ يجب على المستهلك ضمان اكتمال الاستخدام قبل إعادة التدوير.
- لا تتجاوز الميزانيات بصمت ولا تخفِ فشل التخصيص.
- كل Resource type جديد يجب أن يحدد الإنشاء، والملكية، والمشاركة، والإخلاء، والاسترداد.

## بوابة الجاهزية

اختبر الحدود والميزانيات، والمحاذاة، والتخصيص والتحرير المتزامن، وgeneration handles، وصلاحية المراجع، وعمر leases، وarena rewind، وتسرب الموارد، وحالات نفاد الذاكرة، وتكامل GPU/decoder حيث ينطبق.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
