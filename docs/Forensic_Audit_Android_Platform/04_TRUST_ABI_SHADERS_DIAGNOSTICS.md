# 04 — سلسلة الثقة وABI والشيدرز والتشخيص والاختبارات

## 4.1 سلسلة الثقة بين التصدير والتشغيل

توجد آليات تحقق قوية نسبياً على مستوى الملفات:
- manifest schemas تحدد شكل البيانات.
- Native build يفحص ELF class وmachine type للـ ABI.
- build template يطابق ملفات jniLibs مع manifest ويفحص SHA-256.
- APA provider يربط build/export/source revision والـ artifact hash والـ deployment session.
- runtime shader manifest يرفض المسارات غير الآمنة والتكرار وعدم تطابق backend/hash/byte count/target.

لكن هذه السلسلة تثبت سلامة الهوية والملفات أكثر مما تثبت سلامة السلوك. الثغرة المركزية هي أن manifest يمكن أن يكون متسقاً بينما لا توجد مكتبة Runtime حقيقية أو أن المكتبة ليست Runtime لعبة متكاملة. كذلك يمكن أن يثبت APK وجود renderer/audio دون وجود runtime. الـ workflow نفسه يمنع device smoke عند غياب `libgplatform_runtime.so`، ما يكشف أن هذه المكتبة شرط غير محقق ضمن مصدر المشروع.

## 4.2 ABI متعددة

الـ native build يدعم صراحة:
- `arm64-v8a` (ELF machine 183)
- `x86_64` (ELF machine 62)

ويبني ABI واحدة في كل عملية CMake ثم ينسخ النتائج إلى مجلد ABI الخاص بها وينشئ native library manifest. قالب Gradle يحدد ABI filters لهاتين القيمتين، ويقارن قائمة ABI مع مفاتيح المكتبات في manifest ويتحقق من hashes والملفات.

لكن هذا ليس دعم ABI شاملاً:
- لا يوجد دعم معلن/متحقق لـ `armeabi-v7a` أو `x86`.
- لا يوجد `libgplatform_runtime.so` لأي ABI.
- لا توجد مصفوفة إثبات على جهاز ARM64 فعلي ومحاكي x86_64 تثبت renderer + runtime + audio معاً.
- نجاح build renderer/audio لواحدة أو اثنتين من ABI لا يثبت تكامل APK متعدد ABI.
- لا توجد أدلة على تحميل جميع المكتبات بالترتيب الصحيح أو توافق C ABI بين كل مكونات الحزمة على الأجهزة المستهدفة.

### حالة المكتبات الأصلية

| المكتبة | arm64-v8a | x86_64 | التفسير |
|---|---|---|---|
| `libgplatform_renderer.so` | هدف بناء موجود | هدف بناء موجود | لا توجد نتيجة بناء/اختبار جهاز مثبتة هنا |
| `libgplatform_audio.so` | هدف بناء موجود | هدف بناء موجود | لا توجد نتيجة تشغيل صوت مثبتة هنا |
| `libgplatform_runtime.so` | غير موجود في native build | غير موجود في native build | العائق الحاسم؛ لا يمكن اعتبار أي ABI مكتملة |
| GameActivity/host glue | يأتي من AndroidX GameActivity/Prefab | يأتي من AndroidX GameActivity/Prefab | ليس بديلاً عن runtime اللعبة |

مصدر الجدول: `Exporter/python/gplatform_android_native_build.py`، `AndroidGameRuntime/CMakeLists.txt`، `AndroidGameRuntime/README.md`، و`AndroidApplicationTemplate/app/build.gradle.kts`.

## 4.3 الشيدرز وتوافق Vulkan/GLES

يوجد pipeline فعلي منفصل لكل من Vulkan وGLES، مع schemas وlock files وmanifest loader. لكن هناك تباين مقصود بين الصيغ:
- Vulkan artifacts تتطلب SPIR-V وtarget/environment/interface metadata.
- GLES يصرح بعقد source-only في runtime manifest.
- Level 6 loader يتحقق من توافق backend والـ hash والـ ABI/target قبل تحميل shader.

المشكلة ليست غياب كل أدوات shader؛ المشكلة أن هذه الأدوات لا تكتمل إلى pipeline رسم. إنشاء shader module أو compile/link لبرنامج GLES لا ينشئ render pipeline متكامل ولا يربطه بالمواد والـ meshes والـ textures والـ scene. لا يوجد دليل على اختبار بصري لمشهد فعلي على GPU حقيقي لكل backend.

## 4.4 الأجهزة غير المتصلة أو غير المصرح بها أو ذات API منخفض

توجد فحوص ADB لحالة الجهاز، serial، authorization، API level، package installation وdevice mismatch. APA preflight يرفض جهازاً غير متصل/غير مصرح به، ويتطلب API 31+ لمسار APA. هذا سلوك رفض تشغيلي، وليس توافقاً مع الأجهزة ذات API المنخفض.

النتيجة العملية:
- جهاز offline: لا يمكن نشره/قياسه حتى يعود الاتصال.
- unauthorized: لا يمكن التثبيت حتى يتم التفويض.
- API أقل من minSdk أو أقل من حد أداة APA: يتم رفض المسار المناسب.
- GPU/driver لا يدعم Vulkan المطلوب: يوجد GLES fallback، لكن لا يوجد ضمان مشهد GLES كامل لأن مسار GLES نفسه clear/present فقط.
- أجهزة ذات قيود ذاكرة أو GPU مختلف: لا توجد مصفوفة أداء حقيقية شاملة في أدلة المستودع.

## 4.5 التشخيص والسجلات

توجد سجلات مفصلة في أدوات Python، وتقارير JSON، وLogcat markers، وshader diagnostics، وVulkan validation messages، وsymbols tooling، وAPA/Perfetto session artifacts. هذه بنية تشخيصية فعلية.

لكن جودة التشخيص لا تعني أن كل الأعطال قابلة للتشخيص end-to-end:
- Runtime اللعبة الغائب لا ينتج تقارير بدء/تحميل مشهد حقيقية.
- workflow يراقب tag محدداً في Logcat، ولا يجمع بالضرورة trace كامل لسلوك اللعبة أو أخطاء المحتوى.
- لا توجد أدلة على crash symbolication على مجموعة أجهزة فعلية.
- لا توجد سجلات مثبتة من جلسة لعبة مكتملة؛ تقارير الأدوات والعقود ليست نتائج تشغيل.

## 4.6 اختبارات آلية ومحاكيات وأجهزة حقيقية

توجد اختبارات Python كثيرة في `Exporter/Tests/`، واختبارات C++ لعقود Level 6، واختبار Vulkan validation، واختبار bridge في Level 10. تغطي هذه الاختبارات parsing، manifest، toolchain، ADB contract، shader validation، APA session validation، وبعض lifecycle/host contracts.

لكن:
- اختبارات Python لا تعادل اختبار native runtime على GPU.
- اختبارات C++ للعقود لا تثبت تحميل لعبة وتقديم مشهد.
- مجلدات `AndroidGameRuntime/Tests/DeviceTests` و`RuntimeTests` موثقة فقط بملفات README.
- workflow ينشئ محاكي x86_64 واحداً فقط، ولا يغطي أجهزة فعلية أو مصفوفة GPU/driver.
- device smoke مشروط بتمرير مشروع Gradle صريح، ويتطلب runtime library قبل أن يبدأ.
- لا توجد نتيجة مثبتة في هذا التدقيق لنجاح build/launch/runtime على جهاز حقيقي.

## 4.7 APA وPerfetto: حدود الإثبات

APA preflight يشترط جهازاً متصلاً ومصرحاً وAndroid 12/API 31+ وتطبيقاً مثبتاً وProfile APK verified. جلسة القياس ترتبط بالـ build والـ device وGPU/driver وscenario وgraphics API والدقة. عند الإكمال، يشترط trace Perfetto وmetrics normalized مطابقة، مع 30 عينة/إطار على الأقل.

هذا يرفع موثوقية مقارنة البيانات المستوردة، لكنه لا يضمن أن APA capture نفسه مؤتمت بالكامل؛ تشغيل أداة APA موصوف بأنه GUI-driven، والـ trace والـ metrics يدخلان لاحقاً. لا توجد نتائج أداء معيارية منشورة داخل المستودع تثبت استقرار FPS أو frame pacing أو استهلاك الذاكرة على أجهزة متعددة.

## 4.8 النتيجة

توجد سلسلة تحقق للهوية والملفات والأدوات، لكنها لا تصل إلى إثبات لعبة قابلة للعب. الفجوة ليست مجرد توقيع أو ABI إضافية؛ هي غياب المكتبة التي تمثل runtime اللعبة وغياب مسار رسم المشهد المتكامل، ما يجعل الثقة النهائية في المنتج غير مكتملة.
