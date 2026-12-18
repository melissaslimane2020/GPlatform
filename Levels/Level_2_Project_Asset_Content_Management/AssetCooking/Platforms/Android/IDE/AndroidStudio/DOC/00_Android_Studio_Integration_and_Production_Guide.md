# الدليل الرئيسي: إضافة Android Studio إلى GPlatform وجعله بيئة إنتاج احترافية

## 1. الهدف الحقيقي

المطلوب ليس إضافة مجلد باسم Android Studio أو نسخ ملفات البرنامج إلى المستودع. المطلوب إنشاء تكامل رسمي يجعل Android Studio بيئة التطوير والتشخيص والبناء التي يستطيع مطورو GPlatform استخدامها لإنتاج نسخة Android أصلية من لعبة ثلاثية الأبعاد أنشئت داخل GPlatform.

مسار المنتج النهائي:

1. ينشئ المطور لعبة ومشهداً وموارد داخل GPlatform.
2. يجهز Level 2 نسخة أصول مناسبة لهدف Android ويحل الاعتماديات.
3. يختار Level 10 إعدادات التصدير ويطلب إنشاء مشروع Android.
4. ينشئ Android Exporter مشروع Gradle مستقلاً وقابلاً للفتح في Android Studio.
5. يربط المشروع مكتبات GPlatform Runtime وRenderer وAudio الخاصة بـ Android.
6. يبني Gradle/AGP تطبيق APK أو AAB، مع NDK/CMake لبناء مكتبات C/C++ عند الحاجة.
7. يفتح المطور المشروع في Android Studio لتفحصه وتصحيحه وتنميطه واختباره على Emulator أو جهاز حقيقي.
8. يعود تقرير البناء والاختبار إلى GPlatform، ولا تعتبر عملية التصدير ناجحة إلا بعد التحقق من الحزمة الناتجة.

Android Studio لا يحول ملفات اللعبة أو المشاهد تلقائياً إلى لعبة. التحويل مسؤولية Asset Exporter وRuntime وRenderer وPackage Builder. دور Android Studio هو بيئة التطوير والتحقق والتشخيص والبناء.

## 2. الموضع الرسمي في المستودع

الموضع المعتمد:

`Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/IDE/AndroidStudio/`

والوثائق في المجلد الحالي `DOC/`.

هذا الموضع مناسب لأن Android Studio يخدم مشروع Android الذي ينشئه Level 2 Exporter. لا تضع ملفات Android Studio التنفيذية أو SDK/NDK داخله. كما لا تنقل Android Runtime أو Vulkan إلى هذا المجلد؛ فلكل منها مستوى مالك مستقل.

## 3. ما الذي يجب تثبيته خارج المستودع؟

على محطة المطور تثبت الأدوات الرسمية التالية:

- Android Studio: IDE، محرر Gradle، debugger، profiler، APK Analyzer، Device Manager.
- Android SDK: منصات Android وPlatform Tools وBuild Tools وأدوات المحاكي.
- Android NDK: مترجم وأدوات بناء المكتبات native حسب ABI.
- CMake: إعداد وبناء targets native من C/C++.
- JDK/JBR: بيئة تشغيل Android Studio وGradle وفق مصفوفة التوافق.
- Gradle Wrapper: النسخة المثبتة داخل المشروع، وهي المرجع عند البناء.
- Android Emulator أو أجهزة Android فعلية.
- AGDK/Jetpack GameActivity ومكتبات Android game عند اعتمادها في التطبيق.

لا تضع نسخاً من هذه البرامج أو SDK platforms أو system images أو NDK داخل Git. استخدم SDK Manager وNDK side-by-side installation، وخزن مسارات الجهاز في إعدادات محلية غير متعقبة.

## 4. توزيع المسؤوليات داخل GPlatform

- Level 2 AssetCooking: يملك Android Exporter، تحضير الأصول، توليد مشروع Gradle، التحقق من SDK/NDK، التغليف والتقارير.
- Level 5 Rendering: يملك Vulkan وOpenGL ES وEGL وGPU resources وAndroid shader variants.
- Level 6 Runtime: يملك GameActivity integration، دورة حياة التطبيق، الإدخال، السطح، host وتشغيل جلسة اللعبة.
- Level 7 Audio: يملك Android audio device backend وربطه بمحرك الصوت الموجود.
- Level 10 Studio: يملك واجهة إعداد التصدير وعرض حالة الأدوات وسجل البناء وفتح المشروع في IDE.
- Android Studio: يستهلك المشروع المولد ويقدم أدوات التطوير والتصحيح والتنميط. لا يمتلك منطق أي مستوى سابق.

يجب أن يكون الربط عبر public contracts وversioned export manifest، لا عبر اعتماد Level 2 على تفاصيل داخلية لـ Level 5 أو 6 أو 7 أو 10.

## 5. التكامل الإنتاجي المطلوب

### 5.1 مشروع Android مولد ومستقل

يجب أن ينتج Exporter مشروعاً قياسياً قابلاً للفتح مباشرة في Android Studio، مع:

- `settings.gradle.kts` وملفات Gradle ذات الإصدارات المثبتة.
- Gradle Wrapper.
- Android application module.
- AndroidManifest مولد من إعدادات اللعبة والميزات المطلوبة.
- CMake entry point لبناء native libraries.
- مصادر Kotlin/Java لطبقة التطبيق عند الحاجة.
- مكتبات native موزعة وفق ABI.
- GameActivity integration.
- ملفات shaders وassets المجهزة لكل renderer.
- export manifest وbuild report.
- إعدادات تشغيل وتصحيح موثقة.

يجب أن يكون المشروع المولد مستقلاً عن مسارات جهاز المطور وعن checkout المحرر، عدا اعتماديات runtime المعلنة والمضمنة أو المحلولة بطريقة قابلة لإعادة الإنتاج.

### 5.2 Gradle هو واجهة البناء المعتمدة

Android Studio يستدعي Gradle. يجب أن تكون أوامر البناء نفسها قابلة للتنفيذ من سطر الأوامر باستخدام Wrapper، حتى يمكن تكرارها في أجهزة المطورين أو أنظمة البناء دون الاعتماد على GUI.

لا تستخدم تثبيت Gradle عالمي كبديل عن Wrapper. لا تترك إصدارات AGP أو Gradle أو Kotlin أو NDK عائمة أو تعتمد على `latest`.

### 5.3 NDK وCMake

- ابنِ كل ABI عبر Android NDK toolchain.
- لا تمرر Windows libraries مثل Win32 أو Direct3D أو Media Foundation إلى Android targets.
- افصل host tools التي تعمل على جهاز التطوير عن target libraries التي تعمل على الهاتف.
- اربط CMake targets بعقود Level 5 وLevel 6 وLevel 7 المنشورة.
- افحص المكتبات الخارجية وELF alignment ومتطلبات 16 KB pages.
- لا تعتبر وجود ملف `.so` دليلاً على أنه صالح لكل ABI.

### 5.4 Android Studio كمحطة تطوير

يجب أن يستطيع المطور من Android Studio:

- فتح مشروع Android المولد دون إعادة إنشاء يدوية.
- مزامنة Gradle ومعرفة سبب فشل المزامنة.
- بناء Debug وRelease variants.
- اختيار ABI وdevice target.
- تشغيل اللعبة على Emulator أو جهاز حقيقي.
- إرفاق native debugger بمكتبات C/C++.
- فحص logcat وcrash traces.
- فحص APK/AAB ومحتوياته.
- تحليل CPU وMemory وGPU/Frame performance بالأدوات المدعومة.
- فتح مجلد المشروع أو ملفه من واجهة GPlatform.
- إعادة نتائج البناء والتشخيص إلى سجل التصدير.

لا تجعل فتح Android Studio شرطاً لعملية build؛ يجب أن ينجح مسار CLI المستقل أيضاً.

## 6. تصحيح مهم في القالب الحالي

القالب الأولي الموجود في:

`Templates/AndroidApplicationTemplate/`

يستخدم حالياً Android `NativeActivity` مع `android_native_app_glue` كنقطة إثبات أولية. هذا ليس الاختيار المستهدف للإنتاج الجديد.

توصي وثائق Android للألعاب الجديدة التي تستخدم C/C++ باستخدام `GameActivity`، وهي Jetpack library توفر تكاملاً مع دورة حياة التطبيق والإدخال والنصوص وSurfaceView. لذلك يجب أن تتضمن مرحلة الإنتاج استبدال NativeActivity prototype بواجهة GameActivity، وإضافة AAR/Prefab إلى Gradle/CMake، والتحقق من تحميل المكتبة الأصلية واسمها في Manifest. لا تدّعِ أن القالب الحالي أصبح GameActivity قبل تنفيذ ذلك واختباره.

مرجع رسمي: https://developer.android.com/games/agdk/game-activity/get-started

## 7. التفاعل مع بقية أجزاء منصة Android

### Toolchain
Android Studio وSDK Manager يساعدان المطور على تثبيت الحزم. Toolchain Resolver في Level 2 يتحقق من المسارات والإصدارات، ويصدر تقريراً موحداً. لا يغير إعدادات الجهاز بصمت.

### BuildSystem
Android Studio يقرأ Gradle project. Gradle يطبق AGP. AGP يستدعي CMake/NDK للـ native targets ويجمع Manifest وassets وlibraries. Package Builder يتحقق من الناتج بعد البناء.

### Runtime
المشروع يحتوي على Android application shell الذي يستضيف GameActivity ويربطه بـ Level 6 AndroidGameRuntime. Android Studio يوفر debugger؛ لكنه لا ينشئ game loop أو lifecycle adapter.

### Rendering
Level 5 يزود Android renderer بمكتبات Vulkan/OpenGL ES وshader artifacts. Android Studio يستطيع تشغيل التطبيق وتصحيح native code وعرض سجلات GPU حسب دعم الجهاز والأدوات. اختيار backend قرار runtime مبني على capabilities، لا على اختيار IDE.

### Exporter
Level 2 ينشئ مشروع Android. Android Studio يفتحه. نتائج Gradle/ADB/اختبارات الجهاز تعود في Build Report. يجب حفظ export manifest كي يمكن إعادة البناء بنفس المدخلات.

### Templates
القوالب يجب أن تكون versioned وقابلة للاختبار. Android Studio لا يعدل قالب المصدر تلقائياً عند فتح مشروع مولد؛ التعديلات اليدوية تخص نسخة التصدير ولا تكتب إلى المصدر إلا عبر آلية تحديث مقصودة.

### Tests
تستخدم Android Studio لتشغيل Emulator وDevice tests، لكن اختبارات العقود والبناء الأساسية يجب أن تعمل خارج IDE أيضاً. نتائج لم تُنفذ على جهاز يجب أن تسجل NOT RUN لا PASS.

## 8. إدارة الإصدارات

يجب اعتماد Compatibility Set موحد يتضمن:
- Android Studio release channel/version.
- Android Gradle Plugin.
- Gradle Wrapper.
- JDK الذي يشغل Gradle.
- compileSdk وtargetSdk وminSdk.
- NDK.
- CMake.
- Kotlin/AGP plugins عند استعمال Kotlin.
- GameActivity وAGDK libraries.
- ABIs وrenderer feature levels.

لا ترفع إصدار مكون منفرداً دون التحقق من جدول توافق AGP/Gradle/JDK/Studio. صفحة توافق AGP الرسمية تتغير مع الإصدارات: https://developer.android.com/build/releases/about-agp

القالب الحالي في المستودع مثبت على AGP 9.4.0 وGradle 9.6 وJDK 17 وNDK 28.2.13676358 وcompile/target API 36 وmin API 29. هذا baseline موجود في القالب الحالي وليس توصية دائمة أو ضماناً أنه أحدث مجموعة في يوم البناء. يجب مراجعة مصفوفة التوافق قبل الترقية.

## 9. الأمان

- لا تحفظ keystore أو passwords أو service account credentials في Git.
- لا تضف `local.properties` أو مسارات SDK المطلقة إلى commits.
- لا تطلب صلاحيات Android إلا عندما تبررها ميزة لعبة معلنة.
- افصل Debug signing عن Release signing.
- افحص الحزمة النهائية والـ manifest والـ native ABIs والاعتماديات.
- لا تنفذ أوامر shell من بيانات مشروع غير موثوقة دون argument-safe invocation والتحقق من المسارات.
- لا تسمح للقالب المولد بإدراج path traversal أو ملفات خارج مجلد التصدير.

## 10. تعريف الجاهزية الإنتاجية

لا يصبح تكامل Android Studio Production Ready إلا عند نجاح كل ما يلي:

1. Toolchain check يحدد المكونات الناقصة والمتعارضة بوضوح.
2. مشروع مولد يفتح ويزامن Gradle دون تعديل يدوي.
3. Debug build وRelease build قابلان للتكرار عبر Wrapper.
4. جميع native libraries المطلوبة موجودة لكل ABI معلن.
5. GameActivity يستقبل lifecycle/input ويربط Level 6.
6. Vulkan أو GLES يعملان على الأجهزة المستهدفة وفق capabilities.
7. الأصول والمشاهد والـ shaders الفعلية من GPlatform تصل إلى اللعبة.
8. يمكن تشغيل لعبة 3D حقيقية، لا شاشة فارغة أو عينة logging.
9. تصحيح C++ وKotlin وقراءة logs يعملان.
10. اختبارات Emulator وجهاز فعلي ناجحة.
11. فحوص الحزمة والتوقيع والـ 16 KB ELF alignment ناجحة.
12. Build Report يثبت المدخلات والأدوات والـ artifacts والاختبارات.

## 11. مراجع Android الرسمية

- Android Studio install: https://developer.android.com/studio/install
- Update IDE and SDK tools: https://developer.android.com/studio/intro/update
- Android Studio / AGP compatibility: https://developer.android.com/build/releases/about-agp
- JDK selection for Android builds: https://developer.android.com/build/jdks
- GameActivity: https://developer.android.com/games/agdk/game-activity
- AGDK: https://developer.android.com/games/agdk/get-agdk
- Android NDK CMake: https://developer.android.com/ndk/guides/cmake
- Android Emulator: https://developer.android.com/studio/run/emulator
