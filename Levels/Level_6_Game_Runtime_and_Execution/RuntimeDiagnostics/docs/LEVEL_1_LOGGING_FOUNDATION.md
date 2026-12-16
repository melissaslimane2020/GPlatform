# المستوى الأول — نظام التسجيل والتشخيص (Logging & Diagnostics)

> **تصنيف إلزامي: Level 1 — Foundational Infrastructure.**
>
> Logging ليس ميزة تجميلية أو نافذة لعرض النصوص؛ إنه وسيلة الرصد الأساسية التي تحتاجها جميع المستويات لفهم ما حدث، وتشخيص الفشل، والتحقق من سلوك التشغيل في بيئات التطوير والإنتاج.

## لماذا هو ضروري؟

الأنظمة المعقدة تعمل عبر خيوط ومكونات متعددة، وقد يقع الفشل بعيداً عن مكان ظهوره. من دون سجل منظم يحمل الزمن والمستوى والسياق والمصدر، يصبح اكتشاف الأخطاء وإعادة إنتاجها والتحقق من أسبابها أمراً تخمينياً. كما أن الكتابة المتزامنة إلى القرص قد تعطل خيوط التشغيل؛ لذلك يلزم مسار غير متزامن مضبوط السعة وسياسات واضحة عند الضغط.

## تأثيره في المستويات اللاحقة

- **Runtime:** يسجل مراحل التهيئة والإيقاف وأسباب فشل الأنظمة والتراجع.
- **Job System:** يسجل الاستثناءات والإلغاء وفشل المهام وانتهاء المواعيد.
- **Event Bus:** يسجل رفض schema وأخطاء المستمعين وفشل التسليم.
- **Memory/Resources:** يسجل نفاد الميزانيات وتسرب الموارد وأخطاء الملكية.
- **Configuration:** يسجل فشل التحقق والترحيل والحفظ والاسترداد دون كشف الأسرار.
- **Rendering/Audio/Video/Editor:** يوفّر سياقاً لتشخيص فشل الأجهزة والاستيراد والتصدير والتشغيل.

## المسؤوليات والعقود

1. سجلات منظمة تحمل timestamp وseverity وcategory/source وحقول سياق.
2. طابور غير متزامن محدود السعة وعامل كتابة مستقل عن خيوط المنتج.
3. سياسة overflow معلنة، مع إحصاءات submitted/dropped/queued/processed.
4. sinks قابلة للتوسعة مع فصل الجمع عن التخزين.
5. تدوير الملفات وسياسة احتفاظ وأرشفة محددة.
6. تنقية الأسرار والبيانات الحساسة قبل التخزين أو التصدير.
7. معالجة أخطاء sink دون recursion غير محدود أو deadlock.
8. Flush وshutdown منظم يحدد مصير السجلات المعلقة.
9. مستويات تشغيل قابلة للضبط من Configuration.
10. واجهة لا تجبر الأنظمة على الاعتماد على نافذة UI أو نظام ملفات بعينه.

## موضع التنفيذ

المسار العام هو `GPlatform/Diagnostics/`. يصف README وجود asynchronous log queue، severity/category filtering، statistics، redaction، pluggable sinks، rotation/retention ومخازن تشخيصية محدودة. الواجهات تحت `include/GPlatform/Diagnostics/Logging/` والتنفيذ الأساسي في `src/Logging/`.

توجد أيضاً Logger داخل `Engine/` و`src/Core/Logger.cpp`. وجود Loggerين لا يثبت أنهما يكتبان إلى backend واحد أو يشاركان سياسة واحدة. يجب تحديد مصدر السجل المعتمد لكل تطبيق، وتوثيق أي adapter حقيقي بين Engine وGPlatform Diagnostics.

## علاقته ببقية أنظمة المستوى الأول

Runtime يحدد بدء logger وإيقافه. Job System يمنع حجب العمال بعمليات I/O. Memory يحدد حدود الطوابير والمخازن. Event Bus قد يرسل إشعارات تشخيصية لكن لا ينبغي أن يكون المسار الوحيد لتسجيل الفشل. Configuration يحدد السياسات. Tracing يضيف ارتباطاً زمنياً وسياقاً أعمق للسجل.

## قواعد إلزامية للمستويات الأعلى

- لا تستخدم printf أو كتابة ملفات مستقلة كبديل دائم عن واجهة التسجيل المعتمدة.
- لا تسجل كلمات مرور أو مفاتيح API أو tokens أو محتوى أسرار المستخدم.
- لا تفترض أن log call تعني أن السجل حُفظ على القرص؛ راجع ضمانات flush والتخزين.
- لا تجعل فشل logger يؤدي إلى انهيار النظام الذي يحاول تشخيصه.
- لا تضع عمليات I/O ثقيلة داخل خيط الواجهة أو خيط frame.
- يجب أن تحتوي رسائل الأخطاء على سياق كافٍ دون تسريب بيانات حساسة.

## بوابة الجاهزية

اختبر الضغط وoverflow، وترتيب/اكتمال flush، وإيقاف العامل، وفشل القرص أو sink، وتدوير الملفات والاحتفاظ، وتنقية الأسرار، وتزامن عدة منتجين، وعدم حدوث deadlock أو recursion.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 6 may depend on systems in Level 6 and all lower levels (Levels 1 through 5). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
