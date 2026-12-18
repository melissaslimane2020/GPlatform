# فتح مشروع Android ومزامنة Gradle والبناء والتصدير

## نطاق التنفيذ

هذا المسار يخص Level 2. مولّد المشروع ينشئ مشروع Gradle مستقلاً، أما وحدة البناء فتشغّل Gradle Wrapper وتتحقق من artifact فعلي. Android Studio واجهة تحرير ومزامنة وتشخيص اختيارية، وليس شرطاً للبناء ولا مصدراً لإصدارات الأدوات.

المكونات الفعلية:
- `Exporter/python/gplatform_android_exporter.py`: يتحقق من export manifest وhashes والأصول وملفات native لكل ABI، ثم يولّد مشروع Gradle.
- `Exporter/python/gplatform_android_toolchain.py`: يحل SDK/NDK/JDK/Build Tools/Wrapper ويصدر تقرير توافق دون تنزيل أدوات أو تغيير إعدادات الجهاز.
- `Exporter/python/gplatform_android_build.py`: يشغّل Wrapper حصراً، ويحفظ سجل Gradle، ويتحقق من بنية APK/AAB ومكتبات GameActivity وruntime manifest. يفحص APK signature وzip alignment وELF PT_LOAD alignment.
- `gplatform-generation-report.json`: دليل نجاح التوليد فقط، وليس دليلاً على نجاح البناء.
- `build-report/android-<variant>-<artifact>-report.json`: تقرير البناء وفحوص artifact.

## دورة التصدير المعيارية

1. يختار المطور مشروع اللعبة وAndroid export profile.
2. Level 2 يأخذ snapshot ثابتاً للمشروع ويحل dependency closure.
3. يحدد profile الـ renderer/runtime والـ ABI. يجب أن تتوفر كل مكتبات Level 5/6/7 لكل ABI معلن.
4. يتحقق Toolchain Resolver من الإصدارات المقفولة، بما فيها JDK CLI وAndroid SDK وNDK وCMake وBuild Tools وGradle Wrapper.
5. يولّد Exporter في مجلد إخراج منفصل. لا يكتب فوق مجلد غير فارغ.
6. ينقل assets وscene/project/timeline documents وshader artifacts ومكتبات native إلى المشروع المولد، مع hashes موثقة.
7. يفتح المطور مجلد المشروع في Android Studio، أو يبنيه من Terminal باستخدام Wrapper.
8. يجمع Package Builder artifact ويجري فحوص المحتوى والتوقيع والمحاذاة.
9. يعرض Level 10 تقارير التوليد والبناء منفصلة وروابط artifacts، ولا يخلط بينهما وبين اختبار تشغيل اللعبة.

## بنية المشروع المولد

```text
ExportedGame/
├── settings.gradle.kts
├── build.gradle.kts
├── gradle.properties
├── gradlew / gradlew.bat
├── gradle/wrapper/
├── app/
│   ├── build.gradle.kts
│   └── src/main/
│       ├── AndroidManifest.xml
│       ├── java/<applicationId>/
│       ├── cpp/CMakeLists.txt
│       ├── jniLibs/<abi>/*.so
│       ├── assets/gplatform/
│       └── res/
├── gplatform-export-manifest.json
├── gplatform-generation-report.json
└── build-report/
```

يجب أن تتطابق هوية المكتبة `gplatform_android_game` بين Manifest وJava `System.loadLibrary("gplatform_android_game")` وCMake target، وأن توجد مكتبات Level 5/6/7 لكل ABI. لا يعني وجود المجلدات أن runtime أو renderer متكامل.

## فتح المشروع ومزامنة Gradle

- افتح المجلد الذي يحتوي `settings.gradle.kts`، وليس مجلد `app` وحده.
- انتظر Gradle Sync حتى ينتهي، وراجع نافذة Build/Sync عند الفشل.
- لا توافق تلقائياً على AGP Upgrade Assistant أو تغيير Gradle/JDK. الإصدارات المرجعية هي القيم الموجودة في `Exporter/toolchain/android-toolchain.lock.json`.
- لا تلتزم بملف `local.properties` أو `.idea` أو `.gradle` أو keystore أو كلمات المرور. القالب يضعها ضمن ignore policy.
- عند فشل Sync احتفظ بسجل الخطأ الكامل، ونسخة Android Studio وGradle Wrapper وGradle JDK وAGP، لا برسالة مختصرة فقط.
- Gradle JDK الذي يستخدمه IDE قد يختلف عن JBR الذي يشغل Android Studio وعن JDK المستخدم في Terminal. افحصها منفصلة عبر تقرير Resolver.

## البناء من Android Studio

استخدم Build Variants لاختيار `debug` أو `profile` أو `release`. القالب يولد هذه variants صراحة. اختيار ABI يظل تابعاً للـ export manifest ولا يجوز تغييره محلياً دون إعادة تصدير manifest متسق. لا تعتبر نجاح Sync نجاح بناء.

## البناء من Terminal باستخدام Wrapper

بعد توليد المشروع، شغّل الوحدة من مسار المصدر داخل المستودع. لا تستخدم تثبيت Gradle عالمي:

```bash
python <GPlatform>/Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/python/gplatform_android_build.py --project-dir <ExportedGame> --variant debug --artifact apk
python <GPlatform>/Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/python/gplatform_android_build.py --project-dir <ExportedGame> --variant release --artifact apk
python <GPlatform>/Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/python/gplatform_android_build.py --project-dir <ExportedGame> --variant release --artifact aab
```

في Windows استخدم Python نفسه، وستختار الوحدة `gradlew.bat` تلقائياً. يمكن تحديد ABI موجود في manifest عبر `--abi arm64-v8a`. المهام الفعلية هي `:app:assembleDebug`, `:app:assembleRelease`, `:app:bundleRelease`. يتم تمرير `--no-daemon --stacktrace --console=plain` وتُحفظ مخرجات stdout/stderr كاملة في `build-report/gradle-*.log`.

تتحقق الوحدة من Resolver أولاً، وتبني بيئة العملية الفرعية باستخدام JDK وSDK المحلولين. لا تعدل PATH أو إعدادات النظام، ولا تستدعي Gradle العالمي، ولا تنزل SDK/NDK. عند فشل المهمة ترجع exit code غير صفري مع مسار السجل.

## CMake وNDK

- AGP يستدعي CMake عبر `externalNativeBuild` ويستخدم NDK toolchain.
- يمرر AGP الـ ABI المستهدف إلى CMake. لا تنشئ إعدادات متعارضة لـ ABI أو Android platform.
- يجب أن تبقى أدوات تجهيز الأصول المضيفة خارج Android cross-compilation.
- يجب أن تفشل عملية التصدير إذا كانت مكتبة native أو ABI مطلوبة مفقودة.
- يجب أن تكون سياسة libc++ موحدة عبر كل المكتبات المشتركة.
- لا تعلن ABI في manifest ما لم تكن كل التبعيات الأصلية متاحة له.

## فحوص APK/AAB

نجاح Gradle وحده غير كافٍ. بعد البناء تتحقق الوحدة من:
- وجود artifact واحد متوقع وغير فارغ في مجلد variant الصحيح، وأنه ZIP سليم.
- وجود AndroidManifest داخل الحزمة وGPlatform runtime manifest.
- وجود `libgplatform_android_game.so` وملفات native لكل ABI معلن.
- hashes وحجم artifact في التقرير.
- توقيع APK بواسطة `apksigner` ومحاذاة APK بواسطة `zipalign -P 16`.
- محاذاة ELF لكل مكتبة native مضمّنة، وفشل التحقق إذا كان أي PT_LOAD alignment أقل من 16 KiB.

يجب أن يضيف Package Builder فحوص applicationId/version وmerged manifest والـ permissions/features والاعتماديات الديناميكية وحجم كل ABI وAAB bundle validation عبر bundletool قبل اعتماد مسار النشر. فحص ELF وZIP لا يحل محل bundletool ولا اختبار Play Console.

## تشغيل فعلي على جهاز أو Emulator

هذا اختبار مستقل عن البناء:
1. شغّل Emulator أو صِل جهازاً مع USB debugging.
2. ثبّت APK المطابق للـ ABI باستخدام Android Studio أو ADB.
3. تحقق من Activity وGameActivity ونجاح تحميل المكتبات native.
4. تحقق من تحميل runtime manifest وproject documents والأصول والشيدرز.
5. تحقق من surface creation ثم renderer initialization.
6. راقب frame فعلياً من مشهد اللعبة، لا مجرد ظهور Activity أو سجل log.

تقرير البناء يصرّح دائماً أن device runtime test لم ينفذ تلقائياً. لا يعلن أن اللعبة قابلة للعب قبل إثبات ظهور frame حقيقي على جهاز/Emulator.

## التوقيع والأسرار

- Debug يستخدم debug signing ولا يصلح للنشر.
- Release الخارجي يأخذ بيانات التوقيع من متغيرات البيئة `GPLATFORM_ANDROID_KEYSTORE`, `GPLATFORM_ANDROID_KEYSTORE_PASSWORD`, `GPLATFORM_ANDROID_KEY_ALIAS`, `GPLATFORM_ANDROID_KEY_PASSWORD`.
- لا تكتب الأسرار داخل manifest أو Gradle scripts أو logs أو Git.
- لا ترفع keystore إلى المستودع.
- لا يعتبر unsigned artifact جاهزاً للنشر.

## تقارير المخرجات

- `gplatform-generation-report.json`: نجاح/فشل التوليد وحالة التكامل وtoolchain.
- `build-report/gradle-<variant>-<kind>.log`: سجل Gradle الكامل.
- `build-report/android-<variant>-<kind>-report.json`: artifact SHA-256، الحجم، ABI، نتيجة التوقيع والمحاذاة، ونسخة Resolver.
- تقارير البناء لا تعني أن التطبيق ثُبّت أو أن مشهد اللعبة عُرض.

## مصادر Android الرسمية

- [Android Gradle build system](https://developer.android.com/build)
- [Android NDK CMake](https://developer.android.com/ndk/guides/cmake)
- [Android Emulator](https://developer.android.com/studio/run/emulator)
- [APK Analyzer](https://developer.android.com/studio/debug/apk-analyzer)
- [zipalign](https://developer.android.com/tools/zipalign)
- [apksigner](https://developer.android.com/tools/apksigner)
