# ConfigurationEditorAdapterTests.cpp — المواصفة المعيارية للاختبار والتكامل والأمن

> **نوع الوثيقة:** مواصفة للحالة المستهدفة (Normative Target-State Specification).  
> **الغرض:** تحديد ما يجب أن يثبته هذا الاختبار عند اكتماله الإنتاجي، لا تبرير حدود الاختبار الحالي ولا اعتبارها معياراً نهائياً.  
> **قاعدة الإثبات:** وجود دالة أو test case أو CMake target لا يثبت وحده صحة السلوك. لا تُعلن أي بوابة ناجحة إلا بنتيجة تشغيل فعلية موثقة.

**ملف الاختبار:** `Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/tests/ConfigurationEditorAdapterTests.cpp`  
**الواجهة المختبرة:** `Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/include/GPlatform/Editor/ConfigurationEditorAdapter.hpp`  
**تنفيذ المحول:** `Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/ConfigurationEditorAdapter.cpp`  
**الخدمة المالكة:** `Levels/Level_1_Foundation/Configuration/include/GPlatform/Configuration/ConfigurationService.hpp`  
**تسجيل الاختبار:** `Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/CMakeLists.txt`  
**المالك:** Level 10 يملك اختبار تكامل المحرر؛ Level 1 يظل المالك الوحيد لدلالات Configuration والبيانات والسياسات والتخزين.

---

## 1. الدور والهدف

يجب أن يكون هذا الملف اختبار تكامل أمني وسلوكي موثوقاً للحد الفاصل بين واجهة EditorUI ومحول ConfigurationEditorAdapter وخدمة Configuration المركزية. يثبت أن المحرر يتعامل مع الإعدادات عبر API العام المملوك لـLevel 1، وأن كل عملية تمر بسياق المستخدم الصحيح، وتحترم التفويض والنطاق والحساسية والمراجعات، ولا تنشئ مصدراً موازياً للحقيقة.

هذا الملف ليس اختباراً لواجهة Win32 المرئية، ولا اختباراً شاملاً لكل Configuration، ولا بديلاً عن اختبارات Level 1. يجب أن يختبر مسؤولية Level 10 تحديداً: تمرير الطلبات والهوية، تحويل metadata إلى نموذج عرض آمن، التعامل الصحيح مع نتائج الخدمة وأخطائها، وتنسيق عمليات المحرر ذات الأثر.

## 2. المبدأ المعماري وحدود الملكية

المسار المطلوب إثباته:

`Authenticated Editor Host → Trusted ConfigurationPrincipal → ConfigurationEditorAdapter → ConfigurationService → Configuration Domain`

ويجب أن تعود النتيجة عبر المحول إلى نموذج عرض آمن.

### 2.1 ما يجب أن يثبته الاختبار

- استخدام ConfigurationService الفعلية أو test double مطابق تماماً للعقد العام عندما يكون اختبار الوحدة هو المقصود.
- تمرير ConfigurationPrincipal نفسه من سياق المضيف دون إعادة إنشاء أدوار أو رفع صلاحيات.
- أن كل قراءة/كتابة/كشف/استيراد/تدقيق محمية تتم عبر واجهات الخدمة الحاملة لـPrincipal.
- أن المحول لا يتجاوز الخدمة للوصول المباشر إلى Store أو Resolver أو ProfileStore أو AuditStore.
- أن المحول لا يكرر RBAC أو schema validation أو resolution أو persistence أو apply.
- أن نتائج المحول لا تكشف بيانات أكثر مما تسمح به الخدمة.
- أن فشل الخدمة أو رفض السياسة ينتقل إلى المستدعي كفشل، لا كنجاح صوري أو نتيجة فارغة مضللة.

### 2.2 ما لا يجوز لهذا الاختبار امتلاكه

لا يعيد الاختبار تعريف سلوك Configuration الداخلي، ولا يختبر تفاصيل Win32، ولا يختبر تشفير DPAPI أو atomic file replacement باعتبارها مسؤولية EditorUI. هذه السلوكيات تختبر في Level 1. هنا نثبت فقط أن المحول لا يتجاوز تلك الحدود وأنه يتعامل مع نتائجها بأمان.

## 3. استراتيجية الاختبار

يجب تقسيم التغطية منطقياً إلى مجموعات واضحة، حتى لو بقيت في executable واحد:

1. **Contract/Unit:** تحويل metadata، مرشحات البحث، حدود المدخلات، وأنواع النتائج.
2. **Integration:** تكامل حقيقي مع ConfigurationService وConfigurationPolicy وAuditStore وProfileStore.
3. **Authorization/Security:** منع الوصول غير المصرح، عزل الأدوار والمستأجرين، وعدم تسريب الأسرار.
4. **Concurrency:** تبديل السياق/تعارض المراجعات/تزامن عمليات الكتابة والاستيراد.
5. **Failure/Recovery:** أخطاء التخزين والتدقيق والاستيراد والتطبيق والإلغاء واستعادة حالة الاختبار.
6. **Regression:** إثبات عدم العودة إلى overloads غير المحمية أو مسارات المجال الموازية.

لا تخلط اختبارات المحول باختبارات خدمة Configuration التفصيلية؛ أنشئ اختبارات Level 1 المقابلة لأي سلوك لا يمكن إثباته من واجهة المحول.

## 4. قواعد جودة إطار الاختبار

- يجب أن ينتج كل فشل exit code غير صفري ورسالة تتضمن اسم الحالة والشرط المتوقع والفعلي.
- لا تعتمد على `assert` وحدها إذا كان تعطيل assertions ممكناً في أي تكوين. استخدم CHECK/REQUIRE أو إطار اختبار يضمن بقاء الفحوص فعالة في Debug وRelease.
- يجب ألا تُستخدم `/UNDEBUG` كتعويض عن تصميم اختبار غير مستقل عن إعداد البناء؛ يمكن الاحتفاظ بها كحماية إضافية، لا كآلية التحقق الوحيدة.
- كل اختبار يجب أن يثبت نتيجة قابلة للملاحظة، لا مجرد أن استدعاء الدالة لم ينهَر.
- لا تستخدم sleeps أو توقيتات عشوائية لإثبات التزامن؛ استخدم barriers/promises/latches أو مزامنة حتمية.
- لا تعتمد على بيانات أو ملفات أو حسابات من جهاز المطور.
- لا تستخدم بيانات أسرار حقيقية أو تطبعها عند فشل الاختبار.
- كل مورد مؤقت يجب أن يملك RAII cleanup، مع تحقق من فشل التنظيف دون إخفاء الفشل الأصلي.
- يجب أن تكون أسماء الحالات دقيقة ولا توحي بتغطية لم ينفذها جسم الاختبار.
- يجب أن تكون الاختبارات قابلة للتكرار منفردة وبالترتيب الكامل، وألا تعتمد على حالة اختبار سابق.

## 5. بيئة الاختبار وتهيئة Fixture

يجب إنشاء Fixture مركزي يعزل كل حالة اختبار عن الأخرى، ويهيئ:

- ConfigurationService جديدة مستقلة لكل اختبار أو مجموعة معزولة بوضوح.
- ConfigurationContext صريحاً يتضمن organization وtenant ولا يستخدم القيم الافتراضية الضمنية.
- قواعد إعدادات متنوعة: عامة، حساسة، للقراءة فقط، غير قابلة للتعديل، مؤجلة التطبيق، مهملة/deprecated، وأنواع متعددة.
- سياسة RoleBasedConfigurationPolicy ذات صلاحيات دقيقة لكل فعل ومسار ونطاق.
- AuditStore مؤقتاً ومعزولاً، مع خيار حقن فشل التخزين.
- ProfileStore/backup repository عند اختبار الاستيراد، مع ملفات مؤقتة فريدة.
- ConfigurationPrincipal لكل دور، مع subject وorganization وtenant وroles وcorrelation_id مستقل.
- مجلد اختبار خاص بصلاحيات مناسبة، واسم فريد لا يتعارض مع تشغيل متوازٍ.
- وسائل حقن الفشل التي توفرها واجهات المجال العامة أو test doubles محلية للاختبار.

يجب أن يتحقق Fixture من نجاح كل خطوة إعداد قبل الانتقال إلى assertions الخاصة بالحالة. فشل الإعداد ليس نجاحاً للاختبار ولا ينبغي ابتلاعه.

## 6. مصفوفة السلوك الوظيفي المطلوبة

### 6.1 البحث Search

يجب إثبات:

- إرجاع القواعد التي سمحت الخدمة للمستخدم برؤيتها فقط.
- البحث دون مرشح يعيد المجموعة المصرح بها كاملة ضمن حدود الخدمة.
- البحث الجزئي في المسار والفئة والمالك والوصف وفق عقد المطابقة المعلن.
- عدم حساسية حالة الأحرف للمدى المدعوم.
- نتائج صفرية صحيحة عند عدم التطابق، مع تمييزها عن أخطاء الخدمة.
- ثبات النتائج وترتيبها إذا كان الترتيب جزءاً من العقد.
- عدم ظهور metadata غير مصرح بها لمستخدم محدود الصلاحية.
- عدم إدخال قيم الإعدادات أو الأسرار ضمن حقل البحث أو نتائج Entry.
- التعامل الآمن مع المرشح الفارغ والطويل ومحارف التحكم وUTF-8 غير الصالح وفق السياسة المعلنة.
- عدم انهيار البحث أو إرجاع مسارات معدلة عند وجود Unicode أو نص عربي.

يجب ألا يدّعي الاختبار أن `std::tolower` على مستوى البايت يوفر Unicode case folding كاملاً. إذا كان البحث متعدد اللغات مطلباً، فيجب تحديد مكتبة/سياسة Unicode واختبارها صراحة.

### 6.2 إسقاط Metadata

لكل `ConfigurationEditorEntry` يجب اختبار صحة الحقول المتاحة: path وcategory وowner وdescription وtype وsensitivity وmutability وapply_policy وdeprecated.

ويجب التأكد من:

- مطابقة المسار لقيمته القانونية.
- عدم إدراج القيمة الحالية أو القيمة السرية في أي حقل.
- عدم كشف تفاصيل داخلية غير مصرح بعرضها.
- عدم تحويل نوع مجهول إلى نوع مضلل؛ يجب أن تكون دلالة `any` أو النوع غير المحدد واضحة.
- عدم فقدان حالة الحساسية أو قابلية التعديل أو سياسة التطبيق أثناء الإسقاط.

### 6.3 القراءة Read

اختبر قراءة قيمة موجودة من النوع الصحيح، وقراءة الأنواع المختلفة، والمسار غير الموجود، والقراءة غير المصرح بها، والقراءة ضمن organization/tenant خاطئين، وفشل الخدمة.

يجب أن يحافظ المحول على ConfigurationValue typed دون تحويل غير قابل للعكس، وأن يميز خطأ التفويض عن عدم الوجود وعن فشل المجال. لا يجوز أن يعيد قيمة قديمة أو افتراضية عند فشل القراءة.

### 6.4 الكتابة Write

اختبر:

- كتابة قيمة صحيحة وتأكيد انعكاسها عبر قراءة لاحقة مصرح بها.
- كتابة كل نوع يدعمه العقد.
- رفض النوع غير المطابق والقيود والقيم غير الصالحة من الخدمة.
- رفض مسار غير معروف عند تفعيل RejectUnknownKeys.
- رفض مستخدم لا يملك Write.
- رفض سياق tenant أو organization غير مطابق.
- احترام Mutability وApplyPolicy وفق قرار الخدمة.
- عدم إعلان نجاح إذا رفضت الخدمة أو فشل Apply عندما يكون Apply جزءاً من عقد العملية.
- عدم تغيير الحالة عند فشل العملية.
- عدم السماح لنتيجة Search أو metadata الظاهرة بأن تمنح حق الكتابة.
- الحفاظ على correlation_id وفاعل العملية في سجل التدقيق.

يجب اختبار أن المستخدم الذي يملك Write على مسار محدد لا يستطيع الكتابة على مسار آخر بمجرد تخمين اسمه.

## 7. التفويض والأدوار والعزل

يجب أن تكون هذه المجموعة إلزامية، لا مجرد اختبار إيجابي لدور Editor.

أنشئ principals منفصلين على الأقل:

- قارئ: Read فقط.
- كاتب محدود: Write على مسار محدد دون Read أو RevealSecret.
- محرر كامل: الصلاحيات التي تمنحها السياسة صراحة.
- مدقق: ReadAudit دون صلاحيات تعديل.
- مستخدم بلا صلاحيات.
- مستخدم من tenant آخر.
- مستخدم من organization أخرى.
- Principal منتهي/ناقص/غير صالح إذا كان العقد يدعم تمثيل هذه الحالة.

لكل عملية اختبر السماح والرفض. لا تفترض أن Write تعني Read، أو Read تعني RevealSecret، أو ReadAudit تعني قراءة الإعدادات. يجب أن تكون الصلاحيات مستقلة ما لم تنص سياسة المجال صراحة على خلاف ذلك.

اختبر كذلك أن تبديل Principal بين محولين لا يؤدي إلى تسرب صلاحيات أو نتائج مخبأة من المحول السابق، وأن correlation_id لا يُعاد استخدامه بين الطلبات المستقلة.

## 8. الأسرار وحماية البيانات

يجب أن يثبت الاختبار أن السر لا يظهر في:

- Search results أو ConfigurationEditorEntry.
- Read العادي.
- رسائل الأخطاء أو أسباب الرفض.
- سجلات التدقيق.
- تشخيصات الاختبار.
- نصوص الفشل المرسلة إلى stdout/stderr.
- نتائج PreviewImport أو metadata.
- أي تحويل أو serialization ينفذه المحول.

ويجب اختبار:

1. مستخدم يملك Read ولا يملك RevealSecret: يفشل الكشف.
2. مستخدم يملك RevealSecret للمسار المحدد: ينجح الكشف عبر الخدمة.
3. RevealSecret لمسار آخر: يرفض.
4. RevealSecret في tenant أو organization أخرى: يرفض.
5. قيمة سرية فارغة/كبيرة/متعددة الأسطر: لا تسبب تسريباً جانبياً.
6. فشل AuditStore أثناء تسجيل محاولة كشف: يتبع السلوك fail-closed المحدد في Configuration، ولا يخترع المحول نجاحاً.
7. عدم تضمين محتوى السر في assertion message أو exception أو سجل الاختبار.

لا تختبر التشفير نفسه هنا؛ اختبر واجهة المحول مع نتيجة الخدمة. تشفير الأسرار وإدارة المفاتيح واختبارات العبث والتخزين الدائم ملك Level 1.

## 9. سجل التدقيق Audit

يجب اختبار أن `Audit`:

- يمرر Principal إلى QueryAudit.
- يرفض مستخدماً لا يملك ReadAudit.
- يحترم from/to والحد limit وفق عقد الخدمة.
- يعيد أحداثاً ضمن النطاق الزمني المطلوب فقط.
- لا يعيد أحداث tenant أو organization أخرى.
- يتعامل مع from أكبر من to، وlimit صفري أو كبير، وفق نتيجة موثقة من الخدمة.
- يميز مجموعة فارغة عن فشل الاستعلام.
- لا يسرّب secret value أو token في resource أو reason أو metadata.
- يحافظ على هوية الفاعل ووقت الحدث ونتيجته وcorrelation_id عند توفرها.
- لا يتجاوز حدود pagination/retention التي يفرضها مالك المجال.

اختبر فشل AuditStore وفساد السجل في اختبارات Configuration المالكة، واختبر هنا فقط انتقال النتيجة والفشل عبر المحول.

## 10. دورة استيراد Profiles

يجب أن تغطي هذه المجموعة الواجهة العامة الحالية `PreviewImport` و`CommitImport` بصورة مترابطة:

### 10.1 PreviewImport

- ملف صالح وProfile name صحيح ونطاق صحيح.
- ملف غير موجود أو غير قابل للقراءة.
- صيغة تالفة أو إصدار غير مدعوم.
- Profile name فارغ أو غير صالح.
- مستخدم لا يملك صلاحية المعاينة/الاستيراد.
- اختلاف tenant أو organization.
- Profile يحتوي إعدادات حساسة أو مفاتيح غير مصرح بها.
- Profile يتضمن مفاتيح مجهولة أو قيم أنواعها غير مطابقة.
- عدم تعديل الحالة الدائمة أو الحالة الفعالة بمجرد المعاينة.
- عدم كشف أسرار الملف ضمن ImportPreview أو رسائل الخطأ.

### 10.2 CommitImport

- اعتماد Preview صالح مع expected_revision مطابق.
- رفض preview identifier مجهول أو منتهي أو مستهلك سابقاً.
- رفض expected_revision قديم.
- تعديل الحالة بعد المعاينة وقبل الاعتماد ثم إثبات conflict دون فقدان التعديل الأحدث.
- رفض Principal مختلف أو نطاق مختلف عن صاحب المعاينة وفق عقد المجال.
- منع إعادة تطبيق preview إذا كان single-use.
- التحقق من أن فشل commit لا يترك نصف تحديث أو حالة واجهة توحي بالنجاح.
- التأكد من أن الواجهة تعيد تحميل البيانات بعد نجاح الالتزام من مصدر الحقيقة.

إذا لم يوفر عقد الخدمة ضماناً معيناً مثل single-use أو ربط المعاينة بالفاعل، فلا تضع اختباراً يخترع هذا العقد؛ سجّل الحاجة كتغيير مطلوب في Level 1 أولاً.

## 11. المراجعات والتزامن

يجب اختبار الحالات التي يمكن أن تحدث في جلسة محرر متعددة النوافذ أو الطلبات:

- عمليتا Write متزامنتان على المسار نفسه.
- عمليتا Write على مسارين مستقلين.
- Write بالتزامن مع PreviewImport ثم CommitImport.
- تغير ContextRevision بين الطلب والمعالجة.
- تغير السياسة أو صلاحيات المستخدم أثناء الجلسة إذا كانت الخدمة تدعم ذلك.
- استدعاء Search/Read أثناء تحديث إعداد.
- تبديل المستخدم أو إغلاق جلسة المحرر أثناء عملية جارية.
- محاولة CommitImport بعد تغيير الحالة الأساسية.

استخدم مزامنة حتمية، وحدد النتيجة المتوقعة لكل سباق: نجاح واحد، conflict، رفض، أو إلغاء. يجب ألا يقبل الاختبار نتائج غير محددة أو يعتمد على ترتيب جدولة الخيوط.

لا تضع اختبار stress داخل هذا الملف إذا كان يطيل CTest العادي أو يحتاج مئات آلاف العمليات؛ أنشئ هدفاً اختيارياً منفصلاً ضمن سياسة الاختبارات.

## 12. الفشل والتعافي

اختبر انتقال الأخطاء التالية من ConfigurationService إلى المستدعي دون إخفاء أو تحريف:

- Policy denial.
- Validation failure.
- Unknown key.
- Store read/write failure.
- Audit persistence failure.
- Profile parse/import failure.
- Stale revision/conflict.
- Invalid preview token.
- Resource exhaustion أو حد نتائج متجاوز.
- Cancellation أو انتهاء الطلب إن كان مدعوماً.
- Exception من test double إذا كانت واجهة المجال تسمح بالاستثناءات.

لكل فشل تحقق من ثلاثة أشياء: النتيجة المعلنة، عدم تسريب بيانات حساسة، وعدم الإبلاغ عن نجاح أو تعديل حالة لم يحدث. يجب أن يبقى Fixture قابلاً للتنظيف حتى بعد فشل منتصف العملية.

## 13. حدود الحياة والملكية

الواجهة الحالية تحتفظ بمرجع إلى ConfigurationService وبنسخة من ConfigurationPrincipal. يجب أن يثبت الاختبار/عقد الاستخدام أن:

- ConfigurationService تعيش أطول من كل Adapter والعمليات التي تستعملها.
- لا يحتفظ المحول بمؤشر أو مرجع إلى بيانات مؤقتة من الخدمة بعد انتهاء صلاحيتها.
- لا تتم مشاركة Adapter بين جلسات مستخدمين بطريقة تسمح بتغيير Principal أثناء الطلب.
- لا يُستخدم Adapter بعد تدمير الخدمة.
- إغلاق EditorUI لا يؤدي إلى إتلاف ConfigurationService التي يملكها المضيف.
- لا ينشئ المحول أو الاختبار خدمة Configuration عالمية مخفية.

إذا كان ضمان lifetime لا يمكن اختباره بأمان من API الحالي، يجب أن يكون عقد الملكية موثقاً ومفروضاً في Composition Root، لا بمحاولة اختبار سلوك undefined behavior.

## 14. العزل والتنظيف والاختبارات المتوازية

- استخدم مجلداً فريداً لكل Fixture، لا اسماً ثابتاً مشتركاً لكل عمليات الاختبار.
- لا تحذف مجلداً عاماً أو مساراً خارج sandbox الخاص بالاختبار.
- لا تعتمد على `temp_directory_path()/constant-name` دون suffix فريد.
- نظّف الملفات والسجلات والـprofiles والنسخ الاحتياطية عبر RAII.
- اختبر تشغيل executable مرتين بالتوازي دون تصادم.
- لا تستخدم موارد المستخدم الفعلية أو إعدادات النظام.
- يجب أن يكشف الاختبار فشل cleanup دون إخفاء الخطأ الأصلي.
- لا تترك أسراراً أو ملفات profile تحتوي قيماً حساسة بعد انتهاء الاختبار.

## 15. اختبارات الحدود والبيانات العدائية

تتضمن بيانات الاختبار:

- مسارات فارغة، طويلة، غير صالحة، أو تحتوي separators غير مسموحة.
- filter فارغ وطويل جداً ومحارف تحكم وUnicode مختلط.
- وصفاً يحتوي نصاً يشبه HTML أو أوامر shell أو أسطر سجل.
- أسماء فئات ومالكين متشابهة.
- قيم typed حدودية: أعداد سالبة/قصوى، bool، strings طويلة، arrays/maps إن كانت مدعومة.
- قيم حساسة متطابقة مع نصوص الخطأ لاكتشاف التسريب.
- Profile paths غير موثوقة ومحاولات path traversal؛ مسؤولية رفض المسارات تقع في خدمة Configuration، ويثبت المحول عدم تجاوزه لها.
- قيم مكررة أو متعارضة داخل ملف الاستيراد وفق قواعد المجال.

لا تنفذ الاختبارات أوامر shell أو تفتح مسارات غير موثوقة لمجرد اختبارها.

## 16. عدم التكرار مع Level 1

يجب الحفاظ على الفصل التالي:

| المجال | الاختبار المالك |
|---|---|
| schema/type validation وunknown keys | Level 1 Configuration |
| RBAC والسياسات التفصيلية | Level 1 Configuration |
| تشفير/فك الأسرار والتخزين الآمن | Level 1 Configuration |
| atomic save وcrash recovery وmigration | Level 1 Configuration |
| profile format/import/export/backup internals | Level 1 Configuration |
| audit durability/retention/integrity | Level 1 Configuration |
| تمرير Principal والنتيجة عبر المحول | Level 10 EditorUI |
| إسقاط metadata الآمن وSearch behavior | Level 10 EditorUI |
| فصل صلاحيات العرض عن صلاحيات التنفيذ من منظور المحرر | Level 10 EditorUI + Level 1 |
| Preview/Commit orchestration من واجهة المحرر | Level 10 EditorUI |

اختبار التكامل يجوز أن يستدعي مكونات Level 1 الحقيقية، لكنه لا يصبح بديلاً عن اختبارات Level 1 ولا ينقل ملكية السلوك إلى Level 10.

## 17. CMake وCTest

يجب أن يظل الهدف:

`GPlatformConfigurationEditorAdapterTests`

مرتبطاً بـ`GPlatformEditorUI` وهدف Configuration المصدّر، وأن يسجل باسم واضح مثل:

`GPlatform.ConfigurationEditorAdapter`

والـlabels الحالية `editor;configuration;integration` مناسبة لاختبار تكامل المحول. عند فصل اختبارات الأمن أو concurrency أو failure إلى executable مستقل، يجب إضافة labels مطابقة لنوع الاختبار وعدم وضع stress/soak ضمن الاختبارات السريعة افتراضياً.

قواعد البناء:

- لا تضف مصادر إنتاجية إلى executable الاختبار إذا كانت مملوكة بالفعل لـGPlatformEditorUI.
- لا تكرر تجميع ConfigurationEditorAdapter.cpp في أكثر من هدف.
- استخدم C++20 بما يتوافق مع المكتبة.
- يجب أن تبقى الفحوص فعالة في كل configurations.
- لا تشغل أدوات خارجية أو تنشئ ملفات في source tree أثناء configure.
- لا تستخدم `file(GLOB)` لجمع الاختبارات.
- لا تسجل اختباراً لا ينفذ assertions فعالة.
- لا تغير اعتماديات Level 1 أو CMake الخاص به من هذا الاختبار.

## 18. أوامر التحقق المرجعية

من جذر المستودع، وبناءً على خيارات المشروع الفعلية:

```powershell
cmake -S . -B build -DGPLATFORM_BUILD_TESTS=ON
cmake --build build --config Debug --target GPlatformConfigurationEditorAdapterTests
ctest --test-dir build -C Debug -R "^GPlatform.ConfigurationEditorAdapter$" --output-on-failure
```

وللتحقق من بقاء assertions/الفحوص فعالة في Release:

```powershell
cmake --build build --config Release --target GPlatformConfigurationEditorAdapterTests
ctest --test-dir build -C Release -R "^GPlatform.ConfigurationEditorAdapter$" --output-on-failure
```

هذه أوامر مرجعية وليست تقرير نجاح. يجب تسجيل compiler وgenerator وconfiguration ونتيجة CTest الفعلية. لا تدّعِ نجاح Windows/MSVC أو runtime أو sanitizer دون تشغيل حقيقي على البيئة المناسبة.

## 19. معايير القبول النهائية

لا يعتبر الاختبار مكتملاً إنتاجياً حتى تتحقق جميع البوابات التالية:

1. فحوصه فعالة في Debug وRelease ولا تعتمد على assert قابل للتعطيل.
2. يثبت Search وmetadata projection والقراءة والكتابة والنتائج السلبية.
3. يثبت الفصل بين Read وWrite وRevealSecret وReadAudit.
4. يثبت عزل organization وtenant وPrincipal.
5. يثبت عدم تسريب السر في كل مخرجات المحول والاختبار.
6. يثبت Audit filters/limits والرفض والتعامل مع الأخطاء.
7. يثبت دورة PreviewImport/CommitImport بما فيها stale revision والفشل.
8. يثبت أن فشل الخدمة لا ينتج نجاحاً زائفاً ولا حالة جزئية غير معتمدة.
9. يختبر التزامن بتنسيق حتمي، أو يفصل ما يحتاج stress في suite مستقلة.
10. يثبت أن المحول لا يتجاوز ConfigurationService ولا يعيد تنفيذ منطق المجال.
11. يعمل مستقلاً وبالتوازي ولا يعتمد على حالة خارجية.
12. ينظف كل موارده المؤقتة حتى عند الفشل.
13. يتوافق مع ملكية الاختبارات واتجاه الاعتماد المحدد في المستودع.
14. كل حالة اختبار تحمل اسماً دقيقاً ودليلاً واضحاً على السلوك الذي تثبته.
15. توجد نتائج تشغيل فعلية موثقة لكل configuration معلن.

## 20. تنظيم مقترح لحالات الاختبار

يمكن تقسيم التنفيذ إلى دوال مساعدة واضحة مثل:

- `TestSearchReturnsOnlyAuthorizedMetadata`
- `TestSearchFilterIsDeterministicAndSafe`
- `TestEntryProjectionPreservesRuleMetadata`
- `TestReadRequiresScopedReadPermission`
- `TestWriteRequiresScopedWritePermission`
- `TestWritePreservesTypedValues`
- `TestWritePropagatesValidationAndApplyFailures`
- `TestRevealSecretRequiresExplicitPermission`
- `TestSecretsNeverAppearInSearchOrAudit`
- `TestAuditRequiresReadAuditPermission`
- `TestAuditHonorsRangeAndLimit`
- `TestPreviewImportDoesNotMutateConfiguration`
- `TestCommitImportRejectsStaleRevision`
- `TestCommitImportRejectsInvalidOrReusedPreview`
- `TestPrincipalAndTenantIsolation`
- `TestConcurrentWritesProduceDefinedConflict`
- `TestServiceFailureIsPropagatedWithoutFalseSuccess`
- `TestFixtureCleanupIsIsolatedAndRepeatable`

هذه أسماء مقترحة وليست ادعاءً بأن هذه الحالات موجودة بالفعل. لا تضف أسماء اختبار دون تنفيذ حقيقي.

## 21. ما لا يجوز اعتباره دليلاً على الاكتمال

لا يكفي أي مما يلي منفرداً:

- نجاح بناء executable.
- نجاح حالة واحدة لكل API.
- استخدام ProductionMode دون اختبار الرفض والتفويض.
- وجود دور Editor يملك جميع الصلاحيات ثم اختبار المسار الإيجابي فقط.
- فحص أن Audit غير فارغ دون فحص النطاق والتسريب.
- فحص أن RevealSecret يعيد قيمة دون اختبار مستخدم غير مخول.
- استدعاء PreviewImport دون CommitImport أو دون التحقق من عدم تغيير الحالة.
- تشغيل الاختبار في Debug فقط.
- الاعتماد على `assert` مع افتراض أن كل بيئات البناء تعطل NDEBUG.
- وجود CTest registration دون تشغيل CTest.
- وجود هذه الوثيقة أو أي وثيقة أخرى.

## 22. المبدأ النهائي

يجب أن يكون `ConfigurationEditorAdapterTests.cpp` بوابة ثقة تثبت أن محرر GPlatform هو مستهلك آمن لخدمة Configuration المركزية، لا مالكاً موازياً لها. يجب أن يثبت الاختبار الصلاحيات على مستوى الفعل والمورد والنطاق، وسلامة تدفق الأسرار، وصحة دورة الاستيراد، والتعامل مع التعارضات والفشل، مع إبقاء اختبارات المجال العميقة لدى Level 1.

**تعريف الإنجاز:** يكتمل هذا الاختبار عندما يثبت سلوك المحول الحقيقي عبر نتائج قابلة للتكرار، ويكشف أي تجاوز للتفويض أو تسريب أو نجاح زائف، ويظل مستقلاً عن البيئة وقابلاً للتشغيل في كل configurations المعتمدة. الوثيقة تحدد الهدف؛ ولا تمثل إثباتاً بأن التنفيذ الحالي قد حققه.
