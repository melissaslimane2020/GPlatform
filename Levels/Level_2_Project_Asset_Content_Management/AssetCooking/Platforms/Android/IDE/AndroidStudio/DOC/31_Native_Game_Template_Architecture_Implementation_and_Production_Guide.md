# دليل Templates/NativeGameTemplate: معمارية قالب اللعبة الأصلية والتنفيذ والتكامل الإنتاجي مع Android

## 1. الهدف وحدود الدليل

يحدد هذا الدليل كيفية تحويل:

`Levels/Level_6_Game_Runtime_and_Execution/AndroidGameRuntime/Templates/NativeGameTemplate/`

من تعريف مختصر في README إلى قالب Native Game Composition حقيقي، قابل للإصدار والاختبار، ويُستخدم عند إنشاء/تجميع تطبيق Android مصدّر من GPlatform.

المقصود بـ **NativeGameTemplate** ليس مشروع Android Studio كاملاً بديلاً عن قالب Level 2. إنه قالب طبقة اللعبة الأصلية: نقطة تركيب Native Runtime، وواجهات الربط مع GameActivity host، وتهيئة جلسة اللعبة، وتحميل إعدادات Runtime والحزمة المطبوخة، وربط Renderer وAudio عبر عقود عامة، والتعامل مع الإغلاق والفشل.

أما مشروع Android القابل للبناء (Gradle/AGP/Manifest/Java Activity/CMake/JNI libraries/assets) فمالكه:
`Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Templates/AndroidApplicationTemplate/`

يجب أن يتكامل القالبان دون نسخ متضارب أو مسؤوليات مكررة:
- AndroidApplicationTemplate يحدد شكل تطبيق Android وحاوية البناء والتعبئة.
- NativeGameTemplate يحدد تركيب مكونات اللعبة الأصلية داخل تلك الحاوية.
- AndroidHost يترجم أحداث GameActivity وAndroid إلى lifecycle/input/frame events.
- Level 6 يملك Runtime/GameSession/scene execution.
- Level 5 يملك Renderer.
- Level 7 يملك Audio.
- Level 2 يملك cooking والـ manifest والـ artifacts ونسخ القوالب وإنتاج المشروع.

هذا الدليل مواصفة تنفيذ ومعايير قبول؛ إضافة الوثيقة لا تعني أن NativeGameTemplate أصبح منفذاً أو أن لعبة Android أصبحت قابلة للتشغيل.

## 2. الوضع الحالي في المستودع

عند إعداد هذا الدليل، المسار:
`AndroidGameRuntime/Templates/NativeGameTemplate/`
يحتوي فقط على:
`README.md`

والـ README يصف النتيجة المقصودة: تحميل runtime configuration والحزمة المطبوخة، إنشاء Level 6 host، توصيل Level 5 Renderer وLevel 7 Audio عبر العقود المنشورة، والإغلاق الآمن، مع منع editor-only code وتكرار game loop.

في المقابل، يوجد في Level 2 قالب تطبيق Android فعلي يحتوي على:
- Gradle Kotlin DSL وGradle Wrapper وsettings.
- AndroidManifest وJava `GPlatformGameActivity` المشتقة من AndroidX GameActivity.
- CMake target باسم `gplatform_android_game`.
- `GameActivityHost.cpp` و`GPlatformAndroidDiagnostics`.
- إعداد GameActivity 4.4.2 عبر Prefab وABI filters لـ `arm64-v8a` و`x86_64`.
- مرحلة تحقق من native libraries وفق runtime manifest.

كما أن `AndroidGameRuntime/CMakeLists.txt` الحالي يعرّف `GPlatformAndroidLifecycle` و`GPlatformAndroidHostCoordinator` كأهداف CMake من نوع `INTERFACE`. هذه الأهداف توفر عقود/Includes وليست مكتبة Runtime تنفيذية.

إذن الحالة الدقيقة:
- NativeGameTemplate: **MISSING implementation**؛ الموجود README فقط.
- AndroidApplicationTemplate: **PARTIAL application shell**؛ فيه ملفات بناء وHost، لكن وجودها لا يثبت لعبة كاملة.
- AndroidHostCoordinator: **contract/header + tests**؛ لا تساوِ ذلك بـ Runtime production binary.
- Level 5: لا تعتبر clear/present إثباتاً لرسم scene ثلاثية الأبعاد.
- Level 7: وجود Audio API أو مكتبة لا يثبت إخراج صوت gameplay.
- Runtime asset mounting: لا تعتبر وجود manifest أو AssetStore في القالب دليلاً على تحميل مشهد حقيقي حتى يثبت end-to-end.

يجب تحديث هذه الحالة فقط بعد مراجعة المصدر والاختبارات والأدلة الفعلية، لا بعد تغيير README.

## 3. نموذج المسؤوليات والملكية

| المكوّن | المسؤولية الأساسية | ما يجب ألا يفعله |
|---|---|---|
| Level 2 Android Exporter | اختيار القالب، التحقق من المدخلات، stage assets/libs، إنشاء Gradle project، manifest، ABI، build/package | لا يملك GameSession أو Renderer implementation |
| AndroidApplicationTemplate | Android app shell، Activity، Manifest، Gradle، CMake entry، packaging hooks | لا يحتوي نسخة ثانية من Runtime أو Audio/Renderer engine |
| NativeGameTemplate | native composition/bootstrap، إنشاء runtime/session، adapters، shutdown | لا يبني APK ولا يعيد تنفيذ Activity lifecycle أو game loop |
| AndroidHost | ترجمة Android lifecycle/input/surface/focus/frame إلى contracts | لا يملك scene simulation أو asset cooking أو GPU/audio engine |
| Level 6 Runtime | GameSession، world/scene، simulation، asset runtime API، frame advancement | لا يعتمد على Android-specific Activity classes |
| Level 5 Renderer | GPU device/resources/pipelines/render graph/scene submission | لا يملك Gradle أو Android project generation |
| Level 7 Audio | device/mixer/voices/streaming/focus/audio lifecycle | لا يملك Android project template |
| Level 10 Export UI | اختيار إعدادات التصدير وعرض validation/build reports | لا ينفذ منطق القالب أو native build بنفسه |

**قاعدة حاكمة:** اتجاه الاعتماد من Android إلى واجهات GPlatform العامة. لا تسمح لـ Level 6 أو Level 5 أو Level 7 باستيراد ملفات من مجلد Templates الخاص بـ Level 2، ولا تسمح للقالب بأن ينسخ private implementation من هذه المستويات.

## 4. الشكل المستهدف للقالب

البنية التالية مرجع تنظيمي مقترح. يجب إعادة استخدام العقود الحالية وعدم إنشاء أسماء بديلة لنفس المسؤولية. لا تنشئ ملفات فارغة أو stubs لإظهار اكتمال الهيكل.

```text
AndroidGameRuntime/Templates/NativeGameTemplate/
  README.md
  template-manifest.json
  cmake/
    NativeGameComposition.cmake
  include/
    NativeGameConfig.hpp
    NativeGameBootstrap.hpp
    NativeGameDiagnostics.hpp
  src/
    NativeGameEntry.cpp
    NativeGameBootstrap.cpp
    NativeGameComposition.cpp
    NativeGameShutdown.cpp
    adapters/
      RuntimeSessionAdapter.cpp
      RendererAdapter.cpp
      AudioAdapter.cpp
  config/
    native-game-defaults.json
  tests/
    NativeGameTemplateContractTests.cpp
    NativeGameBootstrapTests.cpp
    NativeGameFailurePathTests.cpp
```

قد تبقى بعض الملفات في AndroidApplicationTemplate أو في Level 6 إذا كانت هناك ملكية قائمة بالفعل. المطلوب فصل المسؤوليات لا فرض نقل ميكانيكي. وثّق بوضوح الملفات التي تُنسخ إلى المشروع الناتج، والملفات التي تُبنى مباشرة من المصدر المشترك، والملفات التي تُستورد كمكتبات.

## 5. اختيار استراتيجية الدمج مع قالب Level 2

اعتمد استراتيجية واحدة لكل مكوّن، وسجلها في template manifest:

### A. Shared-source composition

يحتفظ NativeGameTemplate بمصدر composition مشترك يُدرج في CMake للمشروع الناتج، بينما تبقى عقود Runtime/Renderer/Audio في مستوياتها المالكة.

مزاياها:
- لا تتطلب توليد نسخ C++ كثيرة.
- يسهل ربط اختبارات host-side بالمصدر نفسه.
- يمكن مراجعة source revision واحدة.

مخاطرها:
- مسارات المصدر داخل المستودع يجب أن تكون مستقرة في بيئة التصدير.
- يجب أن يكون تصدير المشروع مستقلاً عن مسارات جهاز المطور؛ لا تترك include/source paths إلى مجلد checkout بعد التصدير.

### B. Versioned template materialization

يقوم Level 2 بنسخ مجموعة ملفات NativeGameTemplate إلى مشروع التصدير مع رقم إصدار وhash لكل ملف.

مزاياها:
- المشروع الناتج self-contained.
- يمكن فتحه وبناؤه بعد نقل مجلد المشروع.

مخاطرها:
- النسخ قد تتباعد عن المصدر.
- يجب أن تكون عملية التحديث واعية بإصدار القالب وملكية التغييرات المحلية.

### C. Prebuilt native artifacts

يمكن استخدام مكتبات Runtime/Renderer/Audio المبنية مسبقاً لكل ABI، لكن composition/host adapter يظل متوافقاً مع ABI منشور.

يجب التحقق من:
- ABI architecture.
- API/ABI version و`struct_size`.
- dependency closure وELF SONAME.
- hashes وbuild IDs.
- symbol availability.
- توافق NDK/STL/runtime وminimum API.
- عدم خلط artifacts من commits مختلفة.

لا تستخدم استراتيجية هجينة عشوائية. يجوز الجمع بين الخيارات عندما يكون لكل مكوّن قرار واضح ومعلن. ممنوع نسخ مكتبات prebuilt إلى المصدر كأنها مصدر قابل للتحرير.

## 6. Template Manifest والعقود

أنشئ manifest versioned للقالب يصف ما يحتاجه Level 2 لتوليده. لا تجعل القيم المهمة مبعثرة في Python وGradle وCMake وJSON.

الحد الأدنى من الحقول المنطقية:
- `schemaVersion` و`templateId` و`templateVersion`.
- `minimumExporterVersion` و`runtimeApiVersion`.
- `hostContractVersion` و`rendererApiVersion` و`audioApiVersion`.
- `entryPoint` واسم native target واسم المكتبة.
- مصادر القالب ووجهات materialization.
- المكتبات المطلوبة والاختيارية.
- ABI matrix.
- runtime manifest schema وموضعه.
- entry scene/project package identity.
- متطلبات Android API وGameActivity/Prefab.
- feature flags مدعومة وممنوعة.
- hashes للملفات الثابتة أو bundle digest.
- شروط التحقق والاختبارات المطلوبة.

مثال توضيحي للهيكل فقط؛ يجب مطابقة schema الفعلية التي يعتمدها Level 2 قبل اعتماد أسماء الحقول:

```json
{
  "schemaVersion": 1,
  "templateId": "gplatform.android.native-game",
  "templateVersion": "1.0.0",
  "runtimeApiVersion": 1,
  "entryPoint": "gplatform_native_game_create",
  "nativeTarget": "gplatform_android_game",
  "abis": ["arm64-v8a", "x86_64"],
  "runtimeManifest": "assets/gplatform/gplatform-runtime-manifest.json",
  "requires": {
    "gameActivity": true,
    "runtime": true,
    "renderer": true,
    "audio": false
  }
}
```

لا تعتمد المثال قبل ربطه بـ manifest schema الحقيقي. يجب رفض unknown mandatory fields، وإصدار schema migrations صريحة، والتحقق من أن كل ABI مطلوب لديه كل artifact إلزامي.

## 7. Native composition API

يجب أن يكون للقالب حد API صغير وثابت، ويفضل C ABI أو C++ interface داخل نفس binary إذا كانت جميع المكونات تُبنى معاً.

متطلبات API:
- دالة إنشاء واحدة ذات نتيجة صريحة وopaque handle.
- دالة destroy واحدة idempotent وفق contract موثق.
- دوال lifecycle/input/frame لا تستقبل كائنات Android غير مملوكة لها إلا عبر adapter.
- version negotiation قبل استدعاء function table.
- `struct_size` لكل struct قابل للتوسع.
- أنواع ثابتة العرض؛ لا STL أو exceptions عبر C ABI.
- error code + diagnostic context؛ لا تعتمد على نص log وحده.
- ملكية واضحة للذاكرة والـ handles والـ strings.
- تحديد thread affinity لكل function.

لا تصمم API ثانية تكرر `AndroidHostCoordinator`. NativeGameTemplate يبني adapters ويركب العقود، بينما AndroidHost يستقبل Android events وينسق lifecycle.

## 8. Bootstrap transaction

يجب أن يكون bootstrap عملية مرحلية يمكن إلغاؤها وتنظيفها، لا مجموعة عمليات متفرقة داخل `android_main`.

التسلسل المرجعي:
1. استلام إعدادات Exporter validated وقراءة template/runtime API versions.
2. التحقق من ABI الحالي ومكتباته وdependency closure.
3. قراءة runtime manifest والتحقق من schema/hash/build identity.
4. تهيئة Android AssetProvider من Level 2 وربطه بـ Runtime Asset API.
5. إنشاء Runtime context من Level 6 عبر public factory/ABI.
6. تحميل game package والـ entry scene عبر Runtime؛ لا تفسر scene files في القالب.
7. إنشاء Renderer من Level 5 عبر public API، والتحقق من backend/device capabilities.
8. إنشاء Audio من Level 7 إذا كان مطلوباً في manifest.
9. إنشاء Session/Host adapters وربطها بـ AndroidHostCoordinator.
10. تحقق نهائي من جميع capabilities المطلوبة قبل إعلان READY.
11. بدء session عند lifecycle المناسب؛ لا تبدأ rendering قبل وجود surface صالحة.
12. تسجيل build/session/device identifiers في diagnostics.

قد تختلف الخطوات حسب عقود التنفيذ الفعلية، لكن يجب أن تكون dependencies صريحة. لا تنشئ Runtime أو Renderer مرتين إذا كان Host الحالي يملك دورة الإنشاء. يجب أن توجد نقطة composition واحدة فقط.

### Transactional rollback

إذا فشل أي جزء:
- أوقف callbacks/frames الجديدة.
- لا تعلن READY.
- أوقف session إن بدأت.
- افصل renderer إن اتصل.
- أوقف Audio إن بدأ.
- حرر Runtime وAssetProvider وlibraries بترتيب عكسي.
- اجمع كل أخطاء cleanup مع السبب الأصلي.
- لا تترك partially initialized singleton قابلاً لإعادة الاستخدام.

يجب أن تكون كل خطوة قابلة للاختبار عبر fault injection.

## 9. الربط مع AndroidHost وGameActivity

AndroidApplicationTemplate الحالي يملك `GPlatformGameActivity` و`GameActivityHost.cpp`. لا تنقل Activity أو native glue إلى NativeGameTemplate بطريقة تنتج نقطتي دخول أو event loops.

التقسيم المقترح:
- Java Activity: نقطة الدخول Android، وتحميل native library.
- GameActivity glue: إدارة أحداث Android وفق النسخة المعتمدة من AndroidX.
- AndroidHost: app commands، Surface، focus، input، frame scheduling.
- NativeGame composition: إنشاء مكونات GPlatform وتوصيل adapters.
- Level 6: تنفيذ session/gameplay.

يجب أن يمر كل حدث lifecycle عبر Coordinator canonical واحد. لا تنشئ Choreographer loop ثانياً داخل NativeGameTemplate. لا تستخدم NDK `android_native_app_glue` بالتوازي مع نسخة GameActivity المضمنة في AAR؛ اتبع نسخة GameActivity/Prefab المثبتة في AndroidApplicationTemplate. توثيق Android الرسمي يشرح أن GameActivity AAR يضم Java وnative glue/Prefab، وأن مكتبة GameActivity يجب أن تكون متوافقة بين Activity وCMake وManifest.

### شروط الربط
- اسم المكتبة في `System.loadLibrary` يطابق CMake target وManifest metadata.
- لا يوجد `android_main` مكرر.
- لا يوجد native_app_glue مكرر.
- لا توجد lifecycle callbacks تتجاوز Coordinator.
- NativeGame composition لا يحتفظ بـ ANativeWindow borrowed pointer؛ يترك الملكية لـ Renderer adapter وفق عقد ANativeWindow.
- لا يعاد جدولة frame بعد Pause/SurfaceDestroyed/Destroy.
- input payload ينسخ قبل انتهاء عمر GameActivity input buffer.

## 10. التكامل مع Level 2 Exporter

Level 2 هو المستهلك والمنفذ لقالب NativeGameTemplate.

### المدخلات
- project descriptor موثوق.
- cooked package وruntime manifest.
- entry scene.
- runtime configuration.
- target ABIs وAndroid API.
- feature profile (renderer backend/audio/input/profiling).
- artifact registry بمسارات وhashes.
- template version and compatibility constraints.

### خطوات التوليد
1. تحقق من project identity وexport settings.
2. تحقق من وجود template version متوافق مع Runtime/Host/Renderer/Audio APIs.
3. تحقق من عدم وجود paths خارج workspace المسموح.
4. أنشئ output directory جديداً ولا تكتب فوق مشروع موجود بصمت.
5. انسخ/اربط ملفات القالب وفق strategy.
6. حقن قيم المشروع في ملفات محددة بقائمة allowlist؛ لا تنفذ string replacement شاملاً.
7. stage runtime manifest وcooked package والأصول المطلوبة.
8. stage native artifacts لكل ABI.
9. تحقق من hashes وELF architecture وsymbols وdependencies.
10. تحقق من CMake target وGradle/Manifest/library-name consistency.
11. اكتب generation report مع source revision وtemplate version.
12. نفذ validation/build وفق طلب المستخدم وسياسة الأتمتة.

### منع path traversal وحقن القوالب
- استخدم canonical paths.
- ارفض absolute paths و`..` وsymlink escape.
- لا تمرر project name مباشرة إلى CMake/Gradle/shell.
- استخدم escaping مناسباً لكل صيغة (JSON/XML/Kotlin/CMake).
- لا تنفذ shell interpolation لقيم user-controlled.
- اجعل الملفات المسموح تعديل placeholders فيها معلنة.
- تحقق من أن الناتج لا يحتوي secrets أو local.properties أو signing credentials.

### Reproducibility
نفس project input + template version + toolchain lock + artifact hashes يجب أن ينتج نفس ملفات التوليد المنطقية. استبعد timestamps المتغيرة أو machine paths من manifest canonical hash، أو افصل build metadata المتغيرة عن content identity.

## 11. التكامل مع AndroidApplicationTemplate

AndroidApplicationTemplate هو حاوية Gradle/Android. يجب ألا ينسخ NativeGameTemplate إعدادات Gradle/Manifest/CMake العامة إلى مجلد آخر.

يجب أن يحدد تكامل CMake:
- target واحد واضح يضم Entry/Composition/Host adapter المطلوب.
- public include dirs من Level 6/5/7 وLevel 2 asset API.
- link targets للأسماء الفعلية الموجودة.
- compile definitions حسب feature profile.
- ABI-specific imported libraries أو source targets.
- dependencies order وlink options.
- منع duplicate GameActivity glue.
- فشل configure عند غياب required target/API.

ويجب أن يضمن Gradle:
- Activity والـ Manifest وCMake يستخدمون native library name نفسه.
- ABI filters تطابق manifest/artifacts.
- prefab/GameActivity version موحد.
- preBuild native artifact verification يسبق packaging.
- Release symbols محفوظة مع نفس APK/AAB وSHA-256.
- لا تتضمن Release debug-only permissions أو test hooks.
- لا يوجد placeholder artifact أو stub لإرضاء linker.

لا تعتبر نجاح Gradle build دليلاً على أن NativeGame composition يعمل runtime.

## 12. التكامل مع Level 6 Runtime

Level 6 يملك lifecycle-neutral Runtime APIs وGameSession وscene/world execution. NativeGameTemplate يركّب هذه الخدمات ولا يعيد تنفيذها.

المطلوب:
- Runtime creation من configuration validated.
- ربط AssetProvider/AssetStore عبر Level 2 public API.
- تحميل package وentry scene عبر Runtime loader.
- Session واحدة لكل app process/game instance وفق policy.
- frame advancement عبر session API.
- input/display/focus/memory events تصل إلى Runtime APIs.
- pause/resume/stop متسقة مع Coordinator.
- إغلاق resources مرة واحدة.

لا تسمح للقالب بقراءة ملفات scene أو تعديل world مباشرة. لا تضف لعبة demo أو placeholder scene باعتبارها Runtime. اختبار القالب يجب أن يستخدم fixture project معروفاً ومشهد اختبار حقيقياً.

## 13. التكامل مع Level 5 Renderer

NativeGameTemplate لا ينشئ Vulkan instance أو swapchain بنفسه، ولا يحتفظ GPU resources. هو يستدعي Renderer public API ويقدم configuration وcapabilities.

الحد الأدنى:
- اختيار backend وفق export profile/device support.
- إنشاء renderer بعد التحقق من API/ABI.
- إبلاغ AndroidHost بـ renderer adapter.
- التعامل مع surface generation وresize وdetach.
- التحقق من required features قبل إعلان ready.
- إرسال scene/frame requests عبر Level 6/Renderer contract.
- جمع renderer diagnostics دون نقل تفاصيل backend إلى Level 2.

clear/present smoke test لا يثبت Renderer مكتمل. يجب أن يثبت اختبار قبول مستقل mesh/material/texture/shader/scene submission على Android وفق دليل 3D Renderer.

## 14. التكامل مع Level 7 Audio

Audio اختيار feature معلن، لا implicit assumption:
- إذا `audio.required=true` فغياب المكتبة أو API أو الجهاز يمنع READY.
- إذا كان optional، يعلن التطبيق degraded capability بوضوح.
- Audio lifecycle يدار من Level 7 عبر adapter.
- AndroidHost يمرر Focus/lifecycle.
- NativeGameTemplate لا ينفذ mixer أو gameplay sound policy.
- يجب اختبار device initialization، focus loss/gain، pause/resume، streaming، shutdown والفشل الجزئي.

لا تعتبر وجود `libgplatform_audio.so` دليلاً على صوت فعلي في اللعبة.

## 15. Asset Package وRuntime Manifest

يجب أن يتطابق العقد بين Asset Cooker وExporter وNativeGameTemplate وLevel 6.

تحقق من:
- schema version.
- project/package ID.
- build ID/content digest.
- entry scene ID/path.
- asset IDs وhashes والأحجام.
- compression/codec/platform variants.
- path normalization وعدم وجود traversal.
- required vs optional assets.
- shader/material/mesh formats المدعومة.
- streaming/chunk metadata إذا كانت مدعومة.
- integrity قبل الاستعمال أو وفق streaming verification policy.

لا تضع asset cooking داخل NativeGameTemplate. لا تعتبر نسخ مجلد assets إلى APK دليلاً على أن Runtime يستطيع فتحه أو تحميل scene. اختبر فتح وقراءة/seek/close عبر AssetProvider ثم تحميل entry scene.

## 16. Feature profiles وBuild variants

يجب أن يكون للقالب feature profile موحد يترجم إلى manifest وCMake وGradle وruntime config. أمثلة features:
- Vulkan/GLES support.
- Audio required/optional.
- touch/controller/keyboard.
- profiling/diagnostics.
- asset delivery mode.
- validation layers في Debug/Profile فقط.
- architecture/ABI matrix.

قواعد:
- كل feature له owner وschema وdefault موثق.
- unsupported feature يسبب validation error أو fallback معلن.
- لا تترك flag في Gradle لا ينعكس على native config.
- لا تجعل Release يعتمد على validation/debug libraries غير المسموح بها.
- لا تضع أسرار التوقيع داخل template.
- فصل Debug/Release/Profile يجب أن يكون متسقاً عبر Gradle وCMake والـ runtime manifest.

## 17. ABI وToolchain Compatibility

القالب لا يقرر toolchain independently؛ Level 2 Toolchain Lock هو المصدر الموحد لـ JDK/Gradle/AGP/SDK/NDK/CMake.

لكل ABI:
- يجب وجود كل native library مطلوبة.
- ELF machine/type/SONAME/dependencies صحيحة.
- API level متوافق.
- C++ runtime/STL policy موحدة.
- symbol exports مطابقة لعقد C ABI.
- native debug symbols محفوظة.
- page-size compatibility مفحوصة وفق متطلبات Android المستهدفة.
- لا تخلط x86_64 emulator artifacts مع arm64-v8a device artifacts.

اختبر على ABI المعلن، لا تكتفِ بتغيير `abiFilters` إلى قائمة أطول. وجود اسم ABI في manifest لا يثبت أن المكتبة بنيت له.

## 18. Diagnostics وObservability

يجب أن يضيف القالب correlation IDs تربط:
- export operation.
- template version.
- project/package ID.
- build ID.
- ABI/device.
- runtime instance/session.
- surface generation/frame index.
- crash/tombstone/trace artifacts.

سجل مراحل bootstrap وcapabilities وfailure codes، مع rate limiting وحجم محدود. لا تسجل signing secrets أو بيانات شخصية أو asset contents. لا تستدعِ logger mutex-backed من audio callback أو render hot path أو signal handler.

التقارير يجب أن تفرق بين:
- template materialized.
- Gradle configured.
- native libraries verified.
- APK/AAB built.
- Activity launched.
- Runtime initialized.
- entry scene loaded.
- scene rendered.
- gameplay input accepted.
- audio operational.
- lifecycle/recovery passed.

لا تستخدم Boolean واحداً باسم `playable` قبل إثبات جميع الشروط.

## 19. الاختبارات المطلوبة

### Template static/contract tests
- كل required file موجود ومعلن في manifest.
- لا يوجد editor-only dependency.
- لا توجد NDK glue duplicate.
- native library name consistent.
- template placeholders كلها معروفة ومستهلكة.
- لا يوجد unresolved placeholder في output.
- لا توجد absolute developer paths أو secrets.
- CMake target graph يطابق manifest.
- كل imported artifact له ABI/hash/version.

### Generator tests
- توليد مشروع من fixture project.
- أسماء package/app label وversion code escaping.
- project paths فيها مسافات وUnicode.
- رفض traversal وsymlink escape.
- رفض missing runtime/renderer/audio required artifacts.
- deterministic generation.
- عدم overwrite output دون explicit policy.
- regeneration/version upgrade behavior.
- report يحدد template/source hashes.

### Native tests
- bootstrap success.
- failure injection عند كل مرحلة.
- rollback وdestroy idempotency.
- API version/struct_size mismatch.
- missing symbol/library.
- invalid runtime manifest.
- asset provider errors.
- scene load failure.
- renderer attach/device failure.
- optional/required audio policy.
- lifecycle event ordering.
- no duplicate session/loop.

### Android integration
- configure CMake لكل ABI.
- Gradle Debug/Release/Profile builds.
- verify native artifact manifest.
- inspect APK/AAB contents.
- install and launch GameActivity.
- Runtime creation + asset mount + entry scene load.
- scene draw حقيقي.
- touch/key/controller يغير game state.
- audio output عند تفعيله.
- pause/resume/focus/surface recreation.
- memory pressure/shutdown.
- capture Logcat/tombstone/Perfetto evidence.

Mocks وstatic tests لا تثبت integration على جهاز فعلي.

## 20. خطة التنفيذ

1. **Inventory & ownership:** توثيق الملفات الحالية في NativeGameTemplate وAndroidApplicationTemplate وAndroidHost؛ لا تنقل ملفات قبل رسم dependency graph.
2. **Contract freeze:** تثبيت runtime/host/renderer/audio/asset ABI versions وownership/threading.
3. **Template manifest:** تعريف schema وcompatibility rules وfile inventory.
4. **Composition boundary:** تحديد نقطة إنشاء واحدة للـ Runtime/Session/Renderer/Audio.
5. **Bootstrap transaction:** تنفيذ إنشاء الموارد والتحقق وrollback.
6. **AndroidHost wiring:** إزالة أي duplication مع GameActivityHost الحالي وربط Coordinator canonical.
7. **Level 2 generator:** materialize/compose template deterministically مع hashes وتقارير.
8. **Build graph:** دمج CMake/Gradle/Manifest/ABI/Prefab عبر AndroidApplicationTemplate.
9. **Runtime assets:** ربط AssetProvider وentry scene end-to-end.
10. **Renderer/audio:** تفعيل required capabilities عبر العقود الفعلية.
11. **Test matrix:** contract/generator/native/Android device tests.
12. **Production hardening:** security/performance/recovery/symbols/release acceptance.

كل مرحلة يجب أن تنتج code + tests + evidence. لا تستبدل التنفيذ بملفات README أو stubs.

## 21. بوابات قبول الإنتاج

| البوابة | معيار القبول | الدليل المطلوب |
|---|---|---|
| T0 Ownership | لا ازدواجية بين Level 2/6/Host | dependency graph + code review |
| T1 Template | template manifest وملفات source متطابقة | hash/file inventory tests |
| T2 Generation | مشروع مستقل deterministic | fixture output + generation report |
| T3 Toolchain | configure/build لكل ABI | CMake/Gradle logs |
| T4 Artifact integrity | المكتبات صحيحة ومتطابقة مع manifest | SHA-256 + ELF inspection |
| T5 Bootstrap | Runtime وAssetProvider ينشآن دون rollback failure | device logs + fault tests |
| T6 Scene | entry scene تُحمّل وتُنفذ | runtime report |
| T7 Renderer | مشهد فعلي يرسم | frame capture/screenshot + renderer evidence |
| T8 Input | أحداث Android تغير حالة اللعبة | automated/manual test evidence |
| T9 Audio | audio يعمل وفق required/optional policy | device evidence |
| T10 Lifecycle | pause/resume/focus/surface recreation مستقرة | stress test logs |
| T11 Package | APK/AAB صالح ويحتوي المكونات المطلوبة | package inspection + hashes |
| T12 Release | symbols/reproducibility/security | release evidence bundle |

أي بوابة NOT RUN أو BLOCKED تعني أن الجاهزية غير مثبتة.

## 22. Definition of Done

لا يعد NativeGameTemplate إنتاجياً إلا عندما:
- يحتوي تنفيذ composition فعلياً وليس README فقط.
- له manifest/version compatibility contract.
- لا يكرر AndroidApplicationTemplate أو AndroidHost أو game loop.
- ينشئ Runtime/GameSession واحدة من Level 6.
- يربط cooked package وentry scene عبر AssetProvider.
- يربط Level 5 Renderer وLevel 7 Audio عبر APIs موثقة.
- يملك rollback/cleanup صحيحاً لكل فشل جزئي.
- Level 2 يستطيع توليده بصورة deterministic ومستقلة عن مسارات المطور.
- ينجح CMake/Gradle لكل ABI معلن.
- ينجح APK/AAB inspection والتثبيت.
- يتم تشغيل scene حقيقية وإدخال فعلي على جهاز Android.
- توجد أدلة lifecycle/performance/recovery/release قابلة لإعادة الإنتاج.

## 23. مراجع المستودع المرتبطة

- `Levels/Level_6_Game_Runtime_and_Execution/AndroidGameRuntime/Templates/NativeGameTemplate/README.md`
- `Levels/Level_6_Game_Runtime_and_Execution/AndroidGameRuntime/CMakeLists.txt`
- `Levels/Level_6_Game_Runtime_and_Execution/AndroidGameRuntime/include/GPlatform/Runtime/Android/AndroidHostCoordinator.hpp`
- `Levels/Level_6_Game_Runtime_and_Execution/AndroidGameRuntime/Tests/AndroidHostCoordinatorTests.cpp`
- `Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Templates/AndroidApplicationTemplate/`
- `Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Templates/README.md`
- `Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/`
- `27_Android_Game_Runtime_Architecture_Implementation_and_Production_Guide.md`
- `28_Android_Complete_3D_Renderer_Architecture_Implementation_and_Production_Guide.md`
- `30_AndroidHost_Runtime_Architecture_Implementation_and_Production_Guide.md`

## 24. مراجع Android الرسمية

- GameActivity overview: https://developer.android.com/games/agdk/game-activity
- GameActivity setup and Prefab integration: https://developer.android.com/games/agdk/game-activity/get-started
- NativeActivity to GameActivity migration: https://developer.android.com/games/agdk/game-activity/migrate-native-activity
- Android NDK CMake: https://developer.android.com/ndk/guides/cmake

توضح مراجع Android أن GameActivity موزعة عبر AndroidX AAR، وأن Prefab يتيح ربط مكتبة C/C++ أو مصادرها عبر CMake، وأن native glue التابعة لـ GameActivity يجب ألا تخلط مع نسخة NDK native_app_glue أخرى. يجب دائماً مطابقة هذه التفاصيل مع الإصدار المثبت فعلياً في AndroidApplicationTemplate.

---

**الخلاصة التنفيذية:** NativeGameTemplate هو قالب تركيب اللعبة الأصلية، وليس قالب تطبيق Android كاملاً. Level 2 يولد التطبيق، AndroidHost يترجم أحداث النظام، NativeGameTemplate يركب المكونات، وLevel 6/5/7 تملك Runtime/Renderer/Audio. النجاح الإنتاجي يعني أن هذا المسار يعمل end-to-end على APK حقيقي وجهاز فعلي، وليس أن مجلد القالب أو وثيقته موجودان.
