# الخطة المعمارية الرئيسية لنظام Asset Reference Resolution في GPlatform

**المستوى:** Level 2 — Project & Asset Content Management  
**الوحدة المالكة:** `AssetReferenceResolution`  
**نوع الوثيقة:** تدقيق للكود الحالي + تصميم مستهدف + خارطة طريق تنفيذية.  
**نطاق المراجعة:** ملفات الوحدة، AssetRegistry، تسجيل البناء والاختبار في CMake، وحدود التكامل مع DependencyExtraction.  
**الحالة:** وثيقة تخطيط؛ لا تعني أن التحسينات المقترحة قد نُفذت.

**تحديث التنفيذ:** هذه الوثيقة بدأت كخطة تدقيق، لكن نُفّذت بالفعل أجزاء من المرحلتين 0 و1 وجزء من المرحلة 2. حالة التنفيذ التالية هي المرجع الأحدث عند وجود تعارض مع ملاحظات التدقيق التاريخية أدناه.

### المنفّذ فعلياً في المصدر

- تصحيح حالات `TypeMismatch` و`ContentMismatch` و`Missing`، وإضافة `HashMalformed` و`HashUnavailable` و`InvalidRegistryContext` و`IoError` مع إبقاء القيم الرقمية للحالات القديمة بترتيبها.
- إضافة `ResolutionPolicy`؛ GUID الموجود هو المرجع الحاكم افتراضياً، ولا يسمح بتجاوز تعارضه إلا عند تفعيل سياسة ترحيل صريحة.
- التحقق من SHA-256 (64 خانة hex) وتطبيعه إلى lowercase.
- التحقق من وجود جذري المشروع والأصول، وتثبيت مساريهما canonical والتحقق من الاحتواء.
- إضافة `AssetRegistrySnapshot` immutable مع generation وفهارس GUID/path/SHA-256. عمليات Validate الدفعي تستخدم snapshot واحداً بدلاً من مسح جميع الأصول لكل مرجع.
- إضافة `OpenResolvedAsset()` و`SecureAssetHandle`: فحص مكونات المسار ورفض reparse points، فتح الملف بمقبض Windows، التحقق من أن المسار النهائي من المقبض يطابق المسار canonical المتوقع نفسه ويظل داخل جذر الأصول، وحساب SHA-256 من المقبض المفتوح قبل تسليمه. `ReadAll()` يقرأ من المقبض نفسه مع حد أقصى للحجم.
- إضافة اختبارات مصدرية للحالات الدقيقة، السياسات، snapshots، القراءة عبر المقبض، منع rename أثناء بقاء المقبض مفتوحاً، كشف تعديل الملف بعد Scan، ومحاولة symlink escape (تُنفذ فقط إذا سمحت صلاحيات Windows بإنشاء symlink).

### ما لا يزال غير منفّذ

- `ProjectId/RegistryNamespace` وترحيل schema للمراجع القديمة.
- diagnostics غنية تشمل provenance وremediation وملخصات المرشحين.
- ضمان thread-safety لكل واجهات Registry القديمة التي تعيد references/pointers؛ على المستهلكين المتزامنين استخدام `CaptureSnapshot()`.
- `RebindPlan` وtransaction حفظ متعددة المستندات وjournal/undo عبر ProjectManagement.
- ربط AssetCooking وContentBrowser وResourceManagement بعقد موحد لاستخدام secure handle.
- cancellation/progress لدفعات Validate، واختبارات stress/performance/fuzz.
- التحقق الفعلي من build وCTest؛ لم يتم تشغيلهما في هذه الدفعة.

**حد أمني:** `Resolve()` وحدها تعيد نتيجة preflight تتضمن مساراً؛ المستهلك الذي سيقرأ bytes يجب أن يستخدم `OpenResolvedAsset()` ويحتفظ بـ`SecureAssetHandle`. إعادة فتح `AssetRecord::relativePath` بعد Resolve تلغي ضمان المقبض.

---

---

## 1. الملخص التنفيذي

نظام **Asset Reference Resolution** مسؤول عن حل المراجع الدائمة للأصول داخل المشروع. عندما يشير مشهد أو مادة أو Timeline أو إعداد إلى أصل بواسطة GUID، يجب أن يبقى المرجع صالحاً حتى لو تغير مسار الملف أو أعيدت تسمية الأصل. وإذا فُقدت هوية GUID القديمة، يمكن استخدام المسار المعروف أو بصمة المحتوى كوسيلة استرداد، بشرط ألا يخمّن النظام بين أصول متشابهة.

الوحدة الحالية تمتلك أساساً عملياً جيداً:
- مرجع يحتوي GUID ونوع الأصل والمسار النسبي السابق وSHA-256 اختياري.
- أولوية حل تبدأ بـGUID، ثم المسار، ثم استعادة المحتوى.
- التحقق من نوع الأصل وبصمة المحتوى عند وجودها.
- رفض المسارات المطلقة ومسارات traversal والخروج عن مجلد الأصول.
- رفض الاختيار عند وجود أكثر من أصل يطابق بصمة المحتوى.
- إعادة ربط المرجع في الذاكرة بعد نجاح غير ملتبس.
- تحقق دفعي لا يغير مدخلاته.
- اختبار مخصص مسجل في CMake.

لكنها ما زالت **مكوّناً أولياً لحل مرجع واحد مقابل Registry snapshot**، وليست بعدُ منظومة هوية أصول وإصلاح مراجع على مستوى المشروع. أهم الفجوات هي:
1. حالة `TypeMismatch` معرفة في enum لكنها لا تُعاد من التنفيذ؛ والاختبار الحالي يتوقع `Missing` لحالة النوع الخطأ، بينما README يعد بتقرير mismatch منفصل.
2. التحقق من المسار يتم قبل أن يفتح المستهلك الملف لاحقاً؛ canonicalization وحدها لا تمنع سباق symlink/TOCTOU بين الفحص والاستخدام.
3. إعادة الربط تعدل كائن المرجع في الذاكرة فقط؛ لا توجد معاملة persistence على مستوى الوحدة تضمن حفظ كل المراجع المرتبطة معاً.
4. استعادة المحتوى تمر على جميع أصول Registry لكل مرجع؛ وهذا يتحول إلى تكلفة (O(R 	imes A)) في التحقق الدفعي عند غياب GUID والمسار.
5. لا يوجد عقد واضح لتزامن Registry أو snapshot ثابت أثناء عملية resolve.
6. لا توجد هوية مشروع/Registry namespace ضمن المرجع لمنع إساءة استعمال مرجع من مشروع آخر.
7. الاختبارات الحالية تغطي happy paths وبعض حالات الرفض، لكنها لا تغطي symlinks/junctions والسباقات والتغييرات المتزامنة والـhash failure والسيناريوهات الكبيرة.

**القرار المعماري:** احتفظ بـAssetRegistry باعتباره مالك GUID وفهرسة الأصول والبيانات الوصفية، واحتفظ بـAssetReferenceResolution باعتباره مالك سياسة حل المراجع والاسترداد والتشخيص وإصلاح المراجع. لا تكرر فهرس الأصول أو استخراج التبعيات داخل هذا النظام.

---

## 2. ما هو النظام وما مسؤولياته؟

### 2.1 تعريف رسمي

Asset Reference Resolution هو خدمة تحوّل مرجعاً محفوظاً داخل مستند أو أصل إلى AssetRecord حالي موثوق، مع بيان طريقة الوصول ودرجة الثقة وأسباب الفشل. يجب أن تضمن الخدمة أن المرجع:
- ينتمي إلى المشروع/مساحة الأصول الصحيحة.
- يشير إلى أصل موجود فعلياً داخل حدود المشروع المسموح بها.
- يطابق النوع المتوقع.
- يطابق بصمة المحتوى المطلوبة إذا كانت جزءاً من عقد المرجع.
- لا يُعاد ربطه عند وجود غموض أو تعارض في الهوية.
- يمكن حفظ نتيجة الإصلاح بطريقة ذرية وقابلة للتراجع.

### 2.2 ما لا ينبغي أن يفعله

- لا ينشئ GUID ولا يملك قاعدة بيانات الأصول؛ هذا دور AssetRegistry.
- لا يحلل ملفات OBJ/glTF/FBX أو يستخرج مراجعها؛ هذا دور AssetImportPipeline وDependencyExtraction وفق حدود كل منهما.
- لا يحمّل Mesh/Texture إلى الذاكرة أو GPU؛ هذا دور ResourceManagementPipeline/ResourceManager.
- لا يغير ملفات المشروع أو المشاهد أثناء عملية Resolve عادية.
- لا يخمّن الأصل المقصود اعتماداً على الاسم وحده أو تشابه المسارات.
- لا يعتبر SHA-256 دليلاً على أن أصلين متطابقان دلالياً؛ إنه يثبت تطابق bytes فقط.
- لا يحول missing reference إلى asset جديد تلقائياً من دون سياسة موافقة/ترحيل واضحة.

### 2.3 حالات الاستخدام

1. فتح مشروع بعد نقل مجلد Assets أو إعادة تسمية ملفات.
2. فتح مشهد محفوظ يشير إلى GUID لم يعد موجوداً في Registry الحالي.
3. استعادة أصل من مسار جديد مع بقاء محتواه مطابقاً.
4. كشف مرجع يشير إلى نوع خاطئ، مثل Texture بدلاً من Model.
5. كشف أصل تغيرت بايتاته بينما ظل اسمه ومساره كما هما.
6. إصلاح مراجع متعددة بعد عملية Move/Rename من داخل Content Browser.
7. فحص سلامة مشروع كامل قبل فتح المشاهد أو التصدير أو التشغيل.
8. ترحيل مستندات قديمة من path-only references إلى GUID references.
9. مقارنة مراجع المشروع مع Registry بعد merge أو sync من Version Control.

---

## 3. ماذا يحتوي النظام حالياً؟

### 3.1 الملفات الحالية

| الملف | المحتوى |
|---|---|
| `include/GPlatform/Project/AssetReferenceResolver.hpp` | AssetReference، حالات الحل، نتيجة الحل، وواجهة resolver |
| `src/AssetReferenceResolver.cpp` | أولوية GUID/path/content، فحص المسار، إعادة الربط، التحقق الدفعي |
| `tests/AssetReferenceResolutionTests.cpp` | اختبارات GUID، نقل/إعادة تسمية، digest ambiguity، type، traversal، batch |
| `README.md` | الملكية والمسؤوليات والاعتماد على AssetRegistry |
| `ARCHITECTURE_FILE_MAP.md` | خريطة الملفات |
| `CHANGELOG.md` | تاريخ فصل الوحدة |

### 3.2 نموذج المرجع الحالي

`AssetReference` يحتوي:
- `assetGuid`: GUID دائم.
- `expectedType`: نوع الأصل المتوقع.
- `lastKnownRelativePath`: المسار النسبي السابق.
- `contentSha256`: بصمة محتوى اختيارية، مطلوبة لمسارات الاسترداد القائمة على المحتوى.

`AssetReferenceStatus` يعرف:
- `ResolvedByGuid`
- `ResolvedByPath`
- `RecoveredByContent`
- `Missing`
- `Ambiguous`
- `TypeMismatch`
- `ContentMismatch`
- `UnsafePath`

`AssetReferenceResolution` يحمل الحالة وAssetRecord وعدد المرشحين، ويحدد نجاح الحل عبر `IsResolved()`.

### 3.3 خوارزمية الحل الحالية

1. إذا كان المسار السابق موجوداً وكان مطلقاً أو يحتوي على `..`، تعاد `UnsafePath`.
2. البحث عن GUID في AssetRegistry.
3. إذا وجد، يجري فحص النوع والبصمة (إذا كانت موجودة) وسلامة الملف؛ عند النجاح تكون النتيجة `ResolvedByGuid`.
4. البحث عن المسار السابق في Registry، ثم التحقق من النوع والبصمة وسلامة الملف؛ عند النجاح تكون `ResolvedByPath`.
5. إذا كانت SHA-256 موجودة، يتم المرور على أصول Registry للعثور على الأصول المطابقة للبصمة والنوع والمسار الآمن.
6. مرشح واحد ينتج `RecoveredByContent`، وأكثر من مرشح ينتج `Ambiguous`.
7. عند عدم النجاح تعاد `ContentMismatch` أو `Missing` وفق علم mismatch داخلي.
8. `ResolveAndRebind` يحدث GUID والمسار والبصمة في كائن المرجع بعد نجاح الحل فقط.
9. `Validate` ينفذ Resolve لكل عنصر ويعيد النتائج من دون تعديل قائمة المراجع.

### 3.4 التكامل والبناء

- التنفيذ مدرج في `src/CMakeLists.txt` ضمن `GPlatformRuntime`.
- include directory الخاص بالوحدة متاح لـRuntime.
- يوجد هدف `GPlatformAssetReferenceResolutionTests` في CMake الجذري عند تفعيل `GPLATFORM_BUILD_TESTS`.
- الاختبار مسجل باسم `GPlatform.AssetReferenceResolution` ومصنف labels: assets/references/recovery/integration.
- الاختبار يربط بـ`GPlatformRuntime`، ولذلك هو اختبار تكاملي أكثر من كونه اختبار وحدة معزولاً.
- AssetReferenceResolver يعتمد على API العام لـAssetRegistry ويحتفظ بمرجع const إليه.
- AssetRegistry هو مالك AssetRecord وGUID وSHA-256؛ Registry الحالي يعيد فحص SHA-256 للملفات عند Scan.

**الحالة:** الوحدة ليست مجرد توثيق؛ يوجد API وتنفيذ واختبار وتسجيل بناء فعلي. لم يتم تشغيل build أو CTest أثناء إعداد هذه الوثيقة.

---

## 4. تدقيق الكود: العيوب والفجوات

التصنيف:
- **مؤكد:** واضح من التنفيذ الحالي أو الاختبار أو CMake.
- **مخاطرة/يحتاج تحققاً:** يعتمد على طريقة الاستخدام أو نظام الملفات أو التزامن ولم يثبت باختبار runtime في هذا التدقيق.

### 4.1 P0 — TypeMismatch لا يعمل كما يعد العقد

**المؤكد:**
- enum يحتوي `TypeMismatch`.
- التنفيذ لا يعيّن `AssetReferenceStatus::TypeMismatch` في أي مسار.
- عند العثور على GUID أو path ثم فشل Matches بسبب النوع، يتم ضبط `identityMismatch` ثم قد تنتهي النتيجة إلى `ContentMismatch`.
- اختبار النوع الخاطئ الحالي يتوقع `Missing`، ولا يختبر حالة `TypeMismatch` رغم وجودها في enum.
- README يذكر أن النظام يميز type-mismatched عن missing/content-mismatched.

**المطلوب:**
- تعريف جدول انتقال حالات رسمي.
- التمييز بين: GUID موجود لكن نوعه خطأ، path موجود لكن نوعه خطأ، digest موجود لكن النوع لا يطابق، وغياب الأصل تماماً.
- تحديث الاختبارات لتثبت كل حالة.
- عدم تغيير معنى الحالات بصمت؛ توثيق compatibility إذا كان مستهلكون يعتمدون على القيم الحالية.

### 4.2 P0 — فحص المسار ليس ضماناً ضد TOCTOU

التنفيذ يستخدم `weakly_canonical` ثم يقارن مكونات المسار ويؤكد أن الملف regular file. هذا جيد كطبقة containment أولية، لكنه لا يضمن أن الملف الذي سيفتحه المستهلك لاحقاً هو نفس الكائن الذي تم فحصه.

**المشكلة:** بين Resolve وفتح الملف، يمكن أن يتغير أحد مكونات المسار أو يستبدل symlink/junction، فتكون نتيجة الفحص قديمة. كما أن `Resolve` يعيد AssetRecord يحوي path لا file handle موثوقاً.

**المطلوب:**
- إضافة API يربط التحقق بالاستخدام: فتح آمن تحت جذر موثوق ثم التحقق من نوع الكائن والهوية عبر handle/file descriptor نفسه.
- على Windows: تصميم adapter يعتمد على فتح handles مع سياسة reparse-point واضحة والتحقق من المسار النهائي/هوية الملف على handle نفسه؛ لا تعتمد على فحص path ثم فتحه لاحقاً.
- منع directory junction/reparse escape وفق سياسة صريحة.
- لا تجعل كل المستهلكين يعيدون تنفيذ containment logic بأنفسهم.
- إضافة اختبارات race/adversarial، مع توضيح أن path-only preflight لا يساوي حماية TOCTOU كاملة.

هذا التوجه متوافق مع إرشادات التعامل الآمن مع الملفات التي توصي بتجنب فحص المسار ثم استخدامه لاحقاً، وبالتحقق من الكائن المفتوح نفسه. راجع المراجع التقنية في القسم 14.

### 4.3 P0 — حدود المشروع ومجلد الأصول تحتاج عقد إعداد صريح

- constructor يقبل `projectRoot` و`assetDirectory` من دون نتيجة تحقق أو error object.
- `projectRoot` يصبح absolute ثم lexically_normal، بينما الجذر الفعلي يستخدم weakly_canonical أثناء الفحص.
- لا يوجد عقد واضح يفرض أن `assetDirectory` نسبي وآمن وموجود داخل project root.
- لا توجد حالة مميزة مثل InvalidProjectRoot أو InvalidAssetRoot.
- لا يوجد تعريف لسلوك الجذر إذا كان symlink أو junction أو تغير أثناء حياة resolver.

**المطلوب:** `AssetRootContext` منشأ ومتحقق منه مرة واحدة، يحفظ canonical root وhandle/identity حيث تسمح المنصة، ويمنع إنشاء resolver بحالة غير صالحة.

### 4.4 P1 — سياسة GUID مقابل المحتوى غير مكتملة

المرجع يجمع GUID وdigest، لكن يجب تعريف semantics بدقة:

- هل GUID هو الهوية الأساسية حتى إذا تغير المحتوى؟ في معظم workflows نعم، مع إظهار حالة ChangedContent بدلاً من استبدال الأصل.
- هل digest دليل لاستعادة الأصل بعد حذف GUID فقط، أم يمكنه تجاوز GUID موجوداً لكن محتواه مختلفاً؟ يجب أن يكون ذلك قراراً صريحاً.
- إذا كان GUID يشير إلى أصل موجود لكن digest مختلف، ثم وجد أصل آخر يحمل digest المطلوب، هل يجوز استرداده؟ السلوك الحالي قد ينتقل إلى البحث بالمحتوى. هذا قد يكون مناسباً لسياسة recovery معينة، لكنه قد يعيد ربط مرجع إلى duplicate غير مقصود.
- يجب عدم الخلط بين **Asset Identity** و**Content Identity**. أصلان قد يملكان bytes متطابقة لكنهما أصلان مستقلان في المشروع، أو قد يتشاركان نفس المحتوى عبر deduplication مع بقاء مراجع وهوية منفصلة.

**التوصية:** وضع `ResolutionPolicy` يحدد:
- `StrictGuid`: إذا وجد GUID، لا يستبدل به أصل آخر عند mismatch.
- `GuidThenVerifiedRecovery`: يسمح بالاسترداد بعد GUID مفقود فقط.
- `LegacyPathMigration`: يسمح بالمسار كإشارة ترحيل وفق قيود.
- `ContentRecovery`: يستخدم digest فقط بعد فقدان الهوية الأساسية وبحسب سياسة duplicate.

يجب أن تكون السياسة الافتراضية محافظة، ولا تتجاوز GUID موجوداً ومتعارضاً تلقائياً.

### 4.5 P1 — لا توجد هوية مشروع ضمن AssetReference

GUID وحده قد يكون فريداً ضمن Registry واحد لا على مستوى كل المشاريع/النسخ. لا يوجد في `AssetReference` الحالي ProjectId/RegistryNamespace.

**المطلوب:**
- إضافة `projectId` أو `registryNamespace` في صيغة المرجع المستقبلي.
- تحديد هل المرجع cross-project مسموح، وإذا كان مسموحاً فليكن عبر ExternalAssetReference صريح.
- منع فتح مشروع A بمراجع من مشروع B لمجرد تطابق GUID أو SHA.
- وضع migration للملفات القديمة التي لا تحمل project namespace.

### 4.6 P1 — التحقق من digest ضعيف كعقد إدخال

- لا يوجد تحقق ظاهر أن `contentSha256` يتكون من 64 خانة hex.
- المقارنة نصية وحساسة لحالة الأحرف؛ Registry ينتج lowercase، لذلك hash صحيح بحروف uppercase قد لا يطابق.
- لا توجد حالة HashMalformed أو HashUnavailable.
- لا يميز التنفيذ بين hash فارغ بسبب فشل حساب SHA وبين غياب hash في سجل قديم.
- لا توجد خوارزمية/نسخة digest معلنة داخل المرجع؛ الحقل اسمه sha256 حالياً، لكن versioned identity envelope أكثر قابلية للتطور.

**المطلوب:**
- parse/normalize للـhex مع رفض أي قيمة malformed.
- تمثيل digest كنوع typed لا string حر.
- خزن algorithm ID وdigest bytes/encoding version عند تطوير schema.
- إرجاع HashUnavailable عندما لا يمكن التحقق من بصمة مطلوبة.
- لا تستخدم digest فارغاً كأنه دليل على سلامة الأصل.

### 4.7 P1 — أداء البحث بالمحتوى والتحقق الدفعي

- عند fallback بالمحتوى، يمر التنفيذ على `m_registry.GetAssets()` لكل مرجع.
- `Validate` يكرر Resolve لكل مرجع؛ أسوأ حالة (O(R 	imes A))، حيث R عدد المراجع وA عدد الأصول.
- لا توجد خريطة SHA-256 → candidate IDs ضمن resolver.
- لا توجد batch resolution plan تجمع GUID/path/digest requests وتستفيد من snapshot/index واحد.
- لا يوجد cancellation/progress للعمليات الكبيرة.

**المطلوب:**
- AssetRegistry يوفر public query/index حسب SHA-256 أو snapshot جاهز.
- بناء `AssetReferenceResolutionContext` مرة واحدة للدفعة.
- ترتيب التنفيذ: GUID batch lookup، ثم path batch lookup، ثم digest candidate lookup.
- استخدم immutable snapshot/version حتى لا تتغير النتائج وسط الدفعة.
- لا تنسخ فهرس Registry إلى resolver؛ استهلك query API يملكه Registry.

### 4.8 P1 — تزامن Registry وعمر المؤشرات

- Resolver يحتفظ بـ`const AssetRegistry&`؛ هذا يعني أن عمر Registry يجب أن يتجاوز resolver.
- AssetRegistry الحالي يخزن vector ويعيد pointers/references إلى عناصره.
- Scan يستبدل vector عند نجاح المسح، ولا يظهر في API عقد lock أو snapshot أو thread-safety.
- إذا جرى Scan بالتوازي مع Resolve أو أثناء استخدام AssetRecord pointer فقد يحدث invalidation/data race بحسب نمط الاستخدام.

**المطلوب:**
- تعريف thread-safety contract.
- الأفضل نشر `shared_ptr<const AssetRegistrySnapshot>` immutable لكل generation.
- كل عملية resolve تمسك snapshot ثابتاً طوال العملية.
- لا تحتفظ بمؤشر إلى عنصر Registry خارج عمر snapshot.
- إضافة generation/version إلى نتائج الحل حتى يمكن اكتشاف stale result قبل persistence.

### 4.9 P1 — إعادة الربط ليست عملية حفظ

`ResolveAndRebind` ينسخ AssetReference ويحدث GUID/path/hash ثم يعيد الكائن إلى الذاكرة. لا يحفظ هذا التغيير في Scene أو ProjectManifest أو Material أو Timeline.

**المطلوب:**
- فصل `Resolve` (قراءة فقط) عن `PlanRebind` (اقتراح تعديل) و`ApplyRebindTransaction` (تعديل مستندات).
- إنشاء RebindPlan يحوي كل المراجع القديمة والجديدة وأسباب التغيير ونسخ المستندات.
- التحقق من عدم وجود تعارضات قبل الحفظ.
- حفظ جميع المستندات المتأثرة بمعاملة/عملية atomic أو journal-backed حسب خدمة persistence المالكة.
- إنشاء backup/undo record، وعدم حفظ أي تغيير إذا فشل عنصر واحد في strict batch.
- دعم dry-run وpreview قبل Apply.
- لا تجعل AssetReferenceResolution يملك serialization لكل أنواع المستندات؛ استدعِ public persistence contracts الخاصة بها.

### 4.10 P1 — نتائج الحل غير كافية للتشخيص

النتيجة الحالية تحمل status وAssetRecord وcandidateCount فقط. لا توضح:
- أي مرحلة فشلت.
- هل فشل GUID بسبب غياب أو mismatch.
- هل path كان آمناً لكنه غير موجود.
- هل digest غير صالح أو لم يتوفر.
- قائمة مرشحين (IDs/relative paths) عند Ambiguous.
- هل تم استخدام fallback ولماذا.
- هل النتيجة قابلة للإصلاح تلقائياً أو تتطلب قرار المستخدم.

**المطلوب:** `ResolutionDiagnostic` مع stable error code وseverity وstage وcandidate summaries وremediation. يجب ألا تعرض مسارات مطلقة حساسة في logs افتراضياً.

### 4.11 P2 — المقارنة وتطبيع المسارات عبر Windows

- `IsWithin` يقارن مكونات filesystem::path بالمساواة النصية.
- Windows عادةً يستخدم دلالات case-insensitive في ملفات كثيرة، بينما مقارنة path components قد تكون case-sensitive.
- يلزم تعريف سياسة case sensitivity حسب filesystem/volume بدلاً من افتراض تحويل lowercase دائماً.
- يجب اختبار Unicode normalization، أسماء الملفات ذات trailing dots/spaces، reserved device names، separator variations، junctions وUNC.
- لا تطبق lowercase على كل المسارات بشكل أعمى؛ ذلك قد يفسد أسماء صالحة على أنظمة case-sensitive مستقبلاً.

### 4.12 P2 — هوية الملف الفيزيائية والتغييرات خارج المشروع

- SHA-256 يحدد تطابق bytes، لكنه لا يحدد ما إذا كان الملف الأصلي قد نُقل أو نُسخ.
- لا توجد metadata لملكية الأصل/مصدره أو تاريخ move/rename.
- لا يوجد دعم لتفسير version-control rename/copy metadata.
- لا يوجد Asset Alias أو Redirect record عند merge أو نقل مقصود.
- لا يوجد مفهوم explicit replacement الذي يميز استبدال أصل موجود عن استعادة أصل قديم.

**المطلوب:** Asset lineage/redirect metadata يملكه Registry أو migration service، مع تسجيل move/rename/replace/duplicate كعمليات مميزة.

---

## 5. التصميم المستهدف

### 5.1 التدفق المعماري

```text
Serialized Asset Reference
          |
          v
Reference Decoder + Schema Migration
          |
          v
Project / Registry Namespace Validation
          |
          v
Resolution Policy + Immutable Registry Snapshot
          |
          +----> GUID Lookup
          |          |
          |          v
          |     Identity + Type + Digest Check
          |
          +----> Legacy Path Lookup (policy gated)
          |
          +----> Verified Content Index (policy gated)
          |
          v
Candidate Classification + Ambiguity Analysis
          |
          v
Secure Asset Handle Validation
          |
          v
ResolutionResult + Diagnostics + Provenance
          |
          +----> Consumer (read-only)
          |
          +----> RebindPlan (dry-run)
                       |
                       v
                Conflict Validation
                       |
                       v
                Persistence Transaction
                       |
                       v
                Rebind Journal / Undo
```

### 5.2 API مقترح

الأسماء التالية تصميم مستقبلي وليست موجودة حالياً:

- `AssetReferenceV2`: ProjectId/RegistryNamespace، AssetGuid، expectedType، optional digest descriptor، schema version.
- `AssetDigest`: algorithm، bytes، encoding/version.
- `ResolutionPolicy`: قواعد GUID/path/content fallback.
- `ResolutionRequest`: reference، policy، expected registry generation، options.
- `ResolutionResult`: status، resolved asset identity، resolution method، evidence، generation.
- `ResolutionDiagnostic`: code، severity، stage، message، remediation.
- `AssetRegistrySnapshot`: immutable snapshot + indexes + generation.
- `SecureAssetHandle`: handle إلى الملف المفتوح بعد تحقق المنصة، وليس مجرد path.
- `BatchResolutionRequest/Result`: دفعة منظمة مع diagnostics وcounts.
- `RebindPlan`: تغييرات مقترحة قابلة للمعاينة.
- `RebindTransaction`: تطبيق ذري عبر persistence service المالكة.
- `ReferenceMigrationService`: ترحيل schemas القديمة.
- `ReferenceAuditReport`: تقرير سلامة مراجع المشروع.

### 5.3 حالات الحل المقترحة

يجب أن تكون الحالات منفصلة ولا تستخدم Missing كحاوية لكل الأخطاء:

| الحالة | المعنى |
|---|---|
| ResolvedByGuid | تطابق الهوية الأساسية |
| ResolvedByPath | تطابق مسار legacy وفق السياسة |
| RecoveredByContent | استرداد وحيد ببصمة صحيحة بعد فقدان الهوية |
| Missing | لا يوجد مرشح |
| Ambiguous | أكثر من مرشح صالح |
| TypeMismatch | المرشح موجود لكن نوعه لا يطابق |
| ContentMismatch | الهوية/المسار موجود لكن البصمة لا تطابق |
| HashMalformed | صيغة digest غير صالحة |
| HashUnavailable | مطلوب التحقق لكن digest غير متاح |
| UnsafePath | المرجع أو الهدف خارج sandbox |
| ProjectMismatch | المرجع ينتمي إلى Project/Registry آخر |
| RegistryChanged | تغير snapshot قبل تطبيق النتيجة |
| InvalidRegistryContext | إعدادات الجذر/Registry غير صالحة |
| IoError | تعذر الوصول للملف أو التحقق منه |
| Cancelled | إلغاء الدفعة أو المهمة |

يمكن إضافة status جديد مع الحفاظ على قيم enum القديمة أو إجراء migration موثق إذا كانت هذه القيم serialized في أي مكان. لا تفترض أن enum غير محفوظ لمجرد أنه C++.

### 5.4 قواعد ترتيب الأدلة

ترتيب موصى به محافظ:

1. **Project namespace**: يجب أن يتطابق أولاً.
2. **GUID**: الهوية الأساسية؛ إذا وجد مع type/content conflict فلا تتجاوزه تلقائياً.
3. **Legacy path**: يستخدم فقط إذا كانت السياسة تسمح، وبعد التحقق من النوع والبصمة المتاحة.
4. **Content digest**: استرداد عند فقدان الهوية الأساسية، لا لاستبدال أصل موجود متعارض دون قرار واضح.
5. **Name similarity/metadata**: تستخدم للعرض واقتراح المرشحين فقط، ولا تؤدي إلى auto-rebind.

### 5.5 الهوية مقابل المحتوى

يجب أن تفرق المنظومة بين:
- **Asset GUID:** هوية الأصل داخل المشروع.
- **Content Digest:** تطابق بايتات الملف.
- **Asset Lineage:** علاقة نقل/نسخ/استبدال بين أصول.
- **Artifact ID:** ناتج مشتق من الاستيراد أو الطبخ، وليس هوية المصدر.

قد تتطابق بصمة ملفين لكن يجب أن تبقى هويتهما منفصلة. وعند تكرار المحتوى لا يجوز اختيار أول عنصر في الفهرس؛ يجب الإبلاغ عن ambiguity أو استخدام lineage/path evidence موثوق.

---

## 6. هيكل الملفات المقترح

يضاف تدريجياً فقط عندما يكون لكل ملف تنفيذ واختبار ومستهلك حقيقي:

```text
AssetReferenceResolution/
  include/GPlatform/Project/AssetReferences/
    AssetReference.hpp
    AssetReferenceSchema.hpp
    AssetDigest.hpp
    ResolutionPolicy.hpp
    ResolutionRequest.hpp
    ResolutionResult.hpp
    ResolutionDiagnostic.hpp
    AssetReferenceResolver.hpp
    BatchResolution.hpp
    RebindPlan.hpp
    ReferenceAuditReport.hpp
  src/
    Core/
      AssetReferenceResolver.cpp
      ResolutionPolicy.cpp
      ResolutionStateMachine.cpp
    Validation/
      ReferenceSchemaValidator.cpp
      DigestValidator.cpp
      ProjectNamespaceValidator.cpp
    Security/
      SecureAssetHandle.cpp
      SecurePathAdapter.hpp
      WindowsSecurePathAdapter.cpp
    Batch/
      BatchReferenceResolver.cpp
      ResolutionIndexView.cpp
    Recovery/
      ContentRecovery.cpp
      LegacyPathRecovery.cpp
      CandidateClassifier.cpp
    Rebind/
      RebindPlanner.cpp
      RebindTransaction.cpp
      RebindJournal.cpp
    Migration/
      ReferenceSchemaMigrator.cpp
    Diagnostics/
      ResolutionDiagnostic.cpp
      ReferenceAuditReport.cpp
  tests/
    Unit/
    Policy/
    Security/
    Recovery/
    Batch/
    Migration/
    Integration/
    Fixtures/
  docs/
    ASSET_REFERENCE_RESOLUTION_MASTER_PLAN_AR.md
    REFERENCE_SCHEMA_CONTRACT.md
    RESOLUTION_POLICY.md
    REBIND_TRANSACTION_CONTRACT.md
    SECURITY_MODEL.md
```

لا تنشئ كل الملفات دفعة واحدة. ابدأ بتصحيح الحالات والاختبارات ثم افصل المسؤوليات عندما تنضج العقود.

---

## 7. التكامل الصحيح مع أنظمة GPlatform

| النظام | ملكية المسؤولية | التكامل المطلوب |
|---|---|---|
| AssetRegistry | GUID، AssetRecord، المسارات، metadata، SHA index | Snapshot/query APIs ثابتة، namespace، generation |
| AssetReferenceResolution | policy، resolve، recovery، diagnostics، rebind plan | يستهلك Registry ولا ينسخ فهرسه |
| AssetImportPipeline | قراءة المصدر وتحويله | يحدّث metadata/artifact provenance عبر Registry contract |
| DependencyExtraction | استخراج مراجع الملفات داخل الأصول وبناء dependency closure | يستعمل resolver عند تحويل المرجع إلى أصل مسجل؛ لا يكرر parsing |
| ProjectManagement | فتح/حفظ/استعادة المستندات | يطلب batch audit ويدير persistence transaction |
| ContentBrowser | عمليات Move/Rename/Duplicate/Delete | يطلب RebindPlan/Move operation ويعرض preview |
| ResourceManagementPipeline | تحميل الموارد وإدارة lifetime/cache | يفتح الأصل عبر SecureAssetHandle أو API آمن |
| AssetCooking | استهلاك الأصول/التبعيات وبناء package | يرفض unresolved/ambiguous refs قبل cook |
| Diagnostics/Logging | السجلات والقياسات | يتلقى stable diagnostic codes لا نصوصاً حرة فقط |

**قاعدة مهمة:** لا تجعل AssetReferenceResolution ينفذ إعادة تسمية الملفات أو استخراج تبعيات الصيغ. هو يحل الهوية ويقترح/ينفذ إعادة ربط المراجع عبر عقود persistence، بينما كل نظام يحتفظ بملكيته.

### 7.1 أحداث التكامل المقترحة

يمكن نشر أحداث عبر EventBus بعد نجاح معاملة:
- `AssetReferenceResolved`
- `AssetReferenceRecovered`
- `AssetReferenceRebindCommitted`
- `AssetReferenceBecameMissing`
- `AssetReferenceAmbiguityDetected`
- `AssetRegistryGenerationChanged`

يجب أن تكون الأحداث إشعارات بعد commit، لا وسيلة لتعديل حالة نصف مكتملة.

---

## 8. الاختبارات المطلوبة

### 8.1 Unit / Policy
- كل status له حالة اختبار مستقلة.
- GUID صحيح + type صحيح + digest صحيح.
- GUID صحيح + محتوى تغير.
- GUID موجود + type mismatch.
- GUID مفقود + path صحيح.
- path موجود + digest mismatch.
- GUID/path مفقودان + digest واحد.
- digest مكرر + ambiguity.
- malformed/uppercase/empty digest.
- كل ResolutionPolicy واختلاف نتائجها.

### 8.2 Path Security
- absolute paths، `..`، `.`، empty segments.
- symlink داخل Assets يشير إلى خارجها.
- nested symlink/junction.
- junction على Windows.
- UNC/network path وdrive-relative path.
- Unicode normalization/case variants.
- reparse points وdevice-like paths.
- file replaced between validation and open.
- parent directory swapped between check and use.
- file deleted/replaced after snapshot.
- directory بدل regular file.

### 8.3 Registry / Concurrency
- Scan بالتزامن مع Resolve.
- snapshot ثابت بينما Registry يتغير.
- stale generation قبل Rebind commit.
- asset vector replacement لا يبطل نتائج held snapshots.
- آلاف المراجع وآلاف الأصول.
- batch فيها references متكررة لنفس GUID.
- cancel أثناء batch مع نتائج جزئية معلنة بوضوح.

### 8.4 Rebind / Persistence
- dry-run لا يغير المستند.
- rebind ناجح ويحفظ جميع المستندات المتأثرة.
- فشل منتصف المعاملة يعيد الحالة السابقة.
- undo يعيد المراجع القديمة.
- conflict بسبب تعديل مستند أثناء plan.
- reference schema migration من path-only إلى GUID.
- project namespace mismatch.
- duplicate assets بعد merge من Version Control.

### 8.5 Integration / Acceptance
- Open Project → Registry Scan → Reference Audit → Scene Load.
- Rename Asset in Content Browser → Plan → Confirm → Commit → Reopen Project.
- Move folder containing thousands of assets.
- Cook/Export يرفض Missing/Ambiguous references.
- Load resource after secure resolution without reopening untrusted path.
- project copy/clone/rename وVersion Control branch merge.

### 8.6 Performance
- قياس average/p95 زمن Resolve.
- قياس batch throughput.
- عدد disk canonicalization calls.
- عدد SHA index probes.
- memory footprint للـsnapshot والفهارس.
- benchmark لـ1k/10k/100k assets وreferences.
- هدف مبدئي: لا تعتمد على (R 	imes A) full scans؛ يجب أن يقترب batch من (O(A + R)) أو (O(R log A)) وفق الفهارس.

---

## 9. خطة التنفيذ المرحلية

### المرحلة 0 — عقد الحالات والاختبارات (P0)
1. توثيق semantics للـGUID والمسار والـdigest.
2. إصلاح TypeMismatch وContentMismatch وMissing.
3. كتابة tests لكل status.
4. إضافة digest format validation.
5. تحديد ما إذا كانت أي قيم enum أو AssetReference serialized بالفعل.
6. توثيق عمر Registry وعقد thread safety الحالي.

**معيار القبول:** كل نتيجة تعني حالة واحدة دقيقة ولا يوجد status معلن لا يستطيع التنفيذ إرجاعه.

### المرحلة 1 — أمن المسارات والاستخدام (P0)
1. بناء AssetRootContext متحقق منه.
2. secure open adapter للمنصة.
3. التحقق من الملف عبر handle الذي سيستخدمه المستهلك.
4. حماية symlink/junction/reparse point.
5. إضافة adversarial tests وTOCTOU tests.
6. جعل كل مستهلك يستخدم API موحداً بدلاً من إعادة فتح path غير موثوق.

**معيار القبول:** لا يعتمد قرار الثقة النهائي على فحص path قديم منفصل عن عملية الفتح.

### المرحلة 2 — Registry snapshots وnamespace (P1)
1. إضافة project/registry namespace.
2. Registry immutable snapshot + generation.
3. API للبحث حسب GUID/path/digest.
4. ضمان lifetime للنتائج.
5. تعريف التزامن بين Scan وResolve.
6. migration للمراجع القديمة.

**معيار القبول:** كل batch يستخدم snapshot واحداً ولا يمكن تطبيق نتيجة على Registry generation مختلفة دون كشف التعارض.

### المرحلة 3 — Batch resolution والأداء (P1)
1. Batch request/result.
2. فهرس digest مملوك لـAssetRegistry.
3. Candidate classification.
4. Progress/cancellation.
5. تقارير تلخص missing/ambiguous/type/content errors.
6. benchmarks.

**معيار القبول:** لا يوجد مسح كامل لـRegistry لكل مرجع في دفعة كبيرة.

### المرحلة 4 — Rebind planning وpersistence (P1)
1. PlanRebind منفصل عن Resolve.
2. dry-run وpreview.
3. conflict detection.
4. transaction عبر persistence service المالكة.
5. journal/undo.
6. سجل audit يوضح القديم والجديد والسبب.

**معيار القبول:** إما أن تحفظ كل تغييرات الدفعة بنجاح أو لا تحفظ أي تغيير في strict mode.

### المرحلة 5 — Migration وVersion Control (P2)
1. reference schema versions.
2. migration rules قابلة للتكرار.
3. GUID merge conflict resolution.
4. move/copy/replace lineage.
5. external project references كنوع صريح.
6. تقارير قبل/بعد sync أو merge.

**معيار القبول:** يمكن فتح مشروع قديم وترحيله دون فقدان أو إعادة ربط تخمينية.

### المرحلة 6 — أدوات المحرر والإنتاج (P2/P3)
1. Asset Reference Audit panel.
2. قائمة unresolved/ambiguous/type/content mismatch.
3. عرض candidate previews وevidence.
4. batch repair with user confirmation.
5. undo/history.
6. CLI: audit, resolve, plan-rebind, apply-rebind, verify, report.
7. diagnostics and telemetry.

**معيار القبول:** يستطيع المستخدم فهم سبب كل مرجع مكسور وإصلاحه بطريقة قابلة للتراجع.

---

## 10. الملفات والمكونات الناقصة ذات الأولوية

| المكوّن المقترح | القيمة | الأولوية |
|---|---|---|
| `ResolutionPolicy.hpp/.cpp` | منع fallback غير المقصود | P0 |
| `DigestValidator.hpp/.cpp` | التحقق من SHA-256 وتطبيعه | P0 |
| `AssetRootContext.hpp/.cpp` | سياق جذر مشروع موثوق | P0 |
| `SecureAssetHandle.hpp/.cpp` | ربط الفحص بالفتح الفعلي | P0 |
| `ResolutionDiagnostic.hpp/.cpp` | أخطاء قابلة للمعالجة | P1 |
| `AssetRegistrySnapshot.hpp` | snapshot ثابت وعمر مضمون | P1 |
| `BatchReferenceResolver.hpp/.cpp` | دفعات عالية الأداء | P1 |
| Registry digest index API | بحث سريع دون نسخ الفهرس | P1 |
| `RebindPlan.hpp/.cpp` | preview وdry-run | P1 |
| `RebindTransaction.hpp/.cpp` | حفظ ذري وundo | P1 |
| `ReferenceSchemaMigrator.hpp/.cpp` | توافق المشاريع القديمة | P2 |
| `ReferenceAuditReport.hpp/.cpp` | تقرير سلامة المشروع | P2 |
| Unit/Security/Concurrency/Integration tests | حماية العقد | P0 |
| `SECURITY_MODEL.md` | توثيق حدود الثقة والتهديدات | P1 |

هذه قائمة تصميمية؛ لا تنشئ ملفات فارغة أو واجهات غير مستخدمة. كل ملف جديد يجب أن يأتي مع تنفيذ واختبار ومستهلك واضح.

---

## 11. معايير النجاح النهائية (Definition of Done)

لا يُعد النظام بمستوى إنتاجي حتى:
1. كل حالة معلنة قابلة للوصول ومغطاة باختبار.
2. TypeMismatch وContentMismatch وMissing حالات مستقلة ودقيقة.
3. مرجع كل أصل يحمل project namespace/schema version وفق migration.
4. GUID لا يتم تجاوزه تلقائياً عند وجود تعارض هوية.
5. digest typed وصالح، وفشل حسابه واضح.
6. فحص المسار مرتبط بالملف المفتوح فعلياً عبر secure handle.
7. symlinks/junctions/reparse points لها سياسة موثقة واختبارات.
8. Resolve يستخدم immutable Registry snapshot.
9. batch لا ينفذ O(R×A) بحثاً كاملاً.
10. RebindPlan منفصل عن RebindTransaction.
11. عمليات إصلاح المستندات ذرية وقابلة للتراجع.
12. كل نتيجة تحمل method/evidence/diagnostics/generation.
13. AssetCooking وProjectManagement وContentBrowser وResourceManagement تستخدم API واحداً.
14. يوجد migration path للمشاريع القديمة.
15. توجد اختبارات أمن وتزامن وأداء وتكامل قابلة للتشغيل محلياً.
16. الوثائق تصف التنفيذ الحقيقي ولا تخلط الخطة بالمنجز.

---

## 12. ما الذي لا أنصح به؟

- لا تستخدم filename similarity أو أقرب اسم لإعادة ربط مرجع تلقائياً.
- لا تسمح لـSHA-256 وحده باستبدال GUID موجود ومختلف دون policy صريحة.
- لا تجعل أول مرشح في Registry هو الفائز عند duplicate content.
- لا تنفذ كل Resolve بقراءة الملفات وحساب hash من جديد؛ استهلك verified Registry metadata مع التحقق النهائي عند الحاجة.
- لا تجعل Resolver يملك Registry أو serialization لكل أنواع مستندات المشروع.
- لا تعتمد على `weakly_canonical` وحدها كحماية من السباقات.
- لا تضف async/concurrency قبل تثبيت snapshot/lifetime contracts.
- لا تضع auto-repair ضمن Open Project دون dry-run وundo.
- لا تخلط asset identity مع artifact identity أو content deduplication.

---

## 13. ترتيب العمل الموصى به

1. إصلاح TypeMismatch وعقد الحالات وإضافة اختبارات شاملة.
2. وضع ResolutionPolicy وتثبيت semantics للـGUID مقابل digest.
3. بناء secure open path contract مع handle validation.
4. إضافة project namespace وRegistry snapshot/generation.
5. إنشاء batch resolver وفهرس digest مملوك للـRegistry.
6. إنشاء RebindPlan وtransaction وundo.
7. إضافة schema migration وversion-control recovery.
8. بناء Audit UI/CLI وتقارير diagnostics.
9. تحسين الأداء بعد قياسه على مشاريع كبيرة.

**الأولوية ليست إضافة واجهة جميلة أولاً؛ الأولوية أن لا يعيد النظام ربط أصل خاطئ، وألا يثق بمسار تغير بعد التحقق، وألا يضيع إصلاحاً عند حفظ المشروع.**

---

## 14. المراجع التقنية

هذه المراجع تدعم مبادئ أمان الملفات والتعامل مع المسارات، ولا تعني أن GPlatform يطبقها حالياً:

- [OpenSSF — Developing Secure Software: File Handling](https://lfd121.openssf.org/lfd121) — فتح الملفات بأمان وتجنب فحص المسار ثم استخدامه لاحقاً.
- [CERT C FIO02-C — Canonicalize Path Names](https://cmu-sei.github.io/secure-coding-standards/sei-cert-c-coding-standard/recommendations/input-output-fio/fio02-c/) — تطبيع المسارات وفهم symlinks.
- [Apple Secure Coding Guide — Race Conditions](https://developer.apple.com/library/archive/documentation/Security/Conceptual/SecureCodingGuide/Articles/RaceConditions.html) — symlinks وhard links واستخدام file descriptors.
- [CWE-367 — Time-of-check Time-of-use Race Condition](https://cwe.mitre.org/data/definitions/367.html) — تعريف فئة المخاطر.
- [Nucleon Engine Asset Database](https://docs.nucleonengine.com/en/projects/asset-database) — مثال حديث لممارسات GUID وrename/recovery وحدود قاعدة بيانات الأصول.

---

## 15. سجل التدقيق وحدود التحقق

- تمت مراجعة شجرة AssetReferenceResolution وREADME وARCHITECTURE_FILE_MAP وCHANGELOG.
- تمت مراجعة API والتنفيذ والاختبارات الحالية بالكامل.
- تمت مراجعة AssetRegistry API وتنفيذ Scan/SHA-256/FindById/FindByPath.
- تمت مراجعة إدراج المصدر والـinclude directory في `src/CMakeLists.txt`.
- تمت مراجعة تسجيل `GPlatformAssetReferenceResolutionTests` في CMake الجذري.
- تمت مراجعة وصف DependencyExtraction وحدود ملكيته.
- لم يتم تشغيل build أو CTest أو stress test أو concurrency test أو security/fuzz test أثناء هذا التدقيق.
- لذلك المخاطر التي تعتمد على السباقات أو ظروف نظام الملفات موصوفة كمخاطر تتطلب اختبارات، وليست ادعاءات بوجود استغلال مثبت.
- هذا التغيير توثيقي فقط: لا يغير ملفات التنفيذ ولا يضيف stubs.

**الخلاصة:** AssetReferenceResolution لديه أساس صحيح: GUID أولاً، ثم مسار موثوق، ثم استرداد ببصمة محتوى مع رفض الغموض. لرفعه إلى مستوى احترافي عالٍ يجب أن يتحول من دالة resolve بسيطة إلى خدمة هوية وإصلاح مراجع ذات سياسات صريحة، وRegistry snapshots، وفتح ملفات آمن، وتشخيصات، ودفعات فعالة، ومعاملات persistence قابلة للتراجع. أهم ضمان يجب الحفاظ عليه هو: **لا تخمين ولا إعادة ربط تلقائية عندما تكون الهوية ملتبسة أو متعارضة.**
