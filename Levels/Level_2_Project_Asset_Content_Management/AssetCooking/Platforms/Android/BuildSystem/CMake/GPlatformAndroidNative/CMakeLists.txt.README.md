# المواصفة الهندسية المستهدفة — GPlatform Android Native

> تصف هذه الوثيقة ما ينبغي أن يحققه ملف CMake المجاور، ولا تسرد نقائصه الحالية ولا تدّعي أن جميع معايير القبول اجتازت الاختبار.

**الملف الموثق:** `GPlatformAndroidNative/CMakeLists.txt`  
**النطاق:** مدخل تجميع CMake لمكونات GPlatform الأصلية على Android.  
**المبدأ:** تنسيق أهداف المستويات المالكة، لا إعادة تنفيذها أو نقل ملكيتها.

## 1. الغرض والمسؤولية

ينبغي أن يكون هذا الملف نقطة دخول محددة لبناء المكونات الأصلية اللازمة لتشغيل GPlatform على Android. مسؤولياته هي:

1. التحقق من منصة البناء وNDK toolchain ونسخ الأدوات المقفلة.
2. فرض عقد ABI وAndroid API وC++ compiler وC++ runtime.
3. تركيب target graph من أهداف المستويات المالكة بترتيب اعتماد صحيح.
4. توفير واجهة CMake تجميعية مستقرة للمستهلكين.
5. فصل أهداف الإنتاج عن الاختبارات وأدوات المضيف.
6. إظهار أخطاء مبكرة قابلة للتشخيص عند غياب اعتماد أو عدم توافق إعداد.
7. ضمان أن artifacts المعلنة هي الملفات التي أنتجها البناء بالفعل.

لا ينبغي أن يحتوي هذا الملف على تنفيذ C++، أو منطق تصدير Android، أو نسخ مصادر المستويات إلى مجلد تجميعي، أو إنشاء أهداف شكلية لتغطية مكونات غير منفذة.

## 2. حدود الملكية والتكامل بين المستويات

يقع المدخل في Level 2 ضمن سياق AssetCooking، لكن هذا لا ينقل إليه ملكية المكونات التي يجمعها.

| المستوى | التكامل المتوقع | حد المسؤولية |
|---|---|---|
| Level 1 — Foundation | JobSystem والخدمات الأساسية | استهلاك target الأصلي دون إعادة تعريفه أو نسخ مصادره |
| Level 2 — Asset Content Management | Android Asset Provider | ملكية تنفيذ Android assets وواجهاته تبقى هنا |
| Level 5 — Rendering and 3D Engine | Vulkan وOpenGL ES | استهلاك أهداف backend الرسمية، مع إبقاء تنفيذ العرض في Level 5 |
| Level 6 — Game Runtime and Execution | Android lifecycle وhost coordination | التمييز بين Interface targets وبين مكتبة تشغيل فعلية |
| Level 7 — Audio Engine | Android audio runtime | بناء هدف الصوت المملوك للمستوى دون إدخال أدوات workstation المكتبية |

يجب أن يكون اتجاه الاعتماد من مدخل Android إلى أهداف المستويات، لا العكس. ينبغي أن تبقى المستويات قابلة للبناء وفق منصاتها دون الاعتماد على هذا المدخل.

## 3. عقد NDK وCMake

### 3.1 التحقق من toolchain

يجب رفض أي configure لا يستخدم Android NDK cross-compilation فعلياً. ويجب التحقق من:

- تفعيل `ANDROID`.
- وجود `CMAKE_ANDROID_NDK` وصحة مساره.
- وجود `build/cmake/android.toolchain.cmake` داخل NDK المحدد.
- أن toolchain الفعلي هو NDK الرسمي، أو أن vcpkg يمرره عبر `VCPKG_CHAINLOAD_TOOLCHAIN_FILE` وفق عقد chainload صحيح.
- عدم محاولة تغيير toolchain بعد بدء configure.
- أن المسار الذي جرى التحقق منه هو نفسه المستخدم فعلياً في البناء.

لا يكفي وجود NDK في الجهاز إذا كان CMake يستخدم toolchain آخر. يجب أن تذكر رسالة الفشل المتغير والمسار الفعلي والمتوقع وطريقة التصحيح.

### 3.2 ملف القفل مصدر الحقيقة

المرجع الرسمي هو:

`Platforms/Android/Exporter/toolchain/android-toolchain.lock.json`

يجب قراءة الإصدارات منه بدلاً من تكرارها في عدة ملفات. وفق النسخة التي تمت مراجعتها أثناء إعداد هذه الوثيقة، القيم ذات الصلة هي:

- Android NDK: `28.2.13676358`
- CMake: `3.31.6`
- compileSdk: `36`
- targetSdk: `36`
- minSdk: `29`
- Build Tools: `36.0.0`

يجب التحقق من إصدار NDK من `source.properties`، ومن CMake الفعلي المستخدم. لا ينبغي فرض Android Studio أو Gradle كشرط لبناء C++ إن لم تكن تلك الأدوات مستخدمة في هذه المرحلة؛ لكل مرحلة متطلباتها ومكان التحقق منها.

## 4. ABI وAndroid API

مصفوفة ABI المعلنة حالياً للبناء الأصلي هي:

- `arm64-v8a`
- `x86_64`

يجب رفض أي ABI آخر برسالة تسرد القيم المدعومة. ويجب التوفيق بين `ANDROID_ABI` و`CMAKE_ANDROID_ARCH_ABI` وعدم قبول قيمتين متعارضتين.

يجب اشتقاق Android API level من lock file أو إعداد موثق، وعدم الخلط بين `compileSdk` و`targetSdk` و`minSdk` و`ANDROID_PLATFORM`.

كل ABI يجب أن يُبنى في binary directory مستقل. لا يجوز مشاركة CMake cache بين معماريتين مختلفتين، ولا يجوز إعادة استخدام نواتج ABI سابق.

## 5. سياسة C++ وLinking

يجب أن يفرض المدخل عقداً متسقاً على جميع أهداف Android:

- معيار C++ موحد، والحد الأدنى المتوافق مع المكونات الحالية هو C++20.
- مترجم NDK Clang حصراً لأهداف Android.
- C++ runtime موحد وفق سياسة المشروع، والمتوقع هنا `c++_shared`.
- عدم تعارض `ANDROID_STL` و`CMAKE_ANDROID_STL_TYPE`.
- تفعيل Position Independent Code للأهداف الثابتة التي قد ترتبط بمكتبات مشتركة.
- منع تسرب تعريفات Windows وخيارات MSVC إلى أهداف Android.
- عدم تمرير خيارات linker خاصة بهدف واحد إلى جميع المكونات دون مبرر.
- عدم تكرار الربط بمكتبات النظام إذا كانت أهداف المالك تنقلها بالفعل عبر واجهاتها العامة.

يجب أن تكون خيارات التحذير والـ compile definitions خاصة بالأهداف وبحاجة فعلية. تجنب تعديل متغيرات CMake العامة بما يؤثر في المشروع الأم أو وحدات غير مملوكة لهذا المدخل.

## 6. تركيب target graph

يجب استخدام `add_subdirectory` للمكونات التي تملك CMakeLists خاصة بها، مع binary directory منفصل لكل مكون. ترتيب الإدراج يجب أن يعكس الاعتماديات الفعلية، لا ترتيباً شكلياً للمجلدات.

قبل الربط بهدف اختياري، تحقق من وجوده باستخدام `if(TARGET ...)`. أما الهدف الإلزامي الغائب فيجب أن يسبب configure failure واضحاً، لا تخطياً صامتاً.

### 6.1 Level 1 — JobSystem

يستهلك الهدف من مساره الأصلي في Level 1. يجب المحافظة على واجهاته وC++20 واعتماد Threads، ومنع تعريفات Win32 على Android. لا تعِد تعريف الهدف أو تجميع مصادره مرة ثانية في هدف بديل.

### 6.2 Level 5 — Graphics

استهلك أهداف Vulkan وOpenGL ES التي يعرّفها Level 5. يجب إبقاء الفصل بين backend Vulkan وbackend OpenGL ES، وربط مكتبات Android النظامية مثل Android وEGL وGLESv3 وVulkan من خلال أهدافها المالكة.

لا تفترض أن وجود هدف renderer يعني أن كل backend مطلوب في كل منتج. يجب أن تكون سياسة اختيار Vulkan أو GLES أو كليهما صريحة، وأن تُرفض التهيئة إذا طلبت مكوناً غير متاح.

### 6.3 Level 6 — Android Runtime

يجب التمييز بين:
- مكتبة فعلية تنتج ELF shared object.
- هدف `INTERFACE` ينقل include directories أو compile features أو روابط.
- عقد lifecycle/host coordination لا ينتج بذاته ملفاً قابلاً للتوزيع.

لا تعلن عن runtime `.so` ولا تدرجه في artifacts أو manifest ما لم يوجد target فعلي ينتجه. يجب أن تعكس تقارير البناء هذه الحقيقة دون تضخيم.

### 6.4 Level 7 — Audio

استدعِ نقطة البناء الرسمية في Level 7 واحترم وضع Android audio-only:

- بناء وحدات الصوت المطلوبة للتشغيل فقط.
- عدم إدخال Audio Workstation أو أدوات سطح المكتب في تطبيق Android.
- احترام متطلبات الاعتماديات الخارجية مثل miniaudio ومسار include الموثق.
- عدم نسخ أو إعادة تجميع مصادر الصوت خارج ملكية Level 7.
- فصل اختبارات المضيف عن artifacts الإنتاجية.

ينبغي أن تكون خيارات مثل `GPLATFORM_AUDIO_ONLY_BUILD` و`GPLATFORM_AUDIO_BUILD_TESTS` ذات ملكية وتعريف واضحين. لا تغيّر `BUILD_TESTING` أو متغيرات عامة بصورة دائمة؛ احفظ الحالة السابقة واستعدها متى أمكن.

### 6.5 Level 2 — Android Asset Provider

يجب بناء Android Asset Provider من مصدره الأصلي، وإتاحة include directories وcompile features الصحيحة، وربطه بمكتبات Android المطلوبة.

تبقى دورة حياة `AAssetManager` وملكية الموارد وتحريرها ضمن تنفيذ Level 2. لا تضع منطق إدارة الأصول داخل ملف التجميع ولا تنشئ تنفيذاً ثانياً للمزود.

## 7. واجهة الربط الموحدة

ينبغي توفير هدف تجميعي مستقر، مثل:

- `GPlatformAndroidNative`
- `GPlatform::AndroidNative`

إذا كان الهدف `INTERFACE`، فيجب أن يظل واجهة ربط ونقل اعتماديات، لا مكتبة فعلية ولا artifact. يجب أن:

1. ينقل الاعتماديات العامة اللازمة للمستهلك.
2. لا يربط أهدافاً غير موجودة.
3. يحافظ على ترتيب static link dependencies عند الحاجة.
4. لا يكشف build paths أو مسارات جهاز المطور.
5. يميز بين `BUILD_INTERFACE` و`INSTALL_INTERFACE`.
6. لا يصدّر أهدافاً داخلية غير مقصودة.
7. لا يدّعي إنتاج ملف `.so` لمجرد وجود target تجميعي.

كل مكتبة فعلية يجب أن تمتلك target واسم إخراج وخصائص ABI وتثبيتاً مستقلاً.

## 8. أهداف البناء وملفات التسليم

ينبغي أن يكون هدف مثل `GPlatformAndroidNativeArtifacts` محدداً بدقة، وأن يعتمد فقط على أهداف قابلة للبناء فعلياً. لا تضع Interface targets في قائمة artifacts كما لو كانت ملفات تنفيذية.

لكل artifact فعلي، يجب أن تكون البيانات التالية قابلة للتحقق:

- CMake target المنتج.
- اسم الملف ومساره النهائي.
- ABI وELF class وELF machine.
- مالك المكون والمستوى.
- الاعتماديات الديناميكية.
- Android API ومتطلبات C++ runtime.
- متطلبات page alignment، بما فيها 16 KiB حيث تنطبق.
- رموز التصحيح ومعلومات المصدر في Debug/Profile.
- الحجم وSHA-256.

يجب ألا يحتوي مجلد التسليم على CMake cache أو object files أو نواتج وسيطة غير مطلوبة. يجب أن يعكس manifest الملفات الموجودة فعلياً، لا قائمة متوقعة أو أسماء افتراضية.

## 9. الاختبارات وعقد الجودة

يجب فصل إنتاج artifacts عن اختبارات المضيف. لا ينبغي أن يتطلب بناء Android production تشغيل اختبارات المضيف.

يجب أن تغطي اختبارات العقد على الأقل:

- configure ناجحاً لكل ABI مدعوم.
- رفض ABI غير مدعوم.
- رفض غياب NDK أو اختلاف إصداره عن lock file.
- رفض CMake غير المطابق.
- رفض toolchain غير رسمي أو غير فعال.
- اكتشاف اعتماديات النظام أو المكتبات الخارجية المفقودة.
- صحة وجود targets وترتيب الاعتماديات.
- عدم تسرب خيارات Windows إلى Android.
- عدم تسجيل Interface target كـ shared artifact.
- صحة ELF machine وELF class لكل ABI.
- تحقق page alignment عند انطباقه.
- صحة manifest وSHA-256 وملفات الإخراج.
- رسائل خطأ قابلة للتصرف في الحالات السلبية.

ينبغي اختبار النجاح والفشل معاً. نجاح configure في بيئة صحيحة وحده لا يثبت صلابة العقد.

## 10. إعادة الإنتاج وقابلية النقل

يجب ألا يعتمد البناء على مسارات مطور ثابتة أو Android Studio مفتوح أو متغيرات بيئة غير معلنة أو مكتبات يدوية خارج سياسة المشروع أو CMake cache قديمة.

- مرّر مسارات الاعتماديات عبر متغيرات موثقة وتحقق منها.
- اجعل مجلدات البناء خارج source tree.
- استخدم generator/build tool متوافقاً مع orchestrator وسياسة المشروع.
- لا تفرض Ninja إلا إذا كانت السياسة الرسمية تشترطه، وعندها تحقق من وجوده.
- لا تنفذ تنزيل اعتماديات أو أوامر shell أثناء configure.
- لا تستخدم `file(GLOB)` لاكتشاف مصادر الإنتاج بما يخفي تغييرات شجرة الملفات.
- لا تفترض working directory للمستخدم.
- اجعل configure/build قابلاً للتكرار من بيئة CLI نظيفة.

## 11. التثبيت والتصدير

إذا كان الهدف قابلاً للاستهلاك من مشاريع خارجية، فيجب أن تكون عملية install/export صحيحة:

- استخدام `GNUInstallDirs` عند الحاجة.
- تثبيت headers العامة فقط.
- استخدام BUILD/INSTALL interface بشكل صحيح.
- عدم تصدير target يعتمد على target غير موجود في export set.
- توفير package config وversion file عندما تكون هناك حزمة قابلة للاستهلاك.
- اختبار مشروع consumer مستقل بعد التثبيت.
- منع تسرب مسارات build والمطور إلى ملفات الحزمة.

أما إذا كان الهدف للاستخدام داخل build tree فقط، فيجب توثيق هذا الحد وعدم تقديمه كحزمة CMake قابلة لإعادة التوزيع.

## 12. جودة CMake والتشخيص

يجب أن يلتزم الملف بما يلي:

- استخدام أسماء متغيرات محلية ذات prefix خاص بالمشروع.
- تجنب تعديل cache variables العامة دون ضرورة.
- عدم إعادة تعريف متغيرات Android التي يديرها NDK.
- استخدام `CMAKE_CURRENT_SOURCE_DIR` و`PROJECT_SOURCE_DIR` و`CMAKE_CURRENT_BINARY_DIR` في سياقاتها الصحيحة.
- اشتقاق المسارات من جذر موثوق لا من working directory.
- عدم تنفيذ عمليات شبكة أو تنزيل أثناء configure.
- شروط منصة صريحة لكل مكون اختياري.
- رسائل STATUS موجزة، ورسائل FATAL_ERROR تحدد السبب والمسار والحل.
- عدم مواصلة التهيئة بعد خطأ يجعل target graph غير صالح.
- عدم تضمين منطق CI أو تشغيل GitHub Actions في هذا الملف.

## 13. شروط القبول

يُقبل هذا المدخل عندما تتحقق جميع الشروط التالية:

1. يرفض التهيئة خارج Android برسالة واضحة.
2. يتحقق من NDK toolchain الرسمي الفعلي.
3. يفرض نسخ الأدوات من lock file.
4. يقبل ABI المعلن فقط ويعزل build directory لكل ABI.
5. يوحد C++ compiler/runtime والسياسات.
6. يبني أهداف المستويات من مواقع ملكيتها دون ازدواجية.
7. يميز Interface targets عن artifacts الفعلية.
8. يقدم target تجميعياً مستقراً وصحيح الاعتماديات.
9. لا يسرّب إعدادات Windows أو اختبارات المضيف.
10. لا ينتج artifacts وهمية أو manifest مضللاً.
11. يجتاز configure/build لكل ABI مدعوم.
12. يمكن التحقق من ELF والرموز والاعتماديات والمحاذاة.
13. يعمل من CLI نظيف بمسارات موثقة.
14. لا يغير إعدادات المشروع الأم العامة دون استعادة الحالة.
15. يوفر تشخيصاً محدداً لكل فشل متوقع.

## 14. تسلسل التحقق المقترح

1. قراءة lock file والتحقق من أدوات SDK/NDK/CMake.
2. configure باستخدام NDK الرسمي وABI واحد.
3. التحقق من target graph.
4. build للأهداف المطلوبة.
5. تكرار configure/build في مجلد مستقل لكل ABI.
6. فحص ELF machine وELF class والاعتماديات والمحاذاة.
7. فحص الرموز ومعلومات التصحيح لنسخ Debug/Profile.
8. توليد manifest من artifacts الموجودة فعلياً.
9. تشغيل اختبارات العقد المخصصة عند تفعيل الاختبارات.
10. تجربة consumer مستقل إذا كانت الحزمة قابلة للتثبيت.

مثال توضيحي عام، وليس بديلاً عن orchestrator الرسمي:

```bash
cmake -S <repository-root> -B <build-dir>/arm64-v8a \
  -DCMAKE_TOOLCHAIN_FILE=<ndk>/build/cmake/android.toolchain.cmake \
  -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM=android-29 \
  -DANDROID_STL=c++_shared

cmake --build <build-dir>/arm64-v8a --target GPlatformAndroidNativeArtifacts
```

## 15. مصادر الحقيقة وحدود المواصفة

يجب مطابقة أي تطوير تنفيذي مع عقود الملفات المالكة التالية:

- `AssetCooking/CMakeLists.txt`: دمج AssetCooking وسياسة اختبارات Android المضيف.
- `Platforms/Android/Exporter/toolchain/android-toolchain.lock.json`: إصدارات الأدوات والسياسات المقفلة.
- `Platforms/Android/Exporter/python/gplatform_android_native_build.py`: orchestration، ABI، artifacts، manifest.
- `Platforms/Android/Tests/test_android_native_build.py`: اختبارات عقد البناء الأصلي.
- `Level_1_Foundation/JobSystem/CMakeLists.txt`: ملكية JobSystem.
- `Level_5_Rendering_and_3D_Engine/VulkanBackend/CMakeLists.txt` و`OpenGLESBackend/CMakeLists.txt`: أهداف العرض.
- `Level_6_Game_Runtime_and_Execution/AndroidGameRuntime/CMakeLists.txt` و`LocalizationRuntime/CMakeLists.txt`: Runtime وLocalization.
- `Level_7_Audio_Engine_and_Audio_Workstation/CMakeLists.txt`: ملكية الصوت وسياسة Android.

**قاعدة حاكمة:** عند التعارض، لا تُضف target تخمينياً ولا تتجاوز toolchain validation. يجب أولاً توحيد العقد مع مالك المصدر أو lock file أو schema.

---

**صفة المستند:** مواصفة معمارية وتشغيلية لما يجب أن يحققه الملف المستهدف. لا تعني كتابة هذه المواصفة أن البناء أو الاختبارات قد نُفذت أو اجتازت.
