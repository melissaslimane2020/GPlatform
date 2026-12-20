# العقود الفنية — Configuration

> هذه الوثيقة مرجع للعقود الفنية وحدود التنفيذ. لا تعتبر القدرة منفذة لمجرد ورودها في عقد المنتج. الحالة أدناه تصف ما أثبته فحص المصدر على الفرع main وقت آخر تحديث لهذه الوثيقة.

## سجل الحالة الجنائية

| المعرّف | الحالة | العقد أو الحد المثبت |
|---|---|---|
| FBI-01 | Partially Implemented | أضيف Principal وRoleBasedConfigurationPolicy بسياسة deny-by-default وفصل Read/Write/Erase/Apply/Import/Export/Manage/RevealSecret/ReadAudit/ExportAudit. تتطلب كتابة السر Write وApply، وحذفه Erase وApply، وكشفه RevealSecret؛ أضيفت تعريفات SetSecret/GetSecret/EraseSecret ذات Principal مع تدقيق محاولات القراءة المسموحة والمرفوضة دون قيم، بينما تظل واجهات string-principal للتطوير فقط وممنوعة عند وجود Policy أو ProductionMode، وعمليات Profile الجديدة بـImport، وقراءة سجل النسخ بـRead، وإنشاء/معاينة/اعتماد الاستعادة بـManage مع Write/Erase وApply لكل مفتاح متأثر. يتطلب ProductionMode أن يعلن Policy صراحةً IsFailClosed()، وأن يعلن AuditStore الديمومة عبر IsDurable؛ القدرة IsFailClosed غير افتراضية وغير قابلة للتجاوز polymorphically؛ لا يستطيع مزود مخصص منح نفسه هذه الصفة، ولا يحملها إلا RoleBasedConfigurationPolicy الذي ينشئها عبر constructor خاص، وتُرفض الواجهات القديمة التي لا تحمل Principal. يُقفل سياق organization/tenant بعد bootstrap؛ يجب استخدام service/store منفصل لكل tenant وعدم تبديل السياق على خدمة مشتركة. تتطلب كل عملية Principal subject وcorrelation_id غير فارغين، ويعيد Authorize الرفض عند غياب أي منهما؛ وتختبر مصفوفة التفويض أيضاً رفض SetSecret/GetSecret/EraseSecret القديمة ذات string principal بعد إعداد Policy أو ProductionMode، ويجب أن يصدر المضيف الأدوار والهوية من مصدر موثوق. لا تزال واجهات Profile export/manage/compare وعمليات Apply المستقلة بحاجة إلى overloads وسياسات موحدة. |
| FBI-02 | Partially Implemented | أضيف FileConfigurationAuditStore بكتابة append-only (مع إعادة كتابة محكومة عند retention) وfsync/FlushFileBuffers، واستعلام وتصدير واحتفاظ، مع principal/org/tenant/action/path/timestamp/result/reason/correlation/revision دون قيم إعدادات. تُسجل محاولات التعديل المرفوضة وعمليات القراءة/كشف السر والتعديلات الناجحة؛ وتُسجل عمليات secret read المسموحة والمرفوضة دون قيم، ويُحجب الكشف إذا فشل سجل التدقيق السابق للقراءة. لا تزال تغطية كل مسارات Profile وقرارات Apply غير مكتملة، كما أن فشل كتابة سجل النجاح اللاحق للنشر يبقى بعد سجل Allowed السابق؛ ويجب أن يبني المضيف Principal من مصدر هوية موثوق، لا من claims يرسلها العميل. |
| FBI-03 | Partially Implemented | تحسن الإنشاء ضد symlink على Android/POSIX؛ إنشاء Windows لا يزال path-based ولا يثبت handle-relative atomicity أو إغلاق TOCTOU. |
| FBI-04 | Partially Implemented | واجهة cancellation تعاونية مضافة؛ callbacks القديمة غير قابلة للقطع القسري. |
| FBI-05 | Partially Implemented | أضيف HMAC-SHA256 مع مقارنة ثابتة الزمن، ومصادق يولد المفتاح من CSPRNG النظام ويحميه عبر ConfigurationSecretProtector، وربط التوقيع بإصدار التنسيق ومسار الملف والـpayload. FileConfigurationStore يقبل authenticator اختيارياً في التطوير، لكن ConfigurationService يرفض ProductionMode إذا كان مخزن الملفات أو BackupRepository غير مصادق بمفتاح مهيأ. تبقى providers المخصصة مسؤولة عن إعلان متطلبات سلامة المحتوى عبر واجهة القدرات. |
| FBI-06 | Partially Implemented | أضيف ConfigurationBackupRepository لنسخ snapshots متعددة بإصدارات مستقلة، والتحقق عبر FileConfigurationStore، والاحتفاظ بعدد قابل للضبط، ومعاينة فروقات واستعادة انتقائية/كاملة مرتبطة بـbase revision. يمكن ربطه بالخدمة عبر SetBackupRepository؛ عندها ينشئ Save نسخة تاريخية قبل حفظ كل Revision جديد. أضيفت واجهات ListBackupSnapshots وCreateBackupSnapshot وPreviewBackupRestore وCommitBackupRestore بصلاحيات Read/Manage، ويطبق CommitBackupRestore الفروقات عبر Transaction تتطلب Write/Erase وApply لكل مفتاح. تظل بيانات سبب النسخ/المنشئ وسياسة الاحتفاظ الزمنية غير مكتملة، كما أن الحفظ النهائي بعد restore يظل خطوة Save مستقلة. |
| FBI-07 | Partially Implemented | أضيف PreviewLegacyFile/CommitImportPreview مع token محفوظ في المستودع وربط base revision، وأضيفت واجهات Service PreviewProfileImport/CommitProfileImport محمية بصلاحية Import وتدقيق. الواجهة القديمة ImportProfileFile تبقى مسار توافق مباشر في وضع التطوير، ولا تزال معاينة صيغ typed JSON العامة تحتاج واجهة مستقلة. |
| FBI-08 | Partially Implemented | أضيف NestedRule متكرر يدعم object properties وrequired ورفض الخصائص غير المعروفة وarray items وuniqueItems وقيود عدد العناصر وحد عمق، مع تحقق recursive وتصدير JSON Schema قياسي. ما زالت فحوص email/uri الحالية heuristic وليست validators معيارية، كما أن قيود القيم العددية/النصية المتداخلة ليست بمستوى قواعد الجذر. |
| FBI-09 | Partially Implemented | `EnableProductionMode()` يفرض owner وcategory وdescription/documentation أو استثناءً معللاً؛ لا يفرض تلقائياً قبل تفعيل وضع الإنتاج. |
| FBI-10 | Deferred by Design | نطاق Profile محصور في Global/Project/User/Organization؛ طبقات Resolver الأوسع لا تعني أن Profile يغطيها. |
| FBI-11 | Not in Scope | الوحدة توفر Memory/File stores محلية؛ التخزين المركزي والمزامنة متعددة الأجهزة مسؤولية provider خارجي غير منفذ هنا. |
| FBI-12 | Partially Implemented | أضيف EngineRuntime GPlatformConfigurationAdapter لربط ConfigStore القديم بخدمة Foundation عبر Principal-aware Read/Write/Apply، وأضيف EditorUI ConfigurationEditorAdapter للبحث والتصفية والقراءة والتعديل وكشف الأسرار ومعاينة Profiles وسجل التدقيق، وربط بـEditorPanels واختبارات تكامل. لا تزال واجهة Win32 المرئية نفسها تحتاج لوحة إعدادات فعلية، كما لم تُنفذ بعد adapters مستقلة لمستهلكي Project وRendering وDependencyGraph وAndroid lifecycle. |
| FBI-13 | Partially Implemented | أضيف Android instrumentation suite في مشروع AndroidApplicationTemplate لاختبار ConfigurationSecretBridge مباشرةً مع AndroidKeyStore الحقيقي: AES-GCM round-trip، مسح buffer الإدخال، فك envelope تاريخي V1 بعد انتقال الكتابة إلى V2 باستخدام aliases معزولة لا تلمس مفاتيح التطبيق، tampering، alias غير معروف/مفقود، وحذف مفتاح الاختبار. أضيف CTest للتحقق من تطابق نسخة Java الموزعة في قالب التطبيق مع المصدر القانوني للوحدة. لم يُثبت بعد تشغيل الاختبار على جهاز/محاكي، كما أن اختبار عبور JNI بين ProtectSecret/UnprotectSecret والجسر لم يُضف بعد؛ لذلك لا يُعلن اكتمال المسار الأصلي. |
| FBI-14 | Deferred | Windows وAndroid فقط؛ Linux/macOS مرفوضتان صراحةً من CMake حتى تكتمل backends واختباراتها. |
| FBI-15 | Legacy Fixtures | ملفات `.cfg` الأربع fixtures ترحيل key=value وليست Typed Profiles إنتاجية. |
| FBI-16 | Implemented (Documentation Split) | فصل رؤية المنتج عن العقود الفنية والقرارات؛ ترقيم العناوين التقنية غير رقمي لتجنب تكرار التسلسل. |

## FBI-01 — التفويض المؤسسي

`ConfigurationPrincipal` يحمل subject وorganization وtenant وcorrelation_id. `RoleBasedConfigurationPolicy` يطبق RBAC صريحاً مع deny precedence ورفضاً افتراضياً ونطاق موارد وقيود مؤسسة/مستأجر. `ConfigurationPolicy::IsFailClosed()` غير virtual ولا يمكن لمزود مخصص تزويره؛ constructor منح القدرة خاص بصداقة RoleBasedConfigurationPolicy فقط. لذلك لا يقبل `EnableProductionMode()` أي مزود سياسة مخصص، حتى لو أعاد Authorize السماح للجميع. تتطلب `EnableProductionMode()` مزود سياسة ومخزن تدقيق دائم. عمليات Set/Erase/Commit وGetAuthorized، وSetSecret/EraseSecret/GetSecret ذات Principal تمر عبر السياسة. عند تفعيل السياسة تُحجب واجهات القراءة/التعديل القديمة، وتُرفض واجهات Profile والواجهات القديمة للأسرار التي لا تحمل Principal بدلاً من السماح بتجاوز التفويض.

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

## FBI-08 — Schema المركب والصيغ

ConfigurationNestedRule يصف خصائص object المتداخلة وrequired، ورفض الحقول غير المعروفة، وarray items، وuniqueItems، والحد الأدنى/الأقصى لعدد العناصر، وحد العمق. ينفذ ConfigurationValidator التحقق recursive قبل قبول القيمة، ويصدر serializer حقول properties وrequired وitems وuniqueItems في JSON Schema. لا تزال فحوص email وuri heuristic وليست تحققاً معيارياً، كما أن القيود المتداخلة لا تشمل بعد كل حدود النص/الأرقام الموجودة في ConfigurationRule.

## FBI-09 — عقد Metadata الإنتاجي

على bootstrap الإنتاجي استدعاء EnableProductionMode() بعد تسجيل schema وMetadata وقبل قبول عمليات runtime. يفحص العقد owner وcategory وdescription/documentation، ويسمح باستثناء فقط عند وجود production_exception معلل. بعد التفعيل تصبح schema definitions وunknown-key policy وموفرا policy/audit غير قابلة للاستبدال عبر واجهات الإدارة القديمة. لا يزال فرض owner قبل التفعيل غير تلقائي؛ تقع مسؤولية استدعاء فحص الإنتاج على bootstrap.

## FBI-10 — نطاق Profiles

ConfigurationScope يقتصر على Global وProject وUser وOrganization. طبقات Tenant/Workspace/Device/Session/Task في Resolver ليست نطاقات Profile. أي توسيع مستقبلي يجب أن يضيف scope identity ويختبر عزل tenant والتفويض والوراثة والتحميل.

## FBI-11 — التخزين المؤسسي والموزع

MemoryConfigurationStore وFileConfigurationStore هما موفرا الوحدة. لا توجد هنا مزامنة أو تعارضات موزعة أو مخزن مركزي متعدد المستأجرين. على المضيف ربط provider خارجي موثق عند الحاجة، وعدم استنتاج التخزين المركزي من حقول tenant أو organization في السياق.

## FBI-12 — تكاملات المستهلكين وطبقة التحرير

أضيف Engine::GPlatformConfigurationAdapter في Level 6 لربط Engine::ConfigStore القديم بالخدمة الحديثة. التحميل يستخدم GetAuthorized، والكتابة تجمع التغييرات في Transaction واحدة ثم تستدعي Commit بهوية Principal؛ التحويلات typed ومحددة في Binding، وتُرفض القيم غير الصالحة قبل أي Commit.

أضيف GPlatform::Editor::ConfigurationEditorAdapter في Level 10. يوفر Search/Filter لبيانات schema المصرح بها، وقراءة وتعديل القيم، وكشف الأسرار بصلاحية منفصلة، ومعاينة واعتماد استيراد Profile، والاستعلام عن Audit. يرتبط بـEditorPanels عبر AttachConfigurationService، ويُبنى ويرتبط مباشرة بهدف GPlatform::Configuration؛ لا يصل إلى ملفات التخزين مباشرة. توجد اختبارات عقد مستقلة في EngineRuntime وEditorUI.

هذا لا يعني اكتمال تجربة المستخدم: لم تُنشأ بعد لوحة Win32 مرئية كاملة لإدارة الإعدادات (قائمة/محرر/فلاتر/مقارنة/إمكانية وصول)، ولم تُربط كل وحدات Project وRendering وDependencyGraph وAndroid بجسور مستقلة. يجب اعتبار FBI-12 جزئياً حتى تضاف تلك التكاملات وتُختبر على دورة حياة التطبيق الفعلية.

## FBI-13 — Android Keystore

اختبارات TestSecretProtector واختبارات Windows لا تثبت صحة JNI أو AndroidKeyStore. لا يُعلن اكتمال التحقق على Android قبل إضافة host حقيقي واختبارات instrumentation على API levels محددة تشمل initialize/shutdown، التشفير وفك التشفير، tampering، alias/key failures، والترقية وسياسة النسخ الاحتياطي.

## FBI-14 — المنصات

CMake يرفض غير Windows وAndroid عمداً. لا تُعد فروع POSIX الجزئية دعماً لـLinux/macOS. إضافة منصة جديدة تتطلب backend لمسارات الخصوصية والحماية والتخزين واختبارات بناء وتشغيل ومصفوفة منصات محدثة.

## FBI-15 — ملفات Profiles النموذجية

الملفات في Profiles/*.cfg هي fixtures بصيغة key=value لاختبار التوافق والترحيل. لا تفعّلها كتكوين إنتاجي. يجب على التطبيق المضيف تسجيل schema مغلق يعرّف كل مفتاح ونوعه وحدوده ومالكيه قبل تحويلها إلى Typed Profile.

## FBI-16 — حوكمة الوثائق

README.md يحدد رؤية المنتج ومبادئه. هذه الوثيقة تحدد العقود الفنية وحدودها وحالتها. DECISIONS.md يسجل قرارات النطاق والتوافق. لا تُستخدم هذه الوثائق كسجل زمني لكل commit؛ سجل Git هو تاريخ التغييرات، ويضاف changelog فقط عند إصدار منتج.


## 5.1 حدود الواجهات العامة وفصل التنفيذ

- الواجهات العامة تعرض أنواع البيانات والعقود والتواقيع فقط؛ يجب أن يكون التنفيذ غير القالبي في ملفات مصدر مترجمة ضمن هدف المكتبة.
- نُقل تنفيذ `ConfigurationResolver` إلى `src/Core/ConfigurationResolver.cpp`، مع إبقاء `ConfigurationLayerPrecedence` دالة `constexpr` عامة للحفاظ على التوافق وقت الترجمة.
- نُقل تنسيق الاعتماديات ودورة Prepare/Apply/Rollback وعمليات `ConfigurationApplyTicket` إلى `src/Apply/ConfigurationApply.cpp`. تبقى واجهات المستهلك وCancellationToken في الرأس لأنها عقود تمديد.
- أصبح `ConfigurationProfileStore.hpp` واجهة PIMPL صغيرة؛ توجد الحالة الداخلية والترميز والتحقق والترحيل والاستيراد والمعاينة والحفظ في `src/Profiles/ConfigurationProfileStore.cpp`. تبقى الأنواع العامة `Change` و`ImportPreview` و`Migration` معلنة في الرأس.
- أي إضافة مستقبلية إلى هذه المكونات يجب أن تحافظ على الفصل نفسه، وألا تعيد إدراج منطق التخزين أو التنسيق أو traversal في رأس عام إلا إذا كان قالباً أو constexpr أو عقد تمديد ضرورياً.

## 5.2 حدود محو الأسرار في الذاكرة

- `ConfigurationSecretValue` غلاف RAII غير قابل للنسخ؛ النقل يمسح حالة المصدر، والتدمير يمسح القيمة المملوكة، كما تمسح `SecureErase` القيم المركبة recursively.
- يجب على المستهلك تمرير `Reveal()` مباشرة إلى عملية موثوقة قصيرة العمر، وعدم تسجيله أو التقاطه أو تخزينه أو نسخه إلى كائن طويل العمر. المثال القابل للبناء هو `Documentation/Examples/SecretHandling.cpp`.
- اختبارات `ConfigurationSecretStorageTests.cpp` تتحقق من عدم قابلية النسخ، وتنظيف حالة المصدر بعد النقل، والمسح المتداخل، وحجب الأحداث واللقطات والملفات.
- لا يدعي العقد إمكانية محو نسخ plaintext التي ينشئها المستهلك أو مكتبة نظام خارج ملكية الغلاف؛ تلك النسخ تتطلب إدارة عمر ومسحاً صريحاً لدى الجهة التي أنشأتها. كما لا يُعد `Reveal()` حاجزاً يمنع النسخ؛ إنه حد كشف واضح فقط.

## 5.3 فصل التوافق القديم عن المنتج الحديث

- ملفات `Legacy/Archive` مستبعدة من أهداف المكتبة والاختبارات النشطة، ولا يجوز إعادة ربطها كحل سريع.
- التوافق القديم مسموح فقط عبر قارئات/مهاجرات حديثة تقرأ الصيغ التاريخية إلى أنواع الخدمة الحالية، مع اختبارات ضمن `Compatibility` ومصفوفة الاختبارات.
- أمثلة `key=value` القديمة تبقى مدخلات ترحيل؛ لا تُعامل على أنها Profiles typed حديثة أو عقد API مستقل.

## 5.4 دلالة مصفوفة الاختبارات

- يظل `Tests/TEST_MATRIX.md` المرجع الوحيد لتصنيف مصادر الاختبار. يجب أن يقابل كل صف Active هدفاً مسجلاً في `Tests/CMakeLists.txt`؛ ملفات Archive لا تدخل في التغطية.
- عدد ملفات الاختبار ليس مقياساً للتغطية. تُراجع الحالات وال assertions وحدود المنصة والتكامل في كل مصدر، وتضاف اختبارات مستقلة عند وجود فجوة سلوكية أو منصة غير ممثلة.
- إضافة مصدر اختبار أو نقله أو أرشفته تستلزم تحديث المصفوفة وCMake في التغيير نفسه. لا يجوز إعلان نجاح اختبار لم يُشغّل فعلياً.
