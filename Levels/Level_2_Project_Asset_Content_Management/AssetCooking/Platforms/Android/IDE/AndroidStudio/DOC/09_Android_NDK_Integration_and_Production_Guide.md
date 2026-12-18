# Android NDK: التكامل الهندسي والإنتاجي الشامل مع GPlatform

> **العنصر:** Android NDK  
> **الوصف:** ترجمة محرك C/C++ إلى مكتبات Android أصلية  
> **الأهمية:** أساسي  
> **المالك المعماري:** Level 2 Toolchain يكتشف NDK ويثبت متطلباته، بينما تملك مستويات المحرك مصادر C/C++ ووظائفها.  
> **نطاق الوثيقة:** تصميم التكامل، بناء native، ABI، الربط، التعبئة، التصحيح، الاختبار، التوافق والإصدار.

---

## 1. الهدف: لماذا يحتاج GPlatform إلى Android NDK؟

GPlatform محرك ألعاب يعتمد على أجزاء native مكتوبة بـ C/C++، مثل نواة المحرك، إدارة الذاكرة، الرسوميات، تحميل الأصول، الصوت، الفيزياء، وجدولة العمل. عند تصدير لعبة إلى Android لا يكفي ترجمة طبقة Java/Kotlin أو إنشاء مشروع Gradle؛ يجب بناء هذه الأجزاء إلى مكتبات تنفيذ أصلية بصيغة ELF/Shared Object متوافقة مع Android وABI الجهاز.

**Android NDK (Native Development Kit)** هو مجموعة أدوات ومكتبات ورؤوس وبيئات بناء لتطوير كود C وC++ الذي يعمل داخل عملية تطبيق Android. يتضمن أساساً سلسلة أدوات LLVM/Clang وLinker LLD، وأدوات مساعدة، وواجهات Android native، وملفات دعم لأنظمة البناء مثل CMake وndk-build.

المخرج الشائع لمحرك GPlatform هو مكتبة مشتركة مثل:

```text
libgplatform_runtime.so
libgplatform_renderer.so
libgplatform_audio.so
libgplatform_game.so
```

الأسماء أعلاه أمثلة معمارية وليست تأكيداً بأن هذه المكتبات موجودة حالياً في المستودع. يجب تحديد حدود المكتبات الفعلية بعد جرد وحدات CMake وواجهات الربط الموجودة.

لا يقوم NDK وحده بما يلي:
- لا ينشئ Android APK/AAB أو يدير توقيعهما. هذه مسؤولية Gradle/AGP وأدوات التعبئة.
- لا يوفر Android SDK Platform أو واجهات Java API. هذه من Android SDK.
- لا يستبدل CMake أو Gradle. NDK يقدم toolchain، بينما CMake/ndk-build يصف أهداف البناء وAGP ينسقها.
- لا يوفر Android Studio أو تجربة IDE.
- لا يضمن وجود Vulkan أو OpenGL ES feature معين على جهاز التشغيل.
- لا يحول تطبيق سطح المكتب تلقائياً إلى لعبة Android؛ يجب تكييف دورة الحياة والإدخال والصوت والنوافذ والملفات.

**الهدف الإنتاجي:** بناء مكتبات GPlatform native لكل ABI مستهدف، بإصدارات أدوات مثبتة، وواجهات Android صحيحة، واعتماديات مغلقة، ورموز تصحيح محفوظة، وتوافق صفحات ذاكرة 16KB، ثم تعبئتها في مشروع Android واختبارها على محاكيات وأجهزة فعلية.

## 2. حدود المسؤولية: NDK مقابل بقية منظومة Android

| المكوّن | مسؤوليته | علاقته بالـ NDK |
|---|---|---|
| Android NDK | Clang/LLD، headers، sysroot، native APIs، ABI toolchains | أداة ترجمة وربط C/C++ |
| Android SDK Platform | Android API stubs وواجهات الترجمة وبيانات API | يحدد compileSdk وواجهات Java/Kotlin |
| Android SDK Build Tools | AAPT2 وD8/R8 وzipalign وapksigner وغيرها | تغليف وفحص artifact بعد بناء native |
| CMake | تعريف targets وsources وdependencies وlinking rules | يستخدم NDK toolchain file |
| Ninja | تنفيذ أوامر البناء المولدة من CMake | backend سريع للبناء |
| Gradle / AGP | تنسيق Java/Kotlin وnative build وpackaging variants | يستدعي CMake أو ndk-build عبر ExternalNativeBuild |
| JDK | تشغيل Gradle وAGP | ليس compiler للـ C++ |
| Android Studio | IDE وواجهة SDK Manager وNative Debugger | يعرض إعدادات وبناء وتصحيح native |
| LLDB | تصحيح native وقت التشغيل | يأتي عادة ضمن أدوات Android Studio/NDK حسب التوزيع |
| GameActivity | Activity integration للألعاب native | يربط Android lifecycle/input بمكتبة اللعبة، وليس جزءاً من NDK نفسه |
| Vulkan / OpenGL ES | واجهات الرسوميات وقت التشغيل | NDK يوفر headers ومكتبات الربط اللازمة، والجهاز يوفر التنفيذ/driver |
| Android Audio APIs | واجهات الصوت على الجهاز | بعضها يستخدم من C/C++ عبر NDK |
| GPlatform Exporter | تجهيز المشروع والأصول وإصدار manifest | يطلب native artifacts من build pipeline ويعبئها |

القاعدة المعمارية: **NDK هو compiler toolchain، وليس مدير المشروع ولا Runtime اللعبة ولا نظام التصدير.**

## 3. المخرجات المعمارية المطلوبة

يجب أن ينتج مسار Android من GPlatform:

1. مكتبة أو مجموعة مكتبات native لكل ABI مستهدف.
2. واجهة ABI داخلية مستقرة بين طبقة Android host ونواة المحرك.
3. ربط صحيح مع Android system libraries وNDK libc++.
4. ملفات رموز تصحيح منفصلة ومطابقة تماماً للملفات الثنائية.
5. Native dependencies واضحة ومعبأة في مواضع Android الصحيحة.
6. manifest يصف كل مكتبة وABI وإصدار NDK وCMake وAPI target.
7. تقارير فحص ELF وalignment وsymbols وdependencies.
8. اختبارات native على Android، لا مجرد نجاح cross-compilation.

### 3.1 تقسيم المكتبات

لا تقسم المحرك إلى مكتبة لكل مجلد لمجرد أن المجلد موجود. اختر الحدود بناء على دورة الحياة والاعتمادات وواجهات API:

- **Game/Engine shared library:** نقطة دخول native التي يستدعيها Android host.
- **Runtime core:** أنظمة المحرك الأساسية إن كان فصلها مفيداً وقابلاً للصيانة.
- **Renderer:** Vulkan/GLES integration، إن كان فصله يحقق إدارة واضحة للاعتمادات.
- **Audio:** backend native وواجهات audio.
- **Third-party libraries:** static أو shared حسب الترخيص والتوافق ومتطلبات التعبئة.

يجب تجنب إنشاء عدد كبير من shared libraries الصغيرة دون سبب؛ كل مكتبة إضافية تضيف تعقيداً في التحميل والاعتماديات والتوقيع والتشخيص. كما يجب تجنب دمج كل شيء في مكتبة واحدة ضخمة إذا كان ذلك يمنع عزل الاعتمادات أو إعادة الاستخدام أو اختبار الوحدات.

## 4. إدارة تثبيت NDK وإصداراته

### 4.1 التثبيت خارج المستودع

عادة يثبت NDK عبر Android SDK Manager في مجلد side-by-side:

```text
<ANDROID_SDK_ROOT>/
  ndk/
    <NDK_VERSION>/
      build/
      meta/
      toolchains/
      sources/
```

وقد يوجد تثبيت مستقل تم تنزيله من صفحة NDK الرسمية. لا تفترض أن وجود `ndk-bundle` القديم يعني وجود النسخة المطلوبة.

يجب عدم:
- رفع NDK إلى Git.
- تضمين Clang binaries في المستودع.
- نسخ NDK إلى مجلد المشروع أو مجلد التصدير.
- تعديل NDK المثبت أو ملفات toolchain داخله.
- حذف إصدارات NDK الأخرى تلقائياً.

### 4.2 تثبيت النسخة داخل Gradle

استخدم `ndkVersion` بقيمة دقيقة في قالب Android:

```kotlin
android {
    ndkVersion = "<PINNED_NDK_VERSION>"
}
```

القيمة placeholder، ويجب توليدها من Android Toolchain Lock المعتمد. لا تستخدم `ndkVersion = "latest"` في بناء إنتاجي.

يجب أن يسجل القفل:
- إصدار NDK الكامل، لا رقم major فقط.
- قناة الإصدار: stable أو beta أو canary.
- host platform/architecture المدعوم.
- checksum أو بيانات تحقق من حزمة التوزيع الرسمية عند تنزيلها خارج SDK Manager.
- إصدار CMake وNinja المتوافقين.
- إصدار AGP وGradle وJDK.
- تاريخ اعتماد baseline ونتائج اختباره.

**معلومة مرجعية وقت إعداد هذه الوثيقة:** صفحة Android NDK Downloads تعرض r30 بوصفه أحدث إصدار LTS، مع r31 beta 1 كإصدار ما قبل الإنتاج. هذا لا يعني أن GPlatform يجب أن ينتقل فوراً إلى r30؛ baseline المشروع يجب أن يتغير فقط بعد بناء واختبار كل ABI وكل مكتبة طرف ثالث وكل جهاز مستهدف. لا تستخدم أحدث إصدار تلقائياً لمجرد أنه الأحدث.

### 4.3 Side-by-side وResolver

يجب أن يكتشف Level 2 Toolchain:
- SDK root.
- إصدارات NDK الموجودة تحت `ndk/<version>`.
- ملف `source.properties` وإصدار الحزمة.
- مجلد toolchain host الصحيح.
- وجود Clang وClang++ وLLD وsysroot وNDK CMake toolchain file.
- توافق host OS وCPU architecture.
- الإصدار المطلوب مقابل المثبت.

لا تعتمد على `ANDROID_NDK_HOME` وحده. قد يكون متغيراً قديماً أو يشير إلى إصدار مختلف عن `ndkVersion`. الأولوية لإعداد مشروع صريح ثم SDK root وإصدار ndkVersion، مع إظهار التعارض بدلاً من إخفائه.

## 5. مكونات toolchain الداخلية

### 5.1 Clang وClang++

NDK يستخدم LLVM/Clang للترجمة. استخدم Clang لملفات C وClang++ لملفات C++، واترك CMake/AGP يختاران compiler من ملف toolchain الرسمي. لا تثبت مسار compiler يدوياً في كل target.

### 5.2 LLD

Linker مسؤول عن ربط object files والمكتبات. يجب أن تكون خياراته متوافقة مع Android ABI وAPI level ومتطلبات ELF. لا تمرر خيارات linker خاصة بـ Linux desktop دون مراجعة أثرها على Android.

### 5.3 Sysroot وHeaders

يوفر NDK sysroot ورؤوس النظام ومكتبات الربط لكل target/API. لا تنسخ Android headers إلى المشروع ولا تخلط headers من NDK مختلف.

### 5.4 libc++ وC++ Runtime

اختر استراتيجية C++ runtime بوعي:
- `c++_shared`: مكتبة libc++ المشتركة، وتتطلب التأكد من تضمينها مرة واحدة وبنسخة متوافقة في التطبيق.
- `c++_static`: ربط runtime بشكل static داخل المكتبات، وقد يسبب تضارباً أو تضخماً إذا ربطت عدة shared libraries نسخاً مستقلة من runtime.
- لا تخلط runtime أو ABI أو compiler assumptions بين مكتبات native غير متوافقة.

عند وجود أكثر من shared library تحتوي C++، يجب تحديد سياسة موحدة للـ STL وتجنب تسريب C++ standard library types عبر ABI boundaries بين مكتبات مستقلة أو third-party binaries. فضّل C ABI أو opaque handles عبر حدود المكتبات التي تحتاج استقلالاً ثنائياً.

لا تستخدم system STL كخيار افتراضي لمحرك حديث دون سبب موثق. اختبر إدارة الذاكرة والاستثناءات وRTTI وstatic initialization لكل اعتماد.

## 6. CMake: نظام البناء المفضل

Android يدعم بناء C/C++ عبر CMake باستخدام toolchain file الموجود داخل NDK:

```text
<NDK>/build/cmake/android.toolchain.cmake
```

عند استخدام AGP `externalNativeBuild` يضبط Gradle toolchain file ومعاملات Android تلقائياً. هذا هو المسار المفضل للمشروع المولد من GPlatform ما لم يكن هناك سبب هندسي موثق لاستخدام ndk-build.

### 6.1 هيكل CMake مقترح

```text
AndroidNative/
  CMakeLists.txt
  cmake/
    AndroidWarnings.cmake
    AndroidLinkerOptions.cmake
    AndroidDependencies.cmake
  src/
    android_entry.cpp
    jni_bridge.cpp
  include/
```

هذا الهيكل توضيحي؛ ينبغي دمج Android targets في CMake architecture الحالية للمحرك بدلاً من نسخ أو إعادة تعريف targets قائمة.

مثال CMake مختصر:

```cmake
cmake_minimum_required(VERSION 3.22)
project(GPlatformAndroid LANGUAGES C CXX)

add_library(gplatform_android SHARED
    src/android_entry.cpp
    src/jni_bridge.cpp
)

target_compile_features(gplatform_android PRIVATE cxx_std_20)

target_link_libraries(gplatform_android PRIVATE
    android
    log
)
```

الإصدار الأدنى لـ CMake في المثال ليس baseline إلزامياً؛ يجب أن يطابق إصدار CMake المثبت والمتوافق مع NDK وAGP. لا تكرر `project()` أو تنشئ شجرة CMake منفصلة إذا كان للمستودع root CMake project قائم.

### 6.2 Android toolchain file

عند البناء خارج Gradle، مرر toolchain file الرسمي:

```bash
cmake -S . -B build/android-arm64 \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM=android-<MIN_SDK_API> \
  -DCMAKE_BUILD_TYPE=Release
```

عند البناء من Gradle لا تكرر يدوياً معاملات يمررها AGP مثل ABI وplatform؛ استخدم إعدادات `externalNativeBuild` الرسمية. لا تستخدم CMake built-in Android support بدلاً من NDK toolchain file؛ توثيق Android يوصي باستخدام ملف NDK الرسمي ويحذر من اختلاف السلوك وعدم اختبار المسار المدمج.

### 6.3 Gradle ExternalNativeBuild

مثال توضيحي:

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

هذه قيم placeholders. يجب ألا يكرر قالب Gradle تعريف ABI أو minSdk بطريقة تتعارض مع Export Profile. استخدم Version Catalog/Toolchain Lock أو generator واحداً لتوليد القيم.

### 6.4 Ninja وBuild directories

- استخدم Ninja إذا كان مدعوماً في بيئة البناء المختارة.
- افصل build directory لكل ABI ولكل configuration.
- لا تعِد استخدام CMake cache من NDK مختلف.
- اجعل build directories خارج مجلد المصادر.
- لا تضع absolute paths الخاصة بجهاز المطور في ملفات CMake tracked.
- نفذ clean configure عند تغيير NDK أو ABI أو toolchain أو API target.

## 7. ABI: بناء المكتبات لمعالجات Android

الـ ABI يحدد instruction set وcalling convention وlayout للبيانات والتوافق الثنائي. لا تخلط ABI مع اسم المعالج فقط.

أهم ABIs:

| ABI | الاستخدام المعتاد | الملاحظة |
|---|---|---|
| `arm64-v8a` | هواتف وأجهزة ARM64 الحديثة | هدف الإنتاج الأساسي الموصى به عادة |
| `armeabi-v7a` | أجهزة ARM 32-bit قديمة | يضاف فقط إذا كانت سياسة الدعم تتطلبه |
| `x86_64` | محاكيات وأجهزة Intel/AMD المتوافقة | مفيد لمحاكيات QA، وليس بديلاً عن ARM device testing |
| `x86` | بيئات قديمة | لا تضفه دون حاجة ودعم موثق |

لا تفترض أن ABI واحداً يغطي كل الأجهزة. يجب أن تتفق ABIs بين:
- Gradle `abiFilters`.
- CMake build matrix.
- مكتبات GPlatform.
- كل third-party native dependencies.
- GameActivity/AGDK binaries عند استخدام artifacts native.
- ملفات runtime manifest.
- استراتيجية APK splits أو Android App Bundle.

### 7.1 بناء كل ABI

مع CMake مباشرة، كل build directory يستهدف ABI واحداً. مثال:

```bash
cmake -S . -B build/android-arm64 \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM=android-<MIN_API>

cmake --build build/android-arm64 --config Release
```

كرر configure/build في مجلد مستقل لكل ABI. لا تشارك CMakeCache بين arm64 وx86_64.

مع Gradle، استخدم `abiFilters` أو splits وفق سياسة التغليف. Gradle/AGP ينظم بناء وتعبئة المكتبات المطلوبة.

### 7.2 بنية المكتبات داخل APK

المسار المعتاد للمكتبات native داخل APK:

```text
lib/
  arm64-v8a/
    libgplatform_android.so
  x86_64/
    libgplatform_android.so
```

يجب أن تتطابق أسماء المجلدات مع ABI، وأن تكون جميع المكتبات اللازمة متوفرة لكل ABI يعلن التطبيق دعمه. قد ينجح بناء Java/Kotlin بينما يفشل التثبيت أو بدء التطبيق بسبب مكتبة native مفقودة أو ABI غير متطابق.

### 7.3 App Bundle وABI splits

لتقليل الحجم:
- استخدم Android App Bundle عندما يناسب مسار النشر.
- أو APK splits حسب ABI في سيناريوهات التوزيع المناسبة.
- لا تنتج fat APK ضخماً دون سبب.
- اختبر artifact النهائي الذي سيصل للمستخدم، لا ملفاً وسيطاً فقط.
- تحقق من أن Play-delivered split يحتوي المكتبات الصحيحة لكل جهاز.
- لا تستبعد ABI من UI إذا كانت مكتبات أحد مستويات المحرك لا تدعمه.

## 8. C++ ABI وحدود الواجهات

يجب تصميم واجهة ربط ثابتة بين Android host وGPlatform native library.

### 8.1 JNI boundary

استخدم JNI فقط عند الحاجة لربط Java/Kotlin مع C/C++. قلل عدد نقاط العبور، وتجنب تمرير كائنات Java عبر طبقات المحرك كلها.

قواعد JNI:
- استخدم `JNI_OnLoad` عند الحاجة لتسجيل native methods.
- لا تحتفظ بـ local references بعد انتهاء JNI call.
- استخدم Global References فقط مع دورة حياة واضحة واحذفها.
- لا تحتفظ بـ `JNIEnv*` بين threads؛ كل thread يحتاج البيئة المناسبة عبر JavaVM.
- لا تستدعِ JNI من thread غير attached.
- تعامل مع pending Java exceptions بعد كل استدعاء قد يرمي exception.
- لا تمرر pointers native إلى Java كأرقام دون lifetime/ownership contract.
- لا تحتفظ بـ Activity أو Surface أو Context بعد انتهاء دورة حياتها.
- افصل callbacks عن render/audio worker threads إذا كانت تتطلب UI thread.

### 8.2 C ABI داخلي

لحدود المكتبات المستقلة، فضّل واجهة C واضحة:

```cpp
extern "C" {

struct GPlatformRuntimeHandle;

int gplatform_runtime_create(
    const GPlatformAndroidConfig* config,
    GPlatformRuntimeHandle** out_runtime);

void gplatform_runtime_destroy(
    GPlatformRuntimeHandle* runtime);

int gplatform_runtime_on_surface_created(
    GPlatformRuntimeHandle* runtime,
    void* native_window);

void gplatform_runtime_tick(
    GPlatformRuntimeHandle* runtime,
    double delta_seconds);

}
```

هذا pseudocode لتوضيح شكل العقد، وليس API موجوداً بالفعل. يجب تعريف ownership وthread-safety وerror codes وABI version لكل وظيفة قبل التنفيذ. لا تعرض STL containers أو C++ exceptions أو compiler-specific classes عبر ABI مستقرة.

### 8.3 استثناءات وRTTI وVisibility

- لا تسمح بعبور C ABI exceptions إلى Java أو مكتبة أخرى.
- حدد سياسة exceptions وRTTI لكل engine target.
- استخدم hidden symbol visibility افتراضياً، وصدّر API المطلوبة فقط.
- احتفظ بملف version/script للرموز المصدرة عند الحاجة.
- لا تعتمد على ترتيب أو أسماء الرموز الداخلية كعقد.
- راجع توافق compiler flags بين third-party libraries.

## 9. الذاكرة والأداء وملاءمة Android

المحرك الذي يعمل على Desktop لا يصبح مناسباً للهاتف بمجرد إعادة ترجمته. يجب مراجعة:

- ميزانية RAM وVRAM بحسب فئات الأجهزة.
- أحجام heap وnative allocations.
- تجزئة الذاكرة وتكرار allocation في frame loop.
- تحميل الأصول تدريجياً وتفريغها عند ضغط الذاكرة.
- استهلاك CPU/GPU والطاقة والحرارة.
- عدد threads وسياسة affinity دون افتراض عدد أنوية ثابت.
- تقليل نسخ البيانات بين CPU وGPU.
- التعامل مع background/foreground وفقدان surface.
- مقاومة low-memory callbacks وإغلاق العملية من النظام.

### 9.1 أدوات runtime

استخدم أدوات Android المناسبة عند الاختبار:
- Android Studio Native Memory Profiler حيث يتوفر.
- Perfetto وAndroid GPU Inspector وفق دعم الجهاز.
- simpleperf لتوصيف CPU native.
- heapprofd/Native allocation tracking بحسب البيئة.
- sanitizers في Development/QA builds عند دعمها.
- tombstones وdebuggerd وLogcat لتحليل native crashes.

لا تجعل logging كثيفاً في Release. استخدم مستويات logs، sampling، وقيوداً على حجم السجلات.

## 10. دعم 16KB Memory Pages

يجب أن يكون دعم صفحات الذاكرة 16KB شرط قبول أساسي للمكتبات native الحديثة، خصوصاً ABIs ذات 64-bit.

المشكلة ليست مجرد ضبط linker flag في مكتبة واحدة؛ يجب فحص كل shared library داخل APK/AAB، بما فيها third-party SDKs. قد تمنع مكتبة قديمة غير متوافقة التطبيق من العمل على أجهزة 16KB.

المتطلبات:
- اعتماد NDK حديث يدعم alignment المناسب، والتحقق من سلوك الإصدار المختار.
- فحص ELF LOAD segment alignment لكل `.so`.
- مراجعة native code الذي يفترض أن page size ثابتة.
- عدم استخدام `PAGE_SIZE` كقيمة ثابتة للمنطق وقت التشغيل؛ استخدم `getpagesize()` أو واجهة النظام المناسبة عندما تحتاج الحجم الفعلي.
- مراجعة memory mapping وmmap offsets وshared memory assumptions.
- اختبار APK/AAB النهائي بأدوات Android الرسمية الخاصة بفحص 16KB.
- إعادة بناء جميع المكتبات غير المتوافقة أو استبدال اعتمادياتها.

في NDK r28 وما بعده، تغيرت إعدادات المحاذاة الافتراضية في سلسلة الإصدارات لدعم 16KB وفق توثيق NDK، لكن لا تعتمد على رقم الإصدار وحده: افحص الملفات الثنائية النهائية وراجع release notes للنسخة المستخدمة.

لا تضف linker flags عشوائية إلى كل targets دون فهم تأثيرها. عند الحاجة إلى flags صريحة، طبقها على targets وABIs الصحيحة، واختبر توافقها مع NDK/LLD المختار.

## 11. المكتبات الخارجية وPrefab والاعتماديات

قد يحتاج المحرك إلى مكتبات physics أو compression أو image codecs أو audio أو networking أو GameActivity. يجب إدارة كل native dependency كما لو كانت جزءاً من سلسلة توريد المحرك.

لكل dependency سجل:
- الاسم والنسخة والمصدر.
- الترخيص والقيود التجارية.
- ABIs المتاحة.
- NDK/Clang compatibility.
- min API level.
- C++ runtime assumptions.
- static/shared linkage.
- 16KB page-size compatibility.
- symbols/debug artifacts.
- الثغرات المعروفة وسياسة التحديث.

عند استخدام AAR/Prefab:
- ثبت إصدار AAR.
- تحقق من أن Prefab package يقدم ABIs المطلوبة.
- تحقق من CMake package metadata وtargets.
- لا تنسخ ملفات `.so` يدوياً إلى مجلدات عشوائية.
- تجنب تضمين نسختين من نفس native library.
- افحص تعارض أسماء المكتبات والرموز.

### 11.1 GameActivity

إذا اعتمد Level 6 على GameActivity:
- أضف GameActivity كاعتماد Gradle مثبت الإصدار.
- تحقق من native prefab libraries لكل ABI.
- اربط target CMake مع مكتبات GameActivity حسب تعليمات الإصدار.
- راجع Manifest وActivity configuration وnative entry point.
- لا تعتبر وجود NDK دليلاً على وجود GameActivity.
- لا تستخدم NativeActivity scaffold كبديل دائم دون قرار معماري موثق.
- اختبر lifecycle/input/text input/window events على جهاز فعلي.

## 12. التكامل مع مستويات GPlatform

### 12.1 Level 2: Android Toolchain وAssetCooking وExporter

**المالك المباشر لاكتشاف NDK وإدارة متطلباته.**

مسؤوليات Level 2:
1. قراءة NDK version المطلوبة من Toolchain Lock.
2. اكتشاف NDK side-by-side والتحقق من الملفات والإصدار.
3. اكتشاف CMake وNinja وJDK وSDK وGradle/AGP المتوافقين.
4. إنشاء Native Build Profile يتضمن ABI وmin API وbuild type.
5. استدعاء Gradle/AGP أو CMake وفق build pipeline موحد.
6. جمع native artifacts وsymbols وbuild diagnostics.
7. التحقق من المكتبات وABIs وELF و16KB alignment.
8. إدراج المكتبات في APK/AAB مع Asset Cooker output.
9. إنتاج manifest قابل لإعادة البناء وتقرير Export.

يجب ألا يمتلك Level 2 تفاصيل داخلية عن Renderer أو Audio أو Physics. يمرر لها build configuration وعقوداً عامة.

### 12.2 Level 5: Rendering وVulkan وOpenGL ES وShader Pipeline

NDK عنصر حاسم هنا لأنه يبني C/C++ renderer backend.

- يترجم Vulkan/GLES backend والـ GPU resource management.
- يوفر headers وlinker interfaces اللازمة للربط مع Android system libraries.
- يجب أن تنتج renderer libraries لكل ABI مطلوب.
- لا تخلط بين Vulkan loader/system driver وبين تضمين مكتبة Vulkan من مصدر غير صحيح.
- لا تعتبر نجاح الربط دليلاً على دعم Vulkan في جهاز التشغيل.
- يجب أن يفحص Runtime capabilities ويختار Vulkan أو GLES fallback.
- يجب اختبار Surface lifecycle وswapchain recreation وdevice lost وcontext loss.
- shader compilation/packaging جزء من pipeline منفصل لكنه يستهلك ABI/renderer configuration الناتج عن build profile.
- راجع الأداء والحرارة واستهلاك الذاكرة على أجهزة منخفضة ومتوسطة وعالية.

### 12.3 Level 6: Game Runtime وAndroid Host وGameActivity

- يبني NDK نواة اللعبة native library.
- يوفر Level 6 entry point وربط GameActivity/JNI.
- يجب أن تكون هناك واجهة واضحة لتلقي lifecycle events وinput وsurface.
- لا يجوز تشغيل render loop أو الوصول إلى Surface بعد invalidation.
- يجب إدارة thread attach/detach وJNI refs بعناية.
- يجب أن تتفق أسماء المكتبات مع Manifest/Gradle loader.
- يجب اختبار start/pause/resume/stop/recreate/low-memory/process death.
- يجب ألا يتوقف التطبيق أو يتجمد إذا لم تتوفر مكتبة optional أو renderer backend.

### 12.4 Level 7: Audio

- يبني NDK backend الصوتي native ويربط واجهات Android المناسبة.
- يجب أن يعالج Audio focus وdevice routing وsample rate وbuffer size.
- يجب ألا يحظر render thread بعمليات audio initialization.
- يجب إدارة callback thread وbuffers ودورة حياة audio stream.
- اختبر سماعات سلكية وBluetooth وتبديل أجهزة الإخراج والمقاطعات.
- تأكد من تضمين native dependencies وABIs لكل مكتبة صوتية.

### 12.5 Level 10: Export UI

يجب أن تعرض الواجهة:
- NDK المطلوب والمكتشف.
- حالة CMake/Ninja.
- ABIs المختارة والمفقودة.
- سبب فشل كل ABI بشكل منفصل.
- حجم المكتبات الناتجة.
- حالة 16KB alignment.
- حالة الرموز والتشخيصات.
- تقدم بناء native وإمكانية الإلغاء.
- الفرق بين Native build success وAPK package success وDevice runtime success.

لا تنفذ UI أوامر Clang/CMake بنفسها؛ تتعامل مع Level 2 service وتعرض حالتها.

### 12.6 Android Studio

Android Studio يوفر:
- SDK Manager لتثبيت NDK وCMake side-by-side.
- CMake/Gradle project sync.
- Native debugger باستخدام LLDB.
- Native memory/performance tooling بحسب الدعم.
- إدارة breakpoints وstack traces وsymbols.

لكن Android Studio ليس شرطاً لبناء Release. يجب أن يعمل Gradle Wrapper في CI وCLI. إذا تغير NDK من SDK Manager، يعيد GPlatform Toolchain Resolver الفحص ولا يفترض استمرار النسخة السابقة.

## 13. دورة بناء Android native من المصدر إلى APK

1. اختيار Android Export Profile.
2. حل متطلبات NDK/SDK/JDK/CMake/Gradle/AGP.
3. التحقق من NDK version وCMake version وlicenses.
4. تحديد ABI matrix وmin API وbuild type.
5. توليد CMake/Gradle configuration من مصدر حقيقة واحد.
6. بناء مكتبات native لكل ABI.
7. تشغيل unit tests الخاصة بالمكونات القابلة للاختبار على host أو target.
8. استخراج symbols والاحتفاظ بها في artifact store المناسب.
9. فحص dependencies وELF وSONAME وalignment وABI.
10. تجهيز assets وshaders وruntime manifest.
11. تعبئة المكتبات في Android project عبر AGP.
12. بناء APK/AAB.
13. فحص artifact النهائي والتأكد من وجود كل المكتبات الصحيحة.
14. نشر APK على جهاز محدد عبر ADB.
15. تشغيل smoke test وجمع Logcat/tombstone عند الفشل.
16. إنشاء تقرير يربط build inputs بالمخرجات والاختبارات.

نجاح الخطوة 6 لا يعني نجاح الخطوة 12 أو 15.

## 14. إعدادات البناء: Debug وProfile وRelease

### Debug
- symbols كاملة.
- assertions وdiagnostics.
- إمكانية تفعيل sanitizers عند التوافق.
- optimization منخفض أو متوسط بحسب احتياج التشخيص.
- عدم استخدام مفاتيح توقيع إنتاجية.
- logs مفيدة دون كشف أسرار.

### Profile
- إعداد قريب من Release.
- profiling markers وtracing.
- قياس CPU/GPU/memory/thermal behavior.
- تعطيل أدوات التشخيص التي تغير الأداء بصورة كبيرة عند أخذ القياسات النهائية.

### Release
- Optimization مضبوط ومقاس.
- symbols منفصلة محفوظة ومطابقة.
- strip للرموز من ملفات التوزيع وفق إعداد AGP.
- لا assertions أو logs حساسة غير مقصودة.
- LTO/PGO فقط بعد قياس واختبار toolchain.
- فحص جميع ABIs والاعتماديات.
- توقيع الحزمة في مسار آمن.
- فحص 16KB وsize وcrash smoke tests.

لا تستخدم `-O3` أو LTO أو flags عامة كاختصار لتحسين الأداء. قس الأداء على أجهزة ممثلة، وراقب حجم المكتبات وزمن البناء والاستقرار.

## 15. التصحيح وتحليل الأعطال native

### 15.1 الرموز

احتفظ بملفات symbols غير stripped لكل ABI ولكل build ID. يجب أن يطابق symbol artifact المكتبة المنشورة حرفياً. لا تستخدم symbols من build مختلف حتى لو كان اسم الملف نفسه.

### 15.2 LLDB

- اربط debugger بالعملية الصحيحة.
- تحقق من تحميل المكتبة والرموز.
- استخدم native breakpoints عند نقاط entry وlifecycle وrender/audio.
- لا تضع breakpoints في hot path أثناء قياس الأداء.
- اختبر threads وdeadlocks وJNI boundaries.

### 15.3 Tombstones وLogcat

عند crash:
- احفظ tombstone وstack trace.
- سجل ABI وBuild ID وNDK version وbuild variant.
- اربط العطل بالمكتبة والرمز الصحيحين.
- ميّز SIGSEGV وSIGABRT وSIGBUS وOOM وغيرها.
- لا تعتبر آخر Logcat line سبباً مؤكداً دون تحليل stack وregisters وmemory state.
- احجب tokens والمسارات الشخصية وبيانات المستخدم من التقارير المشتركة.

### 15.4 Sanitizers

استخدم AddressSanitizer وUndefinedBehaviorSanitizer وأدوات التشخيص المناسبة في Debug/QA عندما يدعمها NDK والـ ABI والاعتماديات. تحقق من تأثيرها على startup وmemory footprint. لا تضع runtime الخاص بالـ sanitizer في Release النهائي دون قرار مدروس.

## 16. الأمن وسلسلة توريد native

- ثبّت إصدارات NDK/CMake والاعتماديات.
- لا تنفذ scripts من third-party packages دون مراجعة.
- راجع licenses وSBOM عند اعتماد المكتبات الخارجية.
- افحص الثغرات في third-party native dependencies.
- لا تضع secrets أو signing keys داخل C++ binaries أو ملفات CMake.
- استخدم HTTPS ومصادر تنزيل موثوقة.
- لا تثق بمكتبات `.so` لمجرد أن اسمها متوقع؛ افحص ABI وELF وBuild ID والمصدر.
- لا تسمح بتحميل native library من مسار writable غير موثوق.
- راجع JNI input validation وحدود الذاكرة.
- لا تعرض pointers أو stack memory في logs الإنتاجية.
- افحص symbol exports لتقليل سطح الربط غير المقصود.

## 17. الاختبارات ومصفوفة التوافق

### 17.1 Unit Tests

- اختبارات C++ لوحدات المحرك المستقلة.
- اختبارات API boundary وerror codes.
- اختبارات allocator وresource lifetime.
- اختبارات serialization وasset decoding.
- اختبارات concurrency وthread ownership.
- اختبارات JNI helper functions حيث يمكن عزلها.

### 17.2 Cross-Compile Tests

لكل ABI مدعوم:
- configure نظيف باستخدام NDK المقفل.
- compile وlink لجميع targets.
- تحقق من عدم تسرب مكتبات host.
- تحقق من min API وsymbols.
- فحص ABI لكل third-party dependency.
- فحص 16KB alignment.

### 17.3 Device/Emulator Tests

- arm64-v8a على جهاز حقيقي إلزامي لمسار الإنتاج.
- x86_64 على المحاكي لاختبارات وظيفية مناسبة.
- أجهزة بقدرات GPU مختلفة لاختبار Vulkan/GLES.
- أجهزة RAM منخفضة لاختبار memory pressure.
- أجهزة 16KB page-size أو بيئات اختبار رسمية تدعمها.
- اختبار دورة الحياة وAudio وInput وAsset loading.
- اختبار تشغيل التطبيق بعد تثبيت APK/AAB split الفعلي.

### 17.4 Matrix

أنشئ مصفوفة موثقة تجمع:
- Host OS.
- NDK version.
- CMake/Ninja versions.
- AGP/Gradle/JDK.
- ABI.
- min API.
- Renderer backend.
- build variant.
- جهاز/محاكي.
- نتيجة 16KB.
- نتيجة install/launch/smoke.

لا تعلن دعم ABI أو API أو GPU backend لمجرد أن compilation نجح.

## 18. متطلبات قبول إنتاجية

لا يعد Android NDK integration مكتملاً حتى تتحقق جميع النقاط المناسبة لنطاق الإصدار:

- [ ] NDK Resolver فعلي ضمن Level 2 Toolchain.
- [ ] اختيار NDK side-by-side بإصدار محدد ودقيق.
- [ ] التحقق من Clang/LLD/sysroot/toolchain file.
- [ ] توافق NDK وCMake وAGP وGradle وJDK موثق ومختبر.
- [ ] عدم تخزين NDK أو compiler binaries داخل Git.
- [ ] بناء CMake عبر NDK toolchain file الرسمي.
- [ ] بناء كل ABI معلن دعمه في مجلد مستقل أو إعداد Gradle معزول.
- [ ] لا توجد مكتبات host أو ABI خاطئة في APK.
- [ ] C++ runtime strategy موحدة ولا توجد نسخ libc++ متضاربة.
- [ ] JNI boundaries وthread ownership وlifecycle موثقة ومختبرة.
- [ ] جميع third-party native dependencies لها provenance وlicense وABI inventory.
- [ ] symbols محفوظة ومطابقة للـ binaries.
- [ ] فحص ELF وSONAME وdependencies.
- [ ] فحص 16KB alignment لكل مكتبة داخل artifact النهائي.
- [ ] APK/AAB يحتوي native libraries المطلوبة في المسارات الصحيحة.
- [ ] بناء CLI ينجح دون Android Studio.
- [ ] Native crash diagnostics قابلة للرمزنة والتحليل.
- [ ] تشغيل Smoke Test على جهاز ARM64 حقيقي.
- [ ] اختبارات Renderer وAudio وGameActivity منفذة على أجهزة ممثلة.
- [ ] لا يعلن المنتج نجاحاً اعتماداً على نجاح CMake وحده.

## 19. خطة التنفيذ المرحلية

### المرحلة A: جرد محرك C/C++

- جرد CMake root وsubdirectories وtargets الحالية.
- تحديد المكتبات الخارجية ومصادرها وتراخيصها.
- تحديد نقاط دخول المحرك والواجهات التي تفترض Win32 أو desktop APIs.
- تحديد الاعتماديات التي لا تدعم Android.
- تحديد حدود المكتبات المشتركة وC ABI.

**بوابة القبول:** خريطة اعتماديات حقيقية، لا إعادة إنشاء targets موازية.

### المرحلة B: NDK Toolchain Resolver

- اكتشاف NDK root والإصدار.
- قراءة metadata.
- التحقق من host toolchain وClang/LLD/sysroot.
- التحقق من CMake/Ninja.
- إصدار snapshot غير قابل للتغيير.

**بوابة القبول:** Unit tests مع NDK installations صحيحة وناقصة ومتعارضة.

### المرحلة C: Android Native Build

- تكييف CMake الحالية لتقبل Android toolchain.
- إزالة افتراضات المنصة غير المحمولة.
- فصل platform-specific sources.
- بناء arm64-v8a أولاً، ثم ABI إضافية معتمدة.
- إدارة third-party dependencies.

**بوابة القبول:** بناء نظيف لكل ABI دون host contamination.

### المرحلة D: Runtime Integration

- إنشاء/تثبيت GameActivity host.
- توصيل JNI أو C ABI.
- إدارة surface/lifecycle/input.
- ربط renderer/audio.
- اختبار التحميل والتفريغ الآمن.

**بوابة القبول:** تطبيق native يبدأ ويتوقف ويستعيد دورة الحياة على جهاز فعلي.

### المرحلة E: Packaging وQuality

- تعبئة `.so` لكل ABI.
- فحص dependencies وsymbols.
- فحص 16KB alignment.
- بناء APK/AAB.
- التحقق من التوقيع والـ splits.

**بوابة القبول:** artifact صالح للتثبيت ويحتوي المكتبات المطلوبة.

### المرحلة F: Production Hardening

- Profiling وmemory/thermal tests.
- crash reporting وsymbolication.
- security/SBOM/license audit.
- تحديث NDK baseline بعد اختبار كامل.
- توثيق الأجهزة وAPI/ABI المدعومة.

**بوابة القبول:** نتائج موثقة على أجهزة تمثل نطاق الدعم.

## 20. قرارات هندسية يجب ألا تترك ضمنية

1. هل CMake هو النظام الوحيد لبناء native أم توجد وحدات ndk-build؟ تجنب نظامين لنفس targets.
2. ما هي shared libraries النهائية وما حدود C ABI؟
3. ما هو NDK baseline المعتمد؟ ومن يملك قرار تحديثه؟
4. ما هي C++ standard وruntime وexception/RTTI policies؟
5. ما هي ABIs التي يدعمها كل مستوى؟
6. هل كل third-party native dependency تقدم arm64-v8a وx86_64 وغيرها؟
7. كيف تحفظ symbols وتربطها بإصدارات Release؟
8. كيف تتحقق من 16KB alignment؟
9. كيف تتعامل مع GameActivity وJNI وthreads؟
10. ما هي اختبارات الأجهزة المطلوبة قبل إعلان الإنتاج؟
11. كيف تتوافق إصدارات NDK مع AGP وCMake وJDK؟
12. ما هي استراتيجية APK splits/AAB وحجم المكتبات؟

يجب تسجيل هذه القرارات في Toolchain Lock وAndroid Export Profile وعقود runtime، لا تركها في إعدادات محلية أو تعليمات شفهية.

## 21. مراجع Android الرسمية

- [Android NDK Downloads and revision history](https://developer.android.com/ndk/downloads)
- [Install and configure NDK and CMake](https://developer.android.com/studio/projects/install-ndk)
- [CMake with Android NDK](https://developer.android.com/ndk/guides/cmake)
- [Android ABIs](https://developer.android.com/ndk/guides/abis)
- [Android NDK C++ library support](https://developer.android.com/ndk/guides/cpp-support)
- [Android NDK debugging](https://developer.android.com/ndk/guides/debug)
- [Support 16 KB page sizes](https://developer.android.com/guide/practices/page-sizes)
- [GameActivity](https://developer.android.com/games/agdk/game-activity)

يجب مراجعة صفحات التنزيل وRelease Notes والتوافق الرسمي عند كل تحديث. أرقام الإصدارات تتغير، ولا ينبغي اعتبار أمثلة الوثيقة بديلاً عن baseline مختبر في GPlatform.

## 22. الخلاصة التنفيذية

Android NDK هو المسار الذي يحول C/C++ الخاص بمحرك GPlatform إلى native binaries قابلة للتنفيذ على Android. نجاحه يعتمد على أكثر من استدعاء Clang: يجب أن تتطابق ABI وmin API وC++ runtime والاعتماديات وCMake toolchain، وأن تتصل المكتبات بـ GameActivity وRenderer وAudio بعقود lifecycle وthreading واضحة.

Level 2 يملك اكتشاف NDK والتحقق منه وتنسيق البناء والتعبئة، لكن كل مستوى يظل مالكاً لكوده الأصلي. Level 5 يبني renderer، وLevel 6 يربط runtime وActivity، وLevel 7 يبني audio backend، وLevel 10 يعرض العملية والتشخيصات.

**لا تعتبر NDK إنتاجياً لمجرد أن مكتبة `.so` خرجت من Clang.** الإنتاج يعني بناء كل ABI معلن، وفحص كل مكتبة واعتماد، والتحقق من 16KB alignment، وحفظ symbols، وتعبئة APK/AAB سليمة، ثم تثبيت اللعبة وتشغيلها واختبارها على أجهزة Android فعلية.


---

## 23. حالة تنفيذ NDK في مصدر GPlatform

أضيف وضع بناء native فعلي في جذر CMake عبر `GPLATFORM_ANDROID_NATIVE_BUILD=ON`، مع عزل تطبيق Studio/Player الخاص بـ Windows. يستدعي الوضع أهداف Level 5 Vulkan/GLES، وLevel 6 AndroidHostCoordinator، وLevel 7 AudioEngine/AndroidAudioDevice، وLevel 2 AndroidAssetProvider من ملفات CMake والمصادر التي يملكها كل مستوى.

يتحقق Level 2 Resolver الآن من NDK side-by-side أو المسار الصريح في `ndk.dir` و`ANDROID_NDK_HOME` و`ANDROID_NDK_ROOT`، ويرفض المسار الصريح الخاطئ. لا تكفي مطابقة `source.properties`: يجب أن توجد أدوات Clang وClang++ وLLD الخاصة بالـ host، وsysroot headers، وملف `build/cmake/android.toolchain.cmake` الرسمي.

هذا يحقق عقد المصدر وبناء targets فقط. لا تزال نتيجة NDK configure/build وGradle Sync وAPK/AAB وdevice tests غير مثبتة حتى تنفذ على host يملك SDK/NDK والاعتماديات. كما لا يمثل هدف Level 6 الحالي مكتبة runtime كاملة أو adapter فعلياً إلى GameSessionController.


### 23.1 Host platform compatibility of the locked NDK r28c

The NDK host prebuilt tags are not inferred from the CPU architecture name alone. The official Android NDK documentation lists `darwin-x86_64` for both Intel and Apple Silicon macOS, `linux-x86_64` for Linux x86_64, and `windows-x86_64` for Windows x86_64. The Darwin prebuilt is a universal binary that includes M1 support. Linux ARM64 host support was added only in NDK r31, so it is not valid for this repository's locked NDK r28c. Windows ARM64 is not part of the supported host package matrix for this lock.

The repository lock and resolver therefore advertise only the host platforms that can use the locked NDK package. Unsupported hosts must fail readiness instead of probing invented directory names such as `darwin-arm64` or `linux-aarch64`.
