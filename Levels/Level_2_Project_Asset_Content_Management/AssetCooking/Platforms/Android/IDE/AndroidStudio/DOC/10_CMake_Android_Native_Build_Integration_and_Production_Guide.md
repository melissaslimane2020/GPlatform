# CMake في Android: التكامل الهندسي والإنتاجي الشامل مع GPlatform

> **العنصر:** CMake  
> **الوصف:** إعداد وبناء مكونات المحرك الأصلية C/C++ لكل Android ABI  
> **الأهمية:** أساسي  
> **المالك التشغيلي:** Level 2 يكتشف CMake ويدير إعدادات البناء والتصدير، بينما تملك مستويات المحرك مصادرها وأهدافها ووظائفها.  
> **المسار القياسي:** Gradle/AGP `externalNativeBuild` يستدعي CMake باستخدام NDK toolchain الرسمي، ثم يعبئ المكتبات الناتجة في APK/AAB.  
> **نطاق الوثيقة:** المعمارية، التثبيت والإصدارات، CMakeLists، targets، الربط، Gradle، NDK، ABI، الاعتماديات، الاختبار، الأمن، الأداء، التشخيص، التغليف ومعايير القبول الإنتاجي.

---

## 1. الهدف: ما وظيفة CMake داخل Android Export في GPlatform؟

CMake هو نظام بناء متعدد المنصات يصف **كيف تُترجم وتُربط** مكونات C/C++: ملفات المصدر، الرؤوس، المكتبات، خيارات المترجم والـ linker، الاعتماديات، والأهداف النهائية. لا يقوم CMake بتشغيل اللعبة ولا يقدم Android APIs ولا ينشئ بمفرده تجربة Android كاملة.

في GPlatform، وظيفة CMake هي تحويل مصادر المحرك الأصلية التي تحتاجها نسخة Android إلى مكتبات قابلة للتحميل داخل عملية التطبيق، مع احترام ABI وAndroid API level وNDK وواجهات النظام والاعتماديات الخارجية.

المسار الإنتاجي المستهدف:

```text
GPlatform Project + Export Profile
              |
              v
Level 2 Android Exporter
  |-- Asset cooking and dependency closure
  |-- Toolchain resolver (SDK / NDK / CMake / JDK)
  |-- Runtime and renderer selection
  |-- Generate Android Gradle project
              |
              v
Gradle Wrapper + Android Gradle Plugin
              |
              v
       ExternalNativeBuild
              |
              v
 CMake + NDK android.toolchain.cmake
              |
              v
 Clang / Clang++ -> object files -> LLD
              |
              v
 Native shared libraries (.so), per ABI
              |
              v
 AGP packaging + Android resources + Manifest
              |
              v
             APK / AAB
              |
              v
 GameActivity / Android Host / Level 6 Runtime
              |
              v
 Level 5 Renderer + Level 7 Audio + game systems
```

**المعيار الحاسم:** نجاح CMake يعني أن أهداف native المحددة بُنيت. لا يعني وحده أن APK صالح أو أن Activity تستطيع تحميل المكتبة أو أن Vulkan يعمل أو أن اللعبة تعرض مشهداً ثلاثي الأبعاد. هذه مسؤوليات واختبارات متكاملة عبر بقية السلسلة.

## 2. ما الذي يفعله CMake وما الذي لا يفعله؟

| العنصر | المسؤولية | علاقته بـ CMake |
|---|---|---|
| CMake | تعريف targets ومصادرها واعتمادياتها وقواعد الربط | يصف بناء native |
| NDK | Clang/Clang++ وLLD وsysroot وAndroid headers/libraries | يوفر toolchain وبيئة Android |
| NDK CMake toolchain | تهيئة cross-compilation إلى Android | الملف الذي يجب استخدامه |
| Ninja | تنفيذ أوامر البناء التي يولدها CMake | backend بناء شائع |
| Gradle | تنسيق مراحل المشروع والمهام والـ variants | يشغل CMake عبر AGP |
| Android Gradle Plugin (AGP) | دمج native outputs مع مشروع Android والتعبئة | يمرر ABI وAPI level ويجمع المكتبات |
| Android SDK | Android platform وBuild Tools وADB وغيرها | يوفر بقية أدوات المشروع |
| JDK | تشغيل Gradle وAGP | ليس مترجم C++ |
| Android Studio | IDE وإدارة الأدوات وLLDB والتشخيص | واجهة للمشروع وليست شرطاً للبناء |
| GameActivity | Android activity/lifecycle/input integration للألعاب | dependency يربطها native target عند الحاجة |
| Level 2 | Exporter وToolchain resolver وGradle project generator | يحدد إعدادات التصدير ويشغل المسار |
| Level 5 | Renderer وGPU backends وshader integration | يملك كود الرسوميات وأهدافه |
| Level 6 | Android host وruntime lifecycle/input/surface | يملك نقطة دخول اللعبة وتكامل المضيف |
| Level 7 | Audio engine/backend | يملك كود الصوت وواجهات backend |
| Level 10 | Export UI وتجربة المستخدم | يعرض الإعدادات والنتائج ولا يبني native بنفسه |

لا تخلط بين CMake وNDK. CMake يستطيع بناء مشاريع كثيرة، لكنه لا يعرف Android تلقائياً بالطريقة المطلوبة لمجرد ضبط `CMAKE_SYSTEM_NAME`. Android يوفر toolchain file مخصصاً داخل NDK، ويجب استعماله.

## 3. القرار المعماري داخل GPlatform

### 3.1 مبدأ الملكية

- **Level 2** يملك خدمة Android Native Build Orchestration: اكتشاف CMake/NDK، التحقق من التوافق، تكوين build profile، توليد أو اختيار مشروع Gradle، تشغيل البناء، جمع التقارير وربط المخرجات بالتصدير.
- **Level 5** يملك مصادر renderer وواجهاته وtargets الخاصة بـ Vulkan/OpenGL ES وملفات shader ذات الصلة. لا ينقل Level 2 منطق renderer إلى CMake glue.
- **Level 6** يملك Android host وGameActivity bridge وnative entry point وربط lifecycle/input/window مع runtime.
- **Level 7** يملك audio backend ومكتباته واختباراته.
- **ملاك الأنظمة الأخرى** يحددون targets وواجهات C++ والاعتماديات التي يحتاجها Android.
- **Level 10** يرسل Export Profile إلى Level 2 ويعرض readiness ونتائج البناء والتشخيص.

CMake لا يصبح مالكاً للأنظمة لمجرد أن ملفاتها تظهر في `CMakeLists.txt`. ملفات CMake تصف كيفية بناء وحدات يملكها أصحابها.

### 3.2 حدود الاعتماد

يجب أن تتجه الاعتماديات نحو واجهات عامة مستقرة، لا نحو ملفات داخلية عشوائية:

- يمنع أن يقرأ Level 2 private headers من Level 5 أو Level 6 لبناء قائمة المصادر.
- يمنع أن يكرر Android CMake تعريف نواة المحرك إذا كان هناك target أصلي قائم يمكن إعادة استخدامه.
- يمنع أن يضيف كل Level خيارات compiler عامة تؤثر على جميع targets دون عقد موحد.
- يمنع أن يعتمد Android host على تفاصيل تنفيذ renderer الداخلية.
- يمنع أن تملك طبقتان مختلفتان نقطة دخول أو game loop متنافسة.
- يجب أن يكون لكل target مالك، ومصادر، وواجهات عامة، واعتماديات معلنة، واختبارات.

### 3.3 لا تنشئ شجرة محرك ثانية

قبل إضافة Android targets، يجب جرد CMake root الحالي في المستودع، والبحث عن:
- ملفات `CMakeLists.txt` وملفات `.cmake`.
- targets الموجودة فعلياً وأسماؤها وأنواعها.
- إعدادات C/C++ standards والـ warnings.
- خيارات المنصات والـ renderer.
- third-party dependencies وطرق جلبها.
- خيارات بناء الاختبارات والأدوات.
- افتراضات desktop مثل Win32 أو DirectX أو مسارات النظام.
- أي تعريفات مسبقة للـ asset/runtime/renderer.

إن كان للمحرك root CMake project، أضف Android كمنصة/target configuration داخل البنية القائمة. لا تنشئ نسخة Android موازية تعيد نسخ قائمة ملفات المحرك وتنفصل عنها مع الوقت. إن كانت البنية الحالية غير قابلة لإعادة الاستخدام، صمم refactor تدريجياً مع الحفاظ على targets الحالية واختبارها.

## 4. تثبيت CMake واكتشافه وإدارة إصداراته

### 4.1 مكان التثبيت

يمكن تثبيت CMake عبر Android SDK Manager ضمن:

```text
<ANDROID_SDK_ROOT>/cmake/<CMAKE_VERSION>/
  bin/cmake
  bin/ninja
```

وقد يثبت المطور CMake مستقلاً خارج SDK. يجب أن يسمح resolver بمسارات متعددة، لكنه لا يخلط ملفات تنفيذ من تثبيتات مختلفة.

لا ترفع CMake أو Ninja binaries إلى Git، ولا تنسخ SDK/NDK إلى source tree. يجب أن تبقى أدوات البناء مثبتة خارج المستودع، بينما تحفظ متطلبات المشروع وإصداراته في ملفات version lock أو Gradle configuration.

### 4.2 تثبيت الإصدار

في Gradle يحدد إصدار CMake في إعداد `externalNativeBuild.cmake.version`، ويحدد NDK في `ndkVersion`. يجب أن تكون هذه القيم دقيقة ومختبرة ومتوافقة مع AGP وGradle وJDK وNDK.

مثال توضيحي:

```kotlin
android {
    ndkVersion = "<PINNED_NDK_VERSION>"

    externalNativeBuild {
        cmake {
            path = file("../AndroidNative/CMakeLists.txt")
            version = "<PINNED_CMAKE_VERSION>"
        }
    }
}
```

القيم بين الأقواس placeholders وليست إصدارات معتمدة للمشروع. لا تستخدم `latest` أو اختياراً تلقائياً غير مسجل في Release build.

يجب أن يسجل Toolchain Lock:
- إصدار CMake الكامل.
- مصدر التثبيت ومساره المحلول محلياً.
- إصدار Ninja المستخدم.
- إصدار NDK الكامل.
- إصدار AGP وGradle Wrapper وJDK.
- قائمة Android SDK Platforms وBuild Tools المطلوبة.
- ABI matrix وminSdk.
- host OS/architecture.
- نتيجة smoke test لكل توليفة معتمدة.
- تاريخ اعتماد التوليفة وأي قيود معروفة.

### 4.3 Resolver احترافي

يجب أن يتحقق Level 2 من:
1. وجود CMake executable فعلي وقابل للتنفيذ.
2. تشغيل `cmake --version` ومطابقة الإصدار المطلوب.
3. وجود Ninja إن كان generator المعتمد هو Ninja.
4. وجود NDK directory المحدد من `ndkVersion`.
5. وجود `<NDK>/build/cmake/android.toolchain.cmake`.
6. وجود compiler وlinker وsysroot للـ host/ABI المطلوبين.
7. توافق إصدارات CMake وNDK وAGP وفق مصفوفة المشروع.
8. أن مسارات الأدوات كلها من SDK/NDK/toolchain المتوقعة، لا من نسخ متضاربة في PATH.
9. قابلية إنشاء build directory وكتابة cache وقراءة المصادر.
10. أن تراخيص SDK/NDK المطلوبة مقبولة، دون قبولها نيابة عن المستخدم.

يجب أن يعرض تقريراً يميز بين:
- `Ready`: كل المتطلبات الضرورية موجودة ومتوافقة.
- `Missing`: حزمة أو ملف مفقود.
- `VersionMismatch`: إصدار غير مطابق للقفل.
- `UnsupportedHost`: لا توجد أدوات host مناسبة.
- `LicenseRequired`: يلزم قبول الترخيص من المستخدم.
- `ConfigurationError`: مسار أو إعداد متعارض.
- `BuildFailure`: الأدوات موجودة لكن configure/compile/link فشل.

لا تعتبر وجود مجلد باسم CMake دليلاً على صلاحية الأداة. اختبر الملف التنفيذي وإصداره.

## 5. بنية CMakeLists.txt الاحترافية

### 5.1 ملف الجذر

يجب أن يصف ملف CMake الجذر المشروع واللغات والأهداف، ثم يستدعي وحدات فرعية واضحة. مثال هيكلي توضيحي:

```cmake
cmake_minimum_required(VERSION 3.22)

project(GPlatform LANGUAGES C CXX)

include(cmake/GPlatformOptions.cmake)
include(cmake/GPlatformWarnings.cmake)

add_subdirectory(Engine/Core)
add_subdirectory(Engine/Runtime)
add_subdirectory(Engine/Rendering)
add_subdirectory(Engine/Audio)

if(ANDROID)
    add_subdirectory(Platforms/Android)
endif()
```

هذا نموذج تنظيمي فقط. يجب أن يتوافق الحد الأدنى لـ CMake مع النسخة المختارة فعلياً، وأن تتطابق أسماء المسارات مع بنية المستودع الحقيقية. لا تضف `add_subdirectory` لمسار غير موجود، ولا تعرّف targets افتراضية لإخفاء غياب المكونات.

### 5.2 Android-specific directory

عند الحاجة إلى glue خاص بالمنصة، يمكن أن تكون البنية مثلاً:

```text
Platforms/Android/
  CMakeLists.txt
  src/
    android_entry.cpp
    game_activity_bridge.cpp
  include/
  cmake/
    AndroidPlatformOptions.cmake
    AndroidLinkOptions.cmake
```

يحتوي هذا الجزء على تكامل Android فقط. لا تنقل إليه مصادر المحرك العامة لمجرد تسهيل البناء. يجب أن تبقى ملفات Level 5/6/7 في ملكية مستوياتها وأن تستهلك عبر targets وواجهات محددة.

### 5.3 تعريف target

مثال عام لمكتبة Android مشتركة:

```cmake
add_library(gplatform_android SHARED
    src/android_entry.cpp
    src/game_activity_bridge.cpp
)

target_compile_features(gplatform_android PRIVATE cxx_std_20)

target_include_directories(gplatform_android
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

target_link_libraries(gplatform_android
    PRIVATE
        gplatform_runtime
        android
        log
)
```

الأسماء هنا أمثلة توضيحية. يجب ربط target بالمكتبات الحقيقية الموجودة، وعدم إنشاء `gplatform_runtime` وهمي أو افتراض أن جميع الوحدات shared libraries.

### 5.4 قواعد target-scoped

استخدم:
- `target_sources` لإضافة مصادر target بعينه.
- `target_include_directories` لتحديد الرؤوس العامة والخاصة.
- `target_compile_definitions` لتعريفات compile المحددة.
- `target_compile_features` لمتطلبات لغة C/C++.
- `target_compile_options` لخيارات compiler.
- `target_link_options` لخيارات linker.
- `target_link_libraries` للاعتماديات.
- `PRIVATE` و`PUBLIC` و`INTERFACE` بدقة.

تجنب `include_directories()` و`add_definitions()` و`link_libraries()` على النطاق العام إلا لسبب موثق. الخيارات العامة تتسرب إلى targets أخرى وتخلق أخطاء يصعب تتبعها.

### 5.5 الفصل بين Debug وRelease

استخدم generator expressions أو إعدادات CMake/Gradle الرسمية لتخصيص إعدادات البناء حسب configuration. لا تضع `-O3` أو `-DNDEBUG` في كل الحالات. يجب أن يبقى Debug قابلاً للتصحيح، وأن يستخدم Release إعدادات الأداء والتحقق المناسبة، وأن يكون RelWithDebInfo متاحاً حيث يحتاج الفريق إلى symbols.

لا تستخدم `CMAKE_BUILD_TYPE` باعتباره آلية وحيدة عند استخدام multi-config generator. Gradle/AGP يديران build variants، لذلك يجب اختبار التكوين النهائي الذي يولده AGP.

## 6. NDK Toolchain: الطريقة الصحيحة للترجمة إلى Android

### 6.1 ملف toolchain الرسمي

المسار:

```text
<ANDROID_NDK>/build/cmake/android.toolchain.cmake
```

هذا الملف يهيئ CMake للترجمة المتقاطعة إلى Android، بما في ذلك compiler وsysroot وplatform libraries وABI. توثيق Android يوصي به ويحذر من الاعتماد على CMake built-in Android support بسبب اختلافات السلوك وعدم اختبار هذا المسار.

عند استخدام Gradle `externalNativeBuild`، يقوم AGP بإعداد NDK toolchain وتمرير المعاملات المطلوبة تلقائياً. لا تضع toolchain path ثابتاً في `CMakeLists.txt` ولا تكرر إعدادات ABI/API التي يديرها AGP.

عند تشغيل CMake مباشرة خارج Gradle، مرر الملف صراحة:

```bash
cmake -S . -B build/android-arm64-release \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM=android-<MIN_SDK_API> \
  -DCMAKE_BUILD_TYPE=Release
```

هذا الأمر مثال مستقل. في مشروع Gradle لا تنفذ مساراً ثانياً موازياً دون حاجة، حتى لا تختلف خيارات البناء والتعبئة عن المشروع الرسمي.

### 6.2 معاملات Android المهمة

| المعامل | المعنى | إدارة Gradle |
|---|---|---|
| `ANDROID_ABI` | ABI المستهدف | يمرره AGP حسب ABI filters/variant |
| `ANDROID_PLATFORM` | أقل Android API يبنى له native code | يطابق minSdk ويضبطه AGP |
| `ANDROID_NDK` | مسار NDK | يحدده AGP/بيئة البناء |
| `CMAKE_TOOLCHAIN_FILE` | ملف toolchain | يختاره AGP تلقائياً |
| `ANDROID_STL` | سياسة C++ runtime | يجب توحيدها والتحقق منها |
| `CMAKE_BUILD_TYPE` | نوع configuration في build مستقل | Gradle يدير variants عند استخدام AGP |

لا تضع `ANDROID_ABI` أو `ANDROID_PLATFORM` في `CMakeLists.txt` كقيم ثابتة؛ فهي تختلف بين التصديرات وABIs وminSdk. كما لا تفرض قيمة API أعلى من minSdk دون قرار معماري واضح.

### 6.3 CMake cache

CMake يحتفظ بقرارات configure في `CMakeCache.txt`. لا تشارك cache بين:
- ABI مختلف.
- NDK مختلف.
- CMake toolchain مختلف.
- API level مختلف.
- Debug وRelease إذا كانت الإعدادات تؤثر في الناتج.
- مصدر مشروع مختلف أو generator مختلف.

عند تغيير toolchain أو ABI أو NDK يجب إعادة configure في مجلد بناء مستقل أو حذف cache بطريقة آمنة. لا تعدل cache آلياً لإجبار configure على النجاح.

## 7. Gradle وAGP: الربط الرسمي مع CMake

### 7.1 ExternalNativeBuild

Gradle هو منسق بناء Android، وAGP يربط CMake بمشروع التطبيق. الإعداد يتكون عادة من:
1. تحديد مسار `CMakeLists.txt` وإصدار CMake داخل `android.externalNativeBuild`.
2. تحديد إعدادات native الإضافية داخل `defaultConfig.externalNativeBuild.cmake` عند الحاجة.
3. تحديد NDK version.
4. تحديد ABI filters وسياسة variants.
5. ترك AGP ينشئ أوامر CMake لكل ABI وbuild type ويجمع المكتبات الناتجة.

مثال Kotlin DSL:

```kotlin
android {
    ndkVersion = "<PINNED_NDK_VERSION>"

    defaultConfig {
        minSdk = <MIN_SUPPORTED_API>

        ndk {
            abiFilters += listOf("arm64-v8a", "x86_64")
        }

        externalNativeBuild {
            cmake {
                cppFlags += listOf("-std=c++20")
            }
        }
    }

    externalNativeBuild {
        cmake {
            path = file("../AndroidNative/CMakeLists.txt")
            version = "<PINNED_CMAKE_VERSION>"
        }
    }
}
```

هذا مثال توضيحي، ويجب أن تتوافق قيمه مع Gradle/AGP baseline الفعلي للمشروع. لا تنسخ قيم placeholders كما هي. لا تضف `-DANDROID_ABI` أو `-DANDROID_PLATFORM` إلى arguments في Gradle لأن AGP يمررها تلقائياً وفق الإعدادات.

### 7.2 مصدر حقيقة واحد

يجب أن يأتي NDK/CMake versions وABI list وminSdk وrenderer selection من Export Profile/Toolchain Lock واحد، ثم تُشتق منها:
- إعدادات Gradle.
- معاملات CMake.
- manifest التصدير.
- تقرير البناء.
- قائمة المكتبات المتوقعة.
- اختبارات القبول.

تجنب نسخ القيم نفسها في عدة ملفات يحررها المستخدم يدوياً. عند توليد Gradle files، يجب أن تكون القيم deterministic وقابلة للمقارنة.

### 7.3 Build variants

يجب أن تكون native configuration متوافقة مع:
- Debug.
- Profile/RelWithDebInfo إذا كانت سياسة المشروع تستخدمه.
- Release.
- Product flavors إن وجدت.

لا تسمح بأن يبني Gradle Java/Kotlin من flavor بينما يستخدم CMake تعريفات أو مكتبات flavor آخر. إذا كانت هناك ميزات native اختيارية، اربطها صراحة بvariant/feature profile، واختبر كل تركيبة مدعومة.

### 7.4 مكان المخرجات

AGP يدير مسارات intermediates ونسخ المكتبات إلى package. لا تنسخ ملفات `.so` يدوياً إلى مجلدات عشوائية بعد البناء ولا تجعل Gradle وCMake يتنافسان على الملف نفسه. استخدم CMake target outputs وAGP packaging model، واجعل Exporter يقرأ artifact manifest أو تقارير AGP بدلاً من تخمين أسماء المجلدات.

## 8. ABI matrix وإنتاج المكتبات

### 8.1 ABIs

أهم Android ABIs:

| ABI | الهدف |
|---|---|
| `arm64-v8a` | أجهزة ARM64 الحديثة، وهو هدف إنتاج رئيسي شائع |
| `armeabi-v7a` | أجهزة ARM 32-bit عند وجود سياسة دعم تتطلبه |
| `x86_64` | محاكيات وأجهزة متوافقة، ومفيد لاختبارات CI |
| `x86` | بيئات قديمة، لا يضاف دون حاجة مثبتة |

لا تعلن ABI لمجرد أن CMake يستطيع محاولة بنائه. يجب أن تتوفر جميع المكتبات والاعتماديات الثنائية لنفس ABI، وأن تمر اختبارات التشغيل عليه.

### 8.2 بناء ABI واحد لكل build مستقل

عند تشغيل CMake مباشرة، يبني invocation واحد ABI واحداً. أنشئ مجلد بناء منفصلاً لكل ABI:

```text
build/
  android/
    arm64-v8a/
      Debug/
      Release/
    x86_64/
      Debug/
      Release/
```

مع AGP، ينشئ نظام البناء مجلدات intermediates الخاصة به. لا تنشئ build directory موحداً يخلط معماريات مختلفة.

### 8.3 توافق ABI عبر الاعتماديات

لكل target وdependency سجل:
- ABIs المدعومة.
- نوع المكتبة: STATIC أو SHARED أو INTERFACE أو IMPORTED.
- مصدرها وإصدارها وترخيصها.
- compiler/NDK compatibility إن كانت binary.
- C++ runtime assumptions.
- symbol/API requirements.
- 16 KB page-size compatibility.

يجب أن يفشل التصدير مبكراً إذا كانت dependency مطلوبة مفقودة لABI معين. لا تتجاهلها أو تحذف target بصمت ثم تنتج APK ناقصاً.

## 9. تنظيم Targets وواجهات الربط بين مستويات المحرك

### 9.1 أنواع targets

- `STATIC`: كود يدمج داخل مكتبة أخرى، مناسب لوحدات لا تحتاج تحميلًا مستقلاً.
- `SHARED`: مكتبة ديناميكية تنتج عادة `.so` وتحمّلها Android runtime.
- `OBJECT`: object files قابلة لإعادة الاستخدام داخل targets أخرى.
- `INTERFACE`: إعدادات وواجهات compile/link لا تنتج binary.
- `IMPORTED`: dependency binary موجودة مسبقاً، ويجب تعريفها لكل ABI بدقة.

لا تجعل كل Level مكتبة SHARED افتراضياً. اختر النوع بناء على دورة الحياة وحدود API والتحميل والاعتماديات.

### 9.2 حدود ABI مستقرة

عند عبور حدود shared libraries أو JNI، فضّل C ABI أو opaque handles بدلاً من كشف C++ classes وSTL containers وexceptions عبر حدود ثنائية مستقلة. يجب أن تكون قواعد ownership وallocation/free واضحة، وألا تحرر ذاكرة في runtime مختلف عن الذي خصصها.

### 9.3 JNI

إذا استُخدم JNI:
- اجعل bridge رفيعاً ومحصوراً في Android host.
- لا تضع منطق اللعبة أو renderer في JNI methods.
- تحقق من أسماء الحزم والتواقيع وR8/ProGuard keep rules عند الحاجة.
- لا تحتفظ بـ `JNIEnv*` بين threads.
- احترم attach/detach وقواعد local/global references.
- لا تمرر pointers خاماً إلى Java دون عقد lifetime واضح.
- اختبر exception propagation وthreading وclass-loader behavior.

إذا استخدم GameActivity مسار native entry مختلفاً، اتبع تكامل الإصدار الرسمي ولا تضف JNI bridge مكرراً بلا حاجة.

## 10. الربط مع GameActivity وLevel 6

GameActivity dependency مستقلة عن NDK وCMake. إذا كان المشروع يعتمد GameActivity:
1. يحدد Gradle نسخة AAR المعتمدة.
2. يفعل Prefab وفق تعليمات إصدار GameActivity.
3. يتيح CMake package/targets التي توفرها dependency.
4. يربط Android host target بالهدف الصحيح.
5. يطابق Manifest وActivity class وnative library loading.
6. يربط callbacks مع Level 6 AndroidGameRuntime.
7. يتحقق من أن المكتبة المعبأة هي المكتبة التي يطلب المضيف تحميلها.

مثال تصوري فقط، لأن اسم package/target يتوقف على إصدار dependency وطريقة دمجها:

```cmake
find_package(game-activity REQUIRED CONFIG)

target_link_libraries(gplatform_android
    PRIVATE
        game-activity::game-activity_static
)
```

لا تستخدم اسم target افتراضياً قبل مراجعة Prefab metadata للنسخة المختارة. يجب أن يكون هناك integration واحد واضح، وألا تخلط NativeActivity glue القديم مع GameActivity بطريقة متضاربة.

Level 6 يملك lifecycle وinput وsurface handoff وبدء/إيقاف جلسة اللعبة. CMake يبني الجسر فقط، ولا يقرر سلوك دورة الحياة.

## 11. التكامل مع Level 5 Renderer

CMake مسؤول عن ترجمة وربط renderer backend، لا عن تشغيل GPU أو اختيار جهاز الرسوميات وقت التشغيل.

يجب أن يوفر Level 5 targets واضحة، مثلاً حسب البنية الفعلية:
- renderer core المشترك.
- Vulkan Android backend.
- OpenGL ES/EGL fallback.
- shader/resource support.
- platform surface integration.

قواعد مهمة:
- لا تربط Vulkan أو GLES libraries على كل منصة دون conditional platform logic.
- لا تفترض وجود Vulkan feature/extension على كل جهاز.
- لا تجعل compile-time availability بديلاً عن runtime capability detection.
- لا تجعل اختيار backend في CMake هو الاختيار النهائي للجهاز؛ CMake يحدد ما بُني، وLevel 5/6 يحددان ما يمكن تشغيله.
- لا تخلط DirectX/Win32 sources مع Android target.
- تحقق من أن shader compiler/artifacts متوافقة مع renderer والـ GPU feature tier.
- اختبر إنشاء/destroy surface وإعادة إنشاء swapchain بعد pause/resume وتغير surface.

ينبغي أن يعكس Export Profile renderer capabilities المطلوبة، وأن يضمن Level 2 أن كل native backend مطلوب موجود في binary set، بينما يبقى قرار runtime مبنياً على capabilities الفعلية.

## 12. التكامل مع Level 7 Audio

CMake يربط audio backend بالاعتماديات الصحيحة، لكن Level 7 يملك mixer وDSP وaudio lifecycle. يجب:
- تحديد Android audio API أو مكتبة AGDK المختارة بناء على متطلبات latency والميزات.
- تثبيت نسخة dependency ومصدرها وترخيصها.
- منع إدخال backend desktop غير صالح على Android.
- ضبط thread priorities وbuffer configuration في runtime، لا عبر خيارات CMake وحدها.
- التحقق من sample rate وbuffer size وunderruns وresume بعد فقدان focus.
- اختبار الصوت أثناء الضغط الرسومي وعند suspend/resume.
- ضمان أن كل ABI المطلوب له dependency binary متوافقة.

لا تضف Oboe أو أي مكتبة أخرى لمجرد توفرها؛ يجب أن يقابل كل dependency قراراً واختباراً.

## 13. الاعتماديات الخارجية وإدارة سلسلة التوريد

### 13.1 طرق الدمج

قد تدمج dependency عن طريق:
- CMake target مصدره داخل المستودع.
- FetchContent عند السماح الصريح بالتنزيل وإدارة النسخة.
- package manager مع lockfile موثوق.
- Prefab package من Maven/AGP.
- مكتبة prebuilt معرفة كـ IMPORTED target.

اختر طريقة موحدة لكل فئة. لا تخلط تنزيلات غير مثبتة بإصدارات متغيرة داخل Release build.

### 13.2 FetchContent

إذا استُخدم FetchContent:
- ثبت commit/tag لا branch متحركاً.
- استخدم hash/checksum حيث ينطبق.
- لا تسمح بتنزيل غير متوقع أثناء build معزول أو release.
- راجع license وsecurity advisories.
- اجعل المصادر متاحة في بيئة CI reproducible.
- لا تمرر أسراراً أو tokens ضمن CMake cache أو logs.

### 13.3 مكتبات prebuilt

عند استخدام `.so` أو `.a` جاهزة:
- أنشئ IMPORTED target محدداً.
- عيّن location لكل ABI.
- تحقق من ELF machine type وneeded libraries وsymbols.
- تحقق من NDK/STL compatibility.
- تحقق من 16 KB alignment لكل shared object.
- احتفظ بالمصدر والإصدار والترخيص وhash.
- لا تستخدم مكتبة host desktop بالخطأ.
- لا تخلط نسخ libc++ أو C++ ABI غير المتوافقة.

### 13.4 Prefab

Prefab وسيلة لتوزيع native libraries وheaders ضمن Android ecosystem. عند استعماله يجب التحقق من package metadata وABIs المتاحة والـ CMake target names. لا تفترض أن وجود AAR يعني أن كل ABI موجود أو أن كل targets جاهزة.

## 14. C++ runtime وCompiler policy

يجب أن تكون سياسة C++ موحدة بين مكتبات المحرك والاعتماديات:
- C++ language standard واحد معتمد أو standards متوافقة ومعلنة.
- compiler warnings policy واضحة.
- exceptions وRTTI قرار صريح لكل target.
- libc++ strategy متوافقة مع شكل المكتبات.
- عدم تمرير C++ STL objects عبر ABI boundaries مستقلة دون ضمان توافق.
- عدم خلط debug/release runtime artifacts.
- توثيق أي compiler flags غير افتراضية وسببها.

استخدم target-scoped options. لا تضع `-fno-exceptions` أو `-fno-rtti` أو flags تؤثر على ABI في إعداد عالمي دون تحليل أثرها على جميع الوحدات والاعتماديات.

## 15. توافق صفحات الذاكرة 16 KB

دعم 16 KB ليس فحصاً شكلياً لنسخة NDK. يجب فحص كل shared library داخل APK/AAB، بما فيها third-party dependencies.

المتطلبات العملية:
1. مراجعة إرشادات Android الرسمية الحالية.
2. استخدام linker options المناسبة عندما تتطلبها toolchain/target، مثل max page size بقيمة 16 KB في الحالات المحددة رسمياً.
3. عدم افتراض أن حجم الصفحة ثابت وقت compile؛ استخدم استعلام runtime مثل `getpagesize()` عند الحاجة.
4. تجنب افتراضات ثابتة في allocator أو memory mapping أو alignment.
5. فحص ELF LOAD segment alignment لجميع ملفات `.so`.
6. فحص توافق APK zip alignment بحسب أدوات Android الرسمية.
7. اختبار التطبيق على جهاز أو محاكي بصفحات 16 KB.
8. فحص مكتبات الطرف الثالث، لا مكتبات GPlatform فقط.

لا تضف linker flags عشوائياً إلى كل ABI أو كل NDK version. اجعل سياسة 16 KB target-specific ومختبرة، واحتفظ بتقرير يبين كل مكتبة ونتيجة فحصها.

## 16. الأمان وجودة البناء

### 16.1 سلامة المدخلات

- لا تمرر نصوصاً من المستخدم مباشرة إلى shell command.
- استخدم process argument arrays عند استدعاء CMake/Gradle.
- تحقق من المسارات canonicalized وحدودها.
- امنع path traversal في مسارات المصادر والمخرجات.
- لا تشغل CMake scripts من مشروع غير موثوق دون تحذير/عزل.
- لا تسمح بأن يستبدل ملف مصدر أو toolchain أثناء عملية البناء دون اكتشاف ذلك.

### 16.2 الأسرار

لا تخزن signing keys أو passwords أو access tokens في CMakeLists أو CMakeCache أو Gradle files أو build logs. CMake لا ينبغي أن يكون قناة تمرير أسرار توقيع التطبيق.

### 16.3 خيارات compiler/linker

- لا تستخدم `-Werror` عالمياً دون خطة للتبعيات الخارجية.
- ارفع مستوى التحذيرات تدريجياً على targets التي يملكها GPlatform.
- راجع stack protector وFORTIFY وvisibility وLTO حسب دعم toolchain والاختبارات.
- لا تفعّل LTO أو stripping بطريقة تمنع التشخيص أو تسبب مشاكل linker دون قياس.
- افصل symbols عن Release artifacts المنشورة مع الاحتفاظ بها في symbol archive خاص.

### 16.4 قابلية إعادة الإنتاج

سجل:
- commit SHA لمصدر GPlatform.
- export profile hash.
- NDK/CMake/Ninja/AGP/Gradle/JDK versions.
- ABI وAPI level وbuild variant.
- dependency lock/hash.
- compiler/linker flags.
- artifact hashes.
- build environment identity.

يجب أن تكون مخرجات البناء متوقعة قدر الإمكان، وأن تكون الاختلافات البيئية معروفة وقابلة للتشخيص.

## 17. الأداء: وقت البناء وحجم binary وأداء اللعبة

### 17.1 وقت البناء

- استخدم Ninja عند اعتماده.
- تجنب إعادة configure بلا داعٍ.
- افصل build cache لكل ABI/configuration/toolchain.
- استخدم ccache/sccache فقط بعد التحقق من دعم البيئة وموثوقية cache keys.
- لا تسمح بأن تؤدي تغييرات ملف غير متعلق إلى إعادة بناء المحرك كله.
- قس وقت configure وcompile وlink كلٌ على حدة.

### 17.2 حجم التطبيق

- لا تبنِ ABIs غير مطلوبة.
- استخدم App Bundle أو ABI splits حسب سياسة التوزيع.
- افحص native dependency closure.
- راجع static linking وdead stripping وLTO مع الاحتفاظ بقابلية التصحيح.
- لا تحذف symbols قبل حفظ نسخة مطابقة.
- افحص حجم كل مكتبة وتغيره بين الإصدارات.

### 17.3 أداء اللعبة

CMake لا يحسن frame time تلقائياً. الأداء الفعلي يتطلب profiling على الأجهزة:
- CPU frame time وGPU frame time.
- allocations وmemory pressure.
- startup time وasset loading.
- audio latency/underruns.
- thermal throttling.
- frame pacing.
- shader compilation/stutter.

يجب أن يربط build report كل binary بملف symbols وbuild ID حتى يمكن تحليل الأعطال والأداء بعد البناء.

## 18. الاختبارات والتحقق

لا يكفي أن ينتهي أمر CMake برمز نجاح. يجب تقسيم الاختبار إلى طبقات:

### 18.1 Configure tests
- كل ABI مدعوم.
- كل build configuration مدعوم.
- NDK/CMake versions المقفلة.
- عدم وجود مسارات مطور مطلقة داخل generated project.
- عدم وجود dependency ناقصة أو target غير معروف.

### 18.2 Compile/link tests
- بناء كل native target.
- فحص unresolved symbols.
- فحص dynamic dependencies.
- فحص architecture/machine type.
- فحص C++ runtime.
- فحص warnings الجديدة على كود GPlatform.

### 18.3 Packaging tests
- وجود المكتبات المتوقعة تحت `lib/<abi>/`.
- عدم وجود مكتبات ABI خاطئة أو مكررة.
- تطابق اسم المكتبة مع native loader/Activity.
- فحص Manifest وminSdk.
- فحص 16 KB ELF/ZIP alignment.
- فحص APK/AAB وتوقيعه.

### 18.4 Device/runtime tests
- تثبيت وتشغيل على جهاز ARM64 حقيقي.
- تشغيل محاكي ABI مدعوم لأغراض الاختبار.
- تحميل native library دون linker errors.
- GameActivity startup.
- lifecycle pause/resume/destroy/recreate.
- input/touch/controller حسب الميزات.
- إنشاء graphics surface وrenderer.
- تشغيل مشهد 3D فعلي من GPlatform.
- audio playback أثناء rendering.
- asset loading من package/storage.
- اختبار فقدان/استعادة surface وmemory pressure.
- crash/log collection.

### 18.5 مصفوفة الاختبار

| المحور | الحد الأدنى من الدليل |
|---|---|
| CMake | configure + build logs لكل ABI/configuration |
| NDK | إصدار مقفل ومسار toolchain موثق |
| ABI | مكتبة صحيحة لكل ABI معلن |
| Gradle | CLI build من Gradle Wrapper دون Android Studio |
| Packaging | APK/AAB مفحوص ومحتوياته صحيحة |
| Loader | تحميل المكتبة بنجاح على Android |
| Runtime | بدء Level 6 game session |
| Renderer | مشهد 3D فعلي عبر backend معلن |
| Audio | اختبار backend على جهاز |
| 16 KB | تقرير ELF alignment واختبار تشغيل |
| Diagnostics | symbols وbuild IDs وتقارير قابلة للربط |

## 19. التشخيص وAndroid Studio

### 19.1 CMake build logs

عند استخدام AGP، يحتفظ المشروع بمعلومات أوامر CMake الفعلية ضمن مجلدات `.cxx`، ومنها ملفات مثل `build_command.txt` بحسب إصدار AGP. هذه المعلومات مهمة لمعرفة:
- CMake executable الفعلي.
- NDK/toolchain path.
- ABI وAPI platform.
- generator وNinja path.
- build directory.
- flags التي مررها AGP.

لا تعدل هذه الملفات المولدة يدوياً؛ استخدمها للتشخيص فقط.

### 19.2 LLDB وsymbols

- احتفظ برموز Debug/RelWithDebInfo المطابقة.
- اربط symbols بالـ build ID والـ artifact hash.
- تأكد من أن symbols تخص نفس binary الذي أنتج crash.
- اجمع tombstones وLogcat عند الحاجة.
- لا ترفع رموزاً أو سجلات حساسة دون مراجعة سياسة الخصوصية.
- اختبر native debugger على الجهاز المستهدف، لا على المحاكي فقط.

### 19.3 رسائل خطأ عملية

يجب أن تحدد رسائل GPlatform سبب الفشل والمرحلة:
- CMake غير موجود أو الإصدار خاطئ.
- NDK toolchain file غير موجود.
- ABI غير مدعوم من dependency.
- CMake configure فشل بسبب target/source path.
- compiler error مع الملف والسطر.
- linker error مع symbol والمكتبة المطلوبة.
- native library مفقودة من APK.
- Android loader رفض ABI أو dependency.
- فشل runtime بعد تحميل المكتبة.

لا تختزل كل ذلك إلى "Android build failed".

## 20. Build orchestration داخل Level 2

يجب أن تنفذ خدمة Android Native Build Orchestrator التسلسل التالي:

1. استلام Export Profile وproject revision.
2. التحقق من صحة profile والـ renderer/runtime features.
3. حساب dependency closure للأصول والمكتبات.
4. تشغيل Toolchain Resolver والتحقق من SDK/NDK/CMake/JDK/Gradle/AGP.
5. مطابقة ABI matrix مع كل dependencies.
6. توليد Gradle project من template versioned.
7. ربط CMake root الموجود أو Android CMake integration دون نسخ مصادر المحرك.
8. إنشاء build invocation محدد لكل variant/ABI عبر Gradle.
9. مراقبة العملية وجمع stdout/stderr وexit code ومدة كل مرحلة.
10. استخراج native artifacts من مخرجات AGP الموثقة.
11. فحص أسماء المكتبات وABI/ELF/dependencies/16 KB.
12. تشغيل packaging validation.
13. إنشاء APK/AAB وإرفاق report وhashes.
14. إرجاع نتيجة typed إلى Level 10 وعرضها للمستخدم.

يجب أن تكون العملية قابلة للإلغاء، وألا تترك عمليات compiler معلقة، وألا تحذف ملفات مصدر المستخدم أو مخرجات تصدير أخرى. كما يجب أن تفصل build workspace لكل عملية أو project revision لتجنب تداخل عمليات البناء المتزامنة.

### 20.1 عقد Build Report

نموذج توضيحي:

```json
{
  "schemaVersion": 1,
  "platform": "android",
  "sourceRevision": "<git-commit>",
  "profileId": "<export-profile-id>",
  "toolchain": {
    "cmake": "<resolved-version>",
    "ninja": "<resolved-version>",
    "ndk": "<resolved-version>",
    "agp": "<resolved-version>",
    "gradle": "<resolved-version>",
    "jdk": "<resolved-version>"
  },
  "variant": "release",
  "abis": ["arm64-v8a"],
  "nativeArtifacts": [
    {
      "name": "lib<actual-library>.so",
      "abi": "arm64-v8a",
      "sha256": "<artifact-hash>",
      "elfValidated": true,
      "pageSize16kValidated": true
    }
  ],
  "stages": [],
  "diagnostics": [],
  "status": "success|failed|cancelled"
}
```

الأسماء والقيم placeholders. يجب أن تأتي أسماء المكتبات من artifacts الفعلية، لا من افتراضات أو hard-coded list غير متزامنة مع targets.

## 21. التفاعل مع بقية مستويات GPlatform

| المستوى/العنصر | ما يقدمه لـ CMake | ما يتلقاه من CMake/build pipeline |
|---|---|---|
| Level 2 AssetCooking/Exporter | export profile، assets manifest، dependency graph، ABI/toolchain policy | native artifacts، build report، errors، hashes |
| Android SDK | platform/build tools metadata | لا يعتمد عليه CMake مباشرة إلا عبر تكامل AGP |
| Android NDK | compiler/sysroot/toolchain/system libraries | native binaries لكل ABI |
| Gradle/AGP | variants، minSdk، ABI filters، project model | native build outputs وdependency metadata |
| Level 5 Rendering | renderer sources/targets/shader requirements | Android renderer libraries وlink status |
| Level 6 Runtime | host sources وentry point وGameActivity contract | host library قابلة للتحميل |
| Level 7 Audio | audio backend sources/dependencies | audio native code مدمج ومتوافق |
| GameActivity/Prefab | AAR metadata وCMake targets | native bridge linked مع المكتبة المناسبة |
| Android Studio | مشروع Gradle المولد | CMake model وLLDB/debug symbols |
| Level 10 UI | طلب تصدير وإعدادات المستخدم | readiness وprogress وdiagnostics/artifacts |

### 21.1 ما يؤثر في CMake

- اختيار ABI يحدد target architecture وcompiler flags وdependency variants.
- minSdk يحدد Android API baseline المتاح للكود native.
- اختيار renderer يحدد targets والـ libraries والـ shader artifacts المطلوبة.
- GameActivity version وطريقة Prefab تحددان target names وinclude/link requirements.
- NDK version يؤثر في compiler وsysroot وlibc++ وسلوك linker.
- CMake version يؤثر في لغة CMake والـ generators والـ policies.
- build variant يؤثر في optimization وdebug symbols وdefinitions.
- third-party dependencies قد تفرض ABI أو STL أو API constraints.
- 16 KB requirements تؤثر في linker options وفحص binary.
- إعدادات Export Profile تحدد ما الذي يجب بناؤه وما الذي يجب تعبئته.

### 21.2 ما يؤثر فيه CMake

- يحدد ما إذا كانت native targets قابلة للبناء للـ ABI المختار.
- ينتج مكتبات يعتمد عليها Android host والـ runtime.
- يحدد link dependencies التي قد تؤثر في loader.
- يحدد compiler definitions/options التي قد تؤثر في ABI والسلوك.
- يؤثر في حجم المكتبات ووقت البناء وقابلية التصحيح.
- يحدد ما إذا كانت renderer/audio/platform integrations موجودة في binary.
- يمد AGP بالمخرجات التي يعبئها التطبيق.
- يوفر compile database ومعلومات تشخيص يستفيد منها Android Studio وCI.

CMake لا يحدد وحده صلاحيات Manifest أو توقيع APK أو runtime renderer selection أو نجاح نشر Google Play. يجب أن تبقى هذه المسؤوليات لدى أصحابها.

## 22. CI والبناء دون Android Studio

يجب أن ينجح البناء عبر Gradle Wrapper في بيئة نظيفة لا تحتوي Android Studio IDE، طالما ثبتت أدوات SDK/NDK/JDK المطلوبة وقُبلت التراخيص وفق سياسة البيئة.

CI يجب أن:
- يستخدم إصدارات مثبتة.
- يجهز SDK/NDK/CMake المطلوبة دون تحديثات عشوائية.
- يتحقق من licenses.
- يبني ABI matrix المطلوبة.
- يحفظ logs وreports وsymbols.
- يفحص artifacts.
- يشغل native tests وpackaging tests.
- لا يعتمد على ملفات محلية غير tracked.
- لا يرفع مفاتيح توقيع أو أسرار إلى logs/artifacts العامة.

يجب فصل اختبار CMake configure/build عن اختبار التطبيق على جهاز. نجاح CI cross-compile لا يثبت عمل runtime أو GPU driver.

## 23. خطة إدخال CMake في GPlatform

### المرحلة A: الجرد والقرار
- جرد root CMake والـ targets الموجودة.
- توثيق مالك كل target ومصادره واعتمادياته.
- تحديد desktop-only sources وplatform-specific code.
- تحديد Android host/runtime entry contract.
- تحديد ABI matrix والـ minSdk وrenderer tiers.
- اعتماد Toolchain Lock.

**بوابة الخروج:** مخطط targets حقيقي يعتمد على ملفات موجودة وواجهات فعلية، لا أسماء افتراضية.

### المرحلة B: Toolchain readiness
- اكتشاف CMake وNinja وNDK.
- التحقق من toolchain file وClang/LLD/sysroot.
- اختبار configure بسيط على كل ABI.
- اختبار عدم خلط مسارات SDK/NDK.
- تسجيل تقرير readiness.

**بوابة الخروج:** resolver يكتشف النواقص والتعارضات ويشرحها بدقة.

### المرحلة C: Android native targets
- تكييف CMake root الحالي.
- عزل Android host glue.
- ربط Level 5/6/7 عبر targets وواجهات معلنة.
- دمج GameActivity/Prefab إذا كانت معتمدة.
- بناء مكتبة native حقيقية لكل ABI.

**بوابة الخروج:** build/link ناجح لكل target معلن، مع فحص المكتبات الناتجة.

### المرحلة D: Gradle integration
- إضافة ExternalNativeBuild إلى قالب Gradle.
- توليد ABI/variant settings من مصدر حقيقة واحد.
- منع القيم المتعارضة والمكررة.
- البناء عبر Gradle Wrapper دون IDE.
- التحقق من native libraries داخل APK/AAB.

**بوابة الخروج:** مشروع Android المولد قابل لإعادة البناء من CLI.

### المرحلة E: Device validation
- تثبيت وتشغيل على جهاز ARM64.
- اختبار GameActivity وLevel 6 lifecycle/input.
- اختبار Level 5 renderer ومشهد 3D فعلي.
- اختبار Level 7 audio.
- اختبار الأصول والـ storage.
- اختبار 16 KB page-size environment.

**بوابة الخروج:** دليل تشغيل فعلي، لا مجرد logs من CMake.

### المرحلة F: Production hardening
- dependency/license/security review.
- symbols/crash diagnostics.
- reproducible build metadata.
- package/signing validation.
- performance/size budgets.
- release gates وrollback policy.

**بوابة الخروج:** إصدار قابل للتشخيص والتكرار والتوزيع وفق سياسة المشروع.

## 24. معايير القبول الإنتاجي (Definition of Done)

لا يعتبر CMake Android integration إنتاجياً إلا عند تحقق جميع النقاط المناسبة لسياسة دعم المشروع:

- [ ] CMake وNinja وNDK مثبتة بإصدارات دقيقة ومتحقق منها.
- [ ] NDK toolchain الرسمي مستخدم في كل Android native build.
- [ ] CMake root يعيد استخدام بنية المحرك الحالية ولا ينسخها إلى شجرة منفصلة.
- [ ] كل target له مالك ومصادر وواجهات واعتماديات معلنة.
- [ ] Gradle ExternalNativeBuild هو مسار البناء المعتمد.
- [ ] CLI Gradle build يعمل دون Android Studio.
- [ ] ABI filters متوافقة مع كل native dependency.
- [ ] لا توجد مكتبات مفقودة أو unresolved symbols.
- [ ] سياسة libc++ موحدة ومختبرة.
- [ ] GameActivity/host integration متوافقة مع Level 6.
- [ ] renderer integration متوافقة مع Level 5.
- [ ] audio integration متوافقة مع Level 7.
- [ ] APK/AAB يحتوي المكتبات الصحيحة في المسارات الصحيحة.
- [ ] 16 KB ELF/ZIP alignment مفحوص لكل مكتبة ذات صلة.
- [ ] symbols وbuild IDs محفوظة وقابلة للربط بالـ artifacts.
- [ ] native runtime smoke tests ناجحة على جهاز حقيقي.
- [ ] مشهد 3D فعلي من GPlatform يعمل على Android.
- [ ] logs وBuild Report يحددان سبب الفشل والمرحلة.
- [ ] لا توجد أسرار أو SDK/NDK/CMake binaries داخل Git.
- [ ] الاعتماديات مرخصة ومثبتة الإصدار ومراجعة أمنياً.
- [ ] لا يتم إعلان دعم جهاز/ABI/backend دون اختبار مناسب.

إذا فشل اختبار device/runtime، يجب وصف التكامل بأنه cross-compiled أو partially integrated، لا production-ready.

## 25. أخطاء شائعة يجب منعها

1. استخدام CMake built-in Android support بدلاً من NDK toolchain file الرسمي.
2. تثبيت `ANDROID_ABI` أو `ANDROID_PLATFORM` داخل CMakeLists.
3. استخدام build directory واحد لكل ABIs.
4. خلط CMake/NDK installations مختلفة.
5. نسخ مصادر المحرك إلى مجلد Android مستقل.
6. جعل Level 2 يملك منطق renderer أو audio بدلاً من أصحاب المستويات.
7. تعريف targets وهمية لإخفاء نقص مصادر أو dependencies.
8. استخدام absolute developer paths في ملفات tracked.
9. الاعتماد على Android Studio لبناء المشروع.
10. اعتبار نجاح CMake دليلاً على نجاح APK أو تشغيل اللعبة.
11. تجاهل ABI الخاص بمكتبة طرف ثالث.
12. خلط نسخ libc++ أو تسريب C++ ABI عبر shared library boundaries.
13. حذف symbols قبل حفظها.
14. تجاهل 16 KB alignment في dependencies الخارجية.
15. نسخ `.so` يدوياً إلى APK بدلاً من تكامل AGP.
16. تحديث CMake أو NDK تلقائياً في Release build.
17. تنزيل dependencies من branches متحركة دون تثبيت.
18. اعتبار المحاكي بديلاً عن اختبار جهاز ARM حقيقي.
19. وضع خيارات compiler عامة تتسرب إلى كل targets.
20. بناء native library دون اختبار تحميلها عبر Android host.

## 26. قرارات هندسية يجب توثيقها

ينبغي أن يحتفظ المشروع بسجل قرارات (ADR) لكل مما يلي:
- CMake version وسبب اختيارها.
- NDK version وسبب اختيارها.
- generator: Ninja أو غيره.
- root CMake strategy وكيفية إدخال Android targets.
- ABI support policy.
- C++ standard وexceptions/RTTI policy.
- libc++ strategy.
- static/shared library boundaries.
- GameActivity integration method.
- Vulkan/GLES backend policy.
- third-party dependency acquisition.
- 16 KB compatibility strategy.
- symbols/stripping/LTO strategy.
- CI matrix وdevice test matrix.

لا تجعل هذه القرارات موزعة بين وثائق متعددة بقيم متعارضة. يجب أن يربط ADR مع Toolchain Lock وExport Profile وBuild Report.

## 27. مراجع Android وCMake الرسمية

- Android NDK CMake guide: https://developer.android.com/ndk/guides/cmake
- Link Gradle to native library: https://developer.android.com/studio/projects/gradle-external-native-builds
- Install and configure NDK and CMake: https://developer.android.com/studio/projects/install-ndk
- Add C and C++ code to Android project: https://developer.android.com/studio/projects/add-native-code
- Android ABIs: https://developer.android.com/ndk/guides/abis
- NDK build system maintainers guide: https://android.googlesource.com/platform/ndk/+/master/docs/BuildSystemMaintainers.md
- CMake documentation: https://cmake.org/cmake/help/latest/
- Android GameActivity: https://developer.android.com/games/agdk/game-activity
- Android 16 KB page sizes: https://developer.android.com/guide/practices/page-sizes
- Android NDK downloads: https://developer.android.com/ndk/downloads

## 28. الخلاصة التنفيذية

CMake هو طبقة وصف وبناء native داخل Android pipeline، وليس Android exporter ولا NDK ولا Runtime. التكوين الاحترافي في GPlatform يبدأ بجرد CMake architecture الحالية، ثم تثبيت Toolchain Lock، واستخدام NDK toolchain الرسمي، وربط targets الحقيقية بملاكها في Levels 5 و6 و7، ثم جعل AGP/Gradle يدير build variants وABI packaging.

المسار الذي يجب أن يثق به المشروع هو Gradle Wrapper + AGP ExternalNativeBuild + CMake + NDK. ويجب أن ينتج هذا المسار مكتبات أصلية قابلة للتحميل، مع تقارير symbols وABI وdependencies و16 KB compatibility، ثم يثبت تشغيلها على Android عبر GameActivity وLevel 6 وRenderer Level 5 وAudio Level 7.

**لا يوجد تكامل إنتاجي لمجرد إضافة CMakeLists.txt.** الإنتاجية تعني سلسلة بناء موحدة وقابلة للتكرار والتشخيص، ومخرجات صحيحة لكل ABI، واختبارات على أجهزة فعلية، ومشهد لعبة حقيقي يعمل، وبوابات تمنع إصدار APK ناقص أو غير متوافق.
