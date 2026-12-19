# 02 — سلسلة التصدير والبناء والنشر

## 2.1 ملخص مراحل الخط

| المرحلة | التصنيف | تقدير النضج | الدليل وحدود التنفيذ |
|---|---|---:|---|
| استخراج/تجهيز حزمة المشروع والأصول | منفذ جزئياً | 70% | `gplatform_android_exporter.py` و`AndroidAssetProvider.cpp` وmanifest schemas تنفذ تجهيزاً وفحصاً؛ لا يثبت ذلك وجود Runtime صالح لكل مشروع |
| تكوين Android Export Manifest | منفذ جزئياً | 80% | `compose_android_export_manifest.py` و`gplatform-android-export-manifest.v1.schema.json` وruntime manifest schema؛ صحة manifest لا تضمن وجود runtime executable |
| توليد مشروع Gradle | منفذ جزئياً | 75% | قالب `Templates/AndroidApplicationTemplate` ومولد Python؛ لا توجد واجهة Level 10 مكتملة ولا دليل أن كل التوليفات تنتج مشروعاً قابلاً للبناء |
| بناء APK | منفذ جزئياً | 60% | `gplatform_android_build.py` وGradle template وworkflow؛ البناء الفعلي مشروط بتقديم مشروع مولّد |
| بناء AAB | منفذ جزئياً | 35% | tooling/build variant موجود جزئياً، لكن workflow المعروض يبني `assembleDebug` فقط ولا يثبت `bundleRelease` أو تحقق نشر متجر |
| التوقيع | منفذ جزئياً | 30% | قالب Gradle يربط debug signing؛ لا يثبت إعداد release keystore محمي أو إدارة أسرار أو تحقق توقيع إنتاجي end-to-end |
| نشر ADB | منفذ جزئياً | 65% | `gplatform_android_adb.py` يتضمن فحص الجهاز والتثبيت والإطلاق والتحقق المرحلي؛ لا توجد مصادقة على أجهزة متعددة فعلية ضمن أدلة التشغيل |
| إثبات Runtime Ready | منفذ جزئياً | 25% | workflow يبحث عن marker وfirst surface frame؛ لكنه لا يثبت لعبة قابلة للعب ولا يوجد runtime library في المصدر |
| قياس الأداء APA/Perfetto | منفذ جزئياً | 60% | providers وschemas وsession validation موجودة؛ تسجيل APA الفعلي GUI/يدوي واستيراد trace/metrics يتطلب ملفات خارجية |
| المقارنة البصرية | منفذ جزئياً | 55% | `compare_android_visual_baseline.py` وschema ونافذة الأدوات موجودة؛ لا يوجد ضمان أن الصورة تمثل مشهداً لعبياً حقيقياً أو أن capture pipeline مكتمل آلياً |

لا توجد مرحلة كاملة ومتكاملة وجاهزة للإنتاج وفق الأدلة المتاحة.

## 2.2 استخراج الحزمة والأصول

توجد أداة `gplatform_android_exporter.py` كبيرة، ومزوّد أصول أصلي في:
`Exporter/native/AndroidAssetProvider.cpp` و`Exporter/native/include/GPlatform/Android/AndroidAssetProvider.h`.

توجد عقود manifest متعددة، منها:
- `schema/gplatform-android-export-manifest.v1.schema.json`
- `schema/gplatform-android-runtime-manifest.v1.schema.json`
- `schema/gplatform-android-native-symbol-manifest.v1.schema.json`

هذا يثبت وجود تنسيق وحواجز تحقق ومسار تجهيز أصول. لكنه لا يثبت أن كل مورد مستخدم في مشهد لعبة حقيقي قد طُبخ وأُدرج، أو أن runtime يستهلكه ويحوّله إلى موارد قابلة للرسم. ملف Android runtime README يصف التحقق من manifest والـ asset closure، ويؤكد أن runtime الفعلي لا يزال غير موجود.

## 2.3 تكوين Manifest وسلسلة الهوية

تقوم `compose_android_export_manifest.py` بتكوين بيانات التصدير. كما أن Gradle template يفحص:
- وجود runtime manifest.
- قائمة ABI غير فارغة وفريدة.
- تطابق مفاتيح `nativeLibraries` مع ABI المعلن.
- وجود ملفات المكتبات في المسارات المتوقعة `jniLibs/<abi>/<name>`.
- تطابق SHA-256 ومنع التكرار والملفات غير المتوقعة.

هذه فحوص جيدة لهوية الملفات وملاءمة الحزمة، لكنها لا تثبت أن المكتبة المطلوبة هي Runtime لعبة صالح. الـ manifest قد يكون سليماً بنيوياً ويشير إلى مجموعة مكتبات لا تضم `libgplatform_runtime.so` المطلوبة أو إلى Runtime غير قابل لتهيئة مشهد. فحص hash يثبت تطابق البايتات مع البيان، لا صحة السلوك.

## 2.4 توليد Gradle والبناء

القالب موجود تحت:
`Exporter/Templates/AndroidApplicationTemplate/`

ويتضمن `settings.gradle.kts` و`build.gradle.kts` و`app/build.gradle.kts` وGradle wrapper scripts وJava GameActivity. ملف `app/build.gradle.kts` يحدد ABI filters لـ `arm64-v8a` و`x86_64` ويستخدم debug signing في إعداد البناء الحالي.

الـ workflow لا يستخرج مشروعاً من اللعبة ولا ينشئ مشروعاً تلقائياً في كل تشغيل. مدخل `android_project_dir` اختياري؛ إذا لم يقدمه المالك يسجل APK build وdevice smoke كـ `NOT REQUESTED`. وإذا قُدم، يتحقق من وجود Gradle Wrapper ثم ينفذ `assembleDebug`. لذلك PASS في Python tests أو native build لا يعني أن APK تم إنتاجه.

الـ workflow المعروض لا يقدم دليلاً على AAB release أو Play signing أو ترقية versionCode أو فحص سياسات نشر المتجر. وبناء debug ليس بديلاً عن release validation.

## 2.5 التوقيع

في `app/build.gradle.kts` يوجد ربط واضح بـ `signingConfigs.getByName("debug")`. لا يكفي ذلك لإثبات مسار توقيع إنتاجي:
- لا يظهر في مسار workflow بناء release bundle.
- لا توجد أدلة على keystore إنتاجي أو حقن أسرار آمن أو فصل مفاتيح المطور عن CI.
- لا توجد نتيجة موثقة لفحص شهادة APK/AAB منشور.
- لا يوجد إثبات لتطابق التوقيع عبر تحديثات إصدار متعاقبة.

التصنيف: **منفذ جزئياً (30%)**، لا «جاهز للإنتاج».

## 2.6 ADB والتثبيت والإطلاق

`gplatform_android_adb.py` يحتوي منطقاً فعلياً للتعامل مع serial محدد، وفحص حالة الاتصال/التفويض، والتحقق من build report، والتثبيت، والإطلاق، ومراقبة process وsurface/runtime markers. توجد اختبارات في `Tests/test_android_adb.py`.

هذه طبقة tooling مفيدة، لكنها لا تعوض غياب المكتبة. كما أن فحص جهاز واحد في جلسة لا يثبت التوافق مع مصنّعين وGPU drivers وإصدارات Android مختلفة. حالات device unauthorized/offline وAPI غير المدعوم يجري رفضها/إظهارها كأخطاء، ولا يتحول ذلك إلى توافق عام.

## 2.7 APA وPerfetto

الملفات:
- `gplatform_android_apa_provider.py`
- `gplatform_android_gpu_profiling.py`
- `gplatform_android_studio_profiler.py`
- schemas الخاصة بـ APA وProfiler وGPU profile.
- `ANDROID_GPU_PROFILING.md` و`ANDROID_EMULATOR.md`.

الـ APA provider يفرض build identity وsource revision وProfile APK verified، ويتطلب deployment report يثبت مراحل مثل authorization/install/launch/process/surface/runtime marker. كما يفرض API 31 أو أعلى في preflight. لكن إطلاق APA نفسه موصوف كواجهة GUI مستقلة؛ trace وmetrics يتم استيرادهما بعد التسجيل، والـ metrics تتطلب هوية جلسة مطابقة وعدداً أدنى من العينات. إذن هذه أداة قياس مشروطة وليست benchmark آلياً متكاملاً لكل جهاز/ABI.

## 2.8 المقارنة البصرية والأداء

`compare_android_visual_baseline.py` و`gplatform-android-visual-comparison.v1.schema.json` موجودان، كما توفر نافذة Android Performance أدوات لاختيار baseline/candidate PNG ومقارنة metrics. وجود مقارنة صور لا يثبت أن المشهد الذي جرى تصويره هو لعبة تعمل فعلياً؛ يمكن أن تكون المقارنة على صورة سطح clear أو لقطة غير مرتبطة بمحتوى مشهدي.

## 2.9 حكم السلسلة

الخط يحتوي أجزاء فعلية ومترابطة جزئياً، لكن السلسلة تنقطع عند إنتاج Runtime اللعبة. وجود exporter وGradle وADB لا يجعل التصدير end-to-end. لا توجد أدلة متاحة تثبت: تصدير لعبة حقيقية → runtime library صالحة → APK/AAB إنتاجي موقع → تثبيت على أجهزة متعددة → تحميل مشهد → رسم مشهد → قياس أداء موثوق.
