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
- Gradle 9.6.0 في Gradle Wrapper.
- JDK 17 كخط أساس موثق.
- NDK 28.2.13676358.
- CMake 3.31.6.
- compileSdk/targetSdk 36.
- minSdk 29.
- arm64-v8a وx86_64.

هذه مجموعة القفل الحالية. نطاق Android Studio الذي راجعه القفل هو 2026.1.4 إلى 2026.2.3، والإصدار الموصى به هو 2026.2.3. تقاطع نطاقات AGP الرسمية عبر إصدارات IDE هذه هو AGP 7.1 إلى 9.4.x، ولذلك يظل AGP 9.4.0 المقفول مدعوماً عبر النطاق كله. أي إصدار IDE خارج هذا النطاق يتطلب مراجعة توافق وتحديث القفل قبل اعتماده. يذكر جدول Android الرسمي أن Quail 4 يدعم AGP 9.4، وأن AGP 9.4 يتطلب Gradle 9.6.0 وJDK 17 وBuild-Tools 36.0.0. هذا يثبت توافق الإصدارات المعلن، ولا يغني عن بناء المشروع واختباره على الأجهزة. لا تغير إصدار AGP وحده: الإصدارات الحديثة قد تتطلب إصدار Gradle مختلفاً. لا تنسخ هذه القيم إلى مشاريع أخرى دون مراجعة متطلبات النشر والتوافق.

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


## 8. التنفيذ البرمجي في Level 2

مصدر الحقيقة لإصدارات Android هو:

\`Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/toolchain/android-toolchain.lock.json\`

ويحكمه المخطط \`schema/gplatform-android-toolchain-lock.v1.schema.json\`. يمنع مولد Android قبول Manifest/Profile يحمل JDK أو Gradle أو AGP أو NDK أو CMake أو SDK policy مختلفة عن القفل. يجب تحديث القفل ومخططاته واختباراته كحزمة واحدة.

تم تنفيذ Resolver للقراءة فقط في:

\`Exporter/python/gplatform_android_toolchain.py\`

تشغيله:

\`\`\`sh
python gplatform_android_toolchain.py --project-dir <generated-project> --output <generated-project>/gplatform-toolchain-report.json --strict
\`\`\`

ينتج JSON وفق \`gplatform.android-toolchain-report.v1\`، وعقده محفوظ في \`Exporter/schema/gplatform-android-toolchain-report.v1.schema.json\`. لكل مكوّن يسجل الاسم، الإصدار المطلوب والمكتشف، المسار، مصدر الاكتشاف، نظام التشغيل والمعمارية، الحالة \`compatible\` أو \`missing\` أو \`incompatible\`، وتعليمات الإصلاح. الرمز \`--strict\` يعيد exit code 2 إذا كان أحد المكونات المطلوبة مفقوداً أو غير متوافق.

### ترتيب اكتشاف المسارات

- SDK: \`local.properties:sdk.dir\` أولاً، ثم \`ANDROID_SDK_ROOT\`، ثم \`ANDROID_HOME\`، ثم إعداد SDK المحفوظ في Android Studio، ثم المسار الافتراضي للنظام.
- NDK: \`ANDROID_NDK_HOME\` أو \`ANDROID_NDK_ROOT\` إن كان المسار صالحاً، وإلا NDK side-by-side المحدد داخل SDK. تتم قراءة \`source.properties\` ومقارنة \`Pkg.Revision\` بالإصدار المقفول.
- Java الخاصة ببناء CLI: \`org.gradle.java.home\`، ثم \`JAVA_HOME\`، ثم Java الموجودة في PATH.
- Gradle JDK الخاص بـ Android Studio: إعداد المشروع في \`.idea/gradle.xml\` و\`.gradle/config.properties\`، وعند غياب override للمشروع يكون JBR المرفق مع IDE هو fallback. يسجل التقرير CLI JDK وIDE Gradle JDK وIDE JBR كعناصر منفصلة، ولا يفترض تطابقها.
- Android Studio: \`ANDROID_STUDIO\`، ثم PATH، ثم مواقع التثبيت المعروفة. يقرأ Resolver بيانات \`product-info.json\` أو build metadata عند توفرها.
- CMake وSDK Platform وBuild-Tools وPlatform-Tools وCommand-line Tools: تفحص في مواقع SDK المعتمدة وبحسب سياسة القفل.

يسجل التقرير JBR الخاص بالـ IDE منفصلاً عن Gradle JDK. لا يفترض أن اختيار أحدهما يضبط الآخر. Android Studio وEmulator اختياريان لبناء CLI؛ غياب IDE لا يمنع البناء باستخدام Gradle Wrapper. Emulator اختياري أيضاً عند استخدام هاتف فعلي.

### سياسة عدم التغيير الصامت

Resolver لا يثبت حزم SDK، ولا ينزل Gradle أو NDK، ولا يعدل PATH أو متغيرات البيئة، ولا يكتب local.properties، ولا يغير إعدادات Android Studio، ولا يقرأ أسرار التوقيع. إنه يفحص ويصدر تقريراً فقط.

توليد المشروع ينشئ Gradle Wrapper كاملاً دون استدعاء Gradle عالمي أو الحاجة إلى تثبيته. يتضمن المشروع المولّد gradlew وgradlew.bat وgradle/wrapper/gradle-wrapper.properties وملف Wrapper JAR الرسمي للإصدار المقفول.

يحتوي القفل على عنوان تنزيل Wrapper JAR الرسمي المثبت على الإصدار، وSHA-256 الرسمي لملف Wrapper JAR، وSHA-256 الرسمي لتوزيعة Gradle binary ZIP، إضافة إلى الإصدار ونوع التوزيعة.

يأخذ المولّد JAR من ذاكرة تخزين محلية بعد إعادة التحقق من بصمته، أو ينزله من services.gradle.org عند غياب نسخة صالحة. لا يقبل عنواناً خارج نقطة Gradle الرسمية المقفولة، ويتحقق من SHA-256 ومن بنية ZIP ووجود GradleWrapperMain.class قبل نسخه إلى المشروع. يتم إنشاء الملف المؤقت ثم نقله ذرياً إلى cache، ويُرفض الملف التالف أو غير المطابق. لا تُكتب بيانات اعتماد أو مسارات شخصية في المشروع.

ملف gradle-wrapper.properties يثبت عنوان التوزيعة الدقيقة ويحدد distributionSha256Sum الرسمي. عند أول تشغيل لـ gradlew أو gradlew.bat يقوم Gradle Wrapper نفسه بتنزيل التوزيعة والتحقق من بصمتها قبل فكها وتشغيلها. لذلك لا يحتاج المطور إلى تثبيت Gradle عالمياً، لكنه يحتاج اتصالاً بالشبكة في أول إنشاء للمشروع إذا لم توجد نسخة JAR موثوقة في cache، واتصالاً في أول تشغيل للـ Wrapper إذا لم تكن التوزيعة مخزنة محلياً. بعد التخزين المؤقت يمكن إعادة البناء دون إعادة تنزيل المكونات.

أوامر البناء:
```sh
./gradlew --version
./gradlew :app:assembleDebug
./gradlew :app:assembleRelease
```

على Windows استخدم gradlew.bat بدلاً من ./gradlew. يتطلب تشغيل Wrapper وجود JDK 17 متوافق، كما يتطلب بناء Android وجود SDK/NDK/CMake وAGP dependencies. Android Studio يستخدم ملفات Wrapper نفسها عند استيراد المشروع. لا يعتبر وجود Wrapper دليلاً على نجاح Gradle Sync أو بناء APK/AAB؛ يجب تشغيل الأوامر والتحقق من مخرجاتها.

مصادر التحقق المستقلة:
- Gradle release checksums: https://gradle.org/release-checksums/
- Gradle Wrapper security: https://docs.gradle.org/current/userguide/securing_build_tool.html
- Gradle Wrapper reference: https://docs.gradle.org/current/userguide/gradle_wrapper.html

### حدود تقرير الجاهزية

حالة AGP المتوافقة تعني أن تصريح الإصدار في ملف Gradle المولد يطابق القفل ومتطلبات Gradle. لا تعني أن AGP نُزّل أو أن Gradle Sync أو APK/AAB build نجح. لا تعتبر Toolchain جاهزة إلا بعد نجاح Resolver، ثم البناء الفعلي لكل ABI، ثم اختبار Emulator أو جهاز حقيقي. Android Studio ليس شرطاً لبناء CLI، لكنه يجب أن يطابق الحد الأدنى المسجل عند استخدامه كـ IDE.

