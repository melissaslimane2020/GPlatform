# قرارات النطاق والتوافق — Configuration

## DEC-001 — نطاق Profiles محدود عمداً

- **الحالة:** Accepted
- **القرار:** تقتصر Profiles على Global وProject وUser وOrganization.
- **السبب:** نطاقات Resolver التشغيلية مثل Session وTask وRuntime ليست بالضرورة وحدات قابلة للتصدير أو إعادة الاستخدام مثل Profile.
- **الأثر:** لا يجوز الادعاء بأن Profile يغطي جميع طبقات Resolver. توسيع النطاق يتطلب قراراً جديداً واختبارات عزل هوية النطاق.

## DEC-002 — التخزين الموزع خارج مسؤولية الوحدة

- **الحالة:** Accepted
- **القرار:** Configuration يوفر واجهات التخزين المحلي والذاكري، بينما التخزين المركزي والمزامنة وتعارضات الأجهزة مسؤولية provider يقدمه المضيف.
- **الأثر:** لا تعني حقول tenant/organization وجود مزامنة أو multi-tenancy فعلية.

## DEC-003 — دعم Windows وAndroid في المرحلة الحالية

- **الحالة:** Accepted
- **القرار:** يبقى CMake رافضاً لـLinux وmacOS حتى تتوفر backends واختبارات حقيقية.
- **الأثر:** لا تعتبر فروع POSIX الجزئية دعماً معلناً لمنصة كاملة.

## DEC-004 — ملفات cfg القديمة fixtures للترحيل

- **الحالة:** Accepted
- **القرار:** ملفات Development/Editor/Player/Production بصيغة key=value هي fixtures للتوافق، وليست Typed Profiles إنتاجية.
- **الأثر:** يجب تحويلها عبر schema مغلق مسجل لدى التطبيق المضيف قبل تفعيلها.

## DEC-005 — مهلة تطبيق الإعدادات تعاونية

- **الحالة:** Accepted
- **القرار:** لا يقطع المنسق callback متزامناً قسرياً. المستهلكون الجدد يراقبون cancellation token؛ المستهلكون القدامى يخضعون لفحص تجاوز المهلة بعد عودتهم.
- **الأثر:** لا يوجد ضمان hard timeout ما لم ينفذ المستهلك في executor معزول قابل للإيقاف بأمان.

## DEC-006 — عزل سياق المؤسسة والمستأجر

- **الحالة:** Accepted
- **القرار:** يُنشأ ConfigurationService وسياق تخزين منفصل لكل نطاق organization/tenant في وضع الإنتاج. بعد EnableProductionMode يصبح السياق ثابتاً ولا يمكن تبديله.
- **السبب:** RBAC على سياق مشترك قابل للتبديل لا يعزل بيانات tenants إذا كانت القيم مخزنة في مساحة مفاتيح واحدة.
- **الأثر:** Principal يجب أن يصدر من مصدر هوية موثوق ويحمل subject وroles وcorrelation ID. لا تُمرر claims العميل مباشرة إلى ConfigurationPrincipal.

## DEC-007 — المصادقة المفتاحية لملفات الإعدادات

- **الحالة:** Accepted
- **القرار:** FileConfigurationStore يدعم HMAC-SHA256 اختيارياً عبر ConfigurationAuthenticator، ويجب أن يحمي المفتاح مزود ConfigurationSecretProtector باستخدام CSPRNG النظام.
- **السبب:** SHA-256 وحده لا يمنع إعادة كتابة payload وdigest معاً.
- **الأثر:** المضيف مسؤول عن تهيئة ConfigurationAuthenticator وتمريره إلى CreateFileConfigurationStore. الملف الذي يحمل HMAC لا يُقبل دون المصادق الصحيح. لا يجوز اعتبار التخزين غير الموقع مصادقاً بأثر رجعي.

## DEC-008 — النسخ التاريخية عند الحفظ

- **الحالة:** Accepted
- **القرار:** عند ربط ConfigurationBackupRepository عبر SetBackupRepository، ينشئ ConfigurationService نسخة تاريخية قبل حفظ كل Revision جديد.
- **السبب:** الاحتفاظ بنقاط استعادة قابلة للتحقق بدلاً من الاعتماد على ملف .bak واحد.
- **الأثر:** سياسة retention بالعدد تنفذها الوحدة. اعتماد restore وإعادة حفظ المرشح يظل من مسؤولية المضيف عبر مسار مصرح به.

## DEC-009 — Adapter التحرير لا يساوي لوحة UI مكتملة

- **الحالة:** Accepted
- **القرار:** ConfigurationEditorAdapter هو حد التكامل الرسمي لطبقة EditorUI، ويجب أن تستخدمه الواجهة بدلاً من قراءة ملفات التخزين.
- **السبب:** إبقاء UI منفصلة عن persistence والـplatform backends.
- **الأثر:** وجود adapter واختبار عقد لا يثبت اكتمال لوحة Win32 المرئية أو الوصولية؛ تبقى هذه تجربة UI مهمة مستقلة.

## DEC-010 — مصدر ملفات التوافق وسياسة حسم الإعدادات

- **الحالة:** Accepted
- **القرار:** المسار الوحيد لملفات التوافق التشغيلية الأربع هو `Levels/Level_1_Foundation/Configuration/Profiles`. المقارنة التاريخية مع النسخة السابقة في `Config/Profiles` أثبتت تطابق مفاتيح وقيم Development وEditor وPlayer وProduction؛ لم تكن هناك فروق تشغيلية مقصودة تحتاج إلى دمج، والاختلاف اقتصر على التعليقات. تبقى ملفات `.cfg` fixtures لترحيل صيغة key=value، وليست Typed Profiles إنتاجية ولا مصدراً للقيم الافتراضية.
- **القيم الافتراضية:** `ConfigurationRule.default_value` داخل Schema هو المصدر الوحيد للقيمة الافتراضية. لا تُنسخ القيم الافتراضية إلى ملفات Profile لمجرد تكرارها؛ يحتوي ملف التوافق على overrides صريحة فقط.
- **البيئة:** يحدد المضيف البيئة عبر `ConfigurationContext.environment`. تقيد `ConfigurationRule.environments` انطباق القاعدة؛ القائمة الفارغة تعني عدم تقييدها ببيئة. اسم ملف التوافق لا يبدل البيئة تلقائياً ولا يتجاوز سياق المضيف.
- **الأولوية:** يطبق `ConfigurationLayerPrecedence` ترتيباً مركزياً: Defaults=100، Application=200، Environment=300، Organization=400، Tenant=500، Project=600، Workspace=700، User=800، Device=900، Session=1000، Task=1100، Runtime=1200، Policy=1300، وCustom=0 ما لم يحدد المضيف أولوية صريحة. أعلى أولوية تفوز؛ وعند التعادل تحسم هوية المصدر ترتيبياً بصورة حتمية. أي مرشح Enforced يتقدم على المرشحين Overrideable، ثم تحسم الأولوية بين المرشحين Enforced.
- **التحقق والتطبيق:** لا يُفعّل ملف توافق قبل تحويله عبر Schema مغلق والتحقق من الأنواع والقيود والقيم المسموحة والمفاتيح المعروفة وسياق التطبيق. الاستيراد الحديث يمر عبر Preview ثم Commit مرتبط بالمراجعة؛ لا يسمح بقبول قيم غير صالحة أو إسقاطها بصمت.
- **الأثر:** لا يجوز إنشاء دليل إعدادات أو نسخ ملفات التوافق في جذر المستودع أو جعل أي مستهلك يقرأ منه. ملفات Android emulator/profiler JSON في Level 2 ملفات مجال مستقلة وليست نسخاً من ملفات Foundation الأربع.
