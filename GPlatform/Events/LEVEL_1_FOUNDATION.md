# المستوى الأول — نظام الأحداث والاتصالات (Event Bus)

> **تصنيف إلزامي: Level 1 — Foundational Infrastructure.**
>
> Event Bus قناة الاتصال الأساسية بين الأنظمة. تعتمد عليه المستويات الأعلى لتبادل الإشعارات والنتائج دون ربط مباشر بين تفاصيل تنفيذ كل نظام.

## لماذا هو ضروري؟

كلما زاد عدد الأنظمة، أصبح الاتصال المباشر بينها سبباً للتشابك وصعوبة التطوير والاختبار. يتيح Event Bus للمنتج نشر حدث بعقد Typed Event، وللمستهلك الاشتراك فيه دون معرفة تفاصيل المنتج. بذلك يمكن إضافة نظام جديد أو استبداله دون تعديل جميع الأنظمة التي تتفاعل معه، بشرط الحفاظ على مخطط الحدث وعقد التسليم.

## تأثيره في المستويات اللاحقة

- **المشاهد والعالم:** أحداث إنشاء الكيانات وتغيير المشهد وتحميل الموارد وتحديث الحالة.
- **Rendering وAudio:** إشعارات تغيّر الأصول أو الكاميرا أو حالة التشغيل، مع إبقاء أوامر Graphics/Audio الفعلية في مالكيها.
- **Character Creator والمحررات:** إشعارات التعديل والاستيراد والحفظ والتراجع وتغير حالة الأداة.
- **Video/Timeline:** إشعارات التشغيل والإيقاف وتغير المقاطع والاكتمال والأخطاء.
- **Plugins:** نقاط تكامل محددة ومقيدة بمخططات وأذونات واضحة.
- **Diagnostics:** مراقبة أحداث الفشل والتأخير والتسليم دون فرض اعتماد تشخيصي على المنتج.

## المسؤوليات والعقود

1. أحداث typed ومخططات قابلة للتحقق والتطور مع إصدار واضح.
2. اشتراكات ذات عمر معروف، وإلغاء آمن، ومنع استدعاء مستمع بعد انتهاء اشتراكه.
3. توجيه وترشيح وMiddleware بترتيب محدد.
4. نشر متزامن وغير متزامن مع طوابير محدودة وسياسة overflow معلنة.
5. سياسة ترتيب وتسليم وإعادة محاولة وDead Letter موثقة؛ لا تدّعِ exactly-once ما لم يوجد ضمان مثبت.
6. عزل أخطاء المستمعين، وإظهار نتيجة التسليم وفشل التحقق.
7. قواعد thread-safety، وbackpressure، وdrain/stop، وقياسات التأخير والإسقاط.
8. ضوابط أمنية تمنع تمرير أسرار أو بيانات غير مصرح بها عبر الأحداث.

## موضع التنفيذ وحدود مهمة

المكتبة المستقلة هي `GPlatform/Events/`، وواجهاتها العامة في `include/GPlatform/Events/` داخل المجلد، والتنفيذ في `src/`. توثيق README الحالي يذكر typed subscriptions وRAII cancellation والنشر المتزامن وغير المتزامن وطابوراً محدود السعة وسياسات overflow وschema checks وmiddleware وmetrics.

توجد أيضاً واجهات EventBus داخل مكتبة `Engine/`، كما يمتلك تطبيق GPlatform أحداثاً واختبارات تحت `include/GPlatform` و`src` و`tests`. وجود أكثر من تنفيذ لا يعني أنها متصلة تلقائياً. يجب على المعمارية تحديد الواجهة المعتمدة لكل نطاق وتوثيق أي adapter أو bridge فعلي بينها؛ لا تفترض أن الحدث المنشور في مكتبة ما يصل إلى الأخرى.

## علاقته ببقية أنظمة المستوى الأول

Runtime يحدد بدء الحافلة وإيقافها. Job System ينفذ النشر غير المتزامن. Memory يدير عمر الطوابير والحمولات. Configuration يحدد السياسات. Logging يسجل فشل التحقق والتسليم. Tracing يربط الحدث بسياق التتبع. Dependency Graph يضمن جاهزية الناشر والمستهلك قبل تشغيلهما.

## قواعد إلزامية للمستويات الأعلى

- لا تستخدم event payload غير موثق أو غير قابل للتحقق.
- لا تعتمد على ترتيب الأحداث إلا إذا كان عقد التسليم يضمنه صراحةً.
- لا تحتفظ بمؤشرات إلى بيانات حدث بعد انتهاء عمرها ما لم تنقل الملكية أو تنشئ نسخة آمنة.
- لا تنفذ أعمالاً ثقيلة داخل callback متزامن؛ أرسلها إلى Job System عند الحاجة.
- لا تعتبر النشر الناجح دليلاً على أن كل مستهلك نفّذ العمل بنجاح.

## بوابة الجاهزية

تحقق من صحة المخططات، وإلغاء الاشتراكات أثناء النشر، والتزامن، وoverflow، والإيقاف مع أحداث معلقة، وفشل المستمعين، وترتيب middleware، والضغط، واختبارات الضغط والاسترداد. حدود مثل عدم وجود exactly-once أو النقل الدائم/الموزع يجب أن تبقى معلنة بوضوح.

## GPlatform level architecture and canonical placement

- **Canonical system location:** `Levels/` is the sole official home for every system, subsystem, feature module, or future addition that belongs to one of GPlatform's defined level domains. Place it under its owning `Levels/Level_N_.../` directory and module; never create a parallel authoritative implementation elsewhere.
- **Narrow exception:** content may remain outside `Levels/` only when it is genuinely repository-wide infrastructure or project governance/documentation that does not belong to any system/domain represented by the Levels hierarchy. Convenience, historical location, or cross-level consumption alone is not an exception.
- **Dependency direction:** systems may consume same-level systems through explicit acyclic public contracts and all lower-level systems through their published contracts. They must not depend on higher levels.
- **Upward impact:** lower-level contract changes can directly affect higher-level consumers. Record affected consumers, compatibility expectations, migration notes, and verification evidence.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
