# تثبيت Android Studio والأدوات وإدارة توافق الإصدارات

## 1. مكونات محطة التطوير

1. Android Studio: ثبت الإصدار المستقر المناسب لنظام التشغيل من الموقع الرسمي.
2. SDK: من SDK Manager ثبت Android SDK Platform للإصدار الذي يستهدفه المشروع، Platform Tools، Build Tools، وأدوات command-line المطلوبة.
3. Emulator: ثبت Android Emulator وصورة نظام مناسبة للـ ABI المطلوب، أو استخدم هاتفاً فعلياً.
4. NDK: ثبت النسخة المحددة في Gradle `ndkVersion` من SDK Manager.
5. CMake: ثبت النسخة المحددة في `externalNativeBuild.cmake.version` أو المعتمدة في قالب المشروع.
6. JDK: استخدم JBR المرفق مع Android Studio لتشغيل IDE، واضبط Gradle JDK بما يوافق AGP وGradle. لا تفترض أن JDK الخاص بالـ IDE هو دائماً نفس Java التي يستخدمها Terminal.
7. Gradle: لا تعتمد على تثبيت عام؛ استخدم Gradle Wrapper في مشروع التصدير.
8. AGDK/GameActivity: أضف المكتبات كاعتماديات Gradle مثبتة الإصدار، لا تنسخها يدوياً إلى مجلدات عشوائية.

## 2. إعداد SDK Manager

من Android Studio افتح SDK Manager، ثم تحقق من:
- Android SDK Location.
- SDK Platforms المطلوبة.
- SDK Tools.
- Android SDK Build-Tools.
- Android SDK Platform-Tools.
- Android Emulator عند استخدام AVD.
- NDK (Side by side).
- CMake.

لا تثبت كل الإصدارات المتاحة دون حاجة. يجب أن يحدد المشروع المتطلبات الدقيقة، ويعرض Toolchain Validator ما هو مثبت وما هو مفقود.

## 3. متغيرات البيئة

قد تستخدم بيئة المطور:
- `ANDROID_HOME` لمسار SDK.
- `ANDROID_NDK_HOME` أو المسار المحدد في إعدادات المشروع لاكتشاف NDK عند الحاجة.
- `JAVA_HOME` لتشغيل Gradle من Terminal.

لا تفترض أن متغيرات البيئة موجودة أو صحيحة. استخدم مسارات SDK المكتشفة من إعدادات Android Studio أو Gradle local properties عند الإمكان، ثم تحقق من وجود الملفات وإصداراتها. لا تكتب مسارات الجهاز المطلقة إلى Git.

## 4. إدارة توافق النسخ

احتفظ بملف toolchain lock/version catalog واضح ضمن قالب المشروع، ونسق التوافق التالي كحزمة واحدة:
- Android Studio version range.
- AGP version.
- Gradle Wrapper distribution.
- JDK version.
- compileSdk/targetSdk/minSdk.
- NDK version.
- CMake version.
- Kotlin Gradle Plugin عند الحاجة.
- GameActivity/AGDK dependency versions.

أي تحديث لهذه العناصر يتطلب:
1. مراجعة مصفوفة التوافق الرسمية.
2. تحديث القالب والاختبارات.
3. بناء clean project.
4. التحقق من كل ABI.
5. تشغيل Emulator/device smoke tests.
6. تسجيل سبب التحديث ومخاطره.

صفحة توافق AGP: https://developer.android.com/build/releases/about-agp
اختيار JDK: https://developer.android.com/build/jdks

## 5. Baseline الموجود حالياً في قالب GPlatform

القالب الحالي يثبت:
- AGP 9.4.0.
- Gradle 9.6 في wrapper properties.
- JDK 17 كخط أساس موثق.
- NDK 28.2.13676358.
- CMake 3.31.6.
- compileSdk/targetSdk 36.
- minSdk 29.
- arm64-v8a وx86_64.

هذه مجموعة القالب الحالية، ويجب اختبارها مع إصدار Android Studio المختار قبل اعتمادها كسياسة دعم رسمية. لا تغير إصدار AGP وحده: الإصدارات الحديثة قد تتطلب إصدار Gradle مختلفاً. لا تنسخ هذه القيم إلى مشاريع أخرى دون مراجعة متطلبات النشر والتوافق.

## 6. تقرير Toolchain

يجب أن ينتج Resolver تقريراً منظماً يحتوي:
- tool name وversion.
- resolved path.
- source of resolution.
- host OS/architecture.
- required version/range.
- status: compatible/missing/incompatible.
- remediation instructions.

لا تنزل الأدوات أو تعدل PATH أو إعدادات النظام بصمت. لا تسجل كلمات مرور أو مفاتيح توقيع.

## 7. روابط رسمية

- Install Android Studio: https://developer.android.com/studio/install
- SDK tools update: https://developer.android.com/studio/intro/update
- JDK for builds: https://developer.android.com/build/jdks
- AGP compatibility: https://developer.android.com/build/releases/about-agp
