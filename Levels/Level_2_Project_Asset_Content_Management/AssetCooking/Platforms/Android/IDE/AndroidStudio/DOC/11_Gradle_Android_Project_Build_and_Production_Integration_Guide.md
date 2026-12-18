# Gradle في Android: التكامل الهندسي والإنتاجي الشامل مع GPlatform

> **العنصر:** Gradle وAndroid Gradle Plugin (AGP)  
> **الوصف:** إدارة مشروع Android واعتمادياته ومهامه وتهيئاته وبنائه وإنتاج APK/AAB  
> **الأهمية:** أساسي  
> **المالك التشغيلي:** Level 2 Android Exporter يملك توليد مشروع Android وإدارة Toolchain وتشغيل البناء وجمع النتائج؛ AGP يوفر تكامل Android الرسمي، وتظل مصادر المحرك ووظائفه ملكاً لمستوياتها.  
> **المسار القياسي:** Gradle Wrapper + Gradle + AGP + Android SDK/NDK + CMake ExternalNativeBuild، ثم التحقق من APK/AAB واختبار تشغيل اللعبة.

---

## 1. الهدف ودور Gradle

Gradle نظام أتمتة وبناء عام يعتمد على نموذج مشاريع ومهام واعتماديات. يقرأ إعدادات البناء، ينشئ graph للمهام، يحل الاعتماديات، وينفذ العمليات وفق المدخلات والمخرجات. في Android يضاف Android Gradle Plugin (AGP) لتوفير نموذج Android: application/library modules، SDK levels، build variants، manifest/resources processing، DEX، native integration، APK/AAB packaging والتوقيع.

في GPlatform، Gradle ليس محرك اللعبة ولا Android Exporter ولا Asset Cooker. إنه المنسق الذي يحول مشروع Android المولد إلى مخرجات قابلة للتثبيت والتوزيع، ويستدعي CMake/NDK لبناء مكونات C/C++ عبر تكامل AGP.

**الهدف الإنتاجي:** أن يولد GPlatform مشروع Android مستقلاً ومكتمل المدخلات، ثم يبنى من Gradle Wrapper بإصدارات مقفلة واعتماديات موثوقة وvariants واضحة ومكتبات native صحيحة، وينتج APK/AAB مفحوصاً يمكن تثبيته وتشغيل لعبة GPlatform فعلية عليه.

## 2. حدود المسؤولية: Gradle وAGP وبقية الأدوات

| العنصر | المسؤولية |
|---|---|
| Gradle | دورة البناء، task graph، plugins، dependency resolution، caching، orchestration |
| Gradle Wrapper | تشغيل إصدار Gradle المحدد للمشروع دون الاعتماد على Gradle عام |
| AGP | قواعد Android وvariants وmanifest/resources وDEX وpackaging وsigning وExternalNativeBuild |
| Android SDK | Android platforms وBuild Tools وADB وأدوات المنصة |
| Android NDK | Clang/LLD وsysroot وواجهات native |
| CMake | تعريف native targets ومصادر C/C++ والربط |
| JDK | JVM التي تشغل Gradle وAGP |
| Android Studio | IDE ومزامنة المشروع والتصحيح والتنميط، وليس شرطاً لبناء CLI |
| Level 2 | توليد المشروع، حل الأدوات، orchestration، التحقق، جمع artifacts والتقارير |
| Levels 5/6/7 | امتلاك renderer/runtime/host/audio code وواجهاتها |
| Level 10 | واجهة تصدير تعرض الحالة والخيارات والنتائج |

Gradle لا يطبخ أصول اللعبة، ولا ينفذ Game Loop، ولا يضمن عمل Vulkan أو تحميل مكتبة native، ولا يختبر مشهد 3D. ولا يستبدل SDK أو NDK أو CMake. نجاح Gradle task لا يساوي نجاح اللعبة على جهاز.

## 3. المسار المعماري الكامل

    GPlatform Project + Android Export Profile
                    |
                    v
    Level 2 Android Exporter
      - Asset cooking and dependency closure
      - Toolchain resolver + version lock
      - Android project/template generation
      - Runtime/renderer/audio/ABI selection
                    |
                    v
    Generated Android Project
      - settings.gradle(.kts), build.gradle(.kts)
      - gradle/wrapper/*
      - app module, Manifest, resources
      - CMake integration and export manifest
                    |
                    v
    Gradle Wrapper -> Gradle -> AGP
      - resolve plugins and dependencies
      - configure Android variants
      - compile Java/Kotlin and resources
      - invoke CMake/NDK per configured ABI
      - dex, package, align, sign
                    |
                    v
                 APK / AAB
                    |
                    v
    Artifact validation + install + device smoke tests
                    |
                    v
    GameActivity / Level 6 Host / Runtime
      - Level 5 Renderer
      - Level 7 Audio
      - cooked assets and game content
                    |
                    v
             Actual GPlatform game

يجب أن يكون مشروع Android الناتج مستقلاً عن مجلدات التطوير الداخلية، وألا يحتوي مسارات مطور مطلقة أو اعتماداً خفياً على Android Studio أو ملفات لم تُدرج في Export Manifest.

## 4. إدارة الإصدارات ومصفوفة التوافق

### 4.1 Version Lock

يجب أن يحفظ Android Toolchain Lock إصداراً محدداً لكل من:
- Gradle Wrapper distribution.
- Android Gradle Plugin.
- JDK المستخدم لتشغيل Gradle.
- Android SDK Platform وBuild Tools.
- NDK وCMake وNinja عند استخدام ExternalNativeBuild.
- Kotlin Gradle Plugin إن كان المشروع يستخدم Kotlin.
- GameActivity/AAR/Prefab وأي Android libraries.
- كل plugin إضافي يؤثر في البناء.

امنع dynamic versions مثل 9.+ وlatest.release وSNAPSHOT في Release. لا تعتمد على النسخة المثبتة عالمياً في جهاز المطور.

### 4.2 توافق الإصدارات

يجب الرجوع إلى AGP release notes وجدول التوافق الرسمي عند اعتماد كل baseline. يحدد الجدول إصدارات Gradle وJDK وSDK Build Tools المطلوبة، وقد يحدد NDK الافتراضي ومستوى API الأقصى المدعوم. افحص توافق Android Studio عند اختيار IDE baseline.

في تاريخ إعداد هذه الوثيقة، 18 ديسمبر 2026، تعرض ملاحظات AGP 9.6.0 متطلبات Gradle 9.9.3 وJDK 17 وSDK Build Tools 37.0.0، وتعرض AGP 9.5.0 متطلبات Gradle 9.6.0 وJDK 17. هذه معلومات مرجعية متغيرة وليست قراراً تلقائياً بترقية GPlatform. يجب اختبار baseline المشروع الفعلي ومراجعة أحدث release notes وقت الترقية.

لا تخلط بين:
- Gradle runtime JDK: يشغل Gradle وAGP.
- Java toolchain/source compatibility: يحدد compiler للمصدر عند الحاجة.
- compileSdk: واجهات Android المتاحة أثناء compilation.
- minSdk: أقل إصدار Android يسمح للتطبيق بالعمل عليه.
- targetSdk: مستوى السلوك والتوافق الذي يستهدفه التطبيق.

### 4.3 ترقية منضبطة

1. سجل الإصدارات الحالية والمطلوبة والسبب.
2. اقرأ release notes الخاصة بـ Gradle وAGP وJDK والـ plugins.
3. افحص breaking changes وdeprecated APIs.
4. حدّث مجموعة الإصدارات المترابطة في تغيير واحد قابل للمراجعة.
5. شغّل Gradle validation والبناء والاختبارات ذات الصلة.
6. افحص build output وAPK/AAB وnative outputs.
7. وثق rollback path.
8. لا تحدث Toolchain Lock قبل قبول نتائج الاختبار.

لا تستخدم هذه الوثيقة لتثبيت إصدار جديد غير مختبر على مشروع GPlatform.

## 5. Gradle Wrapper: بوابة التشغيل الموحدة

كل مشروع Android مولد يجب أن يحتوي:
- gradlew و/أو gradlew.bat.
- gradle/wrapper/gradle-wrapper.jar.
- gradle/wrapper/gradle-wrapper.properties.

الـ Wrapper يضمن تشغيل إصدار Gradle المحدد حتى لو لم يثبت المستخدم Gradle عالمياً. يجب أن يستخدم Android Studio وCLI وخدمة Level 2 Wrapper نفسه.

مثال توضيحي لملف gradle-wrapper.properties:

    distributionBase=GRADLE_USER_HOME
    distributionPath=wrapper/dists
    distributionUrl=https://services.gradle.org/distributions/gradle-<PINNED_VERSION>-bin.zip
    distributionSha256Sum=<OFFICIAL_DISTRIBUTION_SHA256>
    zipStoreBase=GRADLE_USER_HOME
    zipStorePath=wrapper/dists

القيم بين الأقواس placeholders. يجب أن تأتي SHA-256 من صفحة checksums الرسمية المطابقة للتوزيعة المختارة. لا تخترع checksum ولا تنسخ قيمة من إصدار آخر. لا تعدل Wrapper JAR أو scripts يدوياً. عند تحديث Gradle استخدم آلية Wrapper الرسمية وراجع diff وchecksum.

سياسة التشغيل:
- شغّل gradlew على Unix وgradlew.bat على Windows.
- لا تشترط Gradle عاماً في PATH.
- لا تنفذ أوامر shell مبنية من إدخال غير موثوق.
- لا تمرر أسراراً في command-line arguments أو logs.
- ادعم offline mode عند وجود الاعتماديات في cache، مع توضيح أن أول بناء قد يحتاج الشبكة.
- اجمع exit code وstdout/stderr والمدة واسم المهمة الفاشلة.
- أوقف process tree عند الإلغاء ولا تترك Gradle daemon أو CMake child processes معلقة.
- لا تعتبر بدء Gradle أو نجاح Sync دليلاً على نجاح APK.

## 6. بنية مشروع Android المولد

نموذج تنظيمي، وليس افتراضاً أن هذه الملفات موجودة حالياً في المستودع:

    AndroidExport/
      settings.gradle.kts
      build.gradle.kts
      gradle.properties
      gradle/
        libs.versions.toml
        verification-metadata.xml
        wrapper/
      app/
        build.gradle.kts
        proguard-rules.pro
        src/main/
          AndroidManifest.xml
          java-or-kotlin/
          res/
          assets/
      native/
        CMakeLists.txt أو reference to engine CMake root
      export/
        export-manifest.json
        cooked-assets/

المبادئ:
- اجعل المشروع المولد قابلاً للنقل وإعادة البناء.
- لا تضع SDK/NDK/JDK أو IDE caches داخل المشروع.
- لا تكرر مصادر المحرك في native؛ استخدم CMake targets حقيقية.
- افصل الملفات المولدة عن ملفات المصدر والقوالب.
- ضع Export Manifest يحدد مصدر كل ملف وhash ونسخة القالب والـ profile.
- لا تنشئ Gradle module لكل Level بلا حاجة.
- لا تحفظ بيانات المستخدم أو مساراته الخاصة داخل artifacts المنشورة.

## 7. settings.gradle وPlugin Management

ملف settings يحدد plugin repositories وdependency repositories وmodules الداخلة في build.

مثال Kotlin DSL توضيحي:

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

قواعد الإنتاج:
- عرّف repositories في موضع مركزي واحد.
- استخدم FAIL_ON_PROJECT_REPOS أو سياسة مكافئة لمنع modules من إضافة مصادر بصمت.
- لا تضف مستودعات مجهولة أو HTTP غير مشفر.
- لا تستخدم JitPack أو flatDir أو Maven repository عشوائياً دون مراجعة provenance والترخيص.
- افصل plugin repositories عن dependency repositories.
- سجل repository allowlist وسياسة fallback داخل Supply Chain policy.

## 8. Plugins وBuild Logic

يمكن تعريف إصدار AGP مركزياً ثم تطبيق plugin في module. مثال توضيحي:

    // Root build.gradle.kts
    plugins {
        id("com.android.application") version "<PINNED_AGP_VERSION>" apply false
    }

    // app/build.gradle.kts
    plugins {
        id("com.android.application")
    }

ثبّت نسخ Kotlin وأي plugins أخرى وراجع توافقها. لا تكرر رقم AGP في عدة ملفات، ولا تعتمد scripts بعيدة تتغير دون مراجعة.

إذا احتاج Level 2 منطق بناء خاصاً، فضّل Gradle plugin داخلياً صغيراً أو convention plugins ضمن included build، بدلاً من نسخ إعدادات طويلة إلى كل مشروع مولد. يجب أن:
- يستخدم Gradle public APIs المستقرة.
- يعلن inputs/outputs لكل task مخصصة.
- يتجنب AGP internals والحقول غير العامة.
- يتجنب afterEvaluate والتعديل المتأخر لنموذج المشروع.
- يستخدم task configuration avoidance وProvider APIs.
- لا ينفذ عمليات ثقيلة أثناء configuration.
- لا ينشئ مهاماً ذات آثار جانبية غير معلنة.
- يختبر plugin على نسخ Gradle/AGP المقفلة.

لا تنشئ plugin داخلياً قبل إثبات الحاجة.

## 9. Dependency Management وGameActivity

ميّز بين:
- Gradle plugins التي تشكل build logic.
- Android AAR/JAR dependencies.
- Kotlin/Java libraries.
- GameActivity AAR/Prefab.
- native prebuilt libraries (.so).
- CMake/NDK dependencies.
- أدوات build-time التي لا تدخل التطبيق.
- runtime assets التي يطبخها Level 2.

لكل dependency سجل group/name/version والمصدر والترخيص وchecksum/signature وABI coverage وminSdk وtransitive dependencies وسبب الاستخدام والمالك وطريقة التحديث.

يمكن استخدام Version Catalog في gradle/libs.versions.toml لتجميع الإصدارات. مثال توضيحي:

    [versions]
    game-activity = "<PINNED_VERSION>"

    [libraries]
    androidx-game-activity = { module = "androidx.games:games-activity", version.ref = "game-activity" }

الإحداثيات والإصدار مثال توضيحي؛ أكد artifact coordinates والإصدار من وثائق GameActivity الرسمية عند اعتماده.

إذا اعتمد Level 6 على GameActivity:
- أضف AAR كاعتماد Gradle مثبت الإصدار.
- تحقق من متطلبات Prefab وتفعيلها في AGP وفق نسخة GameActivity.
- اربط CMake targets التي توفرها الحزمة بالطريقة الرسمية.
- تأكد من توافق ABI وminSdk وNDK/CMake.
- تحقق من Manifest وActivity declaration وnative entry point.
- لا تفترض أن GameActivity جزء من NDK.
- اختبر startup/pause/resume/destroy/recreate وsurface وinput وtext input على جهاز.

امنع 1.+ وlatest.release وSNAPSHOT في Release، واعتماديات branch متحرك دون commit pin، وتنزيل binaries يدوياً دون provenance.

## 10. Modules وAndroid DSL

Gradle modules وسيلة لفصل build units وليست انعكاساً آلياً لمجلدات GPlatform. يمكن أن يبدأ المشروع المولد بـ :app مع native targets عبر CMake. أضف modules مستقلة فقط عند وجود API مستقرة أو فصل حقيقي للـ host أو feature أو build tooling. لا تحول Levels 5/6/7 إلى Android Gradle modules لمجرد أنها Levels.

مثال Android DSL مختصر:

    android {
        namespace = "com.example.gplatform"
        compileSdk = <PINNED_COMPILE_SDK>

        defaultConfig {
            applicationId = "com.example.gplatform.game"
            minSdk = <PINNED_MIN_SDK>
            targetSdk = <PINNED_TARGET_SDK>
            versionCode = <GENERATED_VERSION_CODE>
            versionName = "<GENERATED_VERSION_NAME>"

            ndk {
                abiFilters += listOf("arm64-v8a")
            }
        }
    }

هذا نموذج لا إعداد جاهز للنسخ. namespace يحدد namespace للكود والموارد، وapplicationId يحدد هوية الحزمة المثبتة. ولّد applicationId وفق هوية اللعبة والمنتج. ولّد versionCode/versionName من سياسة إصدار واضحة. لا ترفع targetSdk أو minSdk تلقائياً. لا تضف ABI ما لم تدعمه كل native dependencies. لا تفعل minification قبل إعداد keep rules واختبار JNI/Reflection/serialization.

## 11. Build Types وProduct Flavors وVariants

- debug: قابل للتصحيح، debug signing، native symbols وdiagnostics.
- release: إعدادات توزيع، optimization مدروس، signing آمن وتقليل logs الحساسة.
- profile/benchmark/staging: أضفها عند حاجة حقيقية وخطة اختبار واضحة.

استخدم product flavors عندما تختلف هوية المنتج أو ميزاته أو قناة توزيعه فعلاً، وليس كبديل غير منضبط لاختيار ABI أو renderer. كل variant إضافي يزيد مساحة الاختبار ووقت البناء.

يجب أن ينتج Level 2 مصفوفة واحدة واضحة:

| Dimension | أمثلة | مصدر القرار |
|---|---|---|
| Build type | debug/release/profile | Export Profile |
| Flavor | store/internal/demo | Product configuration |
| ABI | arm64-v8a/x86_64 | Target support matrix |
| Renderer | Vulkan/GLES/automatic | Runtime/device policy |
| Content | development/shipping | AssetCooking profile |

لا تجعل ABI أو renderer يتحدد في موضعين متعارضين. ولّد Gradle DSL وCMake configuration وExport Manifest من مصدر حقيقة واحد. استبعد التركيبات غير المدعومة قبل البناء مع إظهار سبب الاستبعاد.

## 12. ربط Gradle مع CMake وNDK

المسار المعتمد هو AGP externalNativeBuild مع CMake وNDK toolchain الرسمي. مثال Kotlin DSL:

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

المسارات والإصدارات placeholders. لا تكرر يدوياً ANDROID_ABI أو ANDROID_PLATFORM أو CMAKE_TOOLCHAIN_FILE عندما يديرها AGP. لا تضع مسار NDK مطلقاً في ملفات tracked.

قواعد الربط:
- يجب أن يشير path إلى CMakeLists حقيقي وموجود.
- لا تنشئ CMakeLists وهمياً لتجاوز غياب targets.
- لا تنسخ مصادر Levels 5/6/7 إلى مجلد Android.
- مرر خيارات محددة فقط، ولا تحول إدخال المستخدم إلى CMake arguments غير موثوقة.
- طابق ABI filters مع دعم كل dependency.
- اجعل build directories/cache منفصلة لكل ABI/configuration/toolchain حيث يلزم.
- افحص .cxx ومخرجات AGP للتشخيص فقط ولا تعدلها يدوياً.

إذا كان Gradle/AGP هو build orchestrator فلا تشغل Level 2 CMake build مستقلاً ثم تنسخ .so يدوياً إلى APK. ذلك يخلق مسارين قد يختلفان في ABI وAPI وflags وNDK وsymbols. المسار المستقل مسموح لاختبار native موثق، لا ليكون منافساً لمسار إصدار التطبيق.

## 13. Manifest وSDK وAsset Packaging

AGP يدير معالجة AndroidManifest وmanifest merging وresources وAAPT2 وJava/Kotlin compilation وDEX وAPK/AAB packaging والتوقيع وأدوات Android المرتبطة.

يجب أن يولد Level 2 Manifest من Export Profile وRuntime requirements، لا من التخمين. راجع Activity/GameActivity وexported policy وorientation وconfiguration changes وpermissions وgraphics features وaudio/input features وapp identity. لا تضف permissions واسعة كاحتياط.

Gradle/AGP يعبئان assets، لكنهما لا يطبخان محتوى اللعبة. Level 2 AssetCooking ينتج ملفات جاهزة ومفهرسة. يجب أن يحدد Export Manifest:
- الملفات المطبوخة المطلوبة ومساراتها النسبية.
- compression policy.
- checksums وsizes.
- runtime manifest وasset index.
- shader/pipeline artifacts.
- localization/config files.
- streaming rules عند دعمها.

تحقق بعد packaging من وجود كل asset معلن في APK/AAB أو موقع التوزيع الخارجي المعتمد، وصحة المسارات وحالة الأحرف. لا تعتبر نسخ مجلد assets دليلاً على أن Runtime يستطيع قراءته.

## 14. Dependency Locking وVerification وسلسلة التوريد

locking يثبت أي إصدار dependency تم اختياره. verification يتحقق من محتوى artifact عبر checksum أو signature موثوق. استخدم كليهما.

- فعّل dependency locking للتكوينات المهمة وأنشئ lock state بعد مراجعة dependency graph.
- استخدم gradle/verification-metadata.xml للتحقق من checksums/signatures.
- عملية bootstrap للـ verification يجب أن تكون مراجعة، لا قبولاً آلياً لكل checksum.
- راجع المصدر والـ publisher والترخيص قبل اعتماد metadata.
- أنشئ SBOM يشمل Android وnative dependencies مع coordinates/version/source/license/hash/ABI/vulnerabilities.
- استخدم HTTPS وrepository allowlist.
- لا تسجل credentials في logs.
- لا تستخدم dynamic/changing dependencies في Release.
- راجع تحديثات dependencies دورياً وبطريقة مضبوطة.

## 15. Secrets وSigning وRelease Security

توقيع APK/AAB جزء من Android packaging الذي يديره AGP وأدوات Android، لكنه يجب أن يستخدم أسراراً يحقنها نظام آمن وقت البناء.

ممنوع:
- حفظ keystore أو passwords أو service-account keys في Git.
- وضع secrets في build scripts أو gradle.properties المتعقب.
- تمرير كلمات المرور في CLI arguments أو طباعتها في logs.
- استخدام debug signing في Release.
- إعادة استخدام signing key بين منتجات/قنوات دون سياسة معلنة.

المطلوب:
- فصل debug وrelease signing.
- secret provider آمن محلياً أو في بيئة بناء موثوقة.
- صلاحيات محدودة وتدوير واستعادة موثقة للمفاتيح.
- حماية artifacts الموقعة.
- التحقق من package identity وcertificate fingerprint.
- منع Release إذا كانت بيانات التوقيع المطلوبة مفقودة أو غير صحيحة.
- فصل التوقيع عن logs والتقارير العامة.

لا تنشئ مفاتيح توقيع أو تقبل شروط النشر تلقائياً من GPlatform.

## 16. Build Performance دون التضحية بالصحة

| الآلية | ما الذي تحسنه | الحدود |
|---|---|---|
| Gradle Daemon | إعادة استخدام JVM process | لا يجعل task غير صحيح قابلاً للتخزين |
| Dependency cache | artifacts وmetadata المحلولة | لا يثبت صحة مصدر dependency |
| Configuration Cache | نتيجة configuration لمجموعة مهام | يتطلب build logic وplugins متوافقة |
| Build Cache | task outputs قابلة لإعادة الاستخدام | يتطلب inputs/outputs صحيحة |
| Incremental tasks | إعادة تنفيذ ما تغيرت مدخلاته | يعتمد على تعريف المدخلات والمخرجات |
| Parallel execution | تنفيذ مهام مستقلة بالتوازي | يتطلب عدم وجود shared mutable state غير آمن |

ابدأ بقياس baseline. فعّل Configuration Cache بعد إصلاح incompatibilities، واستخدم Build Cache للمهام الحتمية ذات inputs/outputs معلنة. لا تجعل task يقرأ ملفات خارج inputs، ولا تكتب إلى output مشترك من عدة tasks. لا تنفذ network أو scans كبيرة أثناء configuration. لا تشارك remote cache مع أطراف غير موثوقة. قس clean build وincremental build وconfiguration time وnative build time وpackaging time منفصلة.

Configuration Cache وBuild Cache ليسا الشيء نفسه. لا تفعّل caching لمهمة ذات مخرجات غير حتمية أو side effects غير معلنة.

## 17. Reproducible Builds وArtifact Provenance

لتحسين قابلية إعادة الإنتاج:
- ثبّت Gradle/AGP/JDK/SDK/NDK/CMake والـ plugins.
- ثبّت كل dependency وverification metadata.
- لا تستخدم timestamps أو absolute paths عشوائية داخل الموارد أو metadata.
- لا تعتمد على ملفات محلية غير معلنة.
- استخدم build inputs/outputs المعلنة.
- افصل signing من مقارنة reproducibility عند الحاجة.
- سجل source revision وExport Profile وtemplate version.
- سجل toolchain versions وdependency lock state.
- سجل hashes للمكتبات وAPK/AAB.
- احتفظ native symbols المطابقة لكل binary.
- سجل ABI وminSdk وvariant وrenderer features.

فرّق بين بناء قابل للتكرار على نفس البيئة، وبناء قابل لإعادة الإنتاج عبر بيئات مختلفة، وartifact موقّع تختلف بياناته عمداً بسبب التوقيع. لا تدّعِ reproducible build دون مقارنة فعلية للـ artifacts أو إثبات موثق.

## 18. التفاعل مع مستويات GPlatform

### Level 2: Toolchain وAssetCooking وAndroid Exporter
Level 2 هو المالك التشغيلي لمسار Gradle:
1. حل Toolchain Lock والتحقق من JDK/Gradle/AGP/SDK/NDK/CMake.
2. توليد مشروع Android من template versioned.
3. إنشاء Wrapper أو نسخ Wrapper المعتمد والتحقق من checksum.
4. توليد settings/build scripts/Version Catalog/Manifest.
5. حساب dependency closure وتثبيت الاعتماديات.
6. توليد variants وABI matrix من Export Profile.
7. تمرير native build إلى AGP/CMake.
8. إضافة cooked assets وruntime metadata.
9. تشغيل Gradle Wrapper وجمع logs/exit codes.
10. فحص APK/AAB وnative libs وassets والتوقيع.
11. حفظ symbols وBuild Report.
12. إرجاع نتيجة typed إلى Level 10.

لا ينبغي لـ Level 2 أن يعرف تفاصيل تنفيذ Renderer أو Audio؛ يتعامل مع feature contracts وtargets وartifacts معلنة.

### Level 5: Rendering and 3D Engine
- يحدد renderer backends والـ native targets.
- يقدم CMake targets ومكتبات shader/runtime dependencies.
- يحدد ميزات Vulkan/GLES ومتطلبات Android API.
- يستهلك build configuration الناتج من Export Profile.
- يتلقى binaries لكل ABI ويختبر runtime capability selection.
- لا يجعل Gradle يقرر دعم GPU من مجرد وجود dependency.

### Level 6: Game Runtime and Execution
- يملك Android Host وGameActivity/Activity integration وentry point.
- يحدد Manifest requirements وlifecycle contract.
- يربط المكتبة native بالاسم الصحيح.
- يحدد native loading contract وJNI/C ABI.
- يختبر start/pause/resume/destroy/recreate/process death.
- يتلقى APK/AAB وnative artifacts وsymbols.
- لا يعتبر packaging نجاحاً إذا فشل native loader أو lifecycle.

### Level 7: Audio
- يحدد Android audio backend dependencies وnative targets.
- يعلن ABI/API requirements.
- يضمن توافق الاعتماديات الصوتية مع NDK وC++ runtime.
- يختبر audio focus وrouting وlatency وunderruns على أجهزة.
- يضمن ألا تستبعد ABI filters المكتبة المطلوبة.

### Level 10: Export UI
يجب أن تعرض الواجهة:
- حالة JDK/Gradle/AGP/SDK/NDK/CMake.
- الإصدارات المطلوبة والمكتشفة وأسباب عدم التوافق.
- variants وABIs المختارة والمستبعدة.
- مرحلة البناء الحالية والمهام الفاشلة.
- تقدم native build وpackaging.
- حجم APK/AAB وnative libraries.
- حالة التوقيع والتحقق.
- نتائج فحص assets وABI و16KB.
- الفرق بين Sync success وGradle task success وPackage success وDevice runtime success.

لا تنفذ واجهة Level 10 أوامر Gradle مباشرة داخل UI thread. تستدعي خدمة Level 2 غير متزامنة وقابلة للإلغاء وتعرض أحداثاً typed.

## 19. ما الذي يؤثر في Gradle وما الذي يتأثر به؟

### مدخلات تؤثر في Gradle
| المدخل | الأثر |
|---|---|
| Gradle/AGP/JDK versions | plugin compatibility وDSL وtask behavior |
| SDK/compileSdk/targetSdk/minSdk | APIs وmanifest checks وcompatibility |
| NDK/CMake versions | native compilation/link outputs |
| ABI filters | targets التي يبنيها AGP ويعبئها |
| GameActivity version | Android host API وPrefab/native linkage |
| renderer selection | native targets وdependencies وassets |
| audio backend | native libraries وsystem APIs |
| AssetCooking output | ملفات assets وmanifest داخل الحزمة |
| flavors/build types | code/resources/signing/optimization variants |
| dependency repositories/locks | ما يتم تنزيله وربطه |
| signing configuration | هوية artifact النهائي |
| environment/JDK/OS | toolchain host behavior ومسارات الأدوات |

### مخرجات Gradle المؤثرة في بقية المنصة
- APK/AAB وpackage identity.
- native libraries الموضوعة لكل ABI.
- DEX/resources/Manifest النهائي.
- dependency graph الفعلي.
- variant metadata وmapping files.
- build logs وtask outcomes.
- build timing/cache behavior.
- signing certificate identity.
- packaged assets and runtime manifest.

Gradle لا يحسم صحة مشهد اللعبة أو جودة renderer أو سلامة lifecycle أو دعم GPU driver أو صحة Asset Cooker. هذه تتطلب اختبارات المستويات المالكة.

## 20. Build Orchestration داخل Level 2

يجب أن يقدم Level 2 خدمة ذات عقد واضح، لا أن يجعل كل UI أو مستوى ينفذ Gradle بنفسه.

### مدخلات الطلب
- project ID/revision وexport profile ID.
- generated project destination.
- build variant وflavors.
- ABI list وrenderer/audio feature set.
- toolchain lock ID.
- signing profile reference كـ secret handle لا السر نفسه.
- cancellation token.
- build mode: validate/configure/build/package.

### مراحل التنفيذ
1. Validate request/profile.
2. Resolve toolchain and license status.
3. Validate template and Wrapper.
4. Resolve dependencies and verification.
5. Generate project into isolated workspace.
6. Run Gradle configuration/validation.
7. Run selected tasks via Wrapper.
8. Collect native and managed artifacts.
9. Validate package contents and signatures.
10. Run device install/launch tests when a device target is available.
11. Generate report and artifact hashes.
12. Publish result to Level 10 and preserve diagnostics.

### خصائص الخدمة
- asynchronous execution and cancellation.
- process-tree termination.
- per-export isolated workspace and concurrency limits.
- typed progress events and structured errors.
- no secrets in logs.
- no mutation of source project.
- idempotent generation where possible.
- cleanup policy that never deletes user data.
- toolchain snapshot included in report.

نموذج Build Report:

    {
      "schemaVersion": 1,
      "platform": "android",
      "sourceRevision": "<source-revision>",
      "exportProfileId": "<profile-id>",
      "templateVersion": "<template-version>",
      "toolchain": {
        "gradle": "<resolved-version>",
        "agp": "<resolved-version>",
        "jdk": "<resolved-version>",
        "sdk": "<resolved-sdk-packages>",
        "ndk": "<resolved-version>",
        "cmake": "<resolved-version>"
      },
      "variant": "<variant>",
      "abis": ["arm64-v8a"],
      "dependenciesVerified": true,
      "artifacts": [{"type": "apk-or-aab", "sha256": "<hash>"}],
      "stages": [],
      "diagnostics": [],
      "status": "success|failed|cancelled"
    }

القيم placeholders. لا تملأ dependenciesVerified أو deviceTestPassed بقيم افتراضية.

## 21. Diagnostics: Sync وBuild وPackage وRuntime

| الفئة | أمثلة | المالك/الإجراء |
|---|---|---|
| Wrapper | distribution download/checksum/permission | Level 2/Gradle setup |
| JVM | JDK غير متوافق أو daemon crash | Toolchain resolver |
| Plugin resolution | AGP/plugin غير موجود أو repository error | plugin management |
| Dependency resolution | artifact/version/metadata conflict | dependency policy |
| Configuration | DSL أو variant أو module error | generated build logic |
| SDK | platform/build-tools/license missing | SDK resolver |
| Native configure | CMake/NDK/ABI arguments | CMake integration |
| Native compile/link | C++ compile أو unresolved symbol | مالك native target |
| Resource/Manifest | merge/AAPT2/permission error | project generator/host owner |
| DEX/R8 | bytecode/minification issue | managed code owner |
| Packaging | missing library/asset/duplicate entry | Level 2 packaging |
| Signing | keystore/identity/signature error | release security |
| Install/loader | ABI mismatch أو .so missing | Level 6 + native owners |
| Runtime | lifecycle/render/audio/asset failure | Levels 2/5/6/7 حسب السبب |

كل خطأ يجب أن يحتوي stage/task وexit code وvariant/ABI وtoolchain versions وdependency/target المتسبب إن عُرف ورسالة آمنة وlog reference وخطوات استعادة وcorrelation ID. لا تختزل كل الحالات إلى Gradle build failed.

## 22. الاختبارات والتحقق

### Wrapper وToolchain
- Wrapper files موجودة وصحيحة.
- Gradle distribution version وchecksum مطابقان.
- JDK/AGP/Gradle compatibility مثبت.
- لا يعتمد المشروع على Gradle global.
- لا توجد مسارات شخصية مطلقة.

### Configuration
- settings وplugin management سليمان.
- repositories allowlisted.
- modules وvariants المعلنة قابلة للتكوين.
- لا توجد dynamic dependencies.
- Version Catalog/lock/verification متسقة.
- Configuration Cache compatibility مختبرة إن كانت مفعلة.

### Build
- CLI Wrapper build في بيئة نظيفة.
- Debug وRelease لكل variant مدعوم.
- كل ABI معلن.
- CMake ExternalNativeBuild targets صحيحة.
- لا توجد unresolved native symbols.
- لا يعتمد البناء على Android Studio.
- Build Cache لا يغير correctness.

### Package
- APK/AAB موجود وصالح.
- package ID/version/Manifest صحيحة.
- native libraries موجودة لكل ABI وفي المسارات الصحيحة.
- لا توجد dependencies مفقودة أو مكررة.
- assets تطابق Export Manifest.
- التوقيع صحيح وهوية الشهادة متوقعة.
- R8/ProGuard لا يحذف JNI/Reflection entry points المطلوبة.
- فحص 16KB ELF/ZIP alignment حسب متطلبات Android الحالية.

### Device/runtime
- تثبيت APK أو artifact مشتق من AAB وفق مسار التوزيع.
- launch Activity/GameActivity.
- تحميل native libraries بنجاح.
- تشغيل مشهد 3D فعلي من GPlatform.
- اختبار renderer backend المعلن.
- اختبار lifecycle/input/audio/assets.
- اختبار pause/resume/surface recreation.
- جمع Logcat/tombstones عند الفشل.
- اختبار جهاز ARM64 حقيقي إلزامي قبل إعلان دعم إنتاجي لهذا المسار.

لا تخلط بين Gradle Sync وassemble وbundle وinstall وlaunch وgameplay. لكل مرحلة دليل مستقل.

## 23. CLI وAndroid Studio وبيئات البناء

يجب أن يكون Gradle Wrapper هو المسار نفسه في CLI وAndroid Studio وخدمة Level 2 وبيئة البناء الآلية المعتمدة. Android Studio يوفر IDE وSDK Manager وLogcat وDebugger وProfiler، لكنه ليس شرطاً لإنتاج Release.

أمثلة أوامر عامة:

    ./gradlew --version
    ./gradlew tasks
    ./gradlew :app:assembleDebug
    ./gradlew :app:assembleRelease
    ./gradlew :app:bundleRelease
    ./gradlew --dependency-verification strict :app:assembleRelease

أسماء المهام تتغير وفق modules وvariants والقوالب؛ يجب على Level 2 اكتشاف المهمة الصحيحة أو استخدام task contract معروف، لا افتراض أن كل مشروع يملك :app أو variant بعينه.

لا تجعل clean شرطاً لكل Export؛ فهو يهدر incremental cache وقد يخفي اعتماداً ناقصاً على outputs. استخدم clean build في اختبارات مستقلة للتحقق من نظافة البناء.

## 24. خارطة إدخال Gradle في GPlatform

### المرحلة A: جرد الوضع الحالي
- جرد قوالب Android وGradle scripts.
- تحديد Gradle/AGP/JDK/SDK/NDK/CMake baselines.
- جرد dependencies وplugins وrepositories.
- جرد CMake ExternalNativeBuild وGameActivity.
- جرد طريقة توليد Manifest وassets وsigning.

**بوابة القبول:** خريطة ملفات وإصدارات واعتماديات حقيقية، لا مشروع جديد موازٍ.

### المرحلة B: Toolchain governance
- اعتماد Toolchain Lock.
- تثبيت Wrapper distribution وchecksum.
- تحديد AGP/JDK compatibility.
- إنشاء resolver ورسائل أخطاء دقيقة.
- منع global Gradle dependency.

**بوابة القبول:** بيئة نظيفة تشغل Wrapper بالإصدارات المعتمدة.

### المرحلة C: Android project generator
- قوالب settings/build scripts/Version Catalog.
- repository policy وdependency locking/verification.
- Manifest وresources وapplication identity.
- variant/ABI matrix من مصدر حقيقة واحد.
- template versioning وExport Manifest.

**بوابة القبول:** مشروع مولد قابل للمزامنة والبناء دون مسارات مطور.

### المرحلة D: Native integration and packaging
- توصيل CMake/NDK عبر AGP ExternalNativeBuild.
- دمج GameActivity/Prefab عند اعتمادها.
- تجميع native libraries وassets.
- فحص ABI/dependencies/16KB.
- إنتاج APK/AAB.

**بوابة القبول:** artifact يحتوي native code/assets المطلوبة ويجتاز الفحوص.

### المرحلة E: Runtime and device validation
- تثبيت وتشغيل على جهاز ARM64.
- اختبار GameActivity وLevel 6 lifecycle.
- اختبار Level 5 renderer ومشهد 3D.
- اختبار Level 7 audio.
- اختبار assets/input والذاكرة.
- اختبار release artifact.

**بوابة القبول:** لعبة GPlatform فعلية تعمل، لا مجرد Android shell.

### المرحلة F: Production hardening
- dependency verification/SBOM/license review.
- signing secrets management.
- reproducibility and provenance.
- cache/configuration performance.
- crash diagnostics/symbols.
- compatibility matrix وrelease gates.

**بوابة القبول:** بناء قابل للتكرار والتشخيص وآمن الإصدار، مع دليل أجهزة.

## 25. Definition of Done: متى يصبح Gradle إنتاجياً؟

- [ ] Wrapper موجود ويستخدمه كل مسار بناء.
- [ ] Gradle/AGP/JDK/SDK/NDK/CMake versions مقفلة ومتوافقة.
- [ ] لا يوجد اعتماد على Gradle عالمي أو Android Studio للبناء.
- [ ] مشروع Android يتولد من templates versioned وقابل للنقل.
- [ ] plugin/dependency repositories مقيدة وموثوقة.
- [ ] dependencies مثبتة ومتحقق من checksums/signatures لها.
- [ ] لا توجد dynamic/SNAPSHOT dependencies في Release.
- [ ] modules وvariants تعكس احتياجات المنتج الحقيقية.
- [ ] ABI matrix مصدرها واحد ومتوافقة مع native dependencies.
- [ ] CMake/NDK integration يعمل عبر AGP ExternalNativeBuild.
- [ ] GameActivity/Level 6 host مربوطان ومختبران.
- [ ] assets المطبوخة تطابق Export Manifest.
- [ ] APK/AAB يمر بفحوص المحتوى والـ ABI وManifest.
- [ ] signing آمن ولا توجد أسرار في Git أو logs.
- [ ] symbols وmapping files محفوظة ومطابقة.
- [ ] diagnostics تحدد stage/task/variant/ABI.
- [ ] build cache/configuration cache لا يغيران correctness.
- [ ] CLI clean build وincremental build ناجحان.
- [ ] device install/launch tests ناجحة على أجهزة مستهدفة.
- [ ] مشهد 3D فعلي من GPlatform يعمل على Android.
- [ ] Audio وInput وLifecycle وAsset loading مختبرة.
- [ ] لا يعلن المنتج نجاح Export اعتماداً على Sync أو assemble وحدهما.

إذا نجح البناء ولم يختبر runtime، توصف الحالة بأنها Package built, runtime not validated، لا Production Ready.

## 26. أخطاء هندسية يجب منعها

1. الخلط بين Gradle وAGP وGradle Wrapper.
2. استخدام Gradle global بدلاً من Wrapper.
3. تحديث AGP دون تحديث Gradle/JDK المتوافقين.
4. اختيار latest أو dynamic versions في Release.
5. توزيع repository declarations في ملفات كثيرة.
6. قبول أي dependency checksum دون مراجعة.
7. تخزين signing secrets في scripts أو Git.
8. جعل Android Studio شرطاً للبناء.
9. تكرار ABI/renderer settings في Gradle وCMake وExporter بقيم متضاربة.
10. إنشاء Gradle module لكل Level دون مبرر.
11. نسخ native sources أو .so يدوياً لتجاوز ExternalNativeBuild.
12. استخدام Gradle tasks ذات inputs/outputs غير معلنة.
13. تفعيل Configuration Cache أو Build Cache مع تجاهل incompatibilities.
14. تنفيذ network/expensive work أثناء configuration.
15. إخفاء أخطاء البناء عبر continue-on-failure أو رسائل عامة.
16. اعتبار Sync أو assemble دليلاً على تشغيل اللعبة.
17. تجاهل R8/JNI/Reflection keep rules.
18. تعبئة ABI لا تدعمها كل dependencies.
19. تجاهل 16KB compatibility للمكتبات native.
20. نشر APK/AAB دون فحص التوقيع والهوية والمحتويات.

## 27. قرارات يجب تسجيلها في ADR وToolchain Lock

1. Gradle Wrapper version وdistribution checksum.
2. AGP version وcompatibility matrix.
3. JDK vendor/version/runtime selection.
4. SDK platforms وBuild Tools.
5. NDK/CMake/Ninja versions.
6. Kotlin/Java plugin versions إن وجدت.
7. plugin/dependency repository allowlist.
8. dependency locking and verification policy.
9. module boundaries وplugin conventions.
10. build types/flavors/variant matrix.
11. ABI and renderer selection source of truth.
12. GameActivity version وPrefab strategy.
13. asset packaging/compression policy.
14. R8/ProGuard policy.
15. signing/secrets management.
16. Configuration Cache/Build Cache policy.
17. build provenance/SBOM/symbol retention.
18. CI/device test matrix.

يجب ألا تتكرر هذه القرارات بقيم مختلفة بين القوالب والوثائق وExport UI.

## 28. المراجع الرسمية

- [Android Gradle build overview](https://developer.android.com/build/gradle-build-overview)
- [About the Android Gradle Plugin and compatibility](https://developer.android.com/build/releases/about-agp)
- [AGP release notes](https://developer.android.com/build/releases/gradle-plugin)
- [Java versions in Android builds](https://developer.android.com/build/jdks)
- [Configure build variants](https://developer.android.com/build/build-variants)
- [Link Gradle to native C/C++ code](https://developer.android.com/studio/projects/gradle-external-native-builds)
- [Android SDK and NDK setup](https://developer.android.com/studio/projects/install-ndk)
- [Gradle Wrapper](https://docs.gradle.org/current/userguide/gradle_wrapper.html)
- [Gradle dependency locking](https://docs.gradle.org/current/userguide/dependency_locking.html)
- [Gradle dependency verification](https://docs.gradle.org/current/userguide/dependency_verification.html)
- [Gradle Configuration Cache](https://docs.gradle.org/current/userguide/configuration_cache.html)
- [Gradle Build Cache](https://docs.gradle.org/current/userguide/build_cache.html)
- [Gradle performance guide](https://docs.gradle.org/current/userguide/performance.html)
- [GameActivity](https://developer.android.com/games/agdk/game-activity)
- [Android 16 KB page-size support](https://developer.android.com/guide/practices/page-sizes)

راجع صفحات التوافق وRelease Notes عند كل تحديث؛ أرقام الإصدارات تتغير، والأمثلة لا تستبدل baseline مختبراً داخل GPlatform.

## 29. الخلاصة التنفيذية

Gradle هو منسق بناء Android في GPlatform، وAGP هو طبقة قواعد Android التي تحول مشروع Gradle إلى APK/AAB وتربط Java/Kotlin والموارد والـ Manifest ومكتبات C/C++. المسار الاحترافي ليس مجرد build.gradle: إنه Wrapper موثوق، ومصفوفة Gradle/AGP/JDK/SDK/NDK/CMake متوافقة، واعتماديات مقفلة ومتحقق منها، وvariants مشتقة من Export Profile، وCMake integration موحد، وتوقيع آمن، وBuild Report قابل للتدقيق.

Level 2 يملك توليد المشروع وتشغيل Gradle وجمع النتائج، بينما Level 5 يملك renderer، وLevel 6 يملك Android host/runtime، وLevel 7 يملك audio backend. يجب أن تتلاقى هذه الأجزاء عبر عقود وartifacts معلنة، لا عبر scripts متشابكة أو نسخ ملفات يدوية.

**لا يصبح Gradle إنتاجياً لمجرد أن assembleRelease انتهى بنجاح.** الإنتاج يعني أن APK/AAB صحيح وموقع ومكتمل الاعتماديات والأصول، وأن المكتبات native تعمل لكل ABI معلن، وأن اللعبة الفعلية تثبت وتبدأ وتعرض مشهداً ثلاثي الأبعاد وتتعامل مع lifecycle/input/audio على أجهزة Android ممثلة، مع تقارير وأدلة قابلة لإعادة الفحص.
