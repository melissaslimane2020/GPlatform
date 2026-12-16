# المستوى الأول — خدمات الأساس (Foundation Services)

> **تصنيف إلزامي: Level 1 — Foundational Infrastructure.**
>
> يوفر هذا المستوى خدمات الأساس المشتركة التي تعتمد عليها بقية أنظمة GPlatform. لا يملك هذا المستوى دورة تشغيل المحرك ولا ينشئ مدير دورة حياة أو حلقة تشغيل بديلة.

## لماذا هذه الخدمات ضرورية؟
تقدم طبقة الأساس خدمات عامة ومستقلة مثل الوظائف المتوازية، والأحداث، والذاكرة والموارد، والإعدادات، والتسجيل والتشخيص، والتتبع، وأدوات وصف اعتماديات الأنظمة والتحقق منها. هذه الخدمات تبقى قابلة لإعادة الاستخدام ولا تفرض سياسة تشغيل المحرك.

## المسؤوليات
1. توفير خدمات الوظائف والأحداث والذاكرة والموارد والإعدادات.
2. توفير التسجيل والتشخيص والتتبع وقياس الأداء.
3. تقديم أدوات بناء وفحص مخططات اعتماديات الأنظمة.
4. إعلان العقود العامة وحدود التزامن وملكية الموارد.
5. منع الاعتماد العكسي على أنظمة المستويات الأعلى.

## العلاقة مع Engine Runtime
المالك الوحيد لدورة حياة المحرك — التهيئة والتشغيل والتحديث ومعالجة الفشل والإيقاف وتحرير الموارد — هو:
`Levels/Level_6_Game_Runtime_and_Execution/EngineRuntime/`

يستهلك Engine Runtime خدمات Level 1 وفق واجهاتها العامة. لا يحتوي Level 1 على نسخة تنفيذية بديلة لدورة تشغيل المحرك.

## حدود الملكية
- **Level 1:** خدمات الأساس العامة.
- **Level 6 / EngineRuntime:** دورة تشغيل المحرك وتكامل أنظمة التشغيل والمنصات.
- **Level 6 / أنظمة تشغيل اللعبة:** دورة الجلسة والمحاكاة وقواعد اللعب، وتعمل فوق عقود المحرك.
- **Level 5:** الرسم والعرض وموارد GPU.

## بوابة الجاهزية
يجب أن تكون كل خدمة تأسيسية مستقلة وذات عقد معلن، وأن يمكن استهلاكها من Engine Runtime دون أن تعتمد هي على تفاصيل تنفيذه. لا يعد وجود واجهة أو ملف وحده دليلاً على تكامل تشغيلي.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
