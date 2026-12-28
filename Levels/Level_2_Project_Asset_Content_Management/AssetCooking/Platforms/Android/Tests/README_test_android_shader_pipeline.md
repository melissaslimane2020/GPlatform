# العقد الهندسي الشامل لاختبارات Android Vulkan Shader Pipeline

> **نوع الوثيقة:** مواصفة اختبار وعقد قبول هندسي  
> **الملف الموثق:** `Tests/test_android_shader_pipeline.py`  
> **النظام المالك:** Level 2 — Asset Cooking / Android Exporter  
> **المسار:** Vulkan GLSL → SPIR-V  
> **الإصدار المرجعي للعقود:** `gplatform.android-shader-build.v1` و`gplatform.android-shader-artifacts.v1`  
> **طبيعة هذه الوثيقة:** تصف ما يجب أن يضمنه الاختبار عند اكتماله؛ ولا تعتبر وجود اختبار أو نجاحه دليلاً على سلوك لم يتم تنفيذه وتشغيله فعلياً.

---

## 1. الغاية والمسؤولية

يجب أن تكون `test_android_shader_pipeline.py` مجموعة اختبارات عقدية ووحدوية موثوقة لمسار تجهيز شيدرات Vulkan الخاص بتصدير Android في GPlatform. مهمتها حماية الحد الفاصل بين مصادر Shader وملفات البناء وتعريفات الواجهة وأدوات NDK/Vulkan الخارجية وبين ملفات SPIR-V وبياناتها الوصفية التي يستهلكها ما بعد مرحلة Asset Cooking.

يجب أن تثبت المجموعة، بأدلة قابلة للتكرار، أن خط الأنابيب:

1. يقرأ manifest صحيحاً وفق JSON Schema محدد الإصدار.
2. يحترم جذر المشروع وحدود المسارات والاعتماديات.
3. يرفض المدخلات غير الصالحة أو غير الآمنة قبل إنتاج مخرجات قابلة للاستهلاك.
4. يستخدم نسخة NDK والأدوات الخارجية المتوافقة مع ملف القفل.
5. يشغّل المترجم والمدقق وأداة Reflection بوسائط صريحة وآمنة وضمن مهلة محددة.
6. ينتج SPIR-V سليماً بنيوياً ومقبولاً من validator للهدف المحدد.
7. يطابق Reflection الناتج عقد واجهة Level 5، بما في ذلك ABI والقدرات.
8. يستخدم Cache قائمًا على المحتوى دون إعادة استخدام نتائج تالفة أو قديمة.
9. ينشر الملفات والتقارير بطريقة ذرية ومتسقة.
10. يقدم تقريراً قابلاً للتتبع يصف الأدوات والمدخلات والاعتماديات والنتائج والأزمنة بدقة.

هذه ليست اختبارات عرض رسومي ولا اختبارات OpenGL ES ولا اختبارات تشغيل Android. إنها تحمي مسار Vulkan host-side لإنتاج SPIR-V والتحقق منه قبل استهلاكه في المراحل التالية.

## 2. الملكية والحدود المعمارية

الاختبار موجود ضمن:

`Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Tests/test_android_shader_pipeline.py`

والمكوّن التنفيذي الذي يجب أن يختبره من خلال واجهته العامة هو:

`Exporter/python/gplatform_android_shader_pipeline.py`

العقود والمراجع المباشرة:

- `Exporter/schema/gplatform-android-shader-build.v1.schema.json`: عقد manifest المدخل.
- `Exporter/schema/gplatform-android-shader-artifacts.v1.schema.json`: عقد تقرير المخرجات.
- `Exporter/toolchain/android-shader-toolchain.lock.json`: تثبيت NDK وهدف Vulkan/SPIR-V ومهلة الأدوات.
- `Exporter/python/gplatform_android_schema.py`: التحقق المركزي من المخططات.
- `Levels/Level_5_Rendering_and_3D_Engine/ShaderPipeline/schema/gplatform-shader-interface-contract.v1.schema.json`: عقد واجهة Shader الذي يستهلكه Level 2 ويتحقق منه.
- `Levels/Level_5_Rendering_and_3D_Engine/ShaderPipeline/README.md`: المواصفة العليا لدورة حياة Shader.
- `Tests/README.md`: الفصل بين اختبارات المصدر والبناء الفعلي والتشغيل على Android.

### ما يملكه الاختبار

- إعداد Fixtures مؤقتة لبيانات manifest ومصادر GLSL وملفات include وعقد الواجهة.
- محاكاة الأدوات الخارجية عبر executables اختبارية مضبوطة، مع إبقاء واجهة استدعاء pipeline حقيقية.
- التحقق من استدعاءات الأدوات وترتيب المراحل ووسائطها ومهلتها.
- التحقق من ملفات SPIR-V المنشورة وبصماتها وبيانات Reflection والتقرير.
- إثبات سلوك الفشل والتنظيف وعزل الملفات وCache.
- إثبات عدم الخلط بين Backend Vulkan وOpenGL ES.

### ما لا يملكه الاختبار

- لا يعيد تنفيذ منطق المترجم داخل الاختبار ولا يستبدل المكوّن التنفيذي بنسخة موازية.
- لا يثبت صحة العرض المرئي أو أداء GPU.
- لا ينشئ Vulkan Device أو Android Activity أو EGL/Vulkan runtime.
- لا يثبت توافق كل تعريف Shader مع كل جهاز فعلي.
- لا ينبغي أن يحتاج إلى Android Emulator أو GPU أو تنزيل أدوات أو اتصال شبكة في مسار الوحدة الافتراضي.

يجب أن تبقى ملكية Shader ABI وواجهة الموارد لدى Level 5، بينما يستهلك Level 2 عقد الواجهة ويتحقق من تطابق الناتج معه. ولا يجوز أن يعرّف الاختبار ABI بديلاً أو يخفف شروط Level 5 كي يمر الاختبار.

## 3. نموذج الإدخال وManifest

يجب أن تنشئ Fixtures manifest مؤقتاً وفق `gplatform.android-shader-build.v1`، وأن تتحقق من جميع الحقول والقيود المنشورة في المخطط، لا من مجرد وجود JSON قابل للقراءة.

### 3.1 الجذر والبيانات العامة

- `schema`: يجب أن يطابق معرف الإصدار المعتمد حرفياً.
- `projectRoot`: مسار نسبي إلى مجلد manifest، آمن وموجود، ولا يسمح بالصعود خارج الجذر.
- `includeDirectories`: مصفوفة مجلدات نسبية موجودة وفريدة، وكل عنصر منها يبقى داخل جذر المشروع.
- `sourceRevision`: إن وجد، يجب أن يكون Git revision كاملاً بطول 40 أو 64 خانة hex.
- `variants`: مصفوفة غير فارغة من العناصر المعرفة في المخطط.

يجب تغطية JSON المشوه، والترميز غير الصحيح، والحقول الإضافية، وأنواع الحقول الخاطئة، والمخطط المجهول، والحقول المطلوبة الناقصة، والقيم الحدية.

### 3.2 عقد كل Variant

| الحقل | ما يجب أن يثبته الاختبار |
|---|---|
| `id` | معرف آمن يطابق النمط المعلن، غير فارغ وغير مكرر حتى عند اختلاف حالة الأحرف |
| `backend` | Vulkan حصراً في هذا المسار |
| `source` | ملف Shader موجود داخل `projectRoot` |
| `stage` | إحدى المراحل التي يسمح بها المخطط والمترجم |
| `entryPoint` | اسم صالح، مع احترام القيمة الافتراضية الموثقة عند غيابها |
| `defines` | أسماء macros صالحة وقيم scalar من الأنواع المسموحة دون حقن أسطر |
| `requiredCapabilities` | قائمة نصوص غير فارغة وفريدة |
| `interfaceContract` | ملف عقد Level 5 نسبي وموجود داخل المشروع |

يجب اختبار Variant واحد وعدة Variants، وترتيب المصفوفة، والتكرار، والتعارضات، وعدم السماح لتقرير ناجح بأن يسقط Variant أو يكرر آخر.

## 4. عقد NDK وToolchain Lock

يجب أن يحمي الاختبار ملف القفل `android-shader-toolchain.lock.json` بوصفه مرجعاً حتمياً لاختيار بيئة البناء.

وفق القفل المعتمد، يجب أن تتحقق الاختبارات من:

- تطابق `Pkg.Revision` في `source.properties` مع `ndkRevision` المقفول.
- عدم قبول NDK آخر أو إصدار ناقص أو غير قابل للقراءة.
- حل `glslc` من موقعه المسموح داخل NDK المقفول؛ ولا يسمح بتجاوز سياسة تثبيت المترجم.
- حل `spirv-val` و`spirv-cross` وفق سياسة القفل ومتغيرات البيئة المخصصة لهما.
- التحقق من وجود الملف التنفيذي وصلاحيته للتشغيل.
- فحص هوية كل أداة عبر `--version` وتسجيل الإصدار وبصمة SHA-256 للملف التنفيذي.
- رفض إصدار لا يستجيب أو يخرج برمز فشل أو لا يقدم معلومات إصدار.
- تطبيق مهلة تنفيذ محددة، والتعامل مع timeout وOSError والرموز غير الصفرية كفشل صريح.
- استخدام `shell=False` وعدم تمرير أوامر مجمعة إلى shell.

يجب أن تختبر الحالات الإيجابية والسلبية بصورة مستقلة، وألا تعتمد على NDK المطور الحقيقي أو تثبيت Vulkan SDK في جهاز تنفيذ الاختبار. يمكن استعمال executables وهمية حتمية، لكن يجب أن تحاكي عقد CLI الفعلي للأداة بدقة كافية.

## 5. عقد Shader Interface من Level 5

كل Variant ناجح يجب أن يربط بمستند واجهة يطابق `gplatform.shader-interface-contract.v1`. يجب أن تثبت الاختبارات أن pipeline لا يتعامل مع هذا المستند باعتباره metadata اختيارية.

يجب التحقق من:

- معرف المخطط.
- تطابق `shaderId` مع Variant ID.
- Backend يساوي Vulkan.
- تطابق `stage` و`entryPoint`.
- وجود `engineShaderAbiVersion` صالح وغير فارغ وضمن الحد الأقصى.
- `expectedInterfaceHash` بصيغة SHA-256 سداسية صحيحة.
- `expectedReflection` كائن JSON.
- تطابق `requiredCapabilities` بين manifest والعقد.
- رفض الملف المفقود أو غير القابل للقراءة أو JSON غير الصالح أو المخطط غير المعروف.
- رفض عقد أكبر من الحد الأمني المعلن.
- رفض عقد يخص Shader آخر أو Backend آخر أو مرحلة مختلفة.
- تغيير ملف العقد أو ABI أو الواجهة المتوقعة يجب أن يغير build key.

بعد تشغيل reflector، يجب مقارنة Reflection الفعلية بالعقد المتوقع، ثم حساب canonical interface hash وفق التمثيل المتفق عليه والتحقق من مطابقته. لا يكفي أن يحتوي Reflection على اسم entry point فقط، ولا يجوز أن يُعلن نجاحاً إذا اختلفت الواجهة أو البصمة.

## 6. سلامة المسارات والاعتماديات

كل مسار في manifest أو include أو interface contract هو مدخل غير موثوق.

يجب أن تغطي الاختبارات:

1. رفض المسارات المطلقة ومسارات `..` وNUL والفواصل غير المتوافقة.
2. رفض الملفات والمجلدات غير الموجودة أو غير المناسبة لنوع الحقل.
3. رفض symlink أو مسار محلول يؤدي خارج `projectRoot`.
4. رفض include مفقود.
5. رفض include cycle مع تشخيص يحدد سياق الدورة.
6. قبول include متداخل صحيح داخل الجذر.
7. ترتيب البحث: مجلد الملف الحالي ثم مجلدات include المعلنة وفق السياسة التنفيذية.
8. تسجيل كل اعتماد مستخدم مرة واحدة وبمسار نسبي مستقر.
9. احتساب source hash من المصدر والاعتماديات الفعلية ومحتواها، لا من أسماء الملفات وحدها.
10. رفض ملف include غير صالح UTF-8 أو غير قابل للقراءة بدلاً من إسقاطه بصمت.

يجب اختبار أن تغيير include مستخدم يغير source hash وbuild key، وأن الاعتماد غير المستخدم لا يسبب إبطالاً غير مبرر لنتيجة Variant لا تعتمد عليه.

## 7. تعريفات Macros ومراحل Shader

يجب أن تثبت الاختبارات أن تعريفات macros لا تسمح بحقن أوامر preprocessor أو تغيير وسيط المترجم خارج القيم المقصودة.

- أسماء macros تطابق قواعد المعرفات المسموحة.
- القيم من الأنواع المسموحة فقط.
- رفض CR/LF وNUL في القيم النصية.
- تحويل Boolean إلى تمثيل CLI ثابت وصحيح.
- ترتيب تعريفات macros حتمي قبل بناء أمر المترجم.
- رفض قائمة capabilities ذات عناصر غير نصية أو فارغة أو مكررة.
- رفض stage غير مدعومة.
- رفض backend غير Vulkan؛ مسار GLES منفصل ويجب ألا يمر عبر هذا compiler.
- entry point صالح، وقيمة default موثقة عند عدم التصريح بها.

يجب فحص argv المرسل للأداة كقائمة عناصر مستقلة، لا الاكتفاء بفحص نص command rendered.

## 8. عقد الترجمة والتحقق من SPIR-V

يجب أن تحاكي أدوات الاختبار سلوك الأدوات الخارجية من خلال واجهاتها الحقيقية:

### 8.1 glslc

- يتلقى مصدر Variant والمرحلة وentry point والـ include directories والـ defines.
- يتلقى target environment وSPIR-V version من ملف القفل.
- يكتب إلى ملف مؤقت داخل مجلد المخرجات المقصود، لا إلى الملف النهائي مباشرة.
- لا يعد نجاح العملية كافياً إذا لم ينتج ملفاً صالحاً.
- يجب التقاط فشل الأداة ورسائل stdout/stderr والمهلة.

### 8.2 spirv-val

قبل اعتبار الملف صالحاً يجب التحقق من الحد الأدنى لطول SPIR-V، والمحاذاة إلى 4 بايت، وMagic Number الصحيح، ثم تنفيذ validator مع target environment المقفول.

يجب أن يغطي الاختبار:
- ملفاً صالحاً.
- ملفاً فارغاً أو مبتوراً.
- Magic Number خاطئاً.
- طولاً غير صالح.
- validator يعيد exit code غير صفري.
- validator غير موجود أو غير قابل للتشغيل.
- timeout أو تعذر إنشاء العملية.

لا يجوز نشر Artifact نهائي إذا فشل التحقق.

### 8.3 spirv-opt عند تفعيل Optimization

يجب أن تغطي المصفوفة مسار `--optimize` بصورة مستقلة:
- رفض غياب optimizer عند طلب التحسين.
- فشل optimizer أو timeout.
- إنشاء ملف محسّن منفصل.
- إعادة التحقق من SPIR-V بعد التحسين.
- نشر الملف المحسّن فقط بعد اجتياز validator.
- حذف ملفات optimizer المؤقتة عند النجاح والفشل.
- تسجيل هوية optimizer وإصداره وبصمته وزمنه عند استخدامه.
- اختلاف build key بين وضع التحسين وعدم التحسين.

يجب ألا يوحي تقرير البناء بأن التحسين حدث عندما لم يُطلب أو لم ينجح.

## 9. Cache والحتمية وقابلية إعادة الإنتاج

يجب أن يكون Cache content-addressed ومربوطاً بكل مدخل يؤثر في الناتج. ويجب أن تتأكد الاختبارات من تضمين العناصر المؤثرة، ومنها:

- بصمة المصدر والاعتماديات المستخدمة.
- هوية glslc وvalidator وreflector.
- target environment وSPIR-V version.
- stage وentry point وdefines وinclude search configuration.
- ملف interface contract وبصمته.
- Engine Shader ABI version وexpected interface hash.
- optimizer وهويته عند تفعيل التحسين.

مصفوفة القبول:

| السيناريو | النتيجة المطلوبة |
|---|---|
| أول بناء دون cache | `cacheHit=false` |
| إعادة البناء بنفس المدخلات | `cacheHit=true` بعد التحقق من سلامة العنصر |
| تغيير المصدر | build key جديد |
| تغيير include مستخدم | build key جديد |
| تغيير define أو stage أو target | build key جديد |
| تغيير أداة أو بصمتها | build key جديد |
| تغيير عقد Level 5 أو ABI | build key جديد |
| ملف cache مفقود | إعادة بناء |
| metadata تالفة أو JSON غير صالح | تجاهل cache وإعادة بناء |
| buildKey غير مطابق | عدم إعادة الاستخدام |
| SHA-256 للملف المخزن غير مطابق | رفض وإعادة بناء |
| ملف SPIR-V مخزن لا يجتاز validator | حذف العنصر التالف وإعادة بناء |

يجب ألا تعتبر metadata وحدها دليلاً على سلامة cache. يجب فحص الملف نفسه والتحقق منه. ويجب أن تكون الكتابة إلى cache وmetadata ذرية، مع منع ترك ملف جزئي عند الفشل.

## 10. النشر الذري وسلامة المخرجات

يجب أن تحمي الاختبارات عدم ظهور مخرج جزئي أو غير متحقق:

- الترجمة إلى ملف مؤقت فريد في مجلد الوجهة.
- validator ثم optimizer الاختياري ثم validator بعد التحسين.
- reflector والتحقق من العقد قبل اعتماد النتيجة النهائية.
- نشر الملف النهائي باستبدال ذري بعد اكتمال جميع المراحل المطلوبة.
- عدم الكتابة فوق ملف Variant آخر بسبب ID متكرر.
- تنظيف ملفات `.tmp` وملفات optimizer عند جميع مسارات الفشل.
- عدم تعديل manifest أو shader source أو include أو interface contract.
- عدم الكتابة خارج مجلدات output/cache المخصصة.
- عدم ترك تقرير ناجح إذا فشل أي Variant مطلوب في manifest.

ينبغي اختبار فشل الكتابة، وفشل rename/replace متى أمكن محاكاته، وفشل القراءة، وفشل إنشاء مجلدات الوجهة، والتأكد من أن حالة الملفات بعد الفشل متسقة ولا تقدم artifact غير موثوق على أنه صالح.

## 11. تقرير المخرجات وعقد Artifact

يجب أن يكون التقرير مطابقاً لـ `gplatform.android-shader-artifacts.v1` وأن يطابق ما هو موجود فعلياً على القرص.

على مستوى التقرير العام، يجب التحقق من:
- `schema` الصحيح.
- `buildManifest` و`toolchainLock` و`artifactRoot`.
- NDK revision وtarget environment وSPIR-V version.
- هويات الأدوات وإصداراتها وSHA-256.
- `status=validated` فقط بعد اكتمال جميع عمليات التحقق.
- `totalDurationMs` غير سالب.
- `sourceRevision` عند وجوده، وغيابه عند عدم توفيره.

على مستوى كل Artifact:
- الهوية والـ backend والهدف والمرحلة وentry point.
- source hash وdependency hashes.
- compiler/validator/reflector identities.
- required capabilities وdefines.
- Reflection وinterface hash.
- interface contract schema وEngine Shader ABI version وcontract hash.
- المسار النهائي وSHA-256 والحجم الفعلي.
- build key وcacheHit.
- أزمنة compile وvalidation وreflection وoptimization والمدة الكلية.
- بيانات optimizer عند تفعيله فقط.

يجب مقارنة الحجم والبصمة المحسوبين من الملف النهائي مع التقرير. يجب أن يطابق عدد عناصر التقرير عدد Variants الناجحة، وأن ترتبط كل نتيجة بالـ Variant الصحيح. لا تقبل قيماً شكلية أو ثابتة لا تعكس القياس أو الأداة المستخدمة.

## 12. معالجة الأخطاء والرسائل

يجب أن تتحول حالات الفشل المتوقعة إلى `ShaderPipelineError` أو استثناء مجال موثق ومقصود، وأن تنتهي واجهة CLI برمز فشل مناسب، لا traceback غير معالج أو تقرير نجاح ناقص.

تشمل حالات الفشل الواجب تغطيتها:
- manifest أو lock مفقود أو JSON غير صالح.
- schema mismatch أو additional properties غير مسموحة.
- projectRoot أو source أو include أو contract غير آمن.
- NDK revision mismatch.
- أداة خارجية مفقودة أو فشل version probe.
- timeout أو exit code غير صفري.
- include مفقود أو دائري أو غير قابل للقراءة.
- Variant ID مكرر أو غير صالح.
- backend أو stage أو defines أو capabilities غير صالحة.
- interface contract mismatch.
- SPIR-V غير صالح أو validator failure.
- reflection غير صالح JSON أو لا يطابق العقد.
- cache corruption.
- optimizer failure.
- output/cache I/O failure.

ينبغي أن تتضمن الرسالة سياقاً عملياً مثل اسم الأداة أو Variant أو الملف أو سبب الرفض. لا تجعل الاختبارات نص الرسالة الحرفي عقداً هشاً إلا إذا كان النص نفسه جزءاً معلناً من API.

## 13. تصميم Fixtures وبدائل الأدوات

يجب أن تكون الاختبارات معزولة عن بيئة المطور. ويستحسن أن توفر helpers واضحة لإنشاء:

- مشروع Shader مؤقت.
- مصدر GLSL صغير لكل مرحلة مستخدمة.
- ملفات include متداخلة.
- manifest صالح وقابل للتعديل لكل حالة.
- interface contract صحيح مع Reflection متوقعة وhash محسوب بطريقة canonical.
- NDK fixture يحوي `source.properties` وأدوات اختبار.
- glslc وspirv-val وspirv-cross وspirv-opt وهمية، لكل منها سلوك نجاح وفشل قابل للضبط.
- مجلد output وcache مستقلين لكل اختبار.

يجب ألا تكتفي الأدوات الوهمية بإرجاع exit code صفر. يجب أن تنتج أو تتحقق من الملفات والمخرجات المتوقعة، وأن تتيح سيناريوهات فساد أو رفض أو timeout. كما يجب اختبار أن argv والـ environment والـ timeout المرسلة إليها صحيحة.

يجب استخدام `TemporaryDirectory` والتنظيف المضمون في `tearDown` أو آلية مكافئة، مع عدم الاعتماد على ملفات حقيقية في شجرة المستودع أو حالة Cache مشتركة بين الاختبارات.

## 14. استقلال الاختبارات وقابلية التشغيل

الاختبارات الافتراضية يجب أن تكون:
- قابلة للتكرار وبلا شبكة.
- لا تحتاج إلى Android SDK أو Gradle أو JDK أو Emulator أو GPU.
- لا تعتمد على متغيرات بيئة شخصية غير مصرح بها.
- لا تكتب خارج مجلد الاختبار المؤقت.
- لا تعتمد على ترتيب تنفيذ الاختبارات.
- لا تشارك ملفات output/cache قابلة للتعديل.
- قابلة للتشغيل على أنظمة التشغيل المدعومة مع مراعاة فروق executable وWindows paths.
- واضحة في assertions وتفشل عند انحراف السلوك الحقيقي.

يجب أن يظل اختبار pipeline منفصلاً عن اختبار Android runtime أو اختبار C++/Level 5. نجاح الاختبار هنا لا يثبت تشغيل SPIR-V على جهاز.

## 15. مصفوفة التغطية المقترحة

| المجال | الحد الأدنى لحالات الاختبار |
|---|---|
| Manifest | صحيح، JSON تالف، schema مجهول، حقول إضافية، حقول ناقصة، أنواع خاطئة |
| Variants | عنصر واحد، عدة عناصر، فارغ، ID غير صالح، ID مكرر case-insensitive |
| NDK | الإصدار المقفول، إصدار خاطئ، source.properties مفقود أو غير قابل للقراءة |
| Tools | أداة موجودة، مفقودة، غير تنفيذية، version probe فاشل، timeout |
| Include | مباشر، متداخل، مفقود، دورة، traversal، ملف غير صالح |
| Interface | عقد صحيح، مفقود، JSON تالف، schema خاطئ، ABI مختلف، stage/entry/capabilities mismatch |
| Compilation | نجاح، compiler failure، no output، output corrupt، timeout |
| SPIR-V validation | magic صحيح، truncated، alignment خاطئ، validator rejection |
| Reflection | مطابق، JSON تالف، كائن غير متوقع، interface mismatch، hash mismatch |
| Cache | miss، hit، source invalidation، include invalidation، tool invalidation، contract invalidation، corruption |
| Optimization | دون تحسين، مع تحسين، optimizer مفقود، optimizer failure، optimized output invalid |
| Publication | نجاح ذري، فشل كتابة، cleanup، عدم نشر artifact عند فشل مرحلة |
| Report | schema صحيح، hashes مطابقة، عدد artifacts مطابق، sourceRevision صحيح، timings غير سالبة |
| Isolation | لا شبكة، لا SDK/GPU، لا تعديل مصادر، لا ملفات متبقية |

هذه المصفوفة معيار اكتمال للتغطية؛ ولا تعني أن كل حالة منفذة أو مجتازة ما لم يوجد اختبار صريح ودليل تشغيل لها.

## 16. حدود الإثبات والفصل عن الاختبارات الأخرى

| طبقة الإثبات | ما تثبته هذه المجموعة عند نجاحها | ما لا تثبته |
|---|---|---|
| Manifest/Schema | صحة عقد الإدخال | صحة shader دلالياً على كل Driver |
| Toolchain orchestration | اختيار الأدوات والوسائط والمهل وفق العقد | توفر نفس الأدوات على جهاز مستخدم نهائي |
| glslc fixture | تكامل pipeline مع عقد CLI المحاكى | صحة compiler الحقيقي ما لم يُشغّل فعلياً |
| SPIR-V validation fixture | التعامل الصحيح مع validator وملفات الاختبار | توافق كل GPU أو Driver |
| Reflection contract | مقارنة Reflection بعقد Level 5 | صحة ربط pipeline على GPU |
| Cache | صحة سياسة المفاتيح وإعادة الاستخدام ضمن الحالات المختبرة | عدم وجود كل أنواع التصادم أو السباقات دون اختبارات إضافية |
| Android runtime | لا تثبته هذه الوحدة | تحميل Vulkan module وإنشاء pipeline والرسم |
| GLES pipeline | لا تختبره هذه الوحدة | تجهيز GLSL ES لمسار OpenGL ES |

يجب الحفاظ على الفصل عن `test_android_gles_shader_pipeline.py`: ذلك الاختبار يحمي مسار OpenGL ES source preparation، بينما هذا الملف يحمي مسار Vulkan compilation والتحقق من SPIR-V وReflection. لا يجوز توحيد المسارين في اختبار واحد بطريقة تخفي اختلاف العقود أو تسمح بتمرير Backend خاطئ.

كما يجب ربط نتائج Level 5 ShaderPipeline وAndroid runtime في تقارير التكامل المناسبة، دون الادعاء بأن اختبارات Level 2 تحل محل اختبارات تلك الطبقات.

## 17. أوامر التشغيل

من جذر المستودع:

```bash
python -m unittest Levels.Level_2_Project_Asset_Content_Management.AssetCooking.Platforms.Android.Tests.test_android_shader_pipeline -v
```

أو عبر discovery لمجموعة Android Level 2:

```bash
python -m unittest discover -s Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Tests -p "test_*.py" -v
```

يجب تنفيذ الأمر في بيئة Python التي تحتوي اعتماديات التحقق من المخططات التي يستخدمها Android Exporter. لا ينبغي أن يؤدي تشغيل هذا الاختبار وحده إلى تشغيل Gradle أو Android instrumentation أو GitHub Actions.

## 18. Definition of Done

يكون الاختبار بالمستوى الهندسي المطلوب عندما تتحقق جميع الشروط التالية:

1. يغطي manifest وlock وartifact schemas وعقد Level 5 بصرامة.
2. يغطي جميع حدود الثقة للمسارات والملفات والاعتماديات وملفات JSON.
3. يثبت اختيار NDK والأدوات وهوياتها وفق lock دون تجاوز السياسة.
4. يثبت سلامة argv وtimeouts وعدم استخدام shell.
5. يغطي compilation وSPIR-V validation وReflection والتحقق من interface hash.
6. يغطي optimization الاختياري وإعادة validation بعد التحسين.
7. يثبت أن كل مدخل مؤثر ينعكس في source hash/build key.
8. يغطي cache hit/miss/corruption/invalidation دون قبول بيانات غير موثوقة.
9. يمنع نشر artifact قبل اجتياز جميع بوابات التحقق.
10. يثبت atomic publication والتنظيف وعدم تعديل المصادر وعدم تسرب الكتابة خارج المجلدات المحددة.
11. يتحقق من التقرير بمخططه وبمقارنة حقوله مع الملفات الفعلية.
12. يغطي النجاح والفشل وtimeouts وأخطاء I/O وعمليات الأدوات.
13. يبقى مستقلاً عن الشبكة وSDK وGradle وGPU في مسار الوحدة.
14. يوضح بصرامة أن النجاح لا يعني اختباراً على جهاز Android ولا إثباتاً لنتيجة الرسم.
15. يتكامل مع عقود Level 5 دون إعادة تعريفها أو تخفيفها.
16. تكون كل نتيجة PASS مبنية على تنفيذ فعلي موثق، وتبقى الحالات غير المنفذة معلّمة بوضوح.

**المبدأ الحاكم:** لا يكفي أن ينتج pipeline ملفاً بامتداد `.spv`. يجب أن يكون الملف ناتجاً عن toolchain محدد الهوية، مبنياً من مدخلات موثقة، متحققاً منه بنيوياً وبأداة SPIR-V، متوافقاً مع عقد واجهة Level 5، قابلاً لإعادة الإنتاج، منشوراً بأمان، ومصحوباً بتقرير صادق. وظيفة هذا الاختبار أن يجعل هذه الضمانات قابلة للفحص الآلي وألا يسمح بتحويل فشل جزئي إلى نجاح ظاهري.
