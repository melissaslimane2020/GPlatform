# العقود الفنية — Configuration

> هذه الوثيقة مرجع للعقود الفنية وحدود التنفيذ. لا تعتبر القدرة منفذة لمجرد ورودها في عقد المنتج. الحالة أدناه تصف ما أثبته فحص المصدر على الفرع main وقت آخر تحديث لهذه الوثيقة.

## سجل الحالة الجنائية

| المعرّف | الحالة | العقد أو الحد المثبت |
|---|---|---|
| FBI-01 | Partially Implemented | أضيف Principal وRoleBasedConfigurationPolicy بسياسة deny-by-default وفصل Read/Write/Erase/RevealSecret، وربطت عمليات القيمة العامة وعمليات الأسرار ذات Principal. يتطلب ProductionMode وجود Policy وAuditStore، وتُرفض واجهات Profile/Secret القديمة عند تفعيل السياسة. لم تُربط بعد صلاحيات Apply/Import/Export/Manage بكل مساراتها، ولا توجد بعد واجهات Principal-aware لعمليات Profile. |
| FBI-02 | Partially Implemented | أضيف FileConfigurationAuditStore بكتابة append-only وfsync/_commit، واستعلام وتصدير واحتفاظ، مع principal/org/tenant/action/path/timestamp/result/reason/correlation/revision دون قيم إعدادات. تُسجل محاولات التعديل المرفوضة وعمليات القراءة/كشف السر والتعديلات الناجحة. لا تزال تغطية كل مسارات Profile وقرارات Apply غير مكتملة، كما أن فشل كتابة سجل النجاح اللاحق للنشر يبقى بعد سجل Allowed السابق. |
| FBI-03 | Partially Implemented | تحسن الإنشاء ضد symlink على Android/POSIX؛ إنشاء Windows لا يزال path-based ولا يثبت handle-relative atomicity أو إغلاق TOCTOU. |
| FBI-04 | Partially Implemented | واجهة cancellation تعاونية مضافة؛ callbacks القديمة غير قابلة للقطع القسري. |
| FBI-05 | Not Implemented | SHA-256 يكتشف التلف فقط ولا يصادق على الأصالة؛ لا يوجد HMAC موصول بمفتاح محمي في هذا العقد. |
| FBI-06 | Not Implemented | الاستعادة الحالية محصورة في primary ونسخة `.bak` المجاورة. |
| FBI-07 | Not Implemented | لا توجد معاينة Import مستقلة مرتبطة بمعرف/Revision قبل commit. |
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

## FBI-05 — سلامة البيانات مقابل الأصالة

`Integrity::Sha256Hex` checksum غير مفتاحي. يكشف التلف العرضي عندما لا يعيد المهاجم حسابه، لكنه لا يمنع إعادة كتابة payload وإنتاج digest جديد. لا تعتمد عليه كدليل tamper authentication. المصادقة المفتاحية تتطلب مفتاحاً محمياً ومزوداً فعلياً وربط MAC بإصدار التنسيق والبيانات الوصفية.

## FBI-06 — الاستعادة

واجهة `ConfigurationRecovery` الحالية تقبل النسخة المجاورة `primary + ".bak"` فقط. لا تدعي هذه الوحدة وجود تاريخ نسخ متعدد أو retention أو restore preview أو selective restore.

## FBI-07 — استيراد Profiles

`ImportProfileFile` مسار ترحيل legacy ينتهي بالكتابة إلى repository. لا تستخدمه كواجهة استيراد ذات موافقة مسبقة؛ لا يوجد حالياً Preview token مربوط بمراجعة الملف وRevision للمستودع.

## FBI-08 — Schema المركب والصيغ

`ConfigurationNestedRule` يصف خصائص object المتداخلة وrequired، ورفض الحقول غير المعروفة، وarray items، وuniqueItems، والحد الأدنى/الأقصى لعدد العناصر، وحد العمق. ينفذ `ConfigurationValidator` التحقق recursive قبل قبول القيمة، ويصدر serializer حقول `properties` و`required` و`items` و`uniqueItems` في JSON Schema. لا تزال فحوص `email` و`uri` heuristic وليست تحققاً معيارياً، كما أن القيود المتداخلة لا تشمل بعد كل حدود النص/الأرقام الموجودة في `ConfigurationRule`.


## FBI-09 — عقد Metadata الإنتاجي

على bootstrap الإنتاجي استدعاء `ConfigurationService::EnableProductionMode()` بعد إعداد المخطط وقبل قبول تغييرات التشغيل. هذا الفحص يرفض القاعدة التي لا تحتوي owner وcategory ووصفاً أو documentation، ما لم تحمل `production_exception` غير فارغة تشرح الاستثناء. بعد التفعيل، يرفض `Define` القواعد الجديدة غير المكتملة. وضع التطوير لا يفرض هذا العقد لتبقى fixtures والاختبارات القديمة قابلة للبناء.

## FBI-10 — نطاق Profiles

`ConfigurationScope` يقتصر على Global وProject وUser وOrganization. طبقات Tenant/Workspace/Device/Session/Task في Resolver ليست نطاقات Profile. أي توسيع مستقبلي يجب أن يضيف scope identity ويختبر عزل tenant والتفويض والوراثة والتحميل.

## FBI-11 — التخزين المؤسسي والموزع

`MemoryConfigurationStore` و`FileConfigurationStore` هما موفرا الوحدة. لا توجد هنا مزامنة أو تعارضات موزعة أو مخزن مركزي متعدد المستأجرين. على المضيف ربط provider خارجي موثق عند الحاجة، وعدم استنتاج التخزين المركزي من حقول `tenant` أو `organization` في السياق.

## FBI-12 — حدود التكامل مع المستهلكين

توجد واجهات مستخدم وأدوات تحرير في Level 10، وواجهات إعدادات مستقلة في EngineRuntime، ومراجع إعدادات في DependencyGraph، وجسر Android في قالب AssetCooking. وجود هذه الملفات لا يثبت وحده أن جميعها تستخدم `GPlatform::Configuration` الحديثة. معيار الإغلاق هو adapter قابل للاختبار لكل مستهلك يربط schema/context/read/apply/error lifecycle بالخدمة دون الوصول المباشر إلى ملفات التخزين.

## FBI-13 — Android Keystore

اختبارات `TestSecretProtector` واختبارات Windows لا تثبت صحة JNI أو AndroidKeyStore. لا يُعلن اكتمال التحقق على Android قبل إضافة host حقيقي واختبارات instrumentation على API levels محددة تشمل initialize/shutdown، التشفير وفك التشفير، tampering، alias/key failures، والترقية وسياسة النسخ الاحتياطي.

## FBI-14 — المنصات

CMake يرفض غير Windows وAndroid عمداً. لا تُعد فروع POSIX الجزئية دعماً لـLinux/macOS. إضافة منصة جديدة تتطلب backend لمسارات الخصوصية والحماية والتخزين واختبارات بناء وتشغيل ومصفوفة منصات محدثة.

## FBI-15 — ملفات Profiles النموذجية

الملفات في `Profiles/*.cfg` هي fixtures بصيغة `key=value` لاختبار التوافق والترحيل. لا تفعّلها كتكوين إنتاجي. يجب على التطبيق المضيف تسجيل schema مغلق يعرّف كل مفتاح ونوعه وحدوده ومالكيه قبل تحويلها إلى Typed Profile.

## FBI-16 — حوكمة الوثائق

`README.md` يحدد رؤية المنتج ومبادئه. هذه الوثيقة تحدد العقود الفنية وحدودها وحالتها. `DECISIONS.md` يسجل قرارات النطاق والتوافق. لا تُستخدم هذه الوثائق كسجل زمني لكل commit؛ سجل Git هو تاريخ التغييرات، ويضاف changelog فقط عند إصدار منتج.

---

## العقود الفنية التفصيلية المحفوظة

## سياسة المنصات المستهدفة ومراحل الإتاحة

### نطاق المرحلة الأولى

تعتمد المرحلة الأولى من GPlatform Configuration منصتين مستهدفتين فقط:

- **Windows Desktop:** دعم أصلي لبيئة Windows، بما في ذلك التكامل مع DPAPI لحماية الأسرار، ومسارات إعدادات المستخدم المعتمدة على Windows Known Folders.
- **Android:** دعم Android بوصفه هدفاً مستقلاً يعتمد على تكاملات Android الأصلية، مع عدم اعتبار أي قدرة أمنية متاحة قبل ربطها فعلياً بخدمات النظام وإثباتها باختبارات على أجهزة أو محاكيات Android.

يجب أن تكون المنصتان متساويتين في وضوح العقود العامة، لكن لا يجوز افتراض تماثل تفاصيل التنفيذ الداخلي بينهما.

### المنصات المؤجلة

Linux وmacOS خارج نطاق الإتاحة في المرحلة الأولى. لا يجوز وصفهما في هذه المرحلة بأنهما منصتان مدعومتان أو تضمين تنفيذاتهما ضمن أهداف البناء أو حزم التوزيع أو اختبارات القبول.

إعادة تقديم أي منهما مستقبلاً تتطلب مشروع تمكين مستقل يتضمن:

1. تنفيذ تكاملات النظام الأصلية اللازمة، وليس stubs أو دوال تعيد الفشل دائماً.
2. تأمين تخزين الإعدادات والملفات المؤقتة والنسخ الاحتياطية والصلاحيات.
3. تنفيذ حماية الأسرار عبر مخزن أسرار النظام المناسب.
4. إضافة اختبارات بناء وتكامل وأمن خاصة بالمنصة.
5. تحديث مصفوفة الدعم ومعايير القبول بعد إثبات التنفيذ.

### قاعدة اختيار تنفيذ المنصة

يجب أن يختار نظام البناء التنفيذ الأصلي بناءً على الهدف الذي يجري بناؤه:

- Windows يضم تنفيذ Windows فقط.
- Android يضم تنفيذ Android فقط.
- أي هدف آخر يجب أن يفشل برسالة صريحة تفيد بأن المنصة خارج نطاق المرحلة، بدلاً من ربط تنفيذ وهمي أو غير مكتمل.

لا يجوز تجميع ملفات تنفيذ منصات متعددة في الهدف نفسه لمجرد أن بعضها لا يحتوي إلا على شيفرة محاطة بشروط ترجمة.

### عدم مساواة دعم المنصة باكتمال كل ميزة

اعتماد Windows وAndroid كمنصتين مستهدفتين لا يعني تلقائياً أن جميع قدرات Configuration مكتملة على كلتيهما. يجب تقييم كل قدرة أصلية بصورة مستقلة. وبالأخص، لا تعتبر حماية الأسرار على Android مدعومة إنتاجياً إلا بعد تنفيذ جسر Android Keystore فعلياً وربطه بمسار التخزين والتحقق من عدم كتابة النص الصريح.

### قابلية التوسع المستقبلية

يجب أن تبقى الواجهات العامة والعقود المحايدة عن المنصة قابلة لإضافة Linux وmacOS لاحقاً دون إعادة كتابة النموذج الأساسي. لكن قابلية التوسع لا تبرر إبقاء تنفيذات غير مكتملة ضمن البناء الحالي أو الإعلان عن دعم لم يتم إثباته.


---

## ضمانات صلاحيات ملفات التخزين

تُطبق هذه الضمانات على كل ملف إعدادات وملف مؤقت ونسخة احتياطية وملف قفل، وعلى مجلد التخزين الذي يحتويها. لا يجوز الاعتماد على umask أو ACL الموروثة أو الإعدادات الافتراضية للنظام باعتبارها ضماناً أمنياً.

### مبدأ الإنشاء الآمن

- يجب إنشاء مجلد التخزين النهائي بصلاحيات المالك فقط منذ لحظة إنشائه: 0700 على Android/POSIX، أو DACL محمي يمنح Owner Rights فقط على Windows.
- يجب إنشاء كل ملف مؤقت حصرياً وبصلاحيات المالك فقط منذ لحظة الإنشاء: 0600 على Android/POSIX، أو DACL محمي مقيد على Windows.
- يجب ألا يُكتب أي بايت إلى الملف المؤقت قبل نجاح الإنشاء والتحقق من نوعه وملكيته وصلاحياته.
- يجب إنشاء النسخ الاحتياطية في ملفات مؤقتة جديدة ومقيدة، لا باستخدام نسخ قد تنشئ الوجهة بصلاحيات افتراضية.
- يجب الحفاظ على صلاحيات الملف المقيد عند الاستبدال الذري، وإعادة التحقق بعد النشر والاستعادة والترحيل.

### التحقق من المسارات والملكية

- تُرفض الروابط الرمزية وملفات reparse points والمسارات التي تشير إلى مجلد بدلاً من ملف.
- تُرفض الملفات المملوكة لهوية أخرى أو التي تحمل روابط صلبة غير متوقعة.
- يجب التحقق من المجلد والملفات الفعلية، لا الاكتفاء بحماية ملف القفل.
- يجب أن تكون عمليات الإنشاء والفتح الحساسة غير متبعة للروابط قدر ما توفره واجهات النظام، وأن يُتحقق من خصائص الكائن المفتوح قبل استخدامه.
- يجب ألا يُستخدم مجلد عام أو مشترك بوصفه مجلد تخزين خاصاً بالإعدادات.
- يجب تمرير مسار داخل مجلد تخزين مخصص وصريح؛ لا يجوز استخدام مسار ملف نسبي بلا مجلد أب واضح، ولا يجوز تعديل صلاحيات مجلد العمل الحالي ضمنياً.

### سياسة الفشل

أي فشل في إنشاء المجلد أو الملف بصلاحيات مقيدة، أو تطبيق ACL، أو التحقق من الملكية والصلاحيات، يمنع متابعة الحفظ أو الاستبدال أو الاستعادة. لا يجوز الرجوع إلى ofstream أو نسخ الملفات الافتراضي أو قبول صلاحيات أوسع كحل بديل.

### معايير الاختبار

يجب اختبار صلاحيات المجلد والملف المؤقت والملف النهائي والنسخة الاحتياطية وملف القفل بعد الإنشاء والحفظ والاستبدال والاستعادة والترحيل. ويجب أن تثبت الاختبارات استقلال النتيجة عن umask، ورفض الروابط والمسارات غير الآمنة، وفشل العملية عند تعذر تطبيق صلاحيات النظام.



## عقد طبقات المزودات وعمرها والتزامن

- يسجل ConfigurationResolver المزودات عبر shared_ptr<const ConfigurationProvider> فقط؛ لا يقبل مراجع أو مؤشرات غير مالكة. يحتفظ التسجيل بملكية قوية حتى الإزالة، كما تحتفظ عملية Resolve الجارية بنسخة ملكية مستقلة حتى تنتهي بأمان.
- يجب أن يقدم كل مزود SourceName() غير فارغ وثابتاً وفريداً. تُرفض الهوية الفارغة والتسجيلات المكررة، وتستخدم الهوية نفسها في تتبع مصدر القيمة.
- يحدد كل تسجيل أولوية صحيحة ونطاقاً غير فارغ. النطاق global يشمل جميع المفاتيح؛ أما النطاق المحدد فيطابق المسار نفسه أو مفاتيحه الفرعية بحد فاصل النقطة. الأولوية الأعلى تحسم أولاً، وعند التعادل يكون التسجيل الأحدث هو الأسبق في الحسم.
- يوفر RemoveProviderLayer(identity) إزالة صريحة تمنع عمليات الحسم اللاحقة من رؤية الطبقة. لا تبطل الإزالة عملية Resolve بدأت بالفعل، لأن تلك العملية تملك snapshot من تسجيلات المزودات.
- يجب أن تكون عمليات التسجيل والإزالة وأخذ snapshot لقائمة المزودات محمية بقفل داخلي. لا يُحتفظ بالقفل أثناء استدعاء ConfigurationProvider::Get لتجنب حبس دورة حياة المزود أو منع إعادة الدخول.
- تنشر ConfigurationLayer خرائط غير قابلة للتغيير عبر Snapshot() باستخدام shared_ptr<const ValuesMap> ذري. تُسلسل الكتابات بقفل خاص بالكاتب، بينما تقرأ العمليات المتزامنة snapshots ثابتة دون مشاركة خريطة قابلة للتعديل. تعيد Values() نسخة قيمة ولا تكشف مرجعاً إلى الحالة الداخلية.
- لا يجوز إعادة واجهة التسجيل القديمة التي تقبل const ConfigurationProvider& أو مؤشراً خاماً؛ أي توافق من هذا النوع يعيد سبب الخطر الأصلي.
- اختبارات العقد مطلوبة لتغطية بقاء المزود بعد إسقاط المالك الخارجي، وانتهاء عمره بعد الإزالة، ورفض الهوية الفارغة والمكررة، والأولوية والنطاق، وResolve المتزامن مع Set/Erase، وثبات snapshot سبق التقاطه.

## التحقق الموحد من نتائج المزودات وإصدارات الحل

- لا تُعاد أي قيمة من طبقة خارجية مباشرة إلى المستهلك. بعد اختيار المزود، تمر القيمة عبر `ConfigurationValidator::ValidateValue` مقابل قاعدة المسار المسجلة في المخطط الحالي.
- يطبق التحقق الفردي النوع المتوقع والحدين الأدنى والأقصى باستخدام القواعد نفسها التي يستخدمها التحقق الكامل للـSnapshot. ولا يؤدي فحص قيمة واحدة إلى رفضها بسبب إعداد مطلوب آخر غير متعلق بها.
- عند فشل التحقق تُرفض القيمة ولا تُعاد إلى المستهلك، ويُسجل رفض تشخيصي. لا يجري الرجوع بصمت إلى قيمة Snapshot أدنى أولوية؛ فوجود override خارجي غير صالح يعامل كحالة فشل مغلقة.
- يحمل `ConfigurationSchema` رقماً متزايداً لإصداره؛ وتُسلسل إضافة القواعد مع تحديث الحالة. لا تُقبل قاعدة جديدة إذا كانت تجعل قيمة موجودة في Snapshot غير صالحة. كما أن كل عملية Resolve تتحقق من القيمة وفق أحدث إصدار للمخطط قبل إرجاعها.
- تحمل `ConfigurationResolution` مصدر القيمة، و`schema_revision`، و`policy_revision`، و`context_revision`. يمثل إصدار السياسة جيل تسجيل طبقات المزودات وترتيبها ونطاقاتها، ويزداد عند الإضافة والإزالة. ويمثل إصدار السياق جيل سياق التطبيق/البيئة/الملف النشط الذي استُخدم أثناء استدعاء المزود. وبذلك يمكن تحديد المصدر وإصدارات المخطط والسياسة والسياق التي أنتجت النتيجة.
- تبقى المفاتيح التي لا تملك قاعدة مخطط مسجلة متوافقة مع سياسة المفاتيح المفتوحة الحالية؛ أما كل مفتاح له قاعدة معرفة فيخضع إلزامياً لنوعها وحدودها.
- يمكن للمزودات تطبيق `Get(key, context)` لتقديم قيم مرتبطة بالتطبيق والبيئة والملف النشط؛ وتبقى المزودات القديمة متوافقة عبر تنفيذ افتراضي يستدعي `Get(key)`. يؤدي تغيير السياق إلى زيادة `context_revision` وإعادة تنفيذ الحل، ويُهمل أي حل اكتمل تحت سياق أو مخطط أصبح قديماً أثناء التنفيذ.
- واجهة اختيار المزود الخام داخل `ConfigurationResolver` خاصة بخدمة Configuration؛ فلا يستطيع المستهلك استدعاء مسار حل يتجاوز التحقق المركزي.
- تشمل الاختبارات نتائج المزود الخاطئة نوعياً والمتجاوزة للحدود، والنتائج غير المنتهية، والنتائج الصحيحة، وتغير المخطط بعد تسجيل المزود، ورفض تعريف مخطط يتعارض مع قيمة موجودة، وتغير سياق التطبيق وإعادة التحقق، والتحقق من بيانات المصدر والإصدارات.


## التعريف الذري لقواعد الإعدادات

- تنفذ `ConfigurationService::Define` بناء نسخة مرشحة مستقلة من المخطط والحالة الحالية تحت قفل الخدمة نفسه.
- تُضاف القاعدة إلى المخطط المرشح فقط؛ وتُطبق القيمة الافتراضية على الحالة المرشحة، ثم يجري التحقق الكامل من جميع القواعد، بما في ذلك القواعد الإلزامية، والأنواع، والحدود الرقمية، قبل نشر أي تغيير.
- لا يُنشر المخطط أو الحالة إذا فشل أي تحقق. لذلك لا يترك تعريف مرفوض قاعدة يتيمة تؤثر في عمليات `Set` أو `Load` اللاحقة.
- عند نجاح التعريف ذي القيمة الافتراضية، تُنشر نسخة المخطط والحالة معاً داخل المقطع الحرج نفسه، ويزداد إصدار الحالة مرة واحدة فقط. ويصدر إشعار التغيير بعد تحرير القفل حتى لا تنفذ callbacks خارجية داخل القفل.
- تعريف قاعدة إلزامية من دون قيمة موجودة أو قيمة افتراضية يرفض قبل النشر؛ أما القاعدة الإلزامية ذات القيمة الافتراضية فلا تنشر إلا بعد نجاح التحقق من القيمة.
- تتشارك `Define` و`Set` ومرحلة نشر `Load` قفل الحالة، بينما يتحقق `Load` من إصدار المخطط الذي قرأه قبل النشر. إذا تغير المخطط أثناء القراءة، يفشل التحميل بتعارض قابل لإعادة المحاولة بدلاً من نشر حالة تحققت وفق مخطط قديم.
- تغطي اختبارات الوحدة فشل القيمة الافتراضية بسبب النوع والحدود، وغياب قيمة قاعدة إلزامية، وإثبات عدم تسرب القاعدة المرفوضة، ونجاح نشر القاعدة والقيمة الافتراضية بإصدار وإشعار واحد، والتزامن بين التسجيل والكتابة والتحميل.


## الفصل بين قيمة null وعملية الحذف

- تمثل `ConfigurationValue` قيمة null بوصفها جزءاً من نطاق البيانات، وتبقى قابلة للتخزين والتحقق والتسلسل والاستعادة دون تحويلها إلى حذف.
- تمثل `ConfigurationTransaction::Set(key, value)` عملية كتابة قيمة، بما في ذلك null، بينما تمثل `ConfigurationTransaction::Erase(key)` عملية حذف مستقلة ذات نوع صريح.
- لا يجوز استخدام قيمة sentinel أو `IsNull()` لتحديد ما إذا كانت المعاملة تطلب الحذف. يحدد نوع العملية وحده سلوك النشر.
- توفر `ConfigurationService::Erase(path)` حذفاً صريحاً للمفاتيح العامة. ويخضع حذف الإعدادات الحساسة إلى `EraseSecret(path, principal)` وتفويض مستقل من نوع `Erase`.
- يحمل حدث `ConfigurationChangedEvent` نوع العملية `Set` أو `Erase`؛ لذلك يظل تخزين null قابلاً للتمييز عن حذف المفتاح حتى عندما تكون `new_value` null في الحدثين.
- عند تفعيل ملف تعريف، تُحذف مفاتيح الملف السابق عبر عملية Erase، ولا تُستخدم كتابة null كاختصار للحذف.
- تشمل اختبارات العقد تخزين null عبر الخدمة والمعاملة، والتحقق من وجود المفتاح ومصدره، وقبول null كقيمة افتراضية عندما يسمح المخطط، والتحقق من نوع حدث Set مقابل Erase، وإزالة المفتاح ومصدره عند الحذف.


## منع التفاف إصدار الحالة (F-08)

- كل مسار يرفع `ConfigurationSnapshot::revision` يستخدم سياسة موحدة: لا يجوز الانتقال من `UINT64_MAX`، وتُحسب القيمة التالية مرة واحدة بعد التحقق من قابلية الزيادة.
- يرفض `CommitInternal` المعاملة قبل نسخ الحالة المرشحة أو تطبيق أي كتابة أو تكوين أحداث إذا بلغ الإصدار الحد الأقصى. لا تتغير الحالة أو مصادر القيم أو حالة المعاملة، ولا تصدر إشعارات.
- تحمل أحداث التغيير قيمة الإصدار المحسوبة والمتحقق منها نفسها التي ستُنشر في Snapshot؛ ولا يُجرى حساب مستقل من نوع `revision + 1` داخل حلقة الكتابات.
- يستخدم `Define` السياسة ذاتها عند إضافة قيمة افتراضية، ويستخدم ترحيل `Load` السياسة ذاتها قبل حفظ النسخة المحدثة. أما العمليات التي لا ترفع إصدار الحالة فلا ترفض لمجرد بلوغ الحد.
- يختبر العقد Snapshot محمّلاً بإصدار `uint64_t` الأقصى، ويرفض Commit وDefine ذي القيمة الافتراضية دون نشر جزئي أو تغيير الإصدار أو إصدار أحداث.


## عقد المخطط المؤسسي وإصداره (F-09)

يدعم ConfigurationRule الآن الأنواع المعروفة، enum، حدود طول النص ونمطه وتنسيقه، وشروط التطبيق بحسب التطبيق والبيئة والمنصة والميزات. ويدعم قيوداً عابرة للحقول (Requires/Forbids/Equals/NotEquals)، وتصنيف الحساسية والنطاق وقابلية التعديل وسياسة التطبيق، وبيانات المالك والوصف والتوثيق والترجمة والفئة والوحدة والإهمال والبديل. يحمل ConfigurationSchema إصدار العقد والحد الأدنى لإصدار القارئ وسجل بيانات الترحيل.

يرفض AddRule النوع المجهول والحدود غير المنطقية والقيود غير المتوافقة والنمط غير الصالح والقيمة الافتراضية المخالفة للنوع أو enum أو الحدود أو قيود النص قبل إدراج القاعدة. ويرفض AddConstraint المسارات غير المعرفة. يطبق ConfigurationValidator التحقق السياقي والعابر للحقول مع الإبقاء على الواجهات السابقة ذات السياق الافتراضي. يعرّف Schemas/configuration.schema.json شكل عقد البيانات الوصفية بإصدار JSON Schema 2020-12؛ وتظل قواعد C++ الفعلية مصدر التنفيذ.

اختبارات F-09 تغطي النوع المجهول والقيمة الافتراضية المخالفة وenum ونمط النص والمنصة والاعتماديات وإصدار العقد والترحيل.


### مصدر الحقيقة وتوليد JSON Schema

تعريفات الإعدادات الفعلية لا تُكرر في ملف JSON يدوي موازٍ: ConfigurationSchema هو مصدر الحقيقة التنفيذي في C++، وتولد الدالة ConfigurationSchema::ToJsonSchema() مخطط JSON Schema 2020-12 مباشرة من القواعد والقيود والإصدار وبيانات الترحيل الموجودة في كائن المخطط. يتضمن التوليد النوع وenum والحدود والقيود النصية والافتراضيات والمطلوبية والقيود العابرة للحقول وامتدادات GPlatform الخاصة بالمالك والحساسية والنطاق والسياسات والسياق والتوثيق والترجمة.

أما Schemas/configuration.schema.json فهو meta-schema يحدد بنية ملف تعريف العقد الذي تتبادله الأدوات، وليس نسخة ثانية من قائمة إعدادات التطبيق. لذلك لا يمكن أن تنحرف تعريفات المفاتيح التشغيلية بين مصدر C++ وملف JSON؛ فالنسخة التشغيلية تُولد من كائن المخطط نفسه.

---

## مصدر الحقيقة والتحقق المتطابق (F-10)

تعريفات المفاتيح والأنواع والقيم المسموحة والحدود والاعتماديات في الذاكرة مصدرها الوحيد هو كائن `ConfigurationSchema` في C++. لا يُحرر ملف JSON منفصل ليكرر قواعد التطبيق. تنتج `ToJsonSchema()` مخطط JSON Schema 2020-12 من القواعد نفسها، بما في ذلك سياسة المفاتيح الإضافية. عند تفعيل `SetRejectUnknownKeys(true)` يصبح `additionalProperties` في المخطط المولد `false`، ويرفض `ConfigurationValidator` كل مفتاح لا يملك قاعدة معرفة. الوضع المفتوح يبقى متاحاً صراحةً للتوافق مع النطاقات التي تسمح بمفاتيح امتدادية.

تستعمل عمليات Commit وDefine وLoad المدقق المركزي نفسه. لذلك فإن تحميل ملف استيراد مفكوك إلى قيم typed لا يتجاوز المخطط: تُرفض الأنواع والقيود والاعتماديات والمفاتيح المجهولة وفق السياسة نفسها قبل نشر الحالة. يجب تفعيل السياسة المغلقة للنطاقات التي تتطلب عقداً مغلقاً عبر `ConfigurationService::SetRejectUnknownKeys(true)` قبل قبول البيانات.

ملف `Schemas/configuration.schema.json` هو meta-schema لعقد وصف المخطط المتبادل، وليس مخطط مفاتيح التطبيق الجاري. أُغلقت كائنات العقد الفرعية فيه ضد الخصائص الوصفية غير المعروفة. أما ملف `cmake/tools/check_legacy_key_value.py` فهو فحص بنيوي تمهيدي لصيغة `key=value` القديمة فقط؛ لا يدّعي فحص الأنواع أو الحدود أو العلاقات، ولا يحل محل `ConfigurationValidator`. تتم المصادقة الدلالية عند تحميل القيم عبر الخدمة.

تغطي اختبارات العقد تطابق قرار قبول المفتاح المعروف ورفض المجهول بين C++ وJSON Schema المولد، وتتحقق من أن مسار `ConfigurationService::Load` يقبل الاستيراد الصالح ويرفض الاستيراد الذي يتضمن مفتاحاً مجهولاً عند تفعيل الوضع المغلق.

### تكافؤ دلالات JSON Schema والقيم النصية والقيود المركبة

يولد المخطط حدود الأرقام بدقة `max_digits10` بدلاً من تقريب `std::to_string`، ويحوّل نمط C++ ذي المطابقة الكاملة إلى نمط JSON Schema مثبت عند طرفي النص. تُحسب أطوال النصوص في C++ بعدد نقاط Unicode البرمجية، مع رفض UTF-8 غير الصالح عندما تكون قيود الطول مفعلة، بما يطابق دلالة `minLength` و`maxLength` في JSON Schema. كما تتضمن شروط `Equals` و`NotEquals` شرط وجود الهدف صراحةً؛ فلا يقبل JSON Schema هدفاً مفقوداً بينما يرفضه C++.

تُصدر صيغ `email` و`uri` كامتداد GPlatform مع أنماط تحقق مكافئة للفحوص التي تنفذها الخدمة، بدلاً من الاعتماد على اختلاف تطبيقات `format` الاختيارية بين مدققات JSON Schema.



## مستودع ملفات التعريف الإنتاجية

The modern profile workflow uses `ConfigurationProfileStore`, not the legacy in-memory map as its persistence boundary. Construct it with a dedicated `ConfigurationStore` (normally `CreateFileConfigurationStore` at a profile-repository path) and attach it to `ConfigurationService` with `AttachProfileStore`. The dedicated store inherits the configuration file store's atomic replacement, backup, access-control and platform-specific persistence behavior. Keep profile storage separate from the active runtime configuration snapshot.

A profile is a versioned typed document. It contains a stable name, a typed `ConfigurationValue::Object`, ordered parent names, profile format version, schema contract version, minimum reader version, scope, scope identity, source, owner and description. The serializer preserves null, booleans, integers, finite floating-point values, strings, arrays and nested objects. A profile repository revision advances only after a complete candidate has passed validation and durable persistence succeeds.

### التسجيل والاستيراد والتصدير

- Attach a dedicated repository before using persistent profile APIs.
- `RegisterProfile` validates and persists a typed profile when a repository is attached; without one it retains the compatibility in-memory behavior.
- `ImportProfileFile(path, name, scope)` imports a historical `.cfg` key/value file. Every key must exist in the active `ConfigurationSchema`; values are converted using that rule's declared type and the complete candidate is validated before persistence.
- The legacy importer accepts string, boolean, integer and finite number values (and explicit `null` for null rules). It rejects unknown keys, duplicate keys, malformed values, unsupported structured values and invalid UTF-8/type constraints instead of silently coercing them.
- `ExportProfile(name)` returns a lossless GPC2 serialized profile document. `ConfigurationProfileStore::Import` validates, migrates and persists that document. A profile export retains its parent references; import the parent profile documents first (or transfer the full parent chain) so every dependency can be resolved.
- `CompareProfiles(left, right)` resolves both profiles and returns the per-key before/after differences without changing active configuration.

Example:

```cpp
using namespace GPlatform::Configuration;

auto repository = std::make_shared<ConfigurationProfileStore>(
    CreateFileConfigurationStore(profileRepositoryPath));
auto attached = service.AttachProfileStore(repository);
if (!attached) return attached;

auto imported = service.ImportProfileFile(
    profilesDirectory / "Development.cfg", "Development");
if (!imported) return imported;

auto preview = service.CompareProfiles("Development", "Production");
if (!preview) return preview;
// Present preview.Value() to the operator before activation.
```

The schema must be closed (`SetRejectUnknownKeys(true)`) and define every profile key with an accurate type. The persistent repository refuses to attach to an open schema, preventing unknown or unregistered keys from entering durable profiles. For example, `runtime.profile` should be a string rule with `allowed_values` for the supported profile names; it should not be represented as an untyped string outside the schema.

### الوراثة والتركيب

Parents are resolved recursively. Missing parents and cycles are rejected. Multiple parents may share an ancestor (diamond composition); identical inherited values coalesce. If independent parents contribute different values for the same key, resolution fails with a conflict rather than relying on an accidental ordering. Values explicitly supplied by the child override inherited values. The fully composed result is validated against the active schema and context before it can be previewed or activated.

### النطاق والملكية والصلاحيات

The profile scope is one of Global, Project, User or Organization. Non-global profiles carry a `scope_id` that must match the corresponding active `ConfigurationContext` identity. Optional owner metadata is checked against the active user. Applications can install a `ConfigurationProfileAuthorizer` with `SetProfileAuthorizer` to apply their own policy to activation, import, export and modification. A profile whose scope or owner does not match the current context is denied. Sensitive and confidential schema values are rejected from profile documents so exportable profile storage cannot become a plaintext secret channel.

### التفعيل الذري

Profile activation resolves and validates the complete composition before starting the transaction. The previous profile's complete key set is retained even when runtime writes temporarily override the provenance of individual keys. The transaction then replaces the old profile contribution and publishes the new values, `value_sources`, active profile name and configuration revision as one candidate snapshot under the service mutex. Validation, immutability, authorization, revision-overflow or commit failure leaves the prior snapshot and active profile metadata unchanged. Watcher notifications are dispatched only after publication and outside the service state lock.

The active profile's contribution key set is reconstructed from the persistent profile repository on load when that repository is attached. Runtime overrides do not remove keys from the contribution set, so a later profile switch still removes settings contributed by the previous profile.

### ترحيل ملفات التعريف والتوافق

Profile format migrations are registered by source version through `ConfigurationProfileStore::RegisterMigration`. Loading and importing apply each required migration in sequence; missing migration steps and documents requiring a newer reader are rejected. The stored schema contract version is checked against the active schema contract, and all migrated values are revalidated before publication. The existing `ConfigurationProfileManager` remains as an in-memory compatibility API for callers that have not attached a persistent repository; production callers should attach `ConfigurationProfileStore`.


## سياق المنصة وأولوية طبقات الإعدادات (F-12)

يمثل `ConfigurationContext` هوية التنفيذ كاملةً، ويشمل التطبيق والبيئة والمنصة والملف الشخصي والمؤسسة والمستأجر والمشروع ومساحة العمل والمستخدم والجهاز والجلسة والمهمة ونطاق السياسة والميزات. يتلقى كل مزود واعٍ بالسياق نسخة ثابتة من هذا السياق أثناء الحل؛ وتؤدي أيّ قيمة سياق جديدة إلى زيادة `context_revision` وإعادة المحاولة إذا تغير السياق أثناء الحل.

تستخدم الطبقات القياسية أولوية ثابتة لا تعتمد على ترتيب التسجيل: Defaults ثم Application ثم Environment ثم Organization ثم Tenant ثم Project ثم Workspace ثم User ثم Device ثم Session ثم Task ثم Runtime ثم Policy. داخل الفئة نفسها يحسم التعادل بمعرّف المزود الثابت، لا بكونه آخر مزود أضيف. واجهة الأولوية الرقمية القديمة باقية للتوافق فقط؛ يجب أن تستخدم الإضافات الجديدة `ConfigurationLayerKind`.

تُسجل الطبقات العادية بوصفها `Overrideable`، بينما تسجل قيود المنصة غير القابلة للتجاوز بوصفها `Enforced`. المرشح المفروض يتقدم على كل مرشح عادي بصرف النظر عن أولوية طبقته. يعيد `ConfigurationResolution` نوع الطبقة وأولويتها وما إذا كانت مفروضة وسجل قرار يبين عدم تطابق النطاق أو عدم تقديم قيمة أو الاختيار أو التجاوز أو الحجب بسياسة مفروضة. لا يتضمن سجل القرار قيم الإعدادات نفسها.

## نشر تفعيل Profile ذرياً (F-13)

أصبحت مجموعة مفاتيح Profile النشط جزءاً من الحالة المحمية بقفل الخدمة نفسه. يبني `CommitInternal` نسخة الحالة المرشحة، ويتحقق منها، ثم ينشر القيم ومصادرها واسم Profile ومجموعة مفاتيحه والإصدار ضمن مقطع نشر واحد تحت `mutex_`. لا توجد مرحلة ثانية لتحديث اسم Profile أو ملكية مفاتيحه بعد الالتزام.

يقرأ `Snapshot` و`Save` الحالة تحت القفل نفسه؛ لذلك لا يمكنهما التقاط قيم Profile الجديد مع اسم أو مصادر Profile السابق. ويعيد `Load` بناء مجموعة مفاتيح Profile قبل النشر ثم يثبتها مع اللقطة المحملة في المقطع الحرج نفسه. تظل إشعارات Watcher خارج قفل الحالة وبعد اكتمال النشر.


## الالتزام الدلالي دون تغييرات زائفة (F-22)

يفحص `CommitInternal` العمليات مقابل الحالة الحالية قبل حجز إصدار جديد. المعاملة الفارغة، وكتابة القيمة نفسها، وحذف مفتاح غير موجود تُعد عمليات no-op: تُعلَّم المعاملة كمكتملة بنجاح من دون زيادة revision أو إصدار حدث تغيير. وتُحذف العمليات غير المؤثرة من مجموعة الأحداث حتى لا تسجل المنظومة تغييراً لم يقع.

لا تُعد إعادة التفعيل no-op إذا تغيرت هوية Profile أو مجموعة مفاتيحه أو مصادر القيم التي يملكها؛ فهذه تغييرات metadata فعلية تدخل ضمن النشر الذري للحالة. كما يظل التحقق من المسار والتفويض على المفاتيح الحساسة مطلوباً حتى عندما تنتهي العملية إلى no-op.

## رفض القيم الرقمية غير المحدودة عند التحقق (F-20)

يرفض `ConfigurationValidator::ValidateValue` كل قيمة رقمية من نوع integer/double لا تحقق `std::isfinite` قبل قبولها في الحالة، حتى عندما لا يحدد المخطط `minimum` أو `maximum`. بذلك لا يمكن قبول NaN أو Infinity داخل الذاكرة ثم اكتشاف عدم قابليتها للتسلسل لاحقاً. تغطي اختبارات الخدمة القيم NaN و+Infinity و-Infinity في قاعدة رقمية غير محدودة.


## إشعارات استعادة Load (F-15)

بعد نجاح فك التخزين والترحيل والتحقق، يقارن `Load` اللقطة القديمة والمرشحة تحت قفل الحالة نفسه، ويبني أحداث Set/Erase للمفاتيح التي تغيرت دلالياً فقط. تحمل الأحداث revision اللقطة التي نُشرت، وتُرسل بعد نشر الحالة كاملة وخارج قفل الخدمة. تُنقح قيم المفاتيح الحساسة قبل إنشاء الحدث؛ ولا يصدر إشعار عند فشل التحميل أو التحقق أو الحفظ المطلوب للترحيل.

## نتائج Dispatch للمشتركين (F-16)

يعيد `ConfigurationWatcher::Notify` نتيجة Dispatch تتضمن عدد المحاولات والنجاح والفشل ومعرفات المشتركين الفاشلين. لا تُسقط الاستثناءات الناشئة من callbacks بصمت: يسجل المشترك الفاشل كـ `OutOfSync` ويمكن فحصه أو إعادة مزامنته صراحةً. يمكن اختيار سياسة `RetryOnce` لمشترك محدد؛ والسياسة الافتراضية `MarkOutOfSync` لا تعيد تنفيذ callback قد تكون آثارها الجانبية قد بدأت بالفعل. لا تُحفظ نصوص الاستثناءات أو تفاصيلها لأنها قد تحتوي بيانات إعدادات حساسة؛ يستخدم التشخيص فئة خطأ عامة. تمر جميع إشعارات Commit وLoad وDefine وتفعيل Profile عبر نقطة Dispatch موحدة؛ وتزيد `ConfigurationDiagnostics::watcher_failures` عند فشل أي callback، مع تعيين `last_error` إلى الرمز العام `configuration_watcher_dispatch_failed` دون حفظ نص الاستثناء.


## بروتوكول تطبيق التغييرات على المستهلكين (F-14)

تتضمن الوحدة `ConfigurationApplyCoordinator` وخطة تغيير تحمل اللقطة السابقة والمرشحة ومجموعة المفاتيح والإصدار المستهدف. يسجل كل مستهلك معرفاً ثابتاً واعتمادياته ومهلة تعاونية، ويُرتب التنفيذ طوبولوجياً. تمر الخطة بمرحلتين قابلتين للفشل: `Prepare` ثم `Apply` لتجهيز الحالة الجديدة دون نشرها. بعد نجاح جميع المستهلكين فقط ينشر `ConfigurationService` اللقطة، ثم يستدعي `Commit` غير القابل للفشل حسب العقد. عند الرفض أو طلب إعادة التحميل/التشغيل أو انتهاء المهلة، تُنفذ عمليات `Rollback` بترتيب عكسي ولا تتغير لقطة الخدمة أو revision.

تحتوي أحداث التغيير المنشورة على حالة التطبيق ونتائج المستهلكين، وتظل قيم الأسرار منقحة في ChangeSet والأحداث. يطبق البروتوكول على Commit وLoad، وكذلك على `Define` عندما يؤدي تعريف القاعدة إلى نشر قيمة افتراضية؛ فلا تُنشر القاعدة أو القيمة الافتراضية إذا رفض أحد المستهلكين تجهيزها. المهلة تعاونية: يجب على المستهلك احترام deadline داخل callback؛ لا تحاول الوحدة قتل callback عالقاً قسرياً. كما أن Commit للمستهلك يجب أن يكون noexcept وألا ينفذ عملاً قابلاً للفشل. يجب على كل مكون تنفيذ staging خاص به قبل Commit؛ لا يمكن للوحدة ضمان ذرية عابرة للعمليات لمستهلك يخالف هذا العقد.

## سلامة لقطة GPCS3 (F-17)

تضيف الكتابة الحديثة ذيلاً ذا إصدار `GPCS3-INTEGRITY-SHA256-V1` محسوباً على كامل الغلاف والبيانات الوصفية والقيم المتسلسلة. يتحقق FileStore وRecovery من البصمة قبل تحليل المحتوى، ويرفضان الملف عند اختلاف بايت أو metadata. تُقبل ملفات GPCS3 القديمة التي لا تحتوي الذيل بوصفها صيغة انتقالية، ويطلب Load إعادة كتابتها بالصيغة الحديثة مع revision جديد.

هذه البصمة SHA-256 غير مفتاحية: تكشف التلف والتغييرات التي لم يُعاد حساب البصمة لها، لكنها **ليست MAC أو توقيعاً** ولا تثبت هوية الكاتب أمام مهاجم يستطيع تعديل الملف وإعادة حساب البصمة. لذلك لا يُدّعى أنها تحقق مصادقة ضد التعديل المتعمد؛ يتطلب ذلك ربط MAC بمفتاح موثوق ومدار عبر مخزن مفاتيح المنصة، وهو نطاق إضافي لم يُغلق بعد. تشفير الأسرار عند التخزين مستقل عن هذه البصمة.

## محرك استعادة موحد وتقارير المرشحين (F-18 وF-38)

أصبح `FileConfigurationStore::LoadWithReport` نقطة القراءة الوحيدة للمرشحين، ويستخدم `ConfigurationRecovery::RecoverDetailed` المحرك نفسه بدلاً من parser ثانٍ. يفحص المرشح الأساسي والنسخة الاحتياطية باستخدام parser واحد يدعم أغلفة التخزين القديمة والحديثة، ويختار أعلى revision صالح؛ وعند التعادل تُفضل النسخة الأساسية. يتضمن التقرير حالة كل مرشح ورقمه وسبب الاختيار دون تضمين القيم.

عند رفض الملفين، يعيد الخطأ وصفاً منفصلاً لسبب رفض الأساسي والاحتياطي. لا يعيد Load كتابة الأساسي تلقائياً بعد اختيار backup؛ يمكن للمالك استدعاء `ConfigurationRecovery::RecoverAndRepair` كعملية استعادة صريحة، وهي تعيد كتابة الأساسي من المرشح الأعلى revision عبر FileStore الذري. لا يحدث الإصلاح ضمن Load الاعتيادي. كما أن واجهة Recovery الحالية تشترط أن يكون مسار backup هو المسار المجاور `.bak`.

## خدمة مسارات التخزين (F-19)

توفر `PlatformPaths` حلاً لمسار إعدادات المستخدم ومجلد إعدادات المشروع، مع رفض معرفات المشاريع التي تحتوي فواصل أو traversal، وإنشاء المجلد والتحقق من المكونات الرمزية/reparse points وتطبيق صلاحيات المجلد الخاص. يستخدم FileStore الخدمة قبل عمليات القراءة والكتابة، ثم يحتفظ بفحوصات الملكية والصلاحيات والتحقق على مستوى مقبض الملف. على Android يجب تمرير مسار `Context.getFilesDir()` الخاص بالتطبيق؛ لا تستنتج المكتبة هذا المسار من تلقاء نفسها.

## إنشاء ConfigurationPath والتحقق الموحد (F-21)

أصبح constructor الذي يقبل `vector<string>` خاصاً. ينشأ المسار عبر `Parse` أو `Create`، ويعيد `Child` نتيجة تحقق بدلاً من إضافة segment غير مفحوص. القاعدة الحالية مقصودة وواضحة: أسماء ASCII فقط، حروف وأرقام وشرطة سفلية وشرطة ناقصة، مع حساسية لحالة الأحرف وعدم إجراء Unicode normalization. لذلك `Renderer.Quality` و`renderer.quality` مساران مختلفان، وأي UTF-8 غير ASCII مرفوض بدلاً من تطبيعه ضمنياً.

## عقد الحفظ والحالة المتسخة (F-23)

سياسة الوحدة هي Explicit Save وليست Auto-Save. `Commit` يثبت التغيير في الذاكرة فقط ويضع `IsDirty()` على true. `Save` و`Flush` يحفظان لقطة ذات revision محدد؛ بعد نجاح التخزين يسجل `PersistedRevision()` ذلك الإصدار، ولا تمحى حالة dirty إذا حدث Commit أحدث أثناء الحفظ. نجاح Commit لا يعني نجاح الحفظ الدائم. على التطبيق استدعاء `Flush` عند نقاط الحفظ المطلوبة وقبل الإغلاق المنظم، ومعالجة خطأ التخزين وعدم إنهاء التطبيق على أساس أن Commit وحده حفظ البيانات.

## تصنيف مصادر الاختبارات (F-30 وF-31)

المصفوفة الرسمية موجودة في [Tests/TEST_MATRIX.md](Tests/TEST_MATRIX.md). لا تُبنى إلا مصادر Modern Active وLegacy Compatibility Active المدرجة في `Tests/CMakeLists.txt`؛ أما اختبارات الواجهات القديمة فقد نُقلت إلى `Tests/Legacy/Archive` ولا تمثل تغطية للنظام الحديث. يُبنى هدف الخدمة مع `-UNDEBUG` أو `/UNDEBUG`، كما يحتوي المصدر على `#error` إذا وصل إليه `NDEBUG`. لذلك لا تُحذف تعبيرات assert في Release وتبقى السيناريوهات منفذة. يجب تشغيل CTest في Debug وRelease على Windows وAndroid قبل اعتماد التحقق التنفيذي.

## استهلاك حزمة CMake وتوافق الإصدار (F-33 وF-34)

يستدعي ملف الحزمة المثبت `CMakeFindDependencyMacro` ثم `find_dependency(Threads REQUIRED)` قبل تحميل Targets، فلا يحتاج المستهلك إلى اكتشاف Threads يدوياً. يُولد ملف الإصدار باستخدام `write_basic_package_version_file` وسياسة `SameMajorVersion`؛ لا يُقبل إصدار رئيسي مختلف على أنه متوافق. يختبر CTest التثبيت ثم مشروع مستهلك خارجي نظيف، ويتحقق من قبول الإصدار المطابق ورفض طلب الإصدار الرئيسي المختلف.

## أداة فحص صيغة key=value (F-37)

اسم الأداة `check_legacy_key_value.py` يحدد نطاقها: فحص بنيوي لوجود علامة `=`، ومفتاح غير فارغ، وعدم تكرار المفتاح. لا تقرأ المخطط ولا تتحقق من الأنواع أو الحدود أو الاعتماديات أو السياق؛ لا يجوز استخدامها كاختبار قبول دلالي. التحقق الدلالي يتم في `ConfigurationValidator` ضمن مسار الخدمة الحديثة.


## سجل القيم الافتراضية المملوك للمخطط (F-27)

لم تعد `MakeDefaultConfiguration` تبني جدول مفاتيح ثانياً أو تعيد كائنًا فارغاً بوصفه سياسة افتراضية. تُشتق القيم من `ConfigurationRule::default_value` داخل المخطط النشط نفسه، وتعرضها `ConfigurationDefaultsRegistry::FromSchema` مع مالك القاعدة وإصدار عقد المخطط ومبرر موثق. يُرفض إنشاء سجل افتراضي إذا غاب المالك أو المبرر، أو كان المفتاح حساساً، أو فشل التحقق السياقي. بذلك تبقى القيمة الافتراضية في مصدر واحد ولا تنشأ نسخة يدوية موازية.

## أثر قرار الحل وقياسات دورة الحياة (F-28)

يتضمن `ConfigurationResolution::decision_trace` قرارات طبقات المزودات، كما يوضح قرار قيمة Snapshot المباشرة بمصدرها وسبب اختيارها. تشمل `ConfigurationDiagnostics` عدادات محاولات ونجاح وفشل التحميل والحفظ، وفشل التطبيق والمشتركين، وآخر revisions المحملة والمحفوظة، ومدة آخر تطبيق، وعدد المفاتيح والتحديثات المرفوضة. لا تُسجل قيم الإعدادات أو نصوص استثناءات المستهلكين في هذه الحقول؛ وتستخدم `last_error` رموزاً عامة في مسارات التخزين والتطبيق.


## محرك كتابة ذري واحد (F-35)

أزيل مصدر `AtomicFileWriter.cpp` غير المستخدم من الهدف ومن المستودع؛ لم يكن له رأس API معلن ولم يكن FileStore يستدعيه. يبقى `FileConfigurationStore` محرك الحفظ الوحيد، بما يشمل القفل العابر للعمليات والملف المؤقت والنسخة الاحتياطية وعمليات flush والاستبدال الذري وفحوصات صلاحيات الملفات. لا يوجد مسار كتابة ذري ثانٍ ينبغي على المستهلك الاختيار بينه وبين FileStore.

## عزل تطبيقات C++ القديمة (F-36)

نقلت تطبيقات `LegacyConfiguration.cpp` و`LegacyAtomicConfigurationStore.cpp` و`LegacyConfigurationProfiles.cpp` و`LegacyConfigurationSecurity.cpp` إلى `src/Legacy/Archive` وأخرجتها من مجلدات المصدر النشطة. توضح `Documentation/LEGACY_COMPATIBILITY.md` أن التوافق المقصود هو قراءة صيغ البيانات القديمة عبر parser الحديث، وليس تشغيل واجهات C++ القديمة أو إعادة إدراجها في هدف المنتج.
