# المستوى الأول — نظام إدارة المهام والخيوط (Job System)

> **تصنيف إلزامي: Level 1 — Foundational Infrastructure.**
>
> تعتمد المستويات اللاحقة على هذا النظام لتنفيذ الأعمال المتوازية بأمان. لا يجوز لكل محرر أو محرك فرعي إنشاء ThreadPool مستقل عشوائياً أو تجاوز قواعد الجدولة والإيقاف المشتركة.

## لماذا هو ضروري؟

تحتاج الأنظمة الحديثة إلى تنفيذ عمليات كثيرة لا ينبغي أن تحجب خيط الواجهة أو خيط التحديث الرئيسي: استيراد الأصول، فك الترميز، بناء البيانات، تحميل المشاهد، تجهيز الموارد، المعالجة الصوتية/المرئية، وتحليل البيانات. يوفر Job System طريقة موحدة لإرسال هذه الأعمال وجدولتها ومزامنتها وإلغائها، مع التحكم في عدد العمال ومراقبة الحمل.

## التأثير في بقية المستويات

- **Rendering وAsset Pipeline:** تجهيز البيانات وتحميل الأصول بالتوازي مع احترام حدود خيوط GPU/Graphics API.
- **Scene وWorld:** تنفيذ مهام التحميل والتحديث والحسابات المستقلة مع الحفاظ على ترتيب الاعتماد.
- **Video/Audio:** جدولة أعمال فك الترميز والمعالجة دون تعطيل الاستجابة، مع احترام مواعيد العمل والقيود الزمنية.
- **Character Creator وأدوات التحرير:** تنفيذ الاستيراد والتحليل وإعادة البناء في الخلفية، ثم تمرير النتائج إلى خيط الواجهة أو الخيط المالك للمشهد بطريقة آمنة.
- **Plugins:** توفير سياسة موحدة للإلغاء والانتظار والإيقاف بدلاً من عمال لا يملك Runtime أعمارهم.

## المسؤوليات والعقود

1. طوابير مهام محلية وعامة، وتوزيع العمل وسحب المهام (Work-Stealing) عند توفره.
2. أولويات واضحة مع ضمان عدم تجويع المهام منخفضة الأولوية.
3. واجهات futures/continuations أو آلية مكافئة لتسليم النتائج والأخطاء.
4. الإلغاء والتعامل مع المواعيد النهائية وإعادة المحاولة وفق سياسة محددة.
5. تحديد سياسة قبول المهام والضغط العكسي (Backpressure) وحدود الطوابير؛ لا تفترض وجود حد سعة أو رفض تلقائي ما لم يكن ذلك موثقاً ومثبتاً في التنفيذ.
6. إيقاف العمال وإكمال/إلغاء المهام وفق سياسة shutdown موثقة، ومنع deadlocks عند الإيقاف من داخل عامل.
7. إحصاءات الطابور، والمهام النشطة والمنجزة والمسحوبة، وزمن الانتظار والتنفيذ.
8. قواعد واضحة لملكية البيانات ومزامنتها وعدم مشاركة موارد غير آمنة بين الخيوط.

## موضع التنفيذ الحالي

توجد واجهات الجدولة في `Engine/include/Engine/Tasks/`، ومنها `TaskScheduler.hpp` و`TaskGraph.hpp`. ويقع ThreadPool في `Engine/include/Engine/Threading/ThreadPool.hpp` وتنفيذه في `Engine/src/Threading/ThreadPool.cpp`. يستخدم TaskScheduler مجمع الخيوط ويعيد استخدام CancellationToken. لذلك يجب قراءة عقود Tasks وThreading معاً وعدم اعتبار مجلد Tasks وحده كل التنفيذ.

## علاقته ببقية أنظمة المستوى الأول

- Runtime يملك دورة حياة العمال ويجب أن يوقفهم قبل تحرير الخدمات التابعة.
- Memory يوفر تخصيصاً آمناً ومحدوداً للمهام والبيانات المؤقتة.
- Event Bus ينقل نتائج المهام أو إشعارات اكتمالها دون اقتران مباشر.
- Logging يسجل الاستثناءات والإخفاقات والإلغاء.
- Tracing يقيس زمن الانتظار والتنفيذ وانتقالات المهام.
- Dependency Graph يحدد ترتيب المهام والأنظمة التي لا يجوز تشغيلها قبل متطلباتها.
- Configuration يحدد عدد العمال والأولويات والحدود وفق ملف الإعدادات والتحقق منه.

## قواعد إلزامية للمستويات الأعلى

- لا تنشئ خيوطاً طويلة العمر خارج سياسة Runtime/Job System دون مبرر وعقد ملكية موثق.
- لا تنفذ عمليات واجهة المستخدم أو عمليات Graphics API على عامل عشوائي.
- لا تشارك mutable state بين العمال دون مزامنة محددة.
- يجب أن تكون كل مهمة قابلة للتتبع، وأن يكون سلوك الإلغاء والفشل معروفاً.
- يجب أن يكون shutdown آمناً وقابلاً للتكرار، وألا يترك عاملاً يستخدم مورداً بعد تحريره.

## بوابة الجاهزية

اختبر Work-Stealing، وعدالة الأولويات، والإلغاء، والمواعيد النهائية، والضغط العكسي، والمهام الفاشلة، وshutdown المتزامن، والمهام التي تطلب الإيقاف من داخل عامل، واختبارات الضغط وThread Sanitizer حيث تتاح. لا تعتبر ذكر ميزة في هذا المستند إثباتاً لوجودها؛ المرجع هو التنفيذ والاختبارات الفعلية.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 6 may depend on systems in Level 6 and all lower levels (Levels 1 through 5). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
