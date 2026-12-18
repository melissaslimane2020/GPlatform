# تكامل Android Gradle Plugin (AGP) في GPlatform

## 1. القرار التنفيذي الحالي

AGP هو نموذج بناء Android داخل Gradle، وليس محرك اللعبة ولا أداة طبخ الأصول. يملك Level 2 إنشاء مشروع التطبيق المولد، وحوكمة الإصدارات، والتحقق من الأدوات، وتشغيل Gradle Wrapper، وجمع المخرجات والتقارير. تظل ملكية Runtime وRenderer وAudio وAssetCooking في مستوياتها.

خط الأساس المقفل بتاريخ 2026-12-18:

| المكوّن | القيمة |
|---|---:|
| Android Gradle Plugin | 9.4.0 |
| Gradle Wrapper | 9.6.0 |
| Gradle JDK | 17 |
| compileSdk / targetSdk / minSdk | 36 / 36 / 29 |
| SDK Build Tools | 36.0.0 |
| NDK | 28.2.13676358 |
| CMake | 3.31.6 |
| GameActivity | androidx.games:games-activity:4.4.2 |

المصدر الوحيد لهذه القيم هو `Exporter/toolchain/android-toolchain.lock.json`. لا تُحدّث AGP أو Gradle أو JDK أو SDK أو NDK أو CMake كلّاً على حدة.

### لماذا لا نعتمد AGP 9.6.0 الآن؟

AGP 9.4.0 يتطلب Gradle 9.6.0 وBuild Tools 36.0.0 وJDK 17. هذه هي المجموعة الموجودة في القفل، كما أن AGP 9.4 يقع ضمن توافق Android Studio المقفل. أما AGP 9.6.0 فيتطلب Gradle 9.9.3 وBuild Tools 37.0.0، كما يغيّر سلوك الاعتماد الافتراضي على Kotlin Gradle Plugin. لذلك فإن تغيير AGP وحده إلى 9.6.0 سيخلق مجموعة غير متوافقة مع Wrapper وBuild Tools ونطاق Android Studio الحالي. لا تتم الترقية إلا كتغيير Toolchain متناسق بعد مراجعة التوافق والاختبارات.

المراجع الرسمية:
- https://developer.android.com/build/releases/agp-9-4-0-release-notes
- https://developer.android.com/build/releases/agp-9-6-0-release-notes
- https://developer.android.com/build/releases/about-agp

## 2. بنية المشروع المولد

يولّد Level 2 مشروع Android application مستقلاً يحتوي على:

- `settings.gradle.kts`: plugin/dependency repositories وحدود المشروع.
- `build.gradle.kts`: النسخة المركزية الوحيدة لـ `com.android.application`.
- `app/build.gradle.kts`: تطبيق الإضافة وإعداد Android DSL وCMake وGameActivity وbuild types.
- `gradlew` و`gradlew.bat` و`gradle/wrapper/*`: Gradle Wrapper الرسمي المثبت بالنسخة والـ SHA-256.
- `app/src/main/AndroidManifest.xml`: Manifest مولد من Export Manifest.
- `app/src/main/cpp/CMakeLists.txt`: CMake الخاص بمكتبة GameActivity host.
- `app/src/main/jniLibs/<abi>/`: مكتبات Level 5/6/7 المصرح بها في manifest.

الـ application module هو مخرج اللعبة النهائي، ولذلك يستخدم `com.android.application` وليس `com.android.library`.

## 3. Plugin resolution وسلسلة الثقة

قفل Level 2 الآن allowlist صريحاً للمستودعات:

| نطاق الحل | المستودعات المسموحة بالترتيب |
|---|---|
| Gradle pluginManagement | Google Maven |
| dependencyResolutionManagement | Google Maven ثم Maven Central |

يمنع القفل إضافة Gradle Plugin Portal أو Maven Local أو مستودعات HTTP غير موثوقة. ويستخدم `RepositoriesMode.FAIL_ON_PROJECT_REPOS` لمنع الوحدات من إضافة مستودعات dependencies مستقلة.

توجد نسخة AGP مرة واحدة في root `build.gradle.kts`:

```kotlin
plugins {
    id("com.android.application") version "9.4.0" apply false
}
```

وتطبق وحدة التطبيق الإضافة دون إعادة تعريف النسخة:

```kotlin
plugins {
    id("com.android.application")
}
```

لا تستخدم dynamic versions أو SNAPSHOT. لا تعتبر وجود declaration دليلاً على تنزيل plugin بنجاح؛ Gradle Wrapper configuration/build هو الذي يثبت حل artifact فعلياً.

## 4. مسؤوليات Android DSL والـ Variants

يولد Level 2 إعدادات الهوية والمنصة من Android Export Manifest وToolchain Lock. يجب الحفاظ على الفصل بين:

- `namespace`: نطاق موارد/كود Android المولد.
- `applicationId`: هوية التطبيق المثبتة.
- `compileSdk`: واجهات Android المتاحة أثناء البناء.
- `minSdk`: الحد الأدنى للتثبيت.
- `targetSdk`: مستوى السلوك المستهدف.

الـ build types المدعومة في المسار الحالي هي `debug` و`profile` و`release`. لا تتحول ABI أو Renderer إلى product flavors تلقائياً. تأتي ABI من Export Profile نفسه وتستخدمها إعدادات Gradle وCMake ومرحلة التحقق دون مصادر حقيقة متنافسة.

سياسة التوقيع:
- Debug يستخدم debug signing للتطوير فقط.
- Release يتطلب external signing، وsourceRevision مثبتاً، وبصمة شهادة SHA-256 متوقعة.
- مفاتيح التوقيع وكلمات المرور تبقى في بيئة البناء المحمية ولا تدخل Git أو export manifest أو logs.

## 5. Native build وAGP packaging

توجد مرحلتان native واضحتان، ويجب عدم الخلط بينهما:

1. يبني Level 2 عبر `gplatform_android_native_build.py` مكتبات Level 5 renderer وLevel 7 audio باستخدام NDK الرسمي وCMake، في build directory منفصل لكل ABI.
2. يتحقق Level 2 من manifest الناتج، revision، ABI، variant، minSdk، NDK/CMake، مسارات الملفات، hashes والأحجام، ثم يمررها إلى Android Exporter.
3. مشروع التطبيق المولد يستخدم AGP ExternalNativeBuild لتجميع GameActivity host وAndroid Asset Provider. CMake الخاص بالتطبيق يستورد مكتبات Level 5/7 المجهزة كـ prebuilt native artifacts ويربطها بالـ host.
4. يتولى AGP packaging وفق ABI filters وإعدادات JNI packaging. ثم يفحص Level 2 APK/AAB والـ manifest والـ ABI والمكتبات والتوقيع وELF PT_LOAD alignment.

هذا التصميم يجعل إنتاج مكتبات Levels خارج Gradle مرحلة صريحة يملكها Level 2، بينما يظل AGP مسؤولاً عن نموذج تطبيق Android وبناء host وتجميع الحزمة. لا يعني ذلك أن AGP أعاد بناء renderer/audio من مصادرهما داخل app module.

## 6. التحقق والتشخيص

يقوم `gplatform_android_toolchain.py` بفحص:

- Gradle Wrapper launchers وJAR الرسمي وSHA-256 وdistribution checksum.
- نسخة AGP المركزية ونسخة Gradle وJDK.
- إعدادات plugin/dependency repositories مقابل allowlist المقفل.
- تطبيق app module لـ `com.android.application` دون نسخة محلية ثانية.
- SDK Platform وBuild Tools وNDK/CMake وGameActivity declarations.

يضيف تقرير Toolchain مكونات منفصلة لسياسة المستودعات وربط application plugin. حالات `compatible` و`missing` و`incompatible` تخص الفحوص المحلية والتصريحات فقط. لا يثبت ذلك توفر artifact على الشبكة أو نجاح Gradle configuration.

يستخدم `gplatform_android_build.py` Gradle Wrapper فقط، ثم يفحص APK/AAB، Android Manifest، ABI payloads، native library inventory، التوقيع، 16 KiB alignment وsymbols. ويظل deviceRuntimeTested=false حتى تنفذ اختبارات جهاز فعلية.

## 7. الاختبارات

الاختبارات المضيفة في مجلد `Tests` تتحقق من:

- سلامة Toolchain Lock وتوافق AGP/Gradle/JDK.
- رفض plugin repository غير مصرح به.
- رفض إعادة تعريف نسخة AGP في app module.
- تطابق ملفات settings/root/app في المشروع المولد.
- سلامة Gradle Wrapper والـ checksums.
- عقود manifest وABI وnative artifacts.

هذه اختبارات contract وليست Gradle Sync أو assemble. القبول الكامل يتطلب تنفيذ:

```sh
python -m unittest discover -s Tests -p "test_android_*.py" -v
```

ثم على بيئة Android مجهزة بالقيم المقفلة:

```sh
./gradlew --version
./gradlew :app:tasks
./gradlew :app:assembleDebug
./gradlew :app:assembleProfile
./gradlew :app:assembleRelease
```

وتستخدم أداة Level 2 `gplatform_android_build.py` للتحقق من artifact بدلاً من اعتبار assemble وحده دليلاً كافياً.

## 8. ما لم يثبت بعد

لا تعلن هذه المرحلة Production Ready لمجرد أن مشروع Gradle يولد أو أن AGP version مقفلة. ما زالت الأدلة التالية مطلوبة من بيئة Android حقيقية:

- Gradle dependency/plugin resolution وSync فعليان.
- configure/build لكل variant وABI مطلوب.
- APK/AAB ناتج فعلياً ومفحوص.
- تثبيت وتشغيل على أجهزة ARM64 فعلية.
- GameActivity lifecycle/input، وLevel 6 runtime session composition.
- مشهد 3D فعلي بدلاً من clear/present smoke renderer.
- audio asset playback، وتحميل المشاهد والأصول.
- اختبارات 16 KiB page-size على جهاز مناسب.

الحالة الصحيحة حتى ظهور هذه الأدلة هي: **AGP project integration implemented; Android Gradle build and device runtime validation pending**.
