# 05 — Workflow والحكم الإنتاجي ومصفوفة العوائق

## 5.1 ما الذي يغطيه android-platform-readiness.yml فعلياً؟

الملف:
`.github/workflows/android-platform-readiness.yml`

يبدأ يدوياً فقط عبر `workflow_dispatch`، ويثبت JDK 17 وPython 3.11 وAndroid SDK، ثم يثبت Android 36 وBuild Tools 36.0.0 وNDK 28.2.13676358 وCMake 3.31.6 ومحاكي API 35 x86_64.

يتضمن المراحل التالية:
1. تثبيت SDK packages.
2. تثبيت miniaudio من vcpkg baseline والتحقق من header.
3. تشغيل Android toolchain resolver.
4. تشغيل Python contract tests عبر unittest discover.
5. تشغيل native NDK build اختيارياً وفق `run_native_build` وعلى ABI يختارها المستخدم.
6. بناء APK حقيقي فقط إذا تم تمرير `android_project_dir`؛ وإلا يسجل `NOT REQUESTED`.
7. تثبيت APK وإطلاقه على emulator x86_64 فقط إذا نجح البناء.
8. يشترط وجود `lib/x86_64/libgplatform_runtime.so` داخل APK قبل device smoke.
9. يراقب Logcat للعلامتين `GPLATFORM_ANDROID_RUNTIME_READY` و`GPLATFORM_ANDROID_SURFACE_FRAME_PRESENTED`.
10. يجمع تقرير readiness.

## 5.2 ما الذي لا يغطيه الـ workflow؟

- لا يولّد لعبة أو مشروع Android export من مشروع GPlatform تلقائياً.
- لا يثبت أن كل مراحل التصدير متصلة end-to-end.
- لا يبني AAB release ولا يثبت توقيع release أو Play readiness.
- لا يختبر arm64 على جهاز فعلي؛ مسار device smoke المعروض محاكي x86_64.
- لا يغطي مصفوفة Android API أو OEM/GPU drivers.
- لا يثبت تحميل entry scene أو gameplay loop أو input-to-gameplay أو audio playback.
- لا يختبر مشهداً ثلاثي الأبعاد؛ marker السطح يمكن أن ينتج عن clear/present.
- لا يثبت استعادة كاملة بعد device loss أو تدوير الجهاز أو process death.
- لا يشغّل قياس APA/Perfetto تلقائياً ضمن هذا workflow؛ هذه أدوات منفصلة وتتطلب جلسة وأصول قياس.
- لا يحول نجاح contract tests إلى إثبات runtime.

## 5.3 قابلية الوثوق في playableRuntimeReady

يحتوي `android_platform_readiness.py` على تشخيص صريح بأن CMake الحالي يعرّف `GPlatformAndroidHostCoordinator INTERFACE` ولا يعلن `libgplatform_runtime.so`. كما يبحث عن رموز رسم Vulkan 3D محددة ويصنف غيابها BLOCKED.

أما workflow فيشترط وجود runtime .so داخل APK قبل المحاكي، ثم يبحث عن marker runtime-ready وsurface frame. هذه آلية gate مفيدة، لكنها ليست برهاناً مستقلاً على gameplay:
- إن لم يوجد APK مدخل، يتم تجاوز الاختبار مع `NOT REQUESTED`.
- إن لم توجد المكتبة، يتم حظر smoke.
- وجود marker وحده لا يثبت أن محتوى المشهد والموارد والإدخال جاهزة.
- أول surface frame قد يكون clear فقط، لأن Level 5 C ABI يعرض present-clear.
- لا توجد runtime concrete في المستودع تضمن أن `is_ready` يعني اكتمال إعداد لعبة فعلية.

لذلك لا يصح استخدام اسم `playableRuntimeReady` أو marker مماثل كادعاء جاهزية إنتاجية دون مصدر readiness مرتبط بمشهد ولعبة حقيقيين.

## 5.4 مصفوفة المرحلة النهائية

| المجال | التصنيف | العائق الفعلي |
|---|---|---|
| Exporter Python | منفذ جزئياً (70%) | أدوات قوية، لكن لا يثبت تشغيل لعبة كاملة |
| Export manifest | منفذ جزئياً (80%) | صحة البيان لا تضمن وجود Runtime قابل للتشغيل |
| Gradle project generation | منفذ جزئياً (75%) | قالب/مولد موجودان؛ UI الاستوديو المقابل غير منفذ |
| APK debug build | منفذ جزئياً (60%) | مشروط بمشروع مولد يمرره المشغل |
| AAB/release | منفذ جزئياً (35%) | لا يوجد workflow release end-to-end مثبت |
| Production signing | منفذ جزئياً (30%) | الظاهر debug signing، لا سلسلة release موثقة ومثبتة |
| ADB deployment | منفذ جزئياً (65%) | أدوات فعلية؛ لا دليل أجهزة متعددة حقيقية |
| Android runtime | موجود كأساس فقط (عقود/host) | لا يوجد `libgplatform_runtime.so` |
| Vulkan surface backend | منفذ جزئياً (45%) | surface/swapchain/clear/present/shader module، لا scene draw |
| OpenGLES مستقل | موثق فقط بدون تنفيذ حقيقي | مجلد OpenGLESBackend README فقط |
| GLES fallback | منفذ جزئياً (40%) | EGL + clear/present + shader compile/link |
| Shader toolchain | منفذ جزئياً (65%) | build/validation/loader موجود؛ لا graphics pipeline/scene submission |
| Android audio | منفذ جزئياً (45%) | C API وهدف library؛ لا ربط لعبة/اختبار جهاز |
| AndroidGameExportUI | موثق فقط بدون تنفيذ حقيقي | README فقط داخل المجلد |
| Lifecycle contracts | منفذ جزئياً (55%) | coordinator/state/tests؛ لا إثبات جهاز شامل |
| APA/Perfetto | منفذ جزئياً (60%) | session validation وأدوات؛ capture GUI/يدوي |
| Visual comparison | منفذ جزئياً (55%) | مقارنة صور/metrics؛ لا إثبات مشهد حقيقي |
| Device tests | موثق فقط بدون تنفيذ حقيقي في DeviceTests | مجلد README؛ لا suite جهاز متكاملة |
| Physical device acceptance | غير موجود أصلاً كدليل متتبع | لا تقارير تشغيل أجهزة حقيقية |
| Production readiness certification | غير موجود أصلاً | لا سلسلة release + runtime + device matrix مثبتة |

## 5.5 سيناريوهات فشل واقعية

1. **تصدير مشروع دون Runtime library:** manifest/Gradle قد يرفضان المكتبة أو يفشل تحميل التطبيق عند الإطلاق؛ الـ workflow يحظر smoke إذا لم يجد `libgplatform_runtime.so`.
2. **توفير renderer/audio فقط:** يمكن وجود native libraries دون game session runtime؛ هذا لا ينتج لعبة.
3. **الاعتماد على clear frame:** يظهر سطح بلون ثابت ويُفسر خطأً على أنه رسم لعبة؛ لا mesh ولا material ولا scene submission.
4. **جهاز Vulkan غير متوافق:** قد ينتقل backend إلى GLES fallback، لكن GLES الحالي لا يرسم مشهداً متكاملاً.
5. **تغير surface أو فقد GPU device:** تتطلب الحالة إعادة إنشاء swapchain/context والموارد؛ لا يوجد إثبات دورة تعافٍ كاملة.
6. **جهاز غير مصرح أو offline:** يفشل ADB install/deploy؛ هذه حالات مرفوضة وليست معالجة تلقائية.
7. **جهاز API منخفض:** قد لا يفي minSdk أو متطلبات أدوات APA (API 31+)، فيتعذر البناء/النشر/القياس وفق المسار.
8. **ABI غير مدعومة:** لا توجد مكتبات 32-bit معلنة أو مبنية ضمن القائمة الحالية؛ التطبيق لا يعمل على جهاز يتطلب ABI غير مدعوم.
9. **اختلاف GPU/driver:** قد تفشل تهيئة Vulkan أو shader target validation؛ لا توجد مصفوفة أجهزة فعلية تثبت fallback أو rendering correctness.
10. **Release signing:** وجود debug signing لا يثبت إمكانية إنتاج تحديث Play موثوق بمفتاح إصدار صحيح.
11. **Profiler session بلا artifact صالح:** APA يتطلب build/deployment identity وtrace/metrics متطابقة؛ جلسة ناقصة لا تنتج قياساً موثوقاً.
12. **الخلط بين نجاح الاختبارات والجاهزية:** نجاح Python tests أو NDK renderer build لا يثبت APK قابل للعب.

## 5.6 الحد الأدنى الذي يفصل المنصة المكتملة عن الوضع الحالي

هذه شروط تقييم، وليست خطة إصلاح:
- وجود Runtime Android حقيقي مبني ومربوط بـ GameActivity ويصدر readiness بعد تحميل entry scene ومواردها.
- وجود مكتبة runtime متطابقة ومتحقق منها لكل ABI مدعومة.
- مسار رسم مشهد حقيقي عبر Vulkan و/أو GLES، يشمل pipelines والموارد والمواد والـ meshes وdraw submission، لا clear/present فقط.
- إثبات أن input وlifecycle والصوت والتخزين متصلة بالجلسة الفعلية.
- نجاح APK وAAB release مع توقيع إنتاجي قابل للتحقق وسلامة manifest/hash.
- نجاح تثبيت وتشغيل وتحميل مشهد على محاكي وعلى أجهزة فعلية متعددة بواجهات GPU مختلفة وإصدارات API ضمن النطاق المعلن.
- إثبات التعافي من pause/resume وsurface recreation وorientation وdevice loss وprocess restart.
- تقارير Logcat/crash/symbolication وAPA/Perfetto قابلة لإعادة الإنتاج ومربوطة بهوية build والجهاز.
- اختبارات آلية على ABI والأجهزة المستهدفة مع أدلة نتائج محفوظة، لا مجرد ملفات اختبار.

## 5.7 الحكم النهائي

**الحالة الحالية: غير جاهزة للإنتاج.**

يمكن وصف المستودع بأنه يملك Android export/tooling foundation متقدماً نسبياً، وrenderer surface backend جزئياً، وGameActivity host contracts واختبارات وحدات. لا يمكن وصفه بأنه يملك منصة Android مكتملة لتصدير لعبة حقيقية وتشغيلها بشكل موثوق.

السبب الجذري الذي يمنع هذا الادعاء هو غياب Runtime اللعبة التنفيذي `libgplatform_runtime.so` وغياب مسار رسم مشهد 3D متكامل. بقية النقائص — release signing، تعدد ABI الفعلي، الاختبارات الجهازية، التعافي، القياس — تضاعف المخاطر، لكنها ليست بديلاً عن هذين العائقين الأساسيين.
