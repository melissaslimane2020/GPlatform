# العقود الفنية — Configuration

> هذه الوثيقة مرجع للعقود الفنية وحدود التنفيذ. لا تعتبر القدرة منفذة لمجرد ورودها في عقد المنتج. الحالة أدناه تصف ما أثبته فحص المصدر على الفرع main وقت آخر تحديث لهذه الوثيقة.

## سجل الحالة الجنائية

| المعرّف | الحالة | العقد أو الحد المثبت |
|---|---|---|
| FBI-01 | Partially Implemented | أضيف Principal وRoleBasedConfigurationPolicy بسياسة deny-by-default وفصل Read/Write/Erase/RevealSecret، وربطت عمليات القيمة العامة وعمليات الأسرار ذات Principal. يتطلب ProductionMode وجود Policy وAuditStore، وتُرفض واجهات Profile/Secret القديمة عند تفعيل السياسة. لم تُربط بعد صلاحيات Apply/Import/Export/Manage بكل مساراتها، ولا توجد بعد واجهات Principal-aware لعمليات Profile. |
| FBI-02 | Partially Implemented | أضيف FileConfigurationAuditStore بكتابة append-only وfsync/_commit، واستعلام وتصدير واحتفاظ، مع principal/org/tenant/action/path/timestamp/result/reason/correlation/revision دون قيم إعدادات. تُسجل محاولات التعديل المرفوضة وعمليات القراءة/كشف السر والتعديلات الناجحة. لا تزال تغطية كل مسارات Profile وقرارات Apply غير مكتملة، كما أن فشل كتابة سجل النجاح اللاحق للنشر يبقى بعد سجل Allowed السابق. |
| FBI-03 | Partially Implemented | تحسن الإنشاء ضد symlink على Android/POSIX؛ إنشاء Windows لا يزال path-based ولا يثبت handle-relative atomicity أو إغلاق TOCTOU. |
| FBI-04 | Partially Implemented | واجهة cancellation تعاونية مضافة؛ callbacks القديمة غير قابلة للقطع القسري. |
| FBI-05 | Partially Implemented | أضيف HMAC-SHA256 مع مقارنة ثابتة الزمن، ومصادق يحمي مفتاحه عبر ConfigurationSecretProtector، وربط التوقيع بإصدار التنسيق ومسار الملف والـpayload. FileConfigurationStore يقبل authenticator اختيارياً ويوقع snapshots ويرفض الملف الموقّع إذا لم يتوفر المصادق. لا يزال تفعيله اختيارياً من المضيف، ولم يصبح إلزامياً لكل مخازن الإنتاج أو لكل provider. |
| FBI-06 | Partially Implemented | أضيف ConfigurationBackupRepository لنسخ snapshots متعددة بإصدارات مستقلة، والتحقق عبر FileConfigurationStore، والاحتفاظ بعدد قابل للضبط، ومعاينة فروقات واستعادة انتقائية/كاملة مرتبطة بـbase revision. CommitRestore يعيد snapshot مرشحاً ولا يحفظه تلقائياً في ConfigurationService؛ كما أن بيانات سبب النسخ/المنشئ وسياسة الاحتفاظ الزمنية ليست مكتملة. |
| FBI-07 | Partially Implemented | أضيف PreviewLegacyFile/CommitImportPreview مع token محفوظ في المستودع وربط base revision، وأضيفت واجهات Service PreviewProfileImport/CommitProfileImport محمية بصلاحية Import وتدقيق. الواجهة القديمة ImportProfileFile تبقى مسار توافق مباشر في وضع التطوير، ولا تزال معاينة صيغ typed JSON العامة تحتاج واجهة مستقلة. |
| FBI-08 | Partially Implemented | أضيف NestedRule متكرر يدعم object properties وrequired ورفض الخصائص غير المعروفة وarray items وuniqueItems وقيود عدد العناصر وحد عمق، مع تحقق recursive وتصدير JSON Schema قياسي. ما زالت فحوص email/uri الحالية heuristic وليست validators معيارية، كما أن قيود القيم العددية/النصية المتداخلة ليست بمستوى قواعد الجذر. |
| FBI-09 | Partially Implemented | `EnableProductionMode()` يفرض owner وcategory وdescription/documentation أو استثناءً معللاً؛ لا يفرض تلقائياً قبل تفعيل وضع الإنتاج. |
| FBI-10 | Deferred by Design | نطاق Profile محصور في Global/Project/User/Organization؛ طبقات Resolver الأوسع لا تعني أن Profile يغطيها. |
| FBI-11 | Not in Scope | الوحدة توفر Memory/File stores محلية؛ التخزين المركزي والمزامنة متعددة الأجهزة مسؤولية provider خارجي غير منفذ هنا. |
| FBI-12 | Partially Implemented | توجد واجهات تحرير ومكونات إعدادات في مستويات أخرى، لكن لا يوجد حتى الآن إثبات كافٍ على adapters تربطها جميعاً بالخدمة الحديثة وعقودها. |
| FBI-13 | Not Implemented | لا يوجد Android instrumentation test مثبت للجسر الحقيقي وKeystore ضمن الاختبارات النشطة. |
| FBI-14 | Deferred | Windows وAndroid فقط؛ Linux/macOS مرفوضتان صراحةً من CMake حتى تكتمل backends واختباراتها. |
| FBI-15 | Legacy Fixtures | ملفات `.cfg` الأربع fixtures ترحيل key=value وليست Typed Profiles إنتاجية. |
| FBI-16 | Implemented (Documentation Split) | فصل رؤية المنتج عن العقود الفنية والقرارات؛ ترقيم العناوين التقنية غير رقمي لتجنب تكرار التسلسل. |

## FBI-01 — التفويض المؤسسي

`ConfigurationPrincipal` يحمل subject وorganization وtenant وcorrelation_id. `RoleBasedConfigurationPolicy` يطبق RBAC صريحاً مع deny precedence ورفضاً افتراضياً ونطاق موارد وقيود مؤسسة/مستأجر. تتطلب `EnableProductionMode()` مزود سياسة ومخزن تدقيق دائم. عمليات Set/Erase/Commit وGetAuthorized، وSetSecret/EraseSecret/GetSecret ذات Principal تمر عبر السياسة. عند تفعيل السياسة تُحجب واجهات القراءة/التعديل القديمة، وتُرفض واجهات Profile والواجهات القديمة للأسرار التي لا تحمل Principal بدلاً من السماح بتجاوز التفويض.

لا يزال الإغلاق جزئياً: صلاحيات Apply/Import/Export/Manage لم تُربط بعد بجميع مسارات الخدمة، وعمليات Profile لا تملك بعد overloads بهوية Principal. لذلك يجب ألا تعتبر هذه المرحلة RBAC مكتملاً لكل API حتى تُستكمل تلك المسارات.

## FBI-02 — سجل التدقيق الدائم

`ConfigurationAuditEvent` منفصل عن أحداث Watcher، ويخزن هوية المنفذ ومؤسسته ومستأجره والفعل والمسار والطابع الزمني والنتيجة والسبب ومعرف الارتباط والمراجعة، دون حقول للقيم القديمة/الجديدة أو الأسرار. `FileConfigurationAuditStore` يضيف سجلات append-only ويزامن الكتابة إلى وسيط التخزين، ويوفر Query وExport وPruneBefore. تتطلب ProductionMode وجود AuditStore. قبل نشر تغيير القيمة يُكتب سجل Allowed؛ وبعد نجاح النشر يُكتب سجل Succeeded. فشل كتابة سجل Allowed يمنع نشر التغيير.

التغطية لا تزال جزئية لعمليات Profile وApply وبعض قرارات الرفض السابقة لمرحلة Commit. كما أن فشل إضافة سجل Succeeded بعد نشر القيمة لا يلغي النشر؛ يبقى سجل Allowed السابق دليلاً على المحاولة المعتمدة. لا تسجل أي قيمة إعداد أو محتوى سر في سجل التدقيق.


## FBI-03 — ضمانات المسارات

التنفيذ الحالي يرفض الروابط عند الإنشاء المتدرج في مسار Android/POSIX باستخدام file descriptors و`openat`/`mkdirat`/`O_NOFOLLOW`. مسار Windows يفحص reparse points عبر handle بعد عمليات إنشاء تعتمد على اسم المسار؛ هذا لا يساوي ضمان إنشاء handle-relative ذرياً، وتبقى مراجعة TOCTOU مطلوبة.

## FBI-04 — عقد مهلة التطبيق

`ConfigurationApplyCancellationToken` يقدم فحصاً تعاونياً للموعد النهائي. يجب على المستهلكين الجدد override لواجهات `PrepareWithCancellation` و`ApplyWithCancellation` وفحص `StopRequested()` أثناء العمل المجزأ. الواجهات القديمة تبقى متوافقة، لكن المنسق لا يستطيع إنهاء callback متزامن عالق. لا توصف المهلة بأنها hard timeout.

## FBI-05 — سلامة البيانات ومصادقة المحتوى

`Integrity::Sha256Hex` ما زال checksum غير مفتاحي لكشف التلف. أضيف `Integrity::HmacSha256Hex` ومقارنة ثابتة الزمن، كما أضيف `ConfigurationAuthenticator` الذي ينشئ مفتاح HMAC عشوائياً ويحفظه فقط بعد حمايته عبر `ConfigurationSecretProtector` (وبالتالي يمكن ربطه بمزود DPAPI أو Android Keystore). يربط المصادق التوقيع بإصدار envelope وmetadata ومسار الملف والـpayload.

يمكن تمرير المصادق كالمعامل الرابع إلى `CreateFileConfigurationStore`. يضيف FileConfigurationStore trailer مصادقة بعد SHA-256، ويتحقق من HMAC قبل قبول payload؛ الملف الموقّع يُرفض إذا لم يتوفر مصادق، والملفات القديمة تُعلّم للترقية عند استخدام مصادق. لا يزال تفعيل هذه الحماية اختيارياً من المضيف؛ لا يُعلن أن كل مخزن إنتاجي يستخدمها تلقائياً. اختبار المصادق يتضمن تعديل payload وإعادة حساب SHA-256 مع إبقاء HMAC القديم، ويجب أن يفشل التحقق.

## FBI-07 — استيراد Profiles

أضيف `ConfigurationProfileStore::PreviewLegacyFile` ليحلل الملف ويتحقق من schema ويعيد الفروقات والتحذيرات دون حفظ، ويخزن snapshot للمعاينة خلف `preview_id` مع `base_revision`. `CommitImportPreview` لا يعتمد المعاينة إذا تغيرت مراجعة المستودع أو استُهلك الرمز. كما توفر الخدمة `PreviewProfileImport` و`CommitProfileImport` مع تفويض Import وتسجيل التدقيق. مسار `ImportProfileFile` القديم يبقى توافقاً مباشراً في وضع التطوير، لذلك لا يزال عقد المعاينة الإلزامية غير مفروض على جميع واجهات الاستيراد.

## FBI-06 — النسخ والاستعادة ذات الإصدارات

`ConfigurationBackupRepository` ينشئ ملفات snapshots مستقلة باسم يتضمن Revision والطابع الزمني، ويعيد تحميل كل مرشح عبر `FileConfigurationStore` للتحقق من سلامة الملف أو HMAC عند تمرير authenticator. يدعم مستودع النسخ سياسة احتفاظ بعدد أقصى من النسخ، وقائمة النسخ، ومعاينة restore، والاستعادة الكاملة أو الانتقائية لمفاتيح محددة. ترتبط المعاينة بـbase revision، ويرفض `CommitRestore` إرجاع مرشح إذا تغيرت النسخة الحالية بعد المعاينة.

`CommitRestore` يعيد `ConfigurationSnapshot` مرشحاً جديداً ولا يكتبه مباشرة إلى `ConfigurationService` أو المخزن الأساسي؛ يجب على المضيف التحقق منه ثم حفظه عبر مسار التطبيق المصرح به. لا تزال metadata الخاصة بالمنفذ وسبب النسخ، وسياسة retention الزمنية، والدمج الانتقائي للـsecret metadata بحاجة إلى استكمال.


