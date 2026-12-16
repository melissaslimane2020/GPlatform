# المستوى الأول — نظام الإعدادات والتكوين (Configuration System)

> **تصنيف إلزامي: Level 1 — Foundational Infrastructure.**
>
> تعتمد بقية المستويات على Configuration للحصول على إعدادات موحدة ومتحقق منها. لا يجوز لكل نظام أن يخترع طريقة مستقلة لقراءة الإعدادات أو حفظها أو حماية أسراره.

## لماذا هو ضروري؟

تحتاج الأنظمة إلى قيم قابلة للتغيير بحسب المنصة والبيئة والمشروع والمستخدم: مسارات الأصول، إعدادات العرض، الصوت، الذاكرة، عدد العمال، سياسات السجل، إعدادات التصدير، وملفات Profiles. يوفر Configuration مصدراً موحداً للقيم مع قواعد أولوية وتحقق وترحيل وحفظ، حتى لا تتحول القيم المتناثرة أو غير الصالحة إلى أعطال وقت التشغيل.

## تأثيره في المستويات اللاحقة

- **Runtime:** يحمّل إعدادات البيئة والمنصة قبل تهيئة الأنظمة ويحدد سياسات التشغيل.
- **Job System:** يحدد عدد العمال والأولويات والحدود والمواعيد.
- **Rendering/Audio/Video:** يحدد الجودة والدقة ومعدلات المعالجة والأجهزة والمسارات.
- **Character Creator/Editor:** يحفظ تفضيلات المستخدم وملفات العمل وإعدادات الأدوات.
- **Asset/Project Systems:** يحدد جذور الملفات ومسارات cache وسياسات الاستيراد والتصدير.
- **Security/Plugins:** يحدد سياسات الثقة والصلاحيات دون كشف الأسرار.

## المسؤوليات والعقود

1. قيم typed ومسارات مفاتيح محددة ومخططات schema قابلة للإصدار.
2. طبقات إعدادات بترتيب أولوية معلن، مثل defaults ثم system ثم project ثم user/session.
3. Profiles قابلة للتبديل مع تحقق قبل اعتمادها.
4. Validation يرفض القيم غير الصالحة برسائل قابلة للتشخيص.
5. Transactions وsnapshots ذات revision لمنع الكتابة الجزئية وتضارب التحديثات.
6. ترحيل متسلسل للإصدارات القديمة مع اختبارات توافق.
7. حفظ ذري واسترداد من الملفات التالفة أو الانقطاع.
8. Watchers/notifications بعمر واضح، دون استدعاءات خطرة أثناء قفل داخلي.
9. حماية الأسرار بمزود منصة موثوق؛ لا يجوز اعتبار serializer العادي تخزيناً مشفراً.
10. عدم تسجيل كلمات المرور أو المفاتيح أو الرموز في logs.

## موضع التنفيذ وحدود أمنية مهمة

المكتبة المستقلة هي `GPlatform/Configuration/`، وتشمل typed values وschema وvalidation وsnapshots وtransactions وlayers وprofiles وmigration وwatchers وواجهات persistence/recovery.

يدعم المستودع adapters لحماية الأسرار حسب المنصة، ومنها Windows DPAPI. لكن README يصرح بأن الحماية تفشل مغلقة على المنصات التي لم يدمج فيها adapter أصلي موثوق؛ كما أن serializer العام ليس تخزيناً مشفراً. لذلك لا تفترض أن كل منصة توفر حماية الأسرار لمجرد وجود الواجهة.

توجد أيضاً إعدادات داخل `Engine/` و`src/Core/`؛ يجب تحديد مصدر الحقيقة وطبقة adapter بين المكتبات بدلاً من وجود مصادر متضاربة للقيمة نفسها.

## علاقته ببقية أنظمة المستوى الأول

Runtime يستهلك الإعدادات قبل startup. Job System يقرأ سياسات الجدولة. Event Bus يقرأ حدود الطوابير. Memory يقرأ الميزانيات. Diagnostics يقرأ مستويات السجل والاحتفاظ والتنقية. Tracing/Profiling يقرأ sampling وسياسات القياس. Dependency Graph قد يستخدم قيود المنصة والميزات لتحديد صلاحية تشغيل subsystem.

## قواعد إلزامية للمستويات الأعلى

- لا تقرأ ملفات الإعدادات مباشرة من كل نظام إذا كان Configuration يملك هذا المفتاح.
- لا تستخدم قيمة قبل التحقق من نوعها ومداها.
- لا تعدل snapshot مشتركة بطريقة غير transactional.
- لا تكسر ملفات المستخدم عند ترقية schema؛ أضف migration واختبارات رجوع/استرداد.
- لا تضع أسراراً في ملفات عامة أو logs أو رسائل أخطاء.
- يجب أن يعلن كل مفتاح مالكه ونوعه وقيمته الافتراضية وحدوده وإصدار schema.

## بوابة الجاهزية

تحقق من أولوية الطبقات، والقيم غير الصالحة، والتحديثات المتزامنة، والحفظ الذري، والاسترداد، والترحيل بين الإصدارات، وتغيير Profiles، وخصوصية الأسرار على كل منصة مستهدفة.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
