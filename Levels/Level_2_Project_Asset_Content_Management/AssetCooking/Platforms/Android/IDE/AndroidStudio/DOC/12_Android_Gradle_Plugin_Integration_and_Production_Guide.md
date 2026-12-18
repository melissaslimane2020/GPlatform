# Android Gradle Plugin (AGP): التكامل الإنتاجي الشامل مع GPlatform

> **العنصر:** Android Gradle Plugin (AGP)  
> **الوصف:** ربط Gradle بنموذج بناء Android الرسمي وأدواته ومخرجاته.  
> **الأهمية:** أساسي.  
> **المالك التشغيلي في GPlatform:** Level 2 Android Exporter وToolchain/Build Orchestrator.  
> **المبدأ:** Gradle ينظم دورة البناء العامة، وAGP يضيف مفاهيم Android ومهامها وواجهات التكامل الرسمية، بينما تظل مسؤولية Runtime وRenderer وAudio وAsset Cooking لدى مستوياتها المالكة.

---

## 1. لماذا نحتاج Android Gradle Plugin؟

Gradle نظام بناء عام. من دون plugin متخصص لا يعرف Gradle كيف يحول Android Manifest والموارد وJava/Kotlin وموارد Android وملفات C/C++ إلى تطبيق Android متكامل. Android Gradle Plugin (AGP) هو plugin الرسمي الذي يضيف هذا النموذج إلى Gradle.

عند تطبيق AGP على مشروع Android، فإنه يهيئ Android DSL ويعرف Android modules وbuild types وproduct flavors وvariants، ويربط مهام معالجة Manifest والموارد والترجمة وDEX والتعبئة والتوقيع، ويتيح تكامل Android SDK وBuild Tools وNDK/CMake. كما يوفر واجهات رسمية لتوسيع دورة البناء والوصول إلى variants وartifacts.

في GPlatform لا يعني إدخال AGP مجرد إضافة سطر plugin إلى build.gradle. المطلوب هو دمج نسخة AGP متوافقة ومقفلة في مشروع Android الذي يولده Level 2، بحيث ينتج مشروعاً قابلاً للمزامنة والبناء عبر Gradle Wrapper، ويعبئ Host وRuntime والمكتبات native والأصول المطبوخة، ثم ينتج APK/AAB قابلين للفحص والتثبيت.

**AGP ليس** محرك اللعبة، ولا Android SDK نفسه، ولا NDK، ولا CMake، ولا Gradle Wrapper، ولا Android Studio، ولا أداة طبخ الأصول، ولا ضماناً لعمل اللعبة على جهاز حقيقي.

## 2. حدود المسؤوليات بين منظومة البناء

| العنصر | مسؤوليته الأساسية | علاقته بـ AGP |
|---|---|---|
| Gradle | task graph، lifecycle، dependency resolution، caching، orchestration | البيئة التي يعمل داخلها AGP |
| Gradle Wrapper | تثبيت/تشغيل نسخة Gradle المحددة للمشروع | يضمن تشغيل AGP على Gradle المعتمد |
| Android Gradle Plugin | نموذج Android، DSL، variants، Android tasks، packaging | محور هذه الوثيقة |
| Android SDK | platforms وBuild Tools وplatform-tools وأدوات Android | AGP يستهلكها للتحليل والبناء والتعبئة |
| Android NDK | Clang/LLD وsysroot ومكتبات native | AGP ينسق بناء native عند إعداد CMake |
| CMake | وصف targets ومصادر C/C++ والربط | AGP يستدعيه عبر ExternalNativeBuild |
| JDK | JVM التي تشغل Gradle وAGP | يجب أن يوافق متطلبات نسخة AGP |
| Kotlin/Java plugins | ترجمة مصادر Kotlin/Java حسب إعداد المشروع | تتكامل مع Android variants عبر plugins وواجهات مدعومة |
| Android Studio | IDE وGradle Sync وdebugging/profiling | يعرض نموذج AGP ويديره، لكنه ليس شرطاً لبناء CLI |
| Level 2 | توليد مشروع Android وإدارة الأدوات وتشغيل البناء وفحص النتائج | المالك التشغيلي لتكامل AGP |
| Levels 5/6/7 | Renderer وRuntime/Host وAudio | توفر targets/contracts التي يجب أن يعبئها AGP |
| Level 10 | واجهة التصدير | تعرض الحالة والنتائج ولا تنفذ AGP بنفسها |

لا تجعل مستويات GPlatform تعتمد على تفاصيل داخلية لمهام AGP. تعتمد على DSL والـ public extension points والـ artifacts والـ task contracts الموثقة فقط.

## 3. موقع AGP في مسار Android Export

    GPlatform Project + Export Profile
                  |
                  v
    Level 2 Android Exporter
      - toolchain resolution
      - asset cooking and export manifest
      - template/project generation
      - variant and ABI policy
                  |
                  v
    Generated Android Gradle Project
      - settings.gradle(.kts)
      - root build.gradle(.kts)
      - app/build.gradle(.kts)
      - Gradle Wrapper
                  |
                  v
    Gradle Wrapper -> Gradle -> AGP
      - configure Android model
      - create variants and source sets
      - process manifest and resources
      - compile managed code
      - invoke CMake/NDK when configured
      - dex and package
      - align and sign
                  |
                  v
              APK / AAB
                  |
                  v
    Level 2 artifact validation and reports
                  |
                  v
    Install / launch / device runtime tests
                  |
                  v
    Level 6 Host + Level 5 Renderer + Level 7 Audio
                  |
                  v
          Actual GPlatform game

AGP يبني Android package من المدخلات المعلنة. لا يقوم بتصميم مشهد اللعبة ولا يطبخ ملفات المصدر ولا يقرر وحده إمكانات GPU أو صحة lifecycle.

## 4. دورة عمل Gradle وموضع AGP فيها

تمر عملية Gradle بثلاث مراحل رئيسية:

1. **Initialization:** يقرأ Gradle settings ويحدد المشاريع والوحدات ومصادر plugins.
2. **Configuration:** يقيّم build scripts، ويطبق AGP، ويقرأ Android DSL، ويحدد variants والـ tasks اللازمة.
3. **Execution:** ينفذ task graph المطلوب ويكتب outputs.

AGP يضيف Android model أثناء configuration، ويحدد مهام Android المطلوبة، ثم تنفذ هذه المهام ضمن Gradle task graph. لذلك:
- لا تضع عمليات طبخ أو نسخ ضخمة أو network calls في مرحلة configuration.
- لا تحاول قراءة ملفات لم تنتج بعد أثناء configuration.
- لا تسجل task side effects غير معلنة.
- لا تعتمد على أسماء مهام AGP الداخلية أو ترتيبها العرضي.
- اجعل كل مهمة مخصصة تصف inputs وoutputs بدقة.
- استخدم Providers وlazy configuration لتأجيل العمل.

نجاح Gradle Sync يعني أن إعداد المشروع أمكن تفسيره، ولا يعني أن كل مهام البناء نجحت. ونجاح assemble لا يعني أن التطبيق اشتغل على جهاز.

## 5. إدارة نسخ AGP والتوافق

### 5.1 AGP جزء من Toolchain Lock

يجب أن يقفل Level 2 القيم التالية كوحدة توافق واحدة:
- AGP version.
- Gradle Wrapper distribution version وSHA-256.
- JDK runtime version/vendor المعتمد.
- Android SDK Platform وBuild Tools.
- NDK وCMake عند الحاجة.
- Kotlin Gradle Plugin أو أي language plugins.
- Android Studio compatibility range إن كانت تجربة IDE مدعومة رسمياً.
- GameActivity/AAR/Prefab وأي plugin أو library مرتبطة.

لا تختَر AGP منفرداً ثم تفترض أن أي Gradle أو JDK سيعمل معه. راجع مصفوفة التوافق الرسمية لكل إصدار، ومتطلبات compileSdk/API level، وملاحظات الإصدار والتغييرات المتوقفة.

### 5.2 مرجع زمني عند كتابة الوثيقة

بحسب صفحات Android الرسمية المتاحة في 18 ديسمبر 2026:
- صفحة AGP 9.6.0 تعرض Gradle 9.9.3 وJDK 17 وSDK Build Tools 37.0.0 كمتطلبات/إعدادات الإصدار، وتعرض NDK 28.2.13676358 كإصدار افتراضي في جدول التوافق.
- صفحة توافق AGP/Android Studio تعرض توافق إصدارات Android Studio الحديثة مع نطاقات AGP، وتذكر سياسة دعم زمنية لإصدارات AGP.
- الحد الأدنى لـ compileSdk/API level قد يفرض AGP معيناً؛ يجب مراجعة الجدول عند تغيير SDK Platform.

هذه معلومات مرجعية متغيرة وليست أمراً بترقية GPlatform إلى AGP 9.6.0. لا تعتمد أي إصدار لمجرد أنه الأحدث. اعتمد النسخة التي اجتازت اختبارات مشروع GPlatform، وكل plugins وKotlin وCMake وGameActivity التابعة له.

### 5.3 عملية الترقية

1. اقرأ release notes للإصدار الحالي والهدف.
2. افحص Gradle/JDK/SDK/NDK/Kotlin compatibility.
3. افحص breaking changes وdeprecated DSL/APIs.
4. افحص تغييرات defaults وbuild features وvariant behavior.
5. حدّث Toolchain Lock والقوالب ومصفوفة التوافق في تغيير متناسق.
6. نفذ clean build وincremental build لكل variants/ABIs المعتمدة.
7. افحص APK/AAB وManifest وnative libraries وassets وsigning.
8. نفذ اختبارات جهاز فعلية قبل اعتماد Release baseline.
9. وثق rollback plan والنسخ السابقة المعروفة بالعمل.

لا تجعل Android Studio يفرض ترقية غير مراجعة على المشروع المولد.

## 6. Plugin resolution وموضع تعريف AGP

ينبغي تعريف مصدر plugins في settings.gradle.kts، وإدارة نسخة AGP مركزياً في root build script أو Version Catalog وفق سياسة المشروع.

مثال Kotlin DSL توضيحي:

    // settings.gradle.kts
    pluginManagement {
        repositories {
            google()
            mavenCentral()
            gradlePluginPortal()
        }
    }

    dependencyResolutionManagement {
        repositoriesMode.set(RepositoriesMode.FAIL_ON_PROJECT_REPOS)
        repositories {
            google()
            mavenCentral()
        }
    }

    rootProject.name = "GPlatformAndroid"
    include(":app")

ثم:

    // root build.gradle.kts
    plugins {
        id("com.android.application") version "<PINNED_AGP_VERSION>" apply false
    }

وفي الوحدة:

    // app/build.gradle.kts
    plugins {
        id("com.android.application")
    }

القيم بين الأقواس placeholders. لا تضع نسخة مختلفة في كل module. لا تستخدم dynamic plugin versions. لا تضف repositories مجهولة أو HTTP غير مشفر. افصل plugin repositories عن dependency repositories، وطبّق allowlist لمصادر التنزيل. يمكن استخدام Version Catalog أو convention plugin لتقليل التكرار، لكن يجب أن تبقى نسخة AGP واحدة قابلة للتدقيق.

## 7. اختيار نوع Android Plugin

يحدد نوع plugin نوع المخرج:

| Plugin ID | الاستخدام | مخرج نموذجي |
|---|---|---|
| com.android.application | تطبيق Android النهائي | APK/AAB |
| com.android.library | مكتبة Android قابلة للاستهلاك | AAR |
| com.android.test | اختبار Android مستقل/مخصص وفق نموذج AGP | test APK |
| com.android.dynamic-feature | ميزة ديناميكية ضمن تطبيق يدعم هذا النموذج | feature module |

GPlatform Exporter في الغالب يولد application module للعبة النهائية. لا تستخدم library plugin للمشروع النهائي إذا كان المطلوب APK/AAB قابل للتثبيت. استخدم library module فقط لمكوّن Android reusable له حدود واضحة. لا تحول كل Level إلى Gradle module.

يجب أن يتوافق اختيار plugin مع نوع المنتج والتوزيع، لا مع أسماء مجلدات المصدر.

## 8. Android DSL: إعداد هوية التطبيق والمنصة

مثال توضيحي مبسط:

    plugins {
        id("com.android.application")
    }

    android {
        namespace = "com.example.gplatform"

        compileSdk = <PINNED_COMPILE_SDK>

        defaultConfig {
            applicationId = "com.example.gplatform.game"
            minSdk = <PINNED_MIN_SDK>
            targetSdk = <PINNED_TARGET_SDK>
            versionCode = <GENERATED_VERSION_CODE>
            versionName = "<GENERATED_VERSION_NAME>"
        }
    }

هذا نموذج تعليمي وليس ملفاً جاهزاً. يجب على Level 2 توليد القيم من Export Profile وToolchain Lock.

التمييزات المهمة:
- **namespace:** نطاق أسماء موارد/كود Android المولدة للموديول.
- **applicationId:** هوية التطبيق المثبتة على الجهاز والمتاجر.
- **compileSdk:** مستوى واجهات Android المتاحة أثناء compile.
- **minSdk:** أقل API يسمح بتثبيت التطبيق.
- **targetSdk:** مستوى السلوك المستهدف الذي يخضع التطبيق لمتطلباته.
- **versionCode/versionName:** هوية إصدار التطبيق وفق سياسة المنتج.

لا تخلط namespace مع applicationId. ولا ترفع targetSdk أو minSdk تلقائياً مع كل تحديث AGP. يجب اختبار تغييرات سلوك Android ومتطلبات النشر. يجب أن تكون applicationId فريدة ومستقرة لكل لعبة/منتج، وألا تُشتق من اسم مجلد عشوائي.

## 9. Build Types وProduct Flavors وVariants

AGP ينشئ variants من تقاطع build types وproduct flavors.

- debug: تطوير وتصحيح، debug signing، رموز تشخيص، لا يستخدم للنشر.
- release: إعداد توزيع وتحسين وتوقيع إصدار.
- profile/benchmark/staging: عند وجود هدف تشغيلي واضح واختبارات مناسبة.
- flavors: قنوات/نسخ المنتج التي تختلف فعلياً في الهوية أو الميزات أو dependencies.

لا تنشئ flavors لكل ABI أو Renderer تلقائياً. اجعل سياسة ABI وRenderer في Export Profile، ومررها إلى إعداد AGP وCMake من مصدر حقيقة واحد. كل variant إضافي يوسع مصفوفة الاختبارات ووقت البناء.

| البعد | مصدر الحقيقة | المستهلك |
|---|---|---|
| build type | build profile | AGP |
| product flavor | product/export configuration | AGP |
| ABI | platform support matrix | AGP + CMake + Level 2 |
| renderer | runtime capability/profile | Level 5 + Level 2 |
| audio backend | platform capability/profile | Level 7 + Level 2 |
| content profile | AssetCooking profile | Level 2 + package validation |
| signing | secure signing profile | AGP signing configuration |

امنع وجود قيمة ABI أو renderer متعارضة في Gradle وCMake وExporter.

## 10. Source Sets وManifest وResources

AGP ينظم source sets لكل variant، ويعالج AndroidManifest وresources وassets وفق قواعد Android.

المسؤوليات:
- Level 2 يولد Manifest وresources اللازمة للـ Host واللعبة.
- Level 6 يحدد Activity/GameActivity وlifecycle/host requirements.
- Level 5 يحدد graphics requirements والـ renderer metadata.
- Level 7 يحدد audio permissions/features عند الحاجة.
- AGP يدمج Manifest ويفحص/يعالج resources وينتج الحزمة النهائية.

لا تضع permissions احتياطية واسعة. لا تكرر تعريفات Manifest متعارضة في source sets. يجب فحص merged manifest النهائي لا الاكتفاء بملف المصدر. افحص exported components وintent filters وpermissions وfeatures وconfiguration changes وorientation وnative library loading.

لا تعتبر Android assets هي نفسها cooked game assets. AssetCooking مسؤول عن تحويل أصول GPlatform، بينما AGP يعبئ الملفات المحددة ضمن Android package. يجب أن يطابق المحتوى المعبأ Export Manifest.

## 11. التكامل مع Android SDK وBuild Tools

AGP يستخدم SDK Platform وBuild Tools وAAPT2 وD8/R8 وأدوات Android الأخرى وفق إعدادات الإصدار. يجب على Level 2:
- اكتشاف SDK root من resolver موثوق أو إعداد المستخدم.
- التحقق من الحزم المطلوبة والإصدارات الدقيقة.
- التحقق من قبول التراخيص حسب سياسة التثبيت.
- عدم تضمين SDK داخل Git.
- عدم الاعتماد على local.properties بمسار مطور في artifacts.
- إظهار SDK package missing أو license error بوضوح.
- تثبيت compileSdk وBuild Tools وفق التوافق.
- الحفاظ على الفرق بين compileSdk وtargetSdk وminSdk.

لا تستخدم AGP كبديل لـ SDK Manager ولا تنزل الحزم بطريقة مخفية دون إظهار حالة Toolchain.

## 12. التكامل مع NDK وCMake

إذا احتوى التطبيق على native code، يستطيع AGP ربط ExternalNativeBuild مع CMake أو ndk-build. بالنسبة إلى GPlatform، المسار المقترح هو CMake مع NDK toolchain الرسمي.

مثال توضيحي:

    android {
        ndkVersion = "<PINNED_NDK_VERSION>"

        defaultConfig {
            externalNativeBuild {
                cmake {
                    arguments += listOf("-DGP_BUILD_ANDROID=ON")
                }
            }
        }

        externalNativeBuild {
            cmake {
                path = file("../native/CMakeLists.txt")
                version = "<PINNED_CMAKE_VERSION>"
            }
        }
    }

المسار والإصدارات placeholders. يجب أن يشير CMake path إلى CMakeLists حقيقي يحتوي targets المحرك الفعلية. لا تنشئ ملفاً وهمياً لمجرد إرضاء AGP. لا تمرر ANDROID_ABI أو ANDROID_PLATFORM أو CMAKE_TOOLCHAIN_FILE يدوياً إذا كان AGP يتولى هذه القيم. لا تكرر إعدادات NDK في أماكن متضاربة.

AGP ينظم CMake build لكل ABI/variant المطلوب، ثم يربط native outputs بعملية packaging. يجب التأكد من:
- جميع native targets المطلوبة موجودة.
- ABI filters متوافقة مع كل dependency.
- C++ runtime موحد.
- لا توجد unresolved symbols.
- المكتبات في المسار الصحيح داخل APK/AAB.
- native debug symbols محفوظة ومطابقة.
- فحص 16KB page-size requirements لكل shared library ذات صلة.
- GameActivity/Prefab integration متوافقة مع نسخة AGP وCMake/NDK.

لا تنسخ .so يدوياً إلى APK كبديل عن build integration سليم إلا إذا كانت مكتبة prebuilt موثقة وممثلة كـ input/dependency واضح.

## 13. GameActivity وLevel 6 Android Host

GameActivity dependency مستقلة وليست جزءاً من AGP أو NDK. إذا كان Level 6 يستخدمها:
1. يثبت إصدار AAR/Prefab من مصدر موثوق.
2. يحدد متطلبات AGP وGradle وminSdk وNDK.
3. يهيئ Prefab وفق تعليمات الحزمة وإصدار AGP.
4. يربط CMake targets المصدرة من dependency بالطريقة الرسمية.
5. يولد Activity/Manifest/native entry point المتوافقة.
6. يتحقق من تحميل native library.
7. يختبر lifecycle وsurface وinput وtext input على أجهزة.

لا تخلط بين نجاح dependency resolution وبين نجاح تحميل المكتبة أو عمل GameActivity. لا تجعل AGP يملك منطق Game Loop؛ هذه مسؤولية Level 6.

## 14. Variant API وواجهات AGP العامة

عند الحاجة إلى تخصيص build logic، استخدم واجهات AGP العامة الموثقة، خصوصاً Android Components/Variant API وArtifacts API. لا تعتمد على classes أو task names أو internals غير مستقرة.

المفاهيم الرئيسية:
- **finalizeDsl:** نقطة لتعديل DSL قبل إغلاقه وفق العقد الموثق.
- **beforeVariants:** تهيئة/استبعاد variants قبل إنشائها.
- **onVariants:** التعامل مع variants المنشأة وربط خصائص lazy.
- **Artifacts API:** استهلاك أو تحويل أو إنتاج artifacts عبر واجهات provider/operation الموثقة.

قواعد مهمة:
- استخدم callbacks التي توثقها نسخة AGP المعتمدة.
- لا تستخدم afterEvaluate كآلية لربط منطق Android.
- لا تبحث عن task باسم assembleFoo داخلياً ثم تضيف اعتماديات إليه.
- لا تفترض ترتيب تنفيذ tasks من أسماء أو implementation details.
- لا تمسك Variant/DSL objects وتعدلها بعد locking.
- اجعل callbacks سريعة، وأجل العمليات المكلفة إلى tasks.
- استخدم Provider APIs لتحديد القيم ومصادر الملفات lazy.
- لا تسجل task outputs أو تغيّر artifacts خارج API المعتمدة.

نموذج توضيحي لفكرة استخدام Android Components من Kotlin plugin code:

    class GPlatformAndroidConventionPlugin : Plugin<Project> {
        override fun apply(project: Project) {
            // Apply only the required plugins and register supported
            // Android Components callbacks after the Android plugin exists.
            // Use the exact typed API matching the pinned AGP version.
        }
    }

هذا skeleton مقصود به شرح موضع المنطق فقط، وليس implementation جاهزاً. يجب أن يترجم plugin against API artifacts للنسخة المقفلة، وأن يختبر على كل نسخة AGP مدعومة.

## 15. إنشاء Convention Plugin خاص بـ GPlatform

لا تضع عشرات الأسطر من imperative build logic في كل build.gradle.kts مولد. عند تكرار قواعد فعلية بين مشاريع Android، أنشئ convention plugin داخلياً صغيراً.

مسؤوليات محتملة:
- توحيد namespace/application defaults.
- التحقق من Toolchain Lock.
- تطبيق Android DSL conventions.
- إعداد CMake integration من export properties.
- تسجيل مهام GPlatform ذات inputs/outputs صريحة.
- ربط artifacts المخصصة عبر Variant/Artifacts APIs.
- إنشاء Build Report metadata.

لا ينبغي للـ convention plugin:
- أن يطبخ أصول اللعبة بنفسه.
- أن ينسخ مصادر Levels 5/6/7.
- أن يفرض ABI غير مدعوم.
- أن يضع أسرار التوقيع في build files.
- أن يتعامل مع Android SDK بتثبيت صامت غير مراقب.
- أن يعتمد على AGP internals.
- أن ينفذ عمليات ثقيلة أثناء configuration.

اختبر plugin بوحدات واختبارات functional على مشروع Android مصغر، ثم على مشروع GPlatform مولد حقيقي.

## 16. Tasks المخصصة وBuild Lifecycle

عند إضافة task خاصة بـ GPlatform:
- صمم task type قابلاً للاختبار.
- عرّف @Input و@InputFiles و@OutputFile/@OutputDirectory حسب الحاجة.
- لا تقرأ ملفات مخفية خارج inputs.
- لا تكتب في مجلدات غير outputs المعلنة.
- اجعل المهمة حتمية قدر الإمكان.
- استخدم Worker API للعمليات المتوازية المناسبة.
- لا تنفذ external process أثناء configuration.
- تعامل مع exit code وstdout/stderr وcancellation.
- لا تعتمد على أسماء مهام AGP الداخلية.

أمثلة مهام قد تكون مبررة:
- ValidateGPlatformExportManifest.
- VerifyCookedAssetSet.
- ValidateAndroidNativePayload.
- GenerateBuildProvenance.
- InspectPackagedGameContent.

يجب أن تكون هذه مهام Level 2 المخصصة، وليست بديلاً عن مهام AGP الأساسية. لا تضف task إذا كان الفحص أفضل داخل خدمة Level 2 خارج Gradle أو أداة مستقلة.

## 17. Java/Kotlin وD8/R8 وBytecode

AGP ينسق ترجمة المصادر والموارد وتحويل bytecode إلى DEX، ويمكنه تشغيل R8 لتقليل/تحسين/obfuscate الكود وفق إعداد Release.

إذا كان Host يستخدم JNI أو reflection أو serialization:
- راجع keep rules اللازمة.
- اختبر Release وليس Debug فقط.
- تحقق من بقاء entry points التي يستدعيها native.
- احتفظ mapping.txt وملفات symbols المناسبة.
- اختبر crash deobfuscation.
- لا تفعل minification عشوائياً.
- افصل إعدادات Debug/Release.
- لا تضف Kotlin plugin إلا عند الحاجة، وثبت نسخته المتوافقة.

قد يكون مشروع GPlatform native-heavy، لكن هذا لا يعني إهمال DEX/Manifest/resources أو افتراض أن AGP لا يؤثر إلا في Java/Kotlin.

## 18. APK وAAB وPackaging

AGP يدير مهام بناء الحزمة وفق variant. يجب أن يحدد Level 2 نوع المخرج:
- APK للتثبيت والاختبار المباشر أو التوزيع الملائم.
- AAB للنشر عبر مسار التوزيع الذي يدعمه.
- APKs المولدة من AAB عبر أداة/مسار موثق للاختبار على الجهاز.

تحقق من:
- applicationId وversionCode/versionName.
- merged manifest النهائي.
- resources وassets.
- native libraries لكل ABI.
- dependencies والملفات المكررة.
- compression/alignment.
- signing certificate.
- symbols/mapping outputs.
- 16KB page-size compatibility وفق متطلبات Android.
- عدم وجود ملفات تطوير أو أسرار أو مسارات محلية.

لا تخلط بين AAB وAPK؛ AAB ليس ملفاً يثبت مباشرة بالطريقة نفسها على الجهاز. يجب توليد APK مناسب أو استخدام مسار Play/internal distribution للاختبار.

## 19. Signing وRelease Security

AGP يوفر إعدادات signing لنسخ البناء، لكنه لا يوفر مخزن أسرار آمن تلقائياً. يجب أن تأتي مفاتيح الإصدار من secret provider أو بيئة بناء آمنة.

- لا تحفظ keystore أو password أو service credentials في Git.
- لا تضع secrets في build.gradle أو gradle.properties المتعقب.
- لا تمرر passwords في CLI arguments.
- لا تطبع secrets في logs أو Build Scan metadata.
- افصل debug signing عن release signing.
- افحص certificate fingerprint والـ package identity.
- امنع Release عند غياب إعداد توقيع مطلوب.
- احتفظ بسجل تدقيق دون كشف الأسرار.
- وثق key rotation/recovery والمسؤوليات.
- لا تنشئ مفاتيح توقيع تلقائياً دون موافقة وسياسة.

## 20. Dependencies وPlugin Supply Chain

AGP نفسه plugin dependency، وقد يجلب أو يتطلب مكونات أخرى. يجب تأمين:
- Plugin repositories allowlist.
- Dependency repositories allowlist.
- نسخ ثابتة للـ plugins والـ libraries.
- Dependency locking.
- Dependency verification metadata.
- checksum/signature review.
- license inventory وSBOM.
- vulnerability review.
- provenance لكل artifact.
- منع dynamic/SNAPSHOT dependencies في Release.
- عدم استخدام local binaries غير موثقة.

AGP وGradle وAndroid SDK/NDK لا يغنون عن فحص المكتبات native التابعة، بما فيها ABI وC++ runtime و16KB alignment.

## 21. Build Performance وConfiguration Cache

AGP يضيف عدداً كبيراً من Android tasks. لتحسين الأداء:
- قلل عدد variants غير المستخدمة.
- استبعد variants غير المدعومة مبكراً عبر Variant API عند الحاجة.
- تجنب العمل المكلف أثناء configuration.
- استخدم Gradle Configuration Cache بعد التحقق من توافق plugins.
- استخدم Build Cache فقط للمهام ذات inputs/outputs الصحيحة.
- لا تعطل incremental compilation دون سبب.
- تجنب إعادة توليد ملفات ثابتة في كل build.
- اجعل asset cooking مرحلة منفصلة يمكن تخزين مخرجاتها وفق hashes.
- قس configuration time وnative build وresource processing وDEX وpackaging كلّاً على حدة.
- لا تشارك remote cache مع جهات غير موثوقة.
- لا تجعل تحسين الأداء يغير correctness أو يخفي dependencies ناقصة.

لا تخلط Configuration Cache مع Build Cache. الأولى تحفظ نتيجة configuration، والثانية تعيد استخدام task outputs.

## 22. التفاعل مع مستويات GPlatform

### Level 2: Android Exporter وAssetCooking وToolchain

Level 2 هو نقطة التنسيق:
1. يحل JDK/Gradle/AGP/SDK/NDK/CMake من Toolchain Lock.
2. يتحقق من التوافق قبل إنشاء المشروع.
3. يولد settings وplugins وAndroid DSL وManifest.
4. يحدد applicationId/version/SDK levels من Export Profile.
5. يحدد variants وABI وrenderer/audio features من مصدر حقيقة واحد.
6. يربط CMake وGameActivity عند وجودها.
7. يربط cooked assets وExport Manifest.
8. يشغل Gradle Wrapper ويجمع structured diagnostics.
9. يفحص APK/AAB والـ contents والـ signing.
10. يحفظ symbols وmapping وprovenance.
11. يعيد Build Report إلى Level 10.

لا ينبغي أن يحتوي Level 2 على منطق داخلي لرسم المشهد أو audio mixing؛ يستهلك targets وcontracts المعلنة من أصحابها.

### Level 5: Rendering and 3D Engine

- يقدم native targets وrenderer backends.
- يحدد Vulkan/GLES requirements وshader artifacts.
- يعلن ABI/API/NDK constraints.
- يحدد dependencies التي يجب أن تصل إلى package.
- يختبر renderer الفعلي على الأجهزة.
- لا يستنتج دعم GPU من نجاح AGP أو وجود library.

### Level 6: Game Runtime and Execution

- يملك Activity/GameActivity وAndroid Host.
- يحدد Manifest وlifecycle وinput contracts.
- يحدد native entry point وlibrary loading.
- يحدد JNI/C ABI boundary.
- يختبر surface recreation وpause/resume/destroy.
- يتحقق من أن المكتبات المعبأة قابلة للتحميل فعلياً.

### Level 7: Audio

- يقدم Android audio backend والـ native targets.
- يعلن API/ABI وC++ runtime requirements.
- يحدد أي permissions أو features لازمة.
- يختبر audio focus/routing/latency/underruns.
- يضمن عدم إسقاط native dependencies من ABI filters.

### Level 10: Export UI

تعرض الواجهة:
- نسخة AGP المطلوبة والمكتشفة وحالة التوافق.
- نسخة Gradle/JDK/SDK/NDK/CMake ذات الصلة.
- حالة plugin/dependency resolution.
- variants/ABIs والخيارات المستبعدة وسببها.
- مراحل Manifest/resources/native/DEX/package.
- task failure وdiagnostics الآمنة.
- artifact path/hash/size/signing identity.
- الفرق بين Sync وBuild وPackage وInstall وRuntime Test.

Level 10 لا ينفذ AGP ولا يعدل build files أثناء بناء جارٍ. يتواصل مع خدمة Level 2 عبر API غير متزامن وقابل للإلغاء.

## 23. ما الذي يؤثر في AGP؟

| المدخل | التأثير |
|---|---|
| Gradle version | توافق plugin APIs وruntime |
| JDK version | قدرة تشغيل AGP/Gradle |
| Android Studio version | دعم IDE/Sync لهذا AGP |
| compileSdk | Android API model وresource/compiler requirements |
| minSdk/targetSdk | manifest validation وسلوك التوافق |
| SDK Build Tools | AAPT2 وDEX/package tooling |
| NDK/CMake | native build integration |
| GameActivity version | host integration وPrefab/native linkage |
| Kotlin/Java plugins | source compilation وvariant wiring |
| flavors/build types | عدد variants والـ source/dependency selection |
| ABI filters | native targets المضمنة |
| signing profile | توقيع APK/AAB |
| dependencies/repositories | resolved artifacts ومصادرها |
| Export Profile | هوية المنتج وrenderer/audio/content configuration |

## 24. ما الذي ينتجه AGP ويؤثر في بقية المنصة؟

- Android application/library variants.
- merged Manifest وresources.
- DEX والـ managed bytecode outputs.
- APK/AAB packages.
- native library packaging بالتكامل مع CMake/NDK.
- mapping/symbol outputs وفق الإعدادات.
- dependency graph الفعلي.
- task outcomes وdiagnostics.
- signing metadata.
- artifact metadata التي يستهلكها Level 2 وLevel 10.

لكن AGP لا يثبت صحة:
- Game Loop أو lifecycle correctness.
- renderer output أو GPU driver compatibility.
- audio quality أو device routing.
- صحة cooked asset decoding.
- performance داخل اللعبة.
- دعم كل جهاز Android.
هذه تتطلب اختبارات المستويات المالكة على emulator وأجهزة فعلية، مع اعتبار الجهاز الحقيقي شرطاً لقبول دعم الإنتاج.

## 25. Build Orchestration وواجهات الخدمة

ينبغي أن تكون خدمة Level 2 هي واجهة التحكم في AGP، لا أن تنفذ الواجهة الرسومية أو كل Level أوامر Gradle مباشرة.

### Build request contract

- source project ID/revision.
- export profile ID.
- template version.
- toolchain lock ID.
- Android application identity.
- selected variant/flavors.
- ABI list.
- renderer/audio feature selection.
- signing profile handle (مرجع سر آمن فقط).
- output mode APK/AAB.
- cancellation token.
- build mode validate/configure/build/package.

### Execution pipeline

1. Validate request and source revision.
2. Resolve and verify toolchain.
3. Validate AGP/Gradle/JDK compatibility.
4. Generate isolated Android project.
5. Verify Wrapper and plugin repositories.
6. Resolve dependencies with locking/verification.
7. Run Gradle configuration checks.
8. Run selected AGP tasks via Wrapper.
9. Collect APK/AAB, native outputs, symbols and mapping.
10. Inspect Manifest, assets, ABIs and signing.
11. Run install/launch/device tests when available.
12. Generate provenance and structured report.

### Service requirements

- asynchronous and cancellable.
- isolated workspace per export.
- process tree cleanup.
- bounded concurrency.
- typed progress events.
- structured error taxonomy.
- no secret leakage.
- no mutation of source project.
- reproducible inputs and template version.
- logs with correlation IDs.
- cleanup that preserves user data and requested artifacts.

## 26. Diagnostics وتصنيف الأخطاء

| المرحلة | أمثلة | التوجيه |
|---|---|---|
| Plugin resolution | AGP artifact not found، repository blocked | plugin management |
| Compatibility | Gradle/JDK/AGP mismatch | Toolchain resolver |
| Configuration | DSL error، namespace missing | project generator |
| SDK | compileSdk/Build Tools/license missing | SDK resolver |
| Variant | unsupported flavor/ABI combination | Export Profile validation |
| Manifest | merge conflict/invalid exported component | Level 2 + Level 6 |
| Resources | AAPT2/resource merge failure | generated Android resources |
| Kotlin/Java | compiler/D8/R8 failure | managed host module |
| Native | CMake/NDK/link error | Level 5/6/7 target owner |
| Packaging | missing .so/asset/duplicate entry | Level 2 validation |
| Signing | missing keystore/invalid certificate | release signing service |
| Install | ABI/package/API incompatibility | device validation |
| Runtime | crash/lifecycle/render/audio failure | level owning the subsystem |

كل diagnostic يجب أن يتضمن stage وtask/variant/ABI وtoolchain versions وexit code ورسالة آمنة وlog reference وسبباً محتملاً وخطوة استعادة. لا تعرض stacktrace ضخم فقط ولا تختزل كل شيء إلى "AGP failed".

## 27. الاختبارات المطلوبة

### Plugin and toolchain tests
- Gradle Wrapper version/checksum.
- AGP/Gradle/JDK compatibility.
- plugin repository resolution.
- Android Studio compatibility عند دعم IDE.
- plugin API compilation against pinned AGP.
- no dynamic plugin versions.

### Generated project tests
- Kotlin DSL scripts compile/configure.
- namespace/applicationId and SDK levels valid.
- variants match Export Profile.
- Manifest merge succeeds.
- resources/source sets resolve.
- dependency locks/verification pass.

### Native integration tests
- CMake target configured through AGP.
- ABI matrix matches supported libraries.
- native symbols resolve.
- GameActivity/Prefab linkage succeeds.
- all shared libraries packaged correctly.
- 16KB compatibility checks pass.

### Artifact tests
- APK/AAB structure and metadata.
- merged Manifest inspection.
- package identity and version.
- assets match Export Manifest.
- signing certificate expected.
- R8/JNI keep rules correct.
- native libraries and ABI directories complete.
- symbols/mapping retained.

### Runtime tests
- install and launch on target devices.
- Activity/GameActivity native load.
- lifecycle and surface recreation.
- input and text input.
- actual 3D scene rendering.
- Vulkan/GLES backend selection.
- audio output/focus/routing.
- asset loading and scene startup.
- crash diagnostics and recovery.

لا يعتبر اختبار Sync بديلاً عن assemble، ولا assemble بديلاً عن install/launch، ولا launch بديلاً عن اختبار gameplay.

## 28. خطة إدخال AGP في GPlatform

### المرحلة A: Discovery
- جرد Android templates وGradle scripts.
- تحديد plugin IDs والنسخ الحالية.
- جرد Gradle/JDK/SDK/NDK/CMake/Kotlin.
- جرد Manifest وvariants وdependencies.
- تحديد مصدر إعدادات Android الحالية.

**القبول:** baseline حقيقي موثق من الملفات الموجودة، لا تخمين من الوثائق.

### المرحلة B: Version Governance
- اختيار AGP version متوافقة مع Gradle/JDK/compileSdk.
- تحديث Toolchain Lock.
- تثبيت plugin repositories والنسخ.
- اختبار Android Studio Sync وCLI Wrapper.

**القبول:** project configuration يعمل على بيئة نظيفة بإصدارات مقفلة.

### المرحلة C: Android Model Generation
- توليد application/library modules حسب الحاجة.
- توليد DSL وnamespace/applicationId/SDK levels.
- توليد Manifest وresources.
- توليد variants من Export Profile.
- إضافة dependency locking/verification.

**القبول:** مشروع Android مولد قابل للتكوين والبناء دون تعديل يدوي.

### المرحلة D: Native and Content Integration
- توصيل CMake/NDK عبر AGP.
- دمج GameActivity/Prefab عند الحاجة.
- ربط cooked assets وExport Manifest.
- التحقق من ABI وsymbols وpackage.

**القبول:** APK/AAB يحتوي native targets والأصول الصحيحة.

### المرحلة E: Runtime Verification
- تثبيت وتشغيل على ARM64 حقيقي.
- اختبار GameActivity وlifecycle/input.
- تشغيل مشهد 3D فعلي.
- اختبار audio/assets والـ renderer fallback.

**القبول:** لعبة GPlatform فعلية تعمل على جهاز مستهدف.

### المرحلة F: Production Hardening
- signing/secrets.
- SBOM/provenance/dependency verification.
- R8 and symbol management.
- 16KB checks.
- cache/performance/reproducibility.
- release/device matrix.

**القبول:** مسار إصدار آمن، قابل للتشخيص والتكرار ومدعوم بأدلة.

## 29. Definition of Done: متى يكون AGP إنتاجياً؟

- [ ] AGP version مقفلة ومتوافقة مع Gradle/JDK/SDK.
- [ ] Android Studio compatibility معروفة ومختبرة عند الحاجة.
- [ ] كل بناء يستخدم Gradle Wrapper.
- [ ] plugin repositories محددة وموثوقة.
- [ ] لا توجد dynamic plugin/dependency versions في Release.
- [ ] Android DSL يولد من مصدر حقيقة موحد.
- [ ] namespace وapplicationId وSDK levels صحيحة.
- [ ] variants وABI matrix محددة ومدعومة.
- [ ] Manifest merge وresources processing ينجحان.
- [ ] CMake/NDK native build integration يعمل.
- [ ] GameActivity/Host integration مكتمل ومختبر.
- [ ] assets المطبوخة تطابق Export Manifest.
- [ ] APK/AAB يمر بفحص المحتويات والـ ABI.
- [ ] R8/JNI/Reflection behavior مختبر في Release.
- [ ] signing آمن ولا توجد أسرار في Git أو logs.
- [ ] dependency verification/SBOM متاحة.
- [ ] native symbols وmapping files محفوظة.
- [ ] diagnostics تحدد المرحلة والـ variant والـ ABI.
- [ ] CLI build يعمل دون Android Studio.
- [ ] install/launch/runtime tests ناجحة على أجهزة.
- [ ] مشهد 3D فعلي من GPlatform يعمل.
- [ ] audio/input/lifecycle/asset loading مختبرة.
- [ ] لا يُعلن Production Ready بناءً على Sync أو assemble وحدهما.

إذا اكتمل packaging ولم يكتمل اختبار الجهاز، يجب أن تكون الحالة "Package built; runtime not validated".

## 30. أخطاء هندسية يجب منعها

1. التعامل مع AGP وكأنه Gradle نفسه.
2. اختيار AGP دون مطابقة Gradle وJDK.
3. ترقية AGP آلياً من Android Studio دون مراجعة.
4. تعريف نسخة AGP في عدة ملفات بقيم متضاربة.
5. استخدام plugin repositories غير موثوقة.
6. استخدام AGP internal APIs أو task names.
7. ربط logic عبر afterEvaluate أو callbacks غير موثقة.
8. تنفيذ طبخ الأصول أو عمليات network أثناء configuration.
9. إنشاء module لكل Level دون حاجة معمارية.
10. الخلط بين namespace وapplicationId.
11. الخلط بين compileSdk وtargetSdk وminSdk.
12. بناء ABI لا تدعمه كل native dependencies.
13. الاعتماد على AGP لإثبات صحة Runtime.
14. تفعيل R8 دون keep rules لاختبارات JNI.
15. تخزين مفاتيح التوقيع داخل المشروع أو Git.
16. اعتبار AAB ملفاً قابلاً للتثبيت مباشرة.
17. تجاهل Manifest merge النهائي.
18. نسخ native libraries يدوياً لإخفاء خلل CMake integration.
19. إهمال symbols وmapping files.
20. إعلان إنتاجية Android دون اختبار جهاز حقيقي.

## 31. القرارات التي يجب تسجيلها في ADR وToolchain Lock

1. AGP version.
2. Gradle Wrapper version وchecksum.
3. JDK runtime vendor/version.
4. Android Studio compatibility range.
5. compileSdk/targetSdk/minSdk.
6. SDK Build Tools version.
7. NDK/CMake versions.
8. Kotlin/Java plugin versions.
9. plugin/dependency repositories allowlist.
10. application/library module boundaries.
11. build types/flavors/variant policy.
12. ABI and renderer source of truth.
13. GameActivity/Prefab version and integration.
14. Manifest and permissions policy.
15. asset packaging policy.
16. R8/ProGuard/JNI keep rules.
17. signing/secrets policy.
18. Variant API/Artifacts API extension policy.
19. Configuration Cache/Build Cache policy.
20. SBOM/provenance/symbol retention.
21. device validation matrix.

يجب أن تتطابق هذه القرارات بين قوالب المشروع وToolchain Lock وExport UI والوثائق.

## 32. المراجع الرسمية

- [Android Gradle Plugin overview and compatibility](https://developer.android.com/build/releases/about-agp)
- [Android Gradle build overview](https://developer.android.com/build/gradle-build-overview)
- [AGP release notes](https://developer.android.com/build/releases/gradle-plugin)
- [AGP 9.6.0 release notes](https://developer.android.com/build/releases/agp-9-6-0-release-notes)
- [Extend the Android Gradle Plugin](https://developer.android.com/build/extend-agp)
- [Android Components and Variant API](https://developer.android.com/build/extend-agp#variant-api)
- [Gradle Wrapper](https://docs.gradle.org/current/userguide/gradle_wrapper.html)
- [Gradle plugin management](https://docs.gradle.org/current/userguide/plugins_intermediate.html)
- [Android build variants](https://developer.android.com/build/build-variants)
- [Configure external native builds](https://developer.android.com/studio/projects/gradle-external-native-builds)
- [Android SDK and NDK setup](https://developer.android.com/studio/projects/install-ndk)
- [GameActivity](https://developer.android.com/games/agdk/game-activity)
- [Android 16 KB page-size support](https://developer.android.com/guide/practices/page-sizes)

تأكد من مراجعة أحدث compatibility table وrelease notes عند كل ترقية؛ الأمثلة هنا لا تستبدل اختبارات baseline داخل GPlatform.

## 33. الخلاصة التنفيذية

AGP هو طبقة Android الرسمية داخل Gradle. هو الذي يضيف Android DSL وvariants وعمليات Manifest/resources/DEX/packaging/signing ويربط أدوات SDK وCMake/NDK في دورة البناء. لكي يصبح احترافياً في GPlatform يجب أن يكون جزءاً من Toolchain Lock، وأن يولد Level 2 مشروعاً متوافقاً ومقيد الاعتماديات، وأن تستخدم الإضافات واجهات AGP العامة، وأن تتلاقى native targets والأصول والـ Host من المستويات المالكة عبر contracts واضحة.

**لا يثبت نجاح AGP أن لعبة GPlatform تعمل.** معيار الإنتاج هو APK/AAB مكتمل وموقع وصحيح، مع native libraries والأصول المطلوبة، ثم تثبيت وتشغيل لعبة فعلية واختبار مشهد 3D وlifecycle/input/audio على أجهزة Android ممثلة، مع تقارير وأدلة قابلة للتدقيق.
