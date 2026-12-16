# الخطة المعمارية الرسمية — AssetCooking
## Level 2 · Project & Asset Content Management | GPlatform

> **نوع الوثيقة:** تدقيق معماري للمصدر وخطة تطوير مرجعية.
> **الوحدة:** `Levels/Level_2_Project_Asset_Content_Management/AssetCooking/`
> **الفرع الذي تمت مراجعته:** `main`
> **Commit الأساس:** `699e89bc28114389884566e9030f4f77ab85c45c`
> **الحالة:** تحليل للشجرة والملفات وCMake المتاح. لا تعني هذه الوثيقة أن المقترحات نُفذت أو أن اختبارات البناء والتشغيل اجتازت.

---

## 1. الملخص التنفيذي

AssetCooking هو نظام تحويل محتوى المشروع من ملفات المصدر والأصول المرتبطة بها إلى حزمة مشروع قابلة للنقل والتوزيع والاستخراج والتحقق، مع تحديد المحتوى المطلوب عبر مراجع المشاهد والجداول الزمنية واعتماديات الأصول.

ينبغي أن يكون هذا النظام بوابة موثوقة بين **محتوى المشروع القابل للتحرير** و**المحتوى المطبوخ الجاهز للاستهلاك**. وليس مجرد أداة ضغط ملفات أو نسخ مجلد Assets.

### الحكم المعماري

توجد بالفعل نواة تنفيذية ذات قيمة:
- إنشاء حزم `.gpack` وإخراجها.
- إصدار تنسيق الحزمة والتحقق من magic/version.
- SHA-256 لكل ملف في إصدار الحزمة الحديث.
- كتابة الحزمة في ملف مؤقت ثم نشرها.
- استخراج مرحلي إلى مجلد مؤقت ثم نشر المجلد.
- رفض المسارات غير الآمنة والتكرارات والملفات المفقودة.
- دعم قائمة أصول صريحة، والتقدم والإلغاء.
- خدمة تصدير غير متزامنة مع حالات وSnapshot.
- بناء اعتماديات المشاهد والجداول الزمنية والأصول المتداخلة.
- Manifest مضمّن وتقارير تصدير والتحقق من بعض المراجع بعد الاستخراج.

لكن توجد فجوة P0 في **الملكية الفعلية وربط البناء**: README في Level 2 يعلن أن AssetCooking هو المالك الوحيد، بينما `src/CMakeLists.txt` ما زال يضيف وحدة `GamePackagingAndCooker` من Level 6. كما أن مجلد Level 2 الفرعي `AssetCooking/GamePackagingAndCooker` يحتوي CMake وREADME وFile Map قديمة تشير إلى ملفات src غير موجودة في ذلك المجلد. ملفات التنفيذ الموجودة في Level 2 تطابق نسخاً موجودة في Level 6 على مستوى Git blob، لكن CMake الحالي يبني المسار الموجود في Level 6. لذلك **وجود التنفيذ داخل Level 2 لا يثبت أن Level 2 هو المالك الفعلي الذي يبنى منه**.

هذه ليست مسألة تسمية أو توثيق؛ إنها تناقض بين الملكية المعلنة والملكية التنفيذية. يجب حلها قبل إضافة ميزات جديدة.

### الرؤية النهائية

نريد منصة Asset Cooking ذات:
1. ملكية واحدة ومصدر بناء واحد.
2. graph اعتماديات كامل وصحيح وقابل للتفسير.
3. طبقة تحويل/Compile فعلية حسب نوع الأصل والمنصة.
4. builds حتمية قابلة لإعادة الإنتاج.
5. incremental cooking وDerived Data Cache مبنيان على hashes للمدخلات والإعدادات والاعتماديات.
6. حزم versioned قابلة للفحص والترقية والتحقق.
7. أمن قوي ضد path traversal وarchive bombs وsymlink/race attacks.
8. تصدير متعدد المنصات مع profiles واضحة.
9. تقارير تشخيصية قابلة لإعادة الإنتاج.
10. تكامل واضح مع AssetRegistry وDependencyExtraction وAssetImportPipeline وProjectManagement وRuntime.

---

## 2. ما يحتويه النظام حالياً

### 2.1 جرد الملفات الموجودة

| المسار | ما يحتويه فعلياً | التقييم |
|---|---|---|
| `README.md` | يصف AssetCooking كمالك وحيد، ويلخص package cook/extract | جيد كمقدمة، لكنه لا يطابق CMake الحالي |
| `ARCHITECTURE_FILE_MAP.md` | خريطة مسؤوليات الملفات | يحتاج تحديثاً ليتضمن ProjectExportService وواقع الربط |
| `include/GPlatform/Project/AssetCooker.hpp` | خيارات cooking وواجهات CookProject/ExtractPackage | API صغيرة وواضحة كبداية |
| `include/GPlatform/Project/ProjectExportService.hpp` | حالات job وsnapshot والاعتماديات وخيارات التحقق وخدمة غير متزامنة | واجهة export workflow |
| `src/AssetCooker.cpp` | تنسيق .gpack والكتابة والاستخراج والتحقق والـhash | التنفيذ الأساسي للحزم |
| `src/ProjectExportService.cpp` | فحص manifest، قراءة scene/timeline، بناء dependency graph، cooking، manifest/report، verify | منطق orchestration كبير يحتاج تفكيكاً |
| `tools/CookerMain.cpp` | CLI لأمري cook وextract | أداة أولية، واجهة محدودة |
| `GamePackagingAndCooker/README.md` | وصف قديم لوحدة package/export | نسخة توثيقية داخل مجلد فرعي لا يملك المصدر الحالي |
| `GamePackagingAndCooker/ARCHITECTURE_FILE_MAP.md` | خريطة قديمة تشير إلى بنية تنفيذ فرعية | لا تطابق ملفات الوحدة الحالية |
| `GamePackagingAndCooker/CMakeLists.txt` | يضيف src/AssetCooker.cpp وsrc/ProjectExportService.cpp من مساره النسبي | لا توجد هذه الملفات في هذا المجلد الفرعي حالياً؛ مرشح لإزالة/دمج بعد التحقق |

### 2.2 واجهات AssetCooker

يحتوي `AssetCookOptions` حالياً على:
- callback للتقدم والإلغاء.
- JSON اختياري لـembedded export manifest.
- خيار لاستخدام قائمة ملفات صريحة.
- قائمة المسارات المطلوب تضمينها.

وتعرض `AssetCooker`:
- `CookProject(manifestPath, packagePath)`
- overload يقبل `AssetCookOptions`
- `ExtractPackage(packagePath, outputDirectory)`

هذا فصل جيد بين API الأساسية وخيارات عملية cooking، لكنه لا يقدم بعد نموذجاً صريحاً لـTargetPlatform أو CookProfile أو Compression أو Encryption أو Determinism أو Cache policy أو Validation policy.

### 2.3 Package format الموجود

ما تمت ملاحظته في المصدر:
- magic: `GPACK01\0`.
- الإصدار الحالي في المصدر: Version 3.
- دعم قراءة Legacy Version 1.
- Version 2 عند cooking دون embedded manifest.
- Version 3 عند وجود embedded manifest.
- بيانات كل entry تشمل path length وfile size، وفي Version 3 SHA-256 hex digest.
- Version 3 يضيف marker `GPMF` وحجم manifest وSHA-256 للـmanifest.
- حدود للعدد والحجم وطول المسار معرفة كثوابت داخلية.
- extraction يرفض destination موجوداً مسبقاً، ويستعمل staging directory.
- يرفض المسارات غير الآمنة والتكرار، ويتحقق من SHA-256 للملفات في Version 3، ويرفض trailing bytes.
- لا يظهر في المسار الحالي ضغط فعلي للبيانات أو تشفير أو توقيع رقمي.

**ملاحظة مهمة:** SHA-256 هنا يثبت تطابق البيانات مع digest المخزن في الحزمة، لكنه لا يثبت هوية ناشر الحزمة. يستطيع مهاجم يعدّل payload ويعيد حساب digest إذا لم توجد signature موثوقة. لذلك integrity ليست authenticity.

### 2.4 ProjectExportService الموجود

التنفيذ الحالي يقوم بعدة مهام:
1. تحميل ProjectManifest.
2. التحقق من startup scene وstartup timeline.
3. مسح AssetRegistry.
4. جمع مراجع assets من Model/Material/Texture/AudioSource components.
5. جمع مراجع clips من ملفات Timelines.
6. طلب استخراج الاعتماديات المتداخلة من DependencyExtractionService.
7. بناء قائمة الأصول المحددة.
8. حساب SHA-256 والحجم والمسارات والاعتماديات.
9. كتابة export manifest.
10. تمرير explicit asset list وembedded manifest إلى AssetCooker.
11. التحقق من hashes بعد cooking اختيارياً.
12. كتابة export report.
13. إدارة حالة job والإلغاء والانتظار.

هذا يوفر workflow مفيداً، لكنه يجمع validation وdependency discovery وmanifest serialization وcooking وverification وreporting في تنفيذ واحد كبير. ينبغي تقسيم هذه المسؤوليات إلى خدمات داخل الوحدة مع عقود واضحة.

---

## 3. مشكلة الملكية والبناء — P0

### 3.1 الأدلة المرصودة

- `AssetCooking/README.md` يقول إن AssetCooking هو المالك الوحيد للتنفيذ.
- `AssetCooking/ARCHITECTURE_FILE_MAP.md` يقول إن build integration مرجعه `src/CMakeLists.txt`.
- `src/CMakeLists.txt` يضيف فعلياً:
  `Levels/Level_6_Game_Runtime_and_Execution/GamePackagingAndCooker`
  ويعلّق بأن Level 6 يملك complete packaging/cooking/export/integrity workflow.
- مجلد Level 2 `AssetCooking/GamePackagingAndCooker` يحتوي CMake يضيف `src/AssetCooker.cpp` و`src/ProjectExportService.cpp` من مجلد فرعي لا توجد فيه هذه المصادر وفق الشجرة المرصودة.
- ملفات التنفيذ والـheaders في Level 2 لها نسخ مطابقة في Level 6، لكن قائمة CMake الحالية تربط مسار Level 6.
- `tools/CookerMain.cpp` موجود في Level 2، بينما CMake الحالي يضيف subdirectory الخاص بـLevel 6 الذي يعرّف executable من tools الموجود في ذلك المسار.

### 3.2 لماذا هذا خطر؟

1. قد تعدّل Level 2 وتظن أن التغيير هو التنفيذ المستخدم بينما build يستهلك نسخة Level 6.
2. قد تتطور نسختان متطابقتان إلى نسختين مختلفتين لاحقاً.
3. لا يمكن إثبات canonical ownership من README وحده.
4. يمكن أن يكون CLI المبني مختلفاً عن CLI الذي تتوقعه من ملفات Level 2.
5. يصبح اختبار الوحدة أو إصلاحها في مكان غير المكان الذي يستهلكه runtime.
6. تتضرر قاعدة اتجاه الاعتماديات: نظام إدارة المحتوى في Level 2 يجب أن يملك cooking، بينما Level 6 يستهلك ناتجاً runtime-ready لا يملك أداة إنتاج المحتوى.

### 3.3 خطة الإصلاح الصحيحة

1. جرد كل مراجع `AssetCooker` و`ProjectExportService` و`GPlatformCooker` واسم targets في كامل المستودع.
2. تحديد target ownership واحد داخل Level 2.
3. نقل build target وCLI إلى CMake داخل AssetCooking.
4. تعديل `src/CMakeLists.txt` ليضيف Level 2 AssetCooking فقط، لا Level 6 GamePackagingAndCooker.
5. تحويل Level 6 إلى runtime package consumer فقط إن كانت له مسؤولية runtime فعلية، وإلا إزالة module directory بعد التأكد من عدم وجود مراجع.
6. إزالة مجلد Level 2 الفرعي القديم `AssetCooking/GamePackagingAndCooker` أو تحويل وثائقه إلى docs موحدة بعد حفظ أي معلومات لا تزال صالحة.
7. منع duplicate compilation لنفس المصادر.
8. تحديث README وFile Map بعد أن يصبح CMake مطابقاً.
9. إضافة test يثبت أن target يبني من مسارات Level 2 canonical.
10. إضافة test/inspection لعدم وجود duplicate source ownership.

**لا تحذف أي نسخة أو مجلد قبل جرد كل المراجع وتحديد الملف الذي يستخدمه build فعلياً.**

**بوابة القبول:** يوجد target واحد فقط للتنفيذ، وCLI واحد، وCMake يربط Level 2 canonical path، ولا توجد نسخة تنفيذ موازية في Level 6.

---

## 4. الفجوات التقنية في التنفيذ الحالي

التصنيف:
- **مؤكد:** ظاهر في الشيفرة أو إعدادات البناء التي فُحصت.
- **يحتاج اختباراً:** لا يمكن حسمه من قراءة المصدر وحدها.
- **توصية:** مطلوب للوصول إلى مستوى إنتاجي متقدم.

### 4.1 لا توجد مرحلة Cooking متخصصة لكل نوع أصل — P0

المسار الحالي ينسخ bytes للأصول المختارة إلى package بعد حساب hashes. لا يظهر compiler pipeline متخصص يحول:
- Mesh إلى runtime mesh + LODs + quantization.
- Texture إلى mip chains وGPU formats مناسبة.
- Audio إلى codecs/sample formats target-specific.
- Shader إلى compiled shader/pipeline artifacts.
- Animation إلى runtime clips/skeleton data.
- Video إلى playback-friendly profiles أو sidecar metadata.

هذا يعني أن اسم AssetCooking أوسع من التحويل الفعلي الظاهر حالياً؛ الموجود أقرب إلى project archiving مع dependency selection والتحقق.

**المطلوب:** فصل archive packaging عن asset cooking. لا تفرض conversion على كل نوع فوراً، بل أنشئ contract حقيقياً لـAssetCompiler لكل نوع، وابدأ بالأنواع التي يدعمها import pipeline/runtime.

### 4.2 لا يوجد TargetPlatform/PlatformProfile في API — P0

لا تتلقى `AssetCookOptions` الحالية target platform أو device capability profile. لا يمكن بناء خيارات cook دقيقة للـWindows/Android/ARM64 أو GPU texture formats من خلال العقد الظاهر.

**المطلوب:** `CookTarget` يتضمن platform, architecture, graphics API, texture capabilities, audio capabilities, endianness/alignment عند الحاجة، build configuration وquality profile. يجب أن تدخل كل هذه المدخلات في cache key.

### 4.3 عدم وجود deterministic cook contract — P0

لا يوجد عقد معلن يضمن أن نفس source bytes + importer/compiler versions + settings + dependency hashes + target profile تنتج نفس output bytes.

قد تتأثر reproducibility بـ:
- ترتيب traversal أو serialization.
- timestamps وabsolute paths.
- ترتيب الحاويات غير الحتمي.
- tool/compiler version.
- إعدادات غير مسجلة.
- بيانات البيئة أو machine-specific metadata.

**المطلوب:** canonical ordering، منع timestamps والمسارات المطلقة من output، تسجيل toolchain/schema versions، وreproducibility tests تقارن package hashes عبر عمليتي cook مستقلتين.

### 4.4 لا يوجد Derived Data Cache أو incremental cooking — P0/P1

لا يظهر cache keyed by content hash للمدخلات والإعدادات والاعتماديات. كل عملية قد تعيد hashing ونسخ كل الملفات المحددة حتى إن لم يتغير شيء.

**المطلوب:** content-addressed Derived Data Cache:
`CookKey = H(SourceHash + ImporterVersion + CompilerVersion + Settings + Target + DependencyCookKeys)`.
يجب التحقق من metadata وdigest عند cache hit، والكتابة إلى staging ثم نشر completion record أخيراً. لا تعتمد على وجود اسم الملف وحده.

### 4.5 Dependency graph بحاجة إلى نموذج أوضح — P0

الموجود:
- مراجع من Scene components وTimeline clips.
- DependencyExtractionService يستخرج nested references لأنواع assets المسجلة.
- كشف cycle أثناء DFS.
- missing dependency errors.

الفجوات:
- لا يظهر عقد يميز Hard/Soft/EditorOnly/Runtime/Build dependencies.
- لا يظهر تفسير لسبب تضمين أصل أو root الذي أدى إليه.
- لا يوجد واضحاً model مستقل لـroot set وdependency closure وchunk assignment.
- لا تظهر معالجة موحدة للـoptional dependencies والـplatform-conditioned references.
- لا يظهر incremental invalidation أو graph persistence/versioning.
- جمع مراجع Scene/Timeline في ProjectExportService يزيد coupling إلى أنواع أعلى من مسؤولية archive writer.

**المطلوب:** DependencyGraph snapshot مستقلة مع edge kind/source/reason/condition، وroot selection policy، closure resolver، cycle diagnostics تعرض chain، وreverse dependencies لتحديد ما يعاد طبخه.

### 4.6 JSON manifest يقرأ ويكتب يدوياً — P0/P1

ProjectExportService يكتب JSON عبر string concatenation ويفك بعض الحقول بواسطة regex مخصص. هذا هش عند:
- تغيّر ترتيب الحقول.
- وجود حقول إضافية أو اختيارية.
- Unicode وsurrogate pairs.
- malformed JSON أو duplicate keys.
- اختلاف whitespace أو nested objects.
- اختلاف escaping بين writer وreader.

**المطلوب:** JSON library موحدة موجودة بالفعل في المشروع إن أمكن، أو serializer/parser موثوق. يجب التحقق من schema/version/type/required fields والحدود قبل تخصيص ذاكرة كبيرة.

### 4.7 TOCTOU ومصدر الملفات المتغير — P0

AssetCooker يحسب SHA-256 من الملف، ثم يفتح الملف ثانية لنسخ bytes إلى package. يمكن أن يتغير الملف بين hash والقراءة. ProjectExportService لديه hash verification بعد cook، وهذا يساعد في اكتشاف بعض التغييرات لكنه لا يحل كل الحالات ولا يغطي standalone CookProject.

**المطلوب:** قراءة stream واحدة مع hash أثناء كتابة payload، أو snapshot/locking policy واضحة، ثم مقارنة الحجم/metadata وإثبات أن digest يخص bytes التي وضعت فعلاً في الحزمة.

### 4.8 Integrity مقابل authenticity — P0

SHA-256 لا يثبت مصدر الحزمة. من يغير محتوى الحزمة يستطيع إعادة حساب digest إذا لم تكن هناك signature محمية بمفتاح موثوق.

**المطلوب:** package signature اختيارية/مطلوبة حسب release policy، مع key IDs، verification trust store، rotation/revocation، ورفض توقيع غير موثوق عند profile التوزيع الرسمي. لا تضع private signing keys داخل المستودع أو الحزمة.

### 4.9 Archive extraction hardening — P0

توجد حماية جيدة مبدئياً: safe relative paths، canonical containment، منع duplicate paths، staging، رفض destination الموجود، digest verification، limits لبعض الحقول.

لكن يلزم إثبات الحماية ضد:
- symlink/reparse point race أثناء إنشاء المجلدات والكتابة.
- Windows junctions وcase-insensitive path collisions.
- Unicode normalization collisions.
- reserved device names وADS/colon paths.
- أسماء تنتهي بنقطة/مسافة أو مسارات DOS device.
- integer overflow في إجمالي أحجام package/manifest.
- عدد كبير من الملفات الصغيرة (metadata exhaustion).
- package file يتغير أثناء extraction.
- disk exhaustion وquota bypass.
- ملفات متداخلة مع manifest reserved path.
- concurrent extraction/cook إلى نفس الوجهة.
- hard links/reparse points الموجودة في destination ancestors.

يجب تطبيق path policy على مستوى platform adapter، وتفضيل فتح الملفات relative إلى directory handle مع no-follow semantics حيث تتوفر بدلاً من الاعتماد على canonicalize ثم open منفصلين.

### 4.10 إلغاء العملية والنشر الذري — P1

- الحزم تكتب إلى `.tmp` ثم تنشر بـMoveFileExW؛ هذا جيد كخطوة أولية.
- extraction تستخدم staging directory ثم rename.
- ProjectExportService يمكن أن يعلن Cancelled بعد نشر package مع رسالة تفيد أن الحزمة المكتملة احتفظ بها.

هذا سلوك مربك: قد يرى المستخدم Cancelled بينما توجد حزمة منشورة. يجب أن تكون نقطة commit/publish واضحة: قبلها cancellation تعني عدم نشر artifact؛ بعدها لا تقبل الإلغاء أو أبلغ عن CompletedWithCancellationTooLate/PublishedButReportFailed وفق state model صريح.

### 4.11 Progress ليس تقديراً شاملاً للعمل — P1

Progress في AssetCooker يقيس bytes الممررة، لكنه لا يمثل بوضوح:
- scanning.
- hashing.
- dependency extraction.
- compilation.
- compression.
- signing.
- validation.
- publishing.

كما أن totalBytes يضم embedded manifest، بينما بداية callback تحدث قبل نسخ كل شيء؛ يجب أن يوضح العقد نوع المرحلة ووحدة التقدم، وألا يخلط bytes processed مع percentage للعمل الإجمالي.

### 4.12 ProjectExportService مسؤوليات كثيرة وحالة worker — P1

الخدمة تملك worker واحداً وتوفر Snapshot/Cancel/Wait. هذا جيد كبداية، لكن:
- لا يوجد Job Scheduler أو bounded queue.
- لا يوجد progress model مرحلي موحد.
- لا يوجد structured diagnostics لكل فشل.
- لا يوجد resume/retry/checkpoint.
- لا يوجد job persistence.
- يجب اختبار Start/Cancel/Wait/destruction المتزامن بعناية.
- `Cancel` و`Wait` يحتاجان contract واضحاً بشأن concurrent callers.
- job ID المشتق من tick count ليس identity عالمية موثوقة.
- لا توجد سياسة واضحة لتصادم packagePath أو تشغيل عمليتين على نفس output.

### 4.13 حدود الحجم والموارد — P1

توجد حدود لبعض entry count وentry size وpath length وembedded manifest size. يجب توحيد كل الحدود في `CookLimits` configuration قابلة للاختبار، وإضافة:
- max total uncompressed bytes.
- max package bytes.
- max dependency graph nodes/edges/depth.
- max string/attribute lengths.
- max compression ratio.
- max manifest nesting/size.
- max files per directory.
- disk reserve policy.
- memory budget per worker.
- timeout/cancellation checkpoints.

### 4.14 لا توجد اختبارات ظاهرة في الوحدة — P0

شجرة AssetCooking الحالية لا تعرض مجلد tests ولا CMakeLists.txt في جذر الوحدة. هذا لا يثبت غياب اختبارات خارجها، لكنه يعني أن الوحدة لا تعرض test suite مملوكة لها ضمن المسار الحالي.

**المطلوب:** اختبارات Unit/Format/Security/Integration/Determinism/Performance مملوكة داخل AssetCooking ومربوطة بـCTest، مع fixtures صغيرة حقيقية وcorrupt package corpus.

### 4.15 Windows-only coupling — P1

المصدر يستخدم Windows APIs مثل BCrypt وMoveFileExW، كما أن CLI يستخدم `wmain`. هذا متوافق مع بيئة Windows الحالية للمشروع، لكنه لا يقدم portability حقيقية.

**المطلوب:** لا يلزم دعم كل نظام تشغيل فوراً. افصل واجهات hashing/atomic publish/path security/signing إلى platform services، وأعلن المنصات المدعومة بوضوح. لا تقدم portable API بينما implementation محصور في Windows.

### 4.16 لا يوجد compression/streaming/chunking/delta — P1/P2

الحزمة الحالية تكتب بيانات الملفات كما هي، ولا يظهر compression أو chunking أو block-level dedup أو patch/delta package.

هذه ميزات مهمة عند نمو الأصول، لكنها تأتي بعد format hardening وdeterminism وcache. لا تبدأ بضغط كل شيء دون profile يبين الفائدة لكل نوع؛ بعض texture/audio formats مضغوطة مسبقاً.

---

## 5. المعمارية المستهدفة

### 5.1 فصل مراحل المحتوى

يجب أن تكون الرحلة واضحة:

```text
Authored Source Assets
        |
        v
Asset Registry + Import Metadata
        |
        v
Validation / Import Normalization
        |
        v
Dependency Graph + Root Selection
        |
        v
Asset Type Compilers
        |
        v
Target-Specific Cooked Artifacts
        |
        v
Derived Data Cache
        |
        v
Package Layout / Chunk Assignment
        |
        v
Manifest + Integrity + Optional Signature
        |
        v
Package Validation
        |
        v
Atomic Publish / Export Report
        |
        v
Runtime Package Reader / Installer / Patch System
```

لا تخلط بين:
- **Import:** قراءة صيغة المصدر وتكوين representation داخلي قابل للتحرير.
- **Cook/Compile:** تحويل representation إلى runtime-ready artifact.
- **Package:** ترتيب artifacts في container قابل للنقل.
- **Install/Deploy:** تثبيت الحزمة في مكانها المستهدف.
- **Load:** قراءة runtime data داخل المحرك.
- **Stream:** تحميل chunks عند الحاجة.

### 5.2 حدود الملكية

| النظام | المسؤولية |
|---|---|
| AssetRegistry | هوية الأصول، metadata، المسارات، source hashes |
| AssetImportPipeline | import/normalization إلى representation داخلي |
| DependencyExtraction | اكتشاف المراجع حسب نوع الأصل |
| AssetReferenceResolution | حل GUID/reference consistency |
| AssetCooking | compile/cook per type and target + cache |
| AssetPackageFormat | container format, manifest, integrity, signing |
| ProjectExportService | orchestration: validation → roots → cook → package → report |
| ResourceManagementPipeline | runtime loading/streaming/lifetime |
| Runtime/Player | قراءة runtime artifacts واستهلاكها، لا إعادة cooking |

يمكن أن تكون بعض هذه المكونات submodules داخل AssetCooking إذا لم تكن موجودة كأنظمة مستقلة. لكن لا تنشئ implementation موازياً لنظام موجود بالفعل.

### 5.3 Dependency direction

- Level 2 AssetCooking يستهلك Level 1 services والأنظمة المناسبة في Level 2.
- Level 6 Runtime يستهلك package reader/runtime contracts من مستوى أدنى.
- لا يعتمد Level 2 على Level 6.
- لا يجب أن يتضمن AssetCooking Scene/Timeline parsing عشوائياً داخل package writer؛ اجعل ProjectExportService يستخدم adapters/asset references من الأنظمة المالكة.
- لا يعتمد package format على Editor UI.

---

## 6. التصميم البرمجي المقترح

### 6.1 Public API

مقترح API مفاهيمي، وليس ادعاءً بأنه موجود:

- `CookRequest`: project identity, roots, target, profile, options.
- `CookTarget`: platform, architecture, graphics/audio capabilities, build flavor.
- `CookProfile`: quality, size, speed, compression policy.
- `CookResult`: status, artifact manifest, diagnostics, metrics.
- `CookSession`: cancel, progress, snapshot, wait.
- `CookDiagnostic`: code, severity, asset ID, stage, source location, remediation.
- `CookLimits`: حدود الملفات والحجوم والعمق والذاكرة والوقت.
- `CookCapabilities`: ما يدعمه كل compiler/backend.

يجب أن تكون الأخطاء typed، لا مجرد bool + free-form string. يمكن إبقاء overloads القديمة كـcompatibility adapters حتى ترحيل المستهلكين.

### 6.2 AssetCompiler contract

لكل نوع أصل compiler مستقل:

- `IAssetCompiler`
- `AssetCompilerRegistry`
- `AssetCompileContext`
- `AssetCompileInput`
- `AssetCompileOutput`
- `AssetCompileDiagnostics`
- `AssetCompileSettings`
- `AssetTypeDescriptor`

كل compiler يعلن:
- أنواع المصدر المقبولة.
- أنواع/نسخ intermediate data.
- target capabilities المطلوبة.
- dependency extraction contract.
- deterministic support level.
- output schema version.
- cancellation checkpoints.
- memory/temp disk budget.
- toolchain/compiler version.
- validation قبل وبعد compile.

أمثلة مستقبلية:
- MeshCompiler: vertex/index formats, meshlets (إذا دعمها renderer), LODs, quantization.
- TextureCompiler: mip generation, BC/ASTC/ETC formats حسب target, color space, streaming tiles.
- AudioCompiler: codec/sample rate/channel layout/streaming profile.
- ShaderCompiler: shader source → target bytecode + reflection + pipeline metadata.
- AnimationCompiler: skeleton mapping, compression, clip metadata.
- VideoCompiler: فقط إذا كان هناك مسار تحويل فيديو مستقل ومبرر؛ لا تنقل مسؤولية decoder إلى cooker بلا حاجة.

### 6.3 Deterministic build identity

ينبغي أن يحسب key من:
- source content hash.
- importer version.
- compiler version.
- schema versions.
- canonicalized cook settings.
- target platform/architecture/capabilities.
- hashes للـdependency cooked outputs.
- relevant toolchain identity.

لا تدخل:
- absolute file paths.
- wall-clock timestamps.
- machine hostname.
- random IDs غير ثابتة.
- iteration order غير canonical.

ويجب أن ينتج نفس key نفس artifact digest. إذا كانت بعض الأدوات غير deterministic، يجب أن تصرح بذلك ولا تدعي reproducibility.

### 6.4 Derived Data Cache

ملفات مقترحة:
- `Cache/DerivedDataCache.hpp`
- `Cache/CacheKey.hpp`
- `Cache/CacheEntry.hpp`
- `Cache/CacheStore.hpp`
- `Cache/CacheValidation.hpp`
- `Cache/CacheEvictionPolicy.hpp`

قواعد:
1. key مشتق من كامل مدخلات compiler.
2. cache entry immutable بعد النشر.
3. الكتابة إلى temporary staging.
4. التحقق من schema/size/digest قبل إعلان hit.
5. completion manifest يكتب أخيراً.
6. eviction لا يحذف artifact قيد الاستخدام.
7. cache corruption يؤدي إلى discard/rebuild، لا استخدام بيانات غير متحققة.
8. لا يضيع source authored data عند حذف cache.
9. cache local أولاً؛ distributed cache مرحلة لاحقة بعد ثبات determinism.

### 6.5 Dependency graph

ملفات مقترحة:
- `Dependencies/CookDependencyGraph.hpp`
- `Dependencies/DependencyEdge.hpp`
- `Dependencies/DependencyClosureResolver.hpp`
- `Dependencies/DependencyDiagnostics.hpp`
- `Dependencies/ReverseDependencyIndex.hpp`
- `Dependencies/RootSelectionPolicy.hpp`

كل edge يجب أن يحمل:
- from/to asset identity.
- dependency kind: hard/soft/editor-only/build/runtime.
- source reference location.
- reason/provenance.
- optional platform/config condition.
- version/hash snapshot.

النتائج المطلوبة:
- closure لكل root set.
- cycle path واضح.
- missing reference report.
- reverse dependency lookup.
- unused asset report.
- per-chunk dependency set.
- invalidation closure عند تغير أصل.

### 6.6 Package format vNext

ملفات مقترحة:
- `Package/PackageHeader.hpp`
- `Package/PackageReader.hpp`
- `Package/PackageWriter.hpp`
- `Package/PackageEntry.hpp`
- `Package/PackageManifest.hpp`
- `Package/PackageFormatVersion.hpp`
- `Package/PackageLimits.hpp`
- `Package/PackageSignature.hpp`
- `Package/PackageValidator.hpp`
- `Package/PackageMigration.hpp`

التصميم:
- header ثابت endian-defined، لا يعتمد على كتابة native structs مباشرة.
- magic + format version + flags + manifest offset/size + table offsets.
- entry table canonical sorted.
- content digest لكل block/entry.
- optional compression method per entry.
- optional encryption envelope بمفاتيح خارج المستودع.
- optional signature على canonical manifest + content root hash.
- chunk/block boundaries لدعم random access/streaming.
- checksummed metadata وstrict bounds.
- schema migration policy.
- رفض unknown mandatory flags، وتجاهل unknown optional metadata فقط عند السماح.

لا تكسر v1/v2/v3 دون migration plan. يجب أن تكون هناك fixtures لكل إصدار مدعوم.

### 6.7 ProjectExportService

قسّم التنفيذ إلى:
- `ProjectCookPlanner`: validate project and choose roots.
- `ProjectDependencyResolver`: collect and resolve graph.
- `CookJobScheduler`: bounded scheduling/concurrency.
- `CookExecutor`: invokes asset compilers.
- `PackageAssembler`: builds package from cooked outputs.
- `PackageVerifier`: validates final package.
- `ExportReportWriter`: writes reports.
- `CookSessionController`: progress/cancel/state.

State machine المقترحة:
`Created → Validating → Planning → Resolving → Cooking → Assembling → Verifying → Publishing → Completed`
مع مسارات `Failed` و`CancelledBeforePublish` و`PublishedWithReportWarning` حسب نقطة الالتزام. لا تسمح بحالة Cancelled ملتبسة بعد نشر artifact صالح.

### 6.8 CLI

الأداة الحالية تقبل cook/extract فقط. التوسعة المقترحة:
- `cook`: build package.
- `validate`: validate project/package without publish.
- `inspect`: show header, manifest, target, dependencies, hashes.
- `verify`: verify integrity/signature/schema.
- `extract`: safe extraction.
- `diff`: compare package manifests.
- `report`: print machine-readable cook report.
- `cache stats|prune|verify`: cache operations.
- `list-assets`: diagnostic roots/closure only if useful.

كل command يدعم exit codes مستقرة وJSON output اختياري وdiagnostic codes، ولا يطبع أسراراً.

---

## 7. تخطيط الملفات المستهدف

هذا الشكل **اقتراح معماري** وليس جرداً لملفات موجودة. لا تنشئ ملفات فارغة أو stubs لمجرد مطابقة الشجرة.

```text
AssetCooking/
├── CMakeLists.txt
├── README.md
├── include/GPlatform/Project/AssetCooking/
│   ├── AssetCooking.hpp
│   ├── CookRequest.hpp
│   ├── CookResult.hpp
│   ├── CookSession.hpp
│   ├── CookTarget.hpp
│   ├── CookProfile.hpp
│   ├── CookLimits.hpp
│   ├── CookDiagnostic.hpp
│   ├── AssetCompiler.hpp
│   ├── AssetCompilerRegistry.hpp
│   ├── ProjectExportService.hpp
│   ├── PackageReader.hpp
│   ├── PackageWriter.hpp
│   ├── PackageManifest.hpp
│   └── PackageValidator.hpp
├── src/
│   ├── Planning/
│   ├── Dependencies/
│   ├── Compilers/
│   │   ├── Mesh/
│   │   ├── Texture/
│   │   ├── Audio/
│   │   ├── Shader/
│   │   └── Animation/
│   ├── Cache/
│   ├── Package/
│   ├── Export/
│   ├── Validation/
│   └── Diagnostics/
├── backends/
│   ├── Platform/
│   ├── Compression/
│   └── Signing/
├── tools/
│   └── CookerMain.cpp
├── tests/
│   ├── Unit/
│   ├── Contract/
│   ├── Format/
│   ├── Determinism/
│   ├── Security/
│   ├── Integration/
│   ├── Concurrency/
│   └── Performance/
├── benchmarks/
├── testdata/
│   ├── ValidPackages/
│   ├── LegacyPackages/
│   └── CorruptPackages/
└── docs/
    ├── ASSET_COOKING_MASTER_PLAN_AR.md
    ├── ARCHITECTURE.md
    ├── PACKAGE_FORMAT.md
    ├── DETERMINISTIC_COOKING.md
    ├── TARGET_PROFILES.md
    ├── SECURITY_MODEL.md
    ├── CACHE_DESIGN.md
    ├── COMPILER_PLUGIN_GUIDE.md
    └── MIGRATION_AND_COMPATIBILITY.md
```

لا تعِد تنفيذ AssetRegistry أو DependencyExtraction أو AssetImportPipeline داخل هذه الوحدة. أضف adapters وعقود تكامل فقط.

---

## 8. خارطة التنفيذ المرحلية

### المرحلة 0 — تثبيت الملكية الفعلية (P0)

1. جرد كل المراجع والـtargets والـCLI.
2. اعتماد Level 2 كمصدر وحيد.
3. نقل CMake target wiring إلى AssetCooking.
4. تعديل `src/CMakeLists.txt` ليربط Level 2 فقط.
5. حسم مصير Level 6 القديم ومجلد Level 2 الفرعي القديم.
6. حذف duplication بعد إثبات عدم وجود references.
7. تحديث README وFile Map.
8. بناء target مستقل وربط test صغير.
9. إضافة guard يمنع إضافة implementation ثانية.
10. توثيق dependencies واتجاهها.

**بوابة القبول:** build graph يثبت أن كل implementation object يأتي من Level 2 canonical path، ولا توجد duplicate target/source.

### المرحلة 1 — Hardening package format (P0)

1. توثيق binary layout الحالي v1/v2/v3.
2. إنشاء reader/writer منفصلين.
3. تحديد endian وfield widths وinteger bounds.
4. hash أثناء streaming الفعلي للبيانات.
5. رفض malformed/duplicate/colliding paths.
6. تطبيق total-size/entry-count/depth/disk limits.
7. تقوية symlink/reparse point protections.
8. فحص trailing bytes وreserved names وcase collisions.
9. signature verification للتوزيع الموثوق.
10. legacy compatibility fixtures.

**بوابة القبول:** fuzz/corruption/security tests لا تكشف path escape أو overwrite أو unbounded resource use.

### المرحلة 2 — Dependency planning and validation (P0/P1)

1. استخراج root references إلى planner.
2. تمثيل dependency edge kinds.
3. cycle/missing reference diagnostics مع full path.
4. reverse dependency index.
5. platform-conditional dependencies.
6. deterministic manifest ordering.
7. unused content reporting.
8. tests للـclosure وcycles وmissing dependencies.

**بوابة القبول:** كل أصل مضمّن له provenance يشرح سبب اختياره، ولا يفقد أصل مطلوب ولا يضم غير مطلوب وفق policy.

### المرحلة 3 — Deterministic cooking (P1)

1. CookTarget/CookProfile.
2. AssetCompiler contract.
3. compiler versioning/schema.
4. compile inputs canonicalization.
5. deterministic serialization.
6. same-input repeated-cook test.
7. platform profiles.
8. compiler diagnostics.

**بوابة القبول:** repeated cook لنفس inputs/settings/toolchain ينتج نفس cooked artifact hashes، أو يسجل عدم determinism بوضوح.

### المرحلة 4 — Derived Data Cache and incremental build (P1)

1. content-addressed keys.
2. dependency hash propagation.
3. immutable cache entries.
4. atomic publication.
5. cache integrity verification.
6. eviction and byte quotas.
7. incremental recook only affected closure.
8. cache hit/miss metrics.
9. corruption recovery.

**بوابة القبول:** تعديل أصل واحد يعيد طبخ المتأثرين فقط، ولا يغير outputs غير المتأثرة.

### المرحلة 5 — Real asset compilers (P1/P2)

ابدأ حسب قدرة الأنظمة الموجودة:
1. Mesh compiler.
2. Texture compiler مع GPU format capability selection.
3. Audio compiler.
4. Shader compiler وربطه بـshader pipeline.
5. Animation compiler.
6. platform-specific variants and quality profiles.

**بوابة القبول:** runtime يقرأ cooked outputs مباشرة ولا يحتاج source importer أو editor-only dependency.

### المرحلة 6 — Packaging at scale (P2)

1. chunking حسب load/install groups.
2. streaming-friendly index.
3. compression per entry/block.
4. deduplication.
5. delta/patch manifests.
6. optional encryption/signatures.
7. remote/distributed cache فقط بعد reproducibility.
8. resumable transfer/install إذا تطلب المنتج ذلك.

**بوابة القبول:** package size/build time/load latency تتحسن بقياسات مرجعية، لا بمجرد إضافة خيارات.

### المرحلة 7 — Production observability and release governance (P2)

1. structured cook reports.
2. trace integration مع TracingProfiling.
3. per-stage durations and bytes.
4. reproducible environment manifest.
5. package provenance.
6. release signing and verification.
7. compatibility matrix.
8. artifact audit and retention.

**بوابة القبول:** يمكن إعادة بناء package معروف من مدخلاته، والتحقق من مصدره وتوافقه، وتشخيص أي فشل من report محفوظ.

---

## 9. خطة الاختبارات

### 9.1 Unit & contract

- package header magic/version/flags.
- v1/v2/v3 read compatibility.
- endian and integer boundary checks.
- path normalization and safe-relative policy.
- duplicate and case-colliding paths.
- SHA-256 known vectors.
- streaming hash equals payload hash.
- embedded manifest schema validation.
- graph closure/cycle/missing edge.
- root selection policy.
- compiler registration/capability selection.
- CookKey changes when any meaningful input changes.
- CookKey stable when irrelevant machine path changes.
- cache hit/corruption/miss/eviction.
- state machine legal transitions.
- progress monotonicity and cancellation semantics.
- typed diagnostics and exit codes.

### 9.2 Security tests

- `../` and absolute path traversal.
- Windows drive-relative paths.
- UNC/device paths and reserved names.
- alternate data streams.
- symlink/junction/reparse point attacks.
- case-insensitive and Unicode normalization collisions.
- duplicate entries and overlapping file/directory names.
- truncated header/payload/digest/manifest.
- huge count/size/depth and integer overflow.
- zip-bomb-like expansion after compression is introduced.
- package trailing bytes.
- signature tampering/untrusted key/revocation.
- destination race and concurrent extraction.
- disk-full and permission failures.
- fuzz package parser and manifest parser.

### 9.3 Determinism & integration

- same project cooked twice → identical artifact hashes.
- same project from different absolute root paths → identical artifacts.
- same target with different compiler version → different key.
- dependency source changed → only reverse dependency closure recooks.
- unrelated asset changed → unaffected outputs remain cache hits.
- missing nested dependency → precise error chain.
- scene/timeline reference closure test.
- cook → extract → verify → load project.
- package produced on build host validated by clean consumer.
- runtime reader rejects unsupported mandatory format version.

### 9.4 Concurrency & lifecycle

- multiple cook jobs to different outputs.
- reject or serialize same-output concurrent jobs.
- cancel at each stage.
- cancel racing with publish.
- service destruction during active job.
- Snapshot while worker updates.
- cache concurrent writers for same key.
- cache eviction while reader lease active.
- source file mutation during cook.
- extractor cancellation in deep dependency graph.

### 9.5 Performance

- hash throughput for small/large assets.
- package throughput by file count and average size.
- peak memory vs streaming buffer size.
- extraction throughput and peak disk usage.
- graph resolution complexity.
- cache cold vs warm cook.
- incremental recook percentage.
- compression ratio and CPU cost by asset type.
- package index lookup and random read latency.
- no performance targets invented before measuring reference hardware.

---

## 10. معايير القبول الإنتاجي

لا تعتبر الوحدة Production Ready حتى:
1. Level 2 هو canonical owner فعلياً في CMake.
2. لا توجد implementation copies أو duplicate targets.
3. package format موثق ومختبر لكل إصدار مدعوم.
4. extraction آمن ضد traversal وreparse points والموارد المفرطة.
5. integrity/authenticity مفصولان بوضوح.
6. dependency graph كامل وله provenance وdiagnostics.
7. cooking الحقيقي per asset type موصول حيث يعلن دعمه.
8. target platform جزء من request وcache key.
9. deterministic output مثبت باختبارات.
10. incremental cache يعمل مع invalidation صحيح.
11. job cancellation/publish state machine غير ملتبسة.
12. external consumer يستطيع قراءة package دون editor dependencies.
13. التقارير قابلة لإعادة الإنتاج وversioned.
14. لا توجد source-format assumptions مخفية في runtime.
15. security, fuzz, stress, determinism, integration tests مفعلة.
16. كل capability معلنة حسب المنصة، ولا توجد claims وهمية عن ضغط أو تشفير أو توقيع أو GPU cooking غير المنفذ.

---

## 11. ملفات ووثائق إضافية مطلوبة

| الملف/المجموعة | السبب |
|---|---|
| `CMakeLists.txt` في جذر AssetCooking | target ownership واضح ومستقل |
| `tests/CMakeLists.txt` | ربط اختبارات الوحدة بـCTest |
| `PackageFormat.md` أو `docs/PACKAGE_FORMAT.md` | توثيق binary format وversion migration |
| `CookTarget.hpp` | فصل المنصة والقدرات عن options المتفرقة |
| `CookDiagnostic.hpp` | أخطاء typed قابلة للمعالجة |
| `CookLimits.hpp` | حدود الموارد الموحدة |
| `AssetCompiler.hpp` وRegistry | cooking حقيقي لكل نوع أصل |
| `CookDependencyGraph.hpp` | graph مستقل عن orchestration |
| `DerivedDataCache.hpp` | incremental/reproducible cooking |
| `PackageValidator.hpp` | validation مستقلة عن extraction |
| `PackageSignature.hpp` | authenticity للتوزيع الرسمي |
| `PackageReader.hpp` | runtime-facing reader contract |
| `CookReport.json schema` | تقارير آلية versioned |
| `testdata/CorruptPackages` | regression corpus للأمان |
| `tests/Determinism` | إثبات reproducibility |
| `tests/Security` | hardening ضد ملفات خبيثة |
| `benchmarks/AssetCookingBenchmarks.cpp` | قياس السرعة والذاكرة |
| `docs/PLATFORM_COOK_MATRIX.md` | ما يدعمه كل target |
| `docs/COMPATIBILITY_AND_MIGRATION.md` | دعم الحزم القديمة |

هذه عناصر تخطيطية؛ لا تنشئ ملفات فارغة. استخدم أنظمة Level 1/2 الموجودة عندما تملك العقد بالفعل.

---

## 12. التكامل مع بقية GPlatform

| النظام | عقد التكامل |
|---|---|
| ProjectManagement | project identity/manifest/settings |
| AssetRegistry | asset IDs, metadata, source hashes |
| AssetImportPipeline | imported/intermediate artifacts |
| DependencyExtraction | nested asset references |
| AssetReferenceResolution | GUID/reference validation |
| ResourceManagementPipeline | runtime cooked artifact loading |
| MemoryResources | bounded memory/temp allocations |
| JobSystem | bounded asynchronous cook tasks |
| EventBus | progress/completion/failure events |
| TracingProfiling | per-stage spans, throughput, cache hit rates |
| Configuration | cook profiles and limits |
| LoggingDiagnostics | structured diagnostics without circular dependency |
| Runtime/Player | package read/validate/load only |
| Editor/Content Browser | selection, preview, cook status and reports |

### قواعد التكامل

- لا تجعل AssetCooking يملك AssetRegistry أو DependencyExtraction.
- لا تجعل Runtime يعيد compile source assets.
- لا تجعل Editor UI ينفذ cooking داخلياً؛ يستدعي service API.
- لا ترسل callbacks إلى UI من worker thread دون dispatcher contract.
- لا تستخدم EventBus/Logging كاعتماد دائري.
- كل asset ID يبقى stable عبر import/cook/package.
- يجب أن يظل package قابلاً للاستهلاك بعد إغلاق Editor.

---

## 13. قرارات معمارية يجب تثبيتها

1. Level 2 owns AssetCooking; Level 6 consumes runtime package outputs.
2. Source/imported/cooked/runtime representations منفصلة.
3. Package format مستقل عن asset compiler implementations.
4. كل compiler versioned وله capabilities واضحة.
5. deterministic cook هو default goal، وأي استثناء موثق.
6. CookTarget وCookProfile جزء من key.
7. Dependency graph يملك provenance وreverse edges.
8. cache entries immutable ومتحققة.
9. package hash integrity لا يساوي digital signature.
10. extraction لا يكتب إلى destination موجود أو غير موثوق.
11. atomic publish نقطة commit لا يمكن الالتباس حولها.
12. كل limits مركزية وقابلة للاختبار.
13. كل manifest له schema version.
14. كل public API self-contained وقابل للبناء كمستهلك مستقل.
15. لا يوجد global mutable cooker singleton.
16. لا توجد ملفات stubs أو fake compiler backends.
17. لا تعلن compression/encryption/signing/streaming حتى يكون التنفيذ حقيقياً ومختبراً.

---

## 14. مراجع ومعايير تقنية

هذه المراجع استرشادية لتصميم pipeline ولا تعني أن GPlatform يطبقها حالياً:

- [Unreal Engine — Packaging Your Project](https://dev.epicgames.com/documentation/unreal-engine/packaging-your-project?lang=en-US): يشرح الفصل بين build وcook وstage وpackage، وتحويل المحتوى لصيغ runtime حسب المنصة.
- [Unreal Engine — C++ Cooking and Incremental Dependencies](https://dev.epicgames.com/documentation/unreal-engine/cplusplus-cooking-development-reference): يوضح حفظ dependency data وإعادة تقييمها لتجاوز طبخ الحزم غير المتغيرة.
- [Unity — Deterministic Builds](https://docs.unity.com/en-us/engine/6000.3/manual/building-and-publishing/build-deterministic-builds/introduction): أهمية reproducible artifacts وربطها بمدخلات ثابتة.
- [Unity — Addressables Planning](https://unity.com/blog/engine-platform/addressables-planning-and-best-practices): تنظيم المحتوى إلى مجموعات بحسب التحميل والتفريغ والتحديث.
- [Game Engine Architecture — Asset Conditioning Pipeline](https://ebooks.karbust.me/Technology/Game%20Engine%20Architecture.pdf#page=304): فصل المصدر عن runtime assets وعلاقات dependencies وإعادة البناء.
- [CMake — add_subdirectory](https://cmake.org/cmake/help/latest/command/add_subdirectory.html): مرجع لتنظيم ownership وbuild graph عبر وحدات CMake.

المبادئ التي يجب تبنيها: deterministic inputs، dependency-aware incremental builds، target-specific outputs، manifests قابلة للفحص، وvalidation مستقلة عن packaging.

---

## 15. الخلاصة التنفيذية

أقوى طريق لرفع AssetCooking ليس البدء بالضغط أو التشفير أو إضافة عشرات compiler classes. الترتيب الأكثر أماناً وفعالية:

1. **إصلاح ملكية Level 2 وCMake أولاً.**
2. توثيق وتثبيت Package Format الحالي وحماية extraction.
3. فصل planning/dependency resolution عن package writer.
4. تقديم CookTarget وAssetCompiler contracts.
5. إثبات deterministic cooking.
6. بناء Derived Data Cache وincremental invalidation.
7. إضافة compilers حقيقية حسب نوع الأصل والمنصة.
8. توسيع package إلى chunks/streaming/patching عند وجود حاجة وقياسات.
9. إضافة signing وrelease provenance وsecurity policy.
10. ربط التقارير والقياسات مع أدوات GPlatform.

**المعيار الحقيقي للنجاح:** يستطيع فريق التطوير أخذ project revision معروف، اختيار target محدد، تحديد كل أصل دخل الحزمة وسبب دخوله، إعادة طبخه بنفس النتائج، التحقق من سلامة الحزمة ومصدرها، ثم تشغيلها في Runtime دون أدوات Editor أو اعتماديات غير مطلوبة.

---

## 16. سجل التدقيق وحدود التحقق

- تمت مراجعة شجرة AssetCooking على `main`، وREADME وArchitecture File Map والـheaders والـsources وCLI وCMake داخل الوحدة.
- تمت مقارنة مسارات Level 2 وLevel 6 وملف `src/CMakeLists.txt` لتحديد مصدر التنفيذ الذي يربطه build الحالي.
- تمت مراجعة أجزاء من DependencyExtraction وAssetRegistry لفهم عقود الاعتماديات.
- النتائج المؤكدة من المصدر فُصلت عن التوصيات والمخاطر التي تتطلب build/runtime tests.
- لم يتم في هذه المهمة تعديل ملفات المصدر أو إضافة تنفيذات شكلية.
- لم يتم الادعاء بتشغيل build أو CTest أو fuzzing أو benchmarks.
- كل ملف أو capability في الأقسام المستهدفة هو اقتراح حتى يضاف فعلياً ويرتبط ويجتاز اختباراً مناسباً.
