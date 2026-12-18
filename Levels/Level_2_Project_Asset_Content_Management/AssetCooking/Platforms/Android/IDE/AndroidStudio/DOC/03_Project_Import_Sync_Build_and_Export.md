# فتح مشروع Android ومزامنة Gradle والبناء والتصدير

## 1. دورة التصدير

1. يختار المطور مشروع اللعبة وAndroid export profile من GPlatform.
2. يتحقق Level 2 من project snapshot والأصول والاعتماديات.
3. يختار ABI وrenderer/runtime capability profile.
4. يتحقق Toolchain Resolver من SDK/NDK/JDK/CMake.
5. يولد Exporter مشروعاً في مجلد إخراج منفصل.
6. يكتب manifest ونسخ الأدوات والـ hashes.
7. يفتح المطور المشروع في Android Studio أو يبنيه مباشرة عبر Wrapper.
8. يجمع Package Builder النتائج ويفحص APK/AAB.
9. يعرض Level 10 تقريراً واضحاً وروابط artifacts.

## 2. هيكل المشروع المولد

الهيكل المتوقع:

```text
ExportedGame/
├── settings.gradle.kts
├── build.gradle.kts
├── gradle.properties
├── gradlew
├── gradlew.bat
├── gradle/wrapper/
├── app/
│   ├── build.gradle.kts
│   └── src/main/
│       ├── AndroidManifest.xml
│       ├── java/ or kotlin/
│       ├── cpp/
│       │   └── CMakeLists.txt
│       ├── jniLibs/<abi>/
│       ├── assets/GameData/
│       └── res/
├── export-manifest.json
└── build-report/
```

وجود هذا الهيكل وحده لا يثبت أن اللعبة قابلة للتشغيل. يجب أن تتطابق أسماء المكتبات مع Manifest وSystem.loadLibrary وCMake targets.

## 3. فتح المشروع

- استخدم Open في Android Studio واختر مجلد المشروع الذي يحتوي `settings.gradle(.kts)`.
- انتظر Gradle Sync.
- إذا طلب IDE تحديث AGP أو Gradle، لا توافق عشوائياً؛ تحقق من compatibility set للقالب.
- لا تحفظ local SDK paths أو ملفات أسرار في commits.
- إذا فشل Sync، احتفظ برسالة الخطأ كاملة مع Gradle version وJDK المستخدم.

## 4. البناء من Android Studio

استخدم Build Variants لاختيار debug/release والـ ABI عند دعم ذلك. يجب أن تكون variants محددة في القالب. لا تجعل IDE يغير إعدادات ABI أو signing دون انعكاسها في export manifest.

## 5. البناء من سطر الأوامر

من جذر المشروع المولد:

```bash
./gradlew :app:assembleDebug
./gradlew :app:assembleRelease
./gradlew :app:bundleRelease
```

في Windows استخدم `gradlew.bat`.

هذه أوامر مرجعية؛ قد تختلف task names بحسب قوالب المشروع والـ flavors. استخدم Wrapper فقط. يجب أن يعمل المسار من Terminal خارج Android Studio لإثبات reproducibility.

## 6. CMake وNDK

Gradle يستدعي externalNativeBuild وفق إعدادات app module. يجب أن:
- يمرر NDK toolchain الصحيح.
- يبني ABI المطلوب.
- يربط runtime libraries المصدرة من Level 5/6/7.
- يبقي host asset tools خارج Android cross-compilation.
- يفشل بوضوح إذا غابت مكتبة أو ABI مطلوبة.

## 7. تشغيل التطبيق

من Android Studio اختر Emulator أو جهازاً موصولاً مع تفعيل Developer options وUSB debugging. نفذ Run ثم تحقق من:
- تثبيت التطبيق.
- بدء Activity.
- تحميل native library.
- ظهور runtime initialization status.
- وصول assets.
- إنشاء سطح العرض.
- ظهور frame فعلي من اللعبة، لا مجرد شاشة سوداء أو log نجاح.

## 8. فحص الحزمة

بعد البناء افحص:
- applicationId/version.
- Manifest merged permissions/features.
- ABIs وملفات .so.
- assets/shaders.
- native library dependencies.
- ELF alignment ومتطلبات page size.
- التوقيع وحالة release signing.
- حجم الحزمة ومحتوياتها.

لا تعلن نجاح التصدير بناءً على exit code فقط؛ يجب وجود artifact متوقع واجتيازه للفحوص.

## 9. مصادر

- Gradle build system: https://developer.android.com/build
- NDK CMake: https://developer.android.com/ndk/guides/cmake
- Emulator: https://developer.android.com/studio/run/emulator
