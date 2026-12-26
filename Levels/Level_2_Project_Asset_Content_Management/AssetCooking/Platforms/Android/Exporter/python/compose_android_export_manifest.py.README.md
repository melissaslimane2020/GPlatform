# المواصفات الهندسية المرجعية — compose_android_export_manifest.py

> **نوع الوثيقة:** عقد تصميم وسلوك (Normative Engineering Specification)  
> **النطاق:** Level 2 — Project Asset Content Management / Asset Cooking / Android Exporter  
> **الملف الموثّق:** \`compose_android_export_manifest.py\`  
> **عقد الخرج:** \`gplatform.android-export.v1\`  
> **إصدار مخطط JSON:** Draft 2020-12  
> **اللغة:** Python 3.10+  
> **الملكية:** Level 2 مسؤول عن تصدير المشروع وأصوله؛ ويجمع هذا المكوّن بيانات التكامل المعلنة من مستويات المحرك دون الاستيلاء على ملكية تنفيذاتها.

---

## 1. الغرض والمسؤولية المعمارية

يجب أن يكون هذا الملف نقطة التجميع النهائية والموثوقة لبيانات تصدير Android. يستقبل مخرجات تصدير المشروع العامة من Level 2، وملف تعريف Android المعتمد، وجذر المشروع المستخرج، وتقارير بناء المكتبات الأصلية والـShaders عند تفعيلها؛ ثم ينتج وثيقة Android Export Manifest واحدة متماسكة، قابلة للتحقق آلياً، ومناسبة للاستهلاك من بقية خط التصدير وأدوات البناء والتشغيل.

المكوّن **Composer / Contract Gate** وليس:
- Asset Cooker جديداً، ولا Dependency Extractor بديلاً عن خدمات Level 2.
- نظام بناء CMake أو Gradle، ولا مشغّل أدوات NDK أو Shader Compiler.
- مالكاً لواجهات Level 5 الرسومية أو Level 7 الصوتية أو Level 6 runtime.
- مولّداً لمعرفات أو بيانات افتراضية لإخفاء غياب مخرجات المراحل السابقة.
- أداة لتعديل المشروع المصدر أو ملف التعريف أو تقارير المراحل السابقة.

المهمة الجوهرية هي إثبات أن جميع مدخلات التصدير تنتمي إلى **عملية تصدير واحدة**، وأن مراجعها متوافقة، وأن الملفات المشار إليها موجودة داخل حدود مساحة العمل، وأن بصماتها وأحجامها تطابق التقارير، وأن وثيقة الخرج تحقق المخطط المنشور.

## 2. الموقع ضمن خط التصدير

المسار المنطقي المتوقع:

1. Level 2 يطبخ الأصول ويستخرج إغلاق الاعتماديات (Dependency Closure).
2. \`ProjectExportService\` ينتج حزمة المشروع وملف \`gplatform.export-manifest.v1\`، ويضمّن نسخة داخل الحزمة باسم \`GPlatformExportManifest.json\`.
3. مرحلة Android تقرأ Android Profile وتنفذ بناء native وshader بحسب الإعدادات.
4. منتجو البناء يصدرون تقاريرهم وملفاتهم الفعلية مع الهوية والبصمات وبيانات الأدوات.
5. هذا الملف يتحقق من اتساق كل المصادر ويكوّن \`gplatform.android-export.v1\`.
6. يستهلك Android Exporter / Gradle integration هذه الوثيقة لتجهيز حزمة Android النهائية.

يجب أن يظل اتجاه الاعتماد أحادي الاتجاه: هذا الملف يستهلك عقود Level 2 وLevel 5 وLevel 6 وLevel 7 وLevel 10، ولا ينشئ نسخاً موازية من نماذجها أو يغير مسؤولياتها.

## 3. واجهة الاستخدام والعقد الخارجي

### 3.1 واجهة Python

يجب توفير واجهة دلالية مستقرة ومباشرة يمكن استدعاؤها من الاختبارات ومنسّق التصدير:

\`\`\`python
compose(
    project_manifest_path: Path,
    profile_path: Path,
    asset_root: Path,
    output_path: Path,
) -> dict
\`\`\`

- تعيد قاموساً يمثل الوثيقة التي تم التحقق منها ونشرها.
- لا تعدّل أي ملف إدخال أو كائن مشترك لدى المستدعي.
- لا تنفذ بناءً خارجياً أو اتصالاً بالشبكة.
- ترمي استثناءً ذا نوع واضح عند فشل العقد، ولا تعيد وثيقة ناقصة على أنها نجاح.
- يجب أن تكون قابلة للاستدعاء المتكرر على المدخلات نفسها مع نتيجة دلالية متطابقة، باستثناء أي حقول زمنية اختيارية يحددها المخطط صراحةً؛ والأفضل ألا يضيف Composer توقيتاً متغيراً لا يحتاجه العقد.

### 3.2 واجهة CLI

يجب أن تقبل الواجهة الطرفية:

\`\`\`text
compose_android_export_manifest.py
    <project_export_manifest>
    <android_profile>
    --asset-root <extracted-project-root>
    --output <android-export-manifest>
\`\`\`

السلوك المتوقع:
- \`--help\` يعرض شرحاً واضحاً لكل وسيط.
- رفض الوسائط الناقصة أو غير المعروفة برسالة استخدام مفهومة.
- نجاح العملية: رمز خروج \`0\` وملخص JSON على stdout يتضمن الحالة والمخطط ومعرّف التصدير وعدد الاعتماديات ومسار الخرج.
- فشل التحقق أو الإدخال أو نظام الملفات: رمز خروج غير صفري ثابت (المتفق عليه حالياً \`2\`) ورسالة JSON موجزة على stderr.
- لا تطبع محتويات الملفات أو أسرار التوقيع أو بيانات اعتماد البناء.
- يجب ألا تعتبر طباعة رسالة النجاح دليلاً على النشر؛ النجاح لا يحدث إلا بعد اكتمال الكتابة الذرية والتحقق النهائي.

## 4. المدخلات ومصادر الحقيقة

### 4.1 Level 2 Project Export Manifest

المخطط المصدر هو \`gplatform.export-manifest.v1\`. يجب التحقق من:
- قيمة \`schema\` المطابقة تماماً.
- \`projectId\` و\`projectName\` كسلاسل غير فارغة.
- \`dependencies\` كمصفوفة من سجلات الأصول.
- كل سجل أصل يحتوي \`assetId\` و\`path\` و\`sizeBytes\` و\`sha256\` و\`dependencies\`.
- عدم تكرار معرفات الأصول أو المسارات بعد التطبيع.
- سلامة أنواع القيم، وعدم قبول قيم منطقية مكان الأعداد أو صيغ SHA غير صحيحة.
- أن كل مرجع اعتماد يشير إلى أصل موجود، وألا توجد دورة في الرسم البياني إذا كان عقد Level 2 يشترط DAG.
- أن يكون الإغلاق المصدّر مغلقاً فعلياً: لا توجد حافة إلى أصل خارج مجموعة التصدير.

لا يكفي التحقق من وجود المفاتيح فقط؛ يجب تطبيق مخطط المصدر الرسمي أو مدقق مركزي معتمد، ثم إجراء تحقق دلالي إضافي للعلاقات والملفات.

### 4.2 Android Profile

يجب التحقق من الملف عبر \`gplatform-android-profile.v1.schema.json\` بواسطة \`gplatform_android_schema.validate_instance\`، مع التحقق الدلالي من:
- \`schema = gplatform.android-profile.v1\`.
- \`exportId\` و\`projectVersion\` و\`entrySceneId\`.
- \`runtime\` و\`renderer\` و\`android\` و\`build\`.
- \`nativeLibraries\` و\`shaderArtifacts\` و\`integration\`.
- جذور مخرجات native وshader.
- تطابق هوية المشروع والإصدار والمشهد مع مصدرها المعتمد حيث يتيح العقد ذلك.

يجب أن تكون قيم ABI فريدة ومدعومة، وأن تكون سياسات SDK منطقية (على الأقل \`minSdk <= targetSdk <= compileSdk\` ما لم يقرر عقد Android خلاف ذلك). كما يجب رفض إعدادات renderer أو build variant غير المدعومة، وعدم استنتاج قيم مفقودة بصمت.

### 4.3 جذر المشروع المستخرج

يجب أن يحتوي الجذر على:
- \`Project.gproj\`.
- \`GPlatformExportManifest.json\`.
- مجلدات المشاهد والتوقيتات المطلوبة بحسب عقد المشروع.
- وثائق المشاهد \`.gscene\` والتوقيتات \`.gtimeline\`.

يجب أن يطابق الملف المضمّن sidecar الخاص بـProjectExportService دلالياً بعد parsing JSON، لا بمجرد مقارنة نصوص قد تختلف في المسافات أو ترتيب المفاتيح. يجب التأكد من هوية المشروع، ومن وجود \`entrySceneId\` في وثائق المشاهد أو في فهرس المشاهد المعتمد؛ لا يجوز إعلان تصدير ناجح بمشهد دخول غير موجود.

### 4.4 تقارير البناء الاختيارية/المشروطة

- تقرير native: \`gplatform.android-native-build.v1\`.
- تقرير Vulkan shader: \`gplatform.android-shader-artifacts.v1\`.
- تقرير GLES shader: \`gplatform.android-gles-shader-artifacts.v1\`.

وجود إعداد \`nativeBuild\` أو \`shaderBuild\` يعني أن التقرير المقابل شرط إلزامي. غياب التقرير أو فشل قراءته أو اختلافه عن Profile يجب أن يوقف التجميع، لا أن ينتج Manifest جزئياً.

## 5. عقد الخرج

الخرج يجب أن يطابق بالكامل:
\`Exporter/schema/gplatform-android-export-manifest.v1.schema.json\`

والحقول الأساسية:

| الحقل | المعنى |
|---|---|
| \`schema\` | \`gplatform.android-export.v1\` |
| \`exportId\` | هوية عملية التصدير |
| \`project\` | هوية المشروع واسمه وإصداره |
| \`game\` | مشهد الدخول |
| \`runtime\` | عقد API الخاص بالـRuntime |
| \`renderer\` | Backend وقدراته المطلوبة |
| \`android\` | applicationId وABIs وسياسة SDK وسلسلة الأدوات والأذونات والميزات |
| \`build\` | variant وسياسة التوقيع وبصمة شهادة التوقيع المتوقعة عند اشتراطها |
| \`roots\` | جذور assets وnative وshader النسبية |
| \`assets\` | بصمة Dependency Closure وسجلات الاعتماديات |
| \`contentDocuments\` | جرد Project/Scene/Timeline مع الحجم وSHA-256 |
| \`nativeLibraries\` | المكتبات الأصلية مجمعة حسب ABI |
| \`shaderArtifacts\` | مصنوعات Shader وبيانات backend والتحقق |
| \`integration\` | عقود الربط بين مستويات GPlatform |
| \`ads\` | إعدادات الإعلانات عند وجودها |
| \`sourceRevision\` | Revision المصدر عند اشتراطه |

يجب احترام \`additionalProperties: false\` في المخطط وعدم تسريب مفاتيح داخلية أو بيانات تشخيصية لا يجيزها العقد. أي تغيير في بنية الوثيقة يتطلب إصدار Schema جديداً أو تحديثاً توافقياً موثقاً، لا تغييراً صامتاً في v1.

## 6. قواعد تكوين البيانات والتحقق

### 6.1 هوية التصدير والاتساق المرجعي

- يجب أن تشير كل المدخلات إلى \`exportId\` نفسه.
- يجب تطابق \`sourceRevision\` بين Profile وتقارير native وshader في profile/release.
- يجب تطابق إصدار المشروع وentry scene مع بيانات المشروع المعتمدة.
- يجب تطابق ABI وvariant وminSdk وNDK وCMake بين Profile وتقرير native.
- يجب تطابق renderer backend وtarget environment وshader language/version مع تقرير shader.
- يجب أن تتطابق معرفات artifact المضافة إلى \`integration\` مع السجلات المنشورة فعلياً.
- لا يجوز قبول تقارير من تصدير سابق حتى لو كانت الملفات موجودة.

### 6.2 Dependency Closure وبصمة المحتوى

يجب أن تكون بصمة الإغلاق ثابتة وقابلة لإعادة الحساب. تعريف canonicalization يجب أن يكون موثقاً ومختبراً:
1. تطبيع الحقول النصية والمسارات وفق قواعد العقد.
2. ترتيب سجلات الاعتماديات بترتيب ثابت لا يتأثر بترتيب الإدخال.
3. ترتيب قائمة الاعتماديات لكل أصل.
4. ترميز UTF-8 مع فواصل محددة وثابتة.
5. حساب SHA-256 على التمثيل canonical.
6. التحقق من أن كل hash في Manifest يمثل الملف الفعلي لا مجرد قيمة منقولة من التقرير.

يجب أن تكون المسارات نسبية إلى جذر الأصول، وأن تمنع absolute paths و\`..\` وNUL والمسارات الفارغة وأسماء الأجهزة غير الصالحة على المنصات المدعومة. يجب حل symlinks والتحقق من أن الوجهة النهائية داخل الجذر؛ ويجب مراعاة مخاطر TOCTOU قدر الإمكان عبر فتح الملفات والتحقق منها بطريقة لا تسمح باستبدالها بين الفحص والقراءة.

### 6.3 contentDocuments

- إضافة \`Project.gproj\` مرة واحدة.
- جمع جميع ملفات \`.gscene\` و\`.gtimeline\` بصورة recursive وبترتيب canonical.
- رفض الروابط الرمزية التي تخرج عن asset root.
- رفض المسارات المتكررة بعد التطبيع.
- حساب \`sizeBytes\` وSHA-256 من بايتات الملف الفعلية.
- التأكد من أن المشهد المشار إليه في \`entrySceneId\` موجود ويمكن حله.
- عدم إدراج ملفات مؤقتة أو ملفات ناتجة عن أدوات التحرير غير الداخلة في عقد التصدير.

### 6.4 المكتبات الأصلية Native Libraries

عند تفعيل native build:
- يجب أن يكون التقرير بحالة \`built\` ومخطط معروف.
- يجب تطابق قائمة ABIs تماماً مع Profile.
- يجب أن توجد لكل ABI المكتبات الإلزامية المحددة في العقد، وبسجل واحد لكل role مطلوب دون تكرار.
- يجب احترام الملكية: renderer من Level 5، runtime من Level 6، audio من Level 7، وأي platform artifact وفق مالكه المعلن.
- يجب التحقق من \`artifactId\` واسم الملف \`lib*.so\` والمسار والحجم وSHA-256.
- يجب أن يقع الملف النهائي داخل nativeArtifactsRoot.
- يجب التحقق من بنية ELF وABI/Architecture الفعلية، لا الاكتفاء بالامتداد أو اسم ABI في التقرير.
- يجب رفض اختلاف source revision أو variant أو minSdk أو NDK/CMake.
- يجب الحفاظ على مكتبات Profile غير المملوكة للأدوار التي يستبدلها تقرير البناء، مع منع التكرار والتعارض في الهوية أو المسار.
- يجب أن تكون artifact IDs المستقرة موحدة عبر ABIs عندما ينص العقد على ذلك.

### 6.5 Shader Artifacts

يجب دعم backend بصورة صريحة ومنفصلة:

**Vulkan**
- تقرير validated بمخطط Vulkan الصحيح.
- تطابق NDK revision وtarget environment وSPIR-V version مع Profile والسياسة المدعومة.
- كل ملف \`.spv\` موجود داخل shader root.
- تحقق SHA-256 والحجم من الملف الفعلي.
- التحقق من compiler/validator/reflector identity hashes.
- تضمين interface contract وABI version وreflection/interface hashes.
- رفض أي artifact لا يطابق عقد Level 5 shader ABI.

**OpenGL ES**
- تقرير source-prepared بمخطط GLES الصحيح.
- \`targetEnvironment = opengles3.0\`.
- \`language = glsl-es\` و\`languageVersion = 300 es\`.
- \`validationLevel = source-policy-only\` و\`runtimeCompilationRequired = true\`.
- كل ملف \`.glsl\` موجود داخل shader root وتطابق بصمته وحجمه.
- dependencyHashes صحيحة، ومسارات التضمين آمنة وضمن الجذور المعتمدة.
- لا يجوز وصف GLES source بأنه SPIR-V أو الادعاء بأنه خضع لتحقق compiler نهائي إن كان العقد لا يثبت ذلك.

يجب رفض backend غير معروف برسالة خطأ من نطاق Composer، لا ترك استثناء عام يتسرب إلى المستخدم.

## 7. أمن الملفات والمسارات

هذه الوظيفة تتعامل مع ملفات JSON ومسارات وتقارير وملفات تنفيذية/ثنائية قادمة من مراحل بناء؛ لذلك يجب اعتبار جميع المدخلات غير موثوقة حتى يتم التحقق منها.

المتطلبات:
- حل المسارات إلى absolute canonical paths والتحقق من containment باستخدام مقارنة Path components، لا فحص بادئة نصية.
- منع path traversal في كل مدخل مسار، بما في ذلك manifest وshader dependencies وnative artifacts.
- رفض symlink escapes، والتمييز بين الملف والمجلد بوضوح.
- فرض حدود معقولة لحجم JSON والملفات وعدد artifacts والعمق لتفادي استهلاك الذاكرة/الوقت غير المحدود.
- قراءة الملفات الثنائية على دفعات لحساب hash بدلاً من تحميل مكتبات كبيرة كاملة إلى الذاكرة.
- عدم تنفيذ أي ملف أو command من محتوى Profile أو manifest.
- عدم استخدام shell لتشغيل أوامر خارجية في Composer.
- عدم طباعة أسرار التوقيع أو محتويات Profile الحساسة.
- عدم اتباع URL أو مرجع schema شبكي؛ يجب أن تبقى مراجع JSON Schema محلية كما يفرض \`gplatform_android_schema.py\`.
- رسائل الأخطاء لا تعرض بيانات اعتماد أو محتوى ملفات خاصاً.

## 8. الكتابة الذرية وسلامة النشر

يجب ألا يرى المستهلك ملف Manifest جزئياً أو قديماً يبدو كأنه نتيجة العملية الجديدة.

تسلسل النشر:
1. بناء كائن Manifest في الذاكرة دون تعديل المدخلات.
2. التحقق من المخطط والقيود الدلالية النهائية.
3. إنشاء ملف مؤقت فريد في مجلد الخرج نفسه، مع صلاحيات مناسبة.
4. كتابة UTF-8 JSON بترميز ثابت وnewline نهائي.
5. flush ثم fsync حيث تدعمه المنصة.
6. إعادة قراءة الملف المؤقت والتحقق منه بالمخطط نفسه.
7. تنفيذ atomic replace إلى المسار النهائي.
8. تنظيف الملف المؤقت عند كل فشل.
9. عدم حذف ملف خرج سابق صالح قبل التأكد من جاهزية البديل للنشر.

يجب ألا يعتمد اسم الملف المؤقت على suffix ثابت مشترك بين عمليات متزامنة. يجب تحديد سياسة واضحة إذا كان output path نفسه مستخدماً من عمليتي تصدير متزامنتين: رفض التنافس أو استخدام lock/lease موثق. لا يجوز أن تكتب عمليتان فوق بعضهما بصمت.

## 9. بنية التنفيذ والمسؤوليات الداخلية

ينبغي أن تتكون الوحدة من وظائف صغيرة ذات مسؤولية واحدة، مثل:
- \`load_json_document\`: قراءة JSON مع تشخيص واضح للترميز والـparse.
- \`validate_project_manifest\`: تحقق schema والهوية والإغلاق.
- \`validate_android_profile\`: تحقق schema وسياسات Android.
- \`resolve_workspace_path\`: حل المسارات الآمنة وتأكيد containment ونوع المورد.
- \`verify_embedded_project_manifest\`: مطابقة sidecar والنسخة المضمّنة.
- \`collect_content_documents\`: جرد المشاهد والتوقيتات وحساب بصماتها.
- \`verify_native_build_report\`: التحقق من تقرير ومصنوعات native.
- \`verify_shader_build_report\`: التحقق من تقرير ومصنوعات shader حسب backend.
- \`compute_dependency_closure_hash\`: canonical hash موثق.
- \`build_android_manifest\`: تركيب بنية الخرج فقط من بيانات تم التحقق منها.
- \`publish_manifest_atomically\`: نشر آمن.
- \`main\`: CLI وتنسيق رموز الخروج.

يجب ألا تتحول هذه الوظائف إلى إطار عام زائد التعقيد؛ المطلوب فصل حقيقي يسهل اختباره، مع تجنب تكرار منطق schema/path/hash بين الوحدات إذا كان له مالك مشترك موثوق.

## 10. الأخطاء والتشخيص

ينبغي اعتماد تسلسل أخطاء ثابت، مع فئات واضحة على الأقل:
- \`InputError\`: ملف مفقود، JSON غير صالح، ترميز غير صحيح، نوع إدخال غير متوقع.
- \`SchemaValidationError\`: خرق مخطط JSON مع اسم الملف وJSON Pointer.
- \`PathSecurityError\`: مسار مطلق أو traversal أو symlink escape.
- \`ArtifactIntegrityError\`: حجم أو SHA أو بنية ELF أو artifact غير متطابقة.
- \`CrossStageContractError\`: اختلاف exportId أو revision أو ABI أو toolchain أو backend.
- \`PublicationError\`: فشل إنشاء/كتابة/استبدال الخرج.

يجب أن تحمل الأخطاء:
- اسم المرحلة أو المدخل المتسبب.
- المسار النسبي الآمن أو artifact ID عند الحاجة.
- القيمة المتوقعة والفعلية عندما لا يكشف ذلك سراً.
- رمز تشخيص مستقر يمكن للاختبارات والواجهات استهلاكه.

لا تستخدم \`assert\` للتحقق من مدخلات المستخدم؛ فالـassert قد يعطل في بعض أوضاع Python. ولا تستخدم \`ValueError\` عاماً لخطأ backend غير مدعوم دون تحويله إلى خطأ عقد واضح. يجب التقاط الاستثناءات المتوقعة فقط، مع ترك أخطاء البرمجة غير المتوقعة قابلة للرصد في بيئة الاختبار بدلاً من إخفائها.

## 11. الاختبارات المطلوبة

يجب أن تكون الاختبارات تحت ملكية Android Exporter في:
\`Platforms/Android/Tests/\`
وتستخدم fixtures مؤقتة حقيقية، لا ملفات مشروع المطور أو NDK مثبتاً على الجهاز.

### 11.1 اختبارات النجاح

- تكوين Manifest من مشروع صالح وProfile صالح.
- تطابق sidecar مع embedded manifest.
- جمع Project/Scene/Timeline بترتيب ثابت.
- إعادة حساب closure hash ومطابقته.
- دمج native artifacts مع المحافظة على السجلات الأخرى.
- تكوين Vulkan artifacts والتحقق من ABI/reflection metadata.
- تكوين GLES artifacts مع إبقاء runtime compilation required.
- الحفاظ على ads وsourceRevision عندما تكون موجودة.
- تحقق schema نهائي ونجاح إعادة قراءة الخرج.
- تكرار العملية ينتج وثيقة دلالياً متطابقة.

### 11.2 اختبارات الرفض والأمن

- JSON تالف أو UTF-8 غير صالح أو جذر JSON من نوع خاطئ.
- schema/version غير مدعوم أو حقول إضافية غير مسموحة.
- exportId أو sourceRevision غير متطابقين.
- entrySceneId غير موجود.
- dependency ID مكرر أو edge مفقودة أو cycle.
- absolute path و\`..\` وWindows drive path وUNC path وsymlink escape.
- artifact مفقود أو حجم/SHA خاطئ أو امتداد/ABI غير مطابق.
- تقرير native لا يحتوي جميع ABIs أو roles المطلوبة.
- Vulkan report غير validated أو GLES report يدعي تحققاً غير مسموح.
- hash/size mismatch في shader include أو native library.
- output directory غير موجود أو غير قابل للكتابة.
- فشل atomic replace لا يفسد ملف الخرج السابق.
- أسماء مؤقتة متصادمة أو عمليتا نشر متزامنتان.
- غياب jsonschema أو schema محلي غير صالح يجب أن ينتج خطأ اعتماد واضحاً.
- لا ينبغي أن ينتج أي فشل ملف Manifest نهائياً جزئياً.

### 11.3 اختبارات CLI والتكامل

- اختبار \`--help\`، والوسائط الناقصة، ورموز الخروج.
- اختبار stdout/stderr بصيغة JSON مستقرة.
- اختبار استدعاء Composer من \`gplatform_android_exporter.py\` مع مسارات حقيقية.
- اختبار أن فشل composer يمنع مرحلة Gradle/package التالية.
- اختبار أن المستهلك يقرأ manifest النهائي دون إعادة تفسير مصادر Level 2.
- تشغيل مجموعة الاختبارات ذات الصلة من Android Tests، مع توثيق ما نُفذ فعلياً وما لم يُنفذ.

الاختبارات الحالية ذات الصلة يجب أن تتكامل مع:
- \`Tests/test_android_exporter.py\`
- \`Tests/test_android_schema_contracts.py\`
- \`Tests/test_android_native_build.py\`
- \`Tests/test_android_shader_pipeline.py\`
- \`Tests/android_platform_readiness.py\`

وجود اختبار في المستودع لا يعني نجاحه؛ يجب تسجيل أمر التنفيذ ونتيجته وبيئة التنفيذ.

## 12. الاعتماديات وحدود الطبقات

- Python 3.10 أو أحدث.
- \`jsonschema==4.24.0\` عبر متطلبات Android schema validation المعتمدة.
- \`gplatform_android_schema.py\` بوصفه واجهة التحقق الموحدة.
- مكتبات Python القياسية للـJSON والمسارات والهاش والملفات.
- لا حاجة إلى Android SDK أو NDK أو Gradle أو Vulkan tools أو GPU لتجميع Manifest نفسه؛ هذه الأدوات تخص المنتجين السابقين، ويستهلك Composer تقاريرهم ومخرجاتهم فقط.

يجب أن يبقى Composer مستقلاً عن النظام المضيف قدر الإمكان، وقابلاً للاختبار على Windows/Linux مع مراعاة اختلافات المسارات، مع توحيد المسارات المنشورة إلى POSIX relative paths داخل JSON.

## 13. معايير القبول النهائية

لا يعد الملف مطابقاً للمواصفات إلا إذا تحققت جميع النقاط التالية:

- [ ] كل مدخل يتحقق schema ودلالياً قبل استخدامه.
- [ ] جميع مصادر التصدير مرتبطة بعملية واحدة وهوية مشروع واحدة.
- [ ] لا يوجد مسار خارج workspace أو asset/native/shader root.
- [ ] جميع hashes والأحجام محسوبة من البايتات الفعلية.
- [ ] Dependency Closure مغلق وصحيح وبصمته canonical.
- [ ] كل content document مطلوب موجود ومفهرس ومتحقق منه.
- [ ] entrySceneId قابل للحل.
- [ ] تقارير native وshader متوافقة مع Profile ومصنوعاتها سليمة.
- [ ] لا توجد هوية artifact أو ABI أو مسارات متعارضة.
- [ ] الخرج يطابق JSON Schema المنشور دون خصائص غير معروفة.
- [ ] النشر ذري، والتزامن والفشل لا يتركان ملفاً جزئياً.
- [ ] رسائل الخطأ آمنة ومفيدة وقابلة للاختبار.
- [ ] CLI وواجهة Python موثقتان ومستقرتان.
- [ ] اختبارات النجاح والفشل والأمن والتكامل تغطي العقود الأساسية.
- [ ] لا يبني Composer أدوات ولا يكرر منطق أي مستوى آخر.

## 14. الملفات والعقود المرتبطة

| الملف | سبب الارتباط |
|---|---|
| \`Exporter/schema/gplatform-android-export-manifest.v1.schema.json\` | العقد النهائي الذي يجب أن يطابقه الخرج |
| \`Exporter/schema/gplatform-android-profile.v1.schema.json\` | عقد ملف تعريف Android |
| \`Exporter/python/gplatform_android_schema.py\` | المدقق المركزي ومحلل مراجع المخططات المحلية |
| \`Exporter/python/gplatform_android_exporter.py\` | منسق عملية التصدير والمستهلك المتوقع لنتيجة Composer |
| \`Exporter/python/gplatform_android_native_build.py\` | منتج تقرير ومصنوعات native |
| \`Exporter/python/gplatform_android_shader_pipeline.py\` | منتج تقارير ومصنوعات shader |
| \`AssetCooking/include/GPlatform/Project/ProjectExportService.hpp\` | واجهة تصدير مشروع Level 2 |
| \`AssetCooking/src/ProjectExportService.cpp\` | إنتاج sidecar والنسخة المضمّنة من Project Export Manifest |
| \`Platforms/Android/Tests/test_android_exporter.py\` | اختبارات التصدير والتركيب |
| \`Platforms/Android/Tests/test_android_schema_contracts.py\` | حراسة عقود JSON Schema |
| \`Platforms/Android/Tests/test_android_native_build.py\` | تكامل تقرير ومصنوعات native |
| \`Platforms/Android/Tests/test_android_shader_pipeline.py\` | تكامل shader artifacts |
| \`Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md\` | حدود ملكية مستويات GPlatform |
| \`Levels/TEST_OWNERSHIP.md\` | موضع وملكية الاختبارات |

---

## 15. مبدأ هندسي حاكم

يجب أن يكون Android Export Manifest **دليلاً قابلاً للتحقق على سلامة عملية التصدير**، لا مجرد تجميع JSON من عدة ملفات. كل قيمة منشورة يجب أن يكون لها مصدر حقيقة معروف، وكل مسار يجب أن يكون محصوراً في جذره، وكل artifact يجب أن يطابق بصمته وحجمه وهويته، وكل تكامل بين المستويات يجب أن يعكس ملكية المستوى المنتج. عند غياب الدليل أو وجود تعارض، يتوقف التصدير برسالة تشخيصية واضحة بدلاً من إنتاج حزمة تبدو صالحة وهي غير متسقة.
