# دليل AndroidHost: معمارية مضيف Android Runtime والتنفيذ والتكامل الإنتاجي مع GPlatform

## 1. الهدف والنطاق

يحدد هذا الدليل كيفية بناء المكوّن `AndroidHost/` الموجود ضمن `Levels/Level_6_Game_Runtime_and_Execution/AndroidGameRuntime/AndroidHost/` بوصفه طبقة الاستضافة الأصلية التي تصل Android وAndroidX GameActivity بالـ Runtime الموحد للعبة.

AndroidHost هو **Platform Host Boundary**: يستقبل أوامر Activity وWindow/Surface وFocus وInput، وينسق عمر الجلسة والنافذة، ويمرر توقيت الإطار والأحداث إلى عقود GPlatform، ويرتب الإقلاع والإغلاق والتشخيص. ليس محركاً مستقلاً، ولا Game Loop ثانياً، ولا Renderer، ولا Audio Engine، ولا Asset Cooker، ولا Exporter.

الهدف الإنتاجي هو تطبيق Android مولّد من Level 2 يقلع عبر GameActivity، وينشئ Runtime/GameSession حقيقية واحدة، ويربط المشروع والأصول والمشهد والإدخال والرسم والصوت، ويتعامل مع Surface recreation وPause/Resume وFocus وLow Memory والإغلاق، مع أدلة اختبار لكل ABI وجهاز مستهدف.

وجود المجلد أو Header أو اختبارات Coordinator لا يثبت اكتمال Android Runtime أو وجود لعبة قابلة للعب.

## 2. الوضع الحالي المثبت والفجوات

المصادر الحالية في المستودع تتضمن:
- `AndroidHost/README.md` ويحدد GameActivity وPrefab-provided `android_native_app_glue` وحدود مسؤولية المضيف.
- `AndroidHostCoordinator.hpp` ويعرّف `IAndroidGameSession` و`IAndroidRendererHost` و`IAndroidAudioHost` وCoordinator.
- `AndroidHostCoordinatorTests.cpp` ويختبر انتقالات lifecycle، وبدء/إيقاف session/audio، وattach/detach/resize، وإعادة إنشاء Surface، وحد delta وبعض حالات الرفض.
- `AndroidVulkanRendererHostAdapter.hpp` ويصل إلى Level 5 C ABI لإعداد validation وربط النافذة وفصلها وclear/present.
- قالب Level 2 `GameActivityHost.cpp` ويحتوي نقطة الدخول، وتحميل المكتبات عبر C ABI، وAssetStore، وadapters، وCoordinator، ومعالجة أوامر GameActivity والإدخال وجدولة الإطارات.
- `AndroidGameRuntime/CMakeLists.txt` ويعرّف حالياً `GPlatformAndroidLifecycle` و`GPlatformAndroidHostCoordinator` كـ CMake INTERFACE targets.

الفجوات التي يجب ألا تختفي من أي تقرير:
1. INTERFACE targets ليست Runtime implementation ولا تنتج `libgplatform_runtime.so`.
2. يجب فحص قالب GameActivity في كل تغيير؛ لا تفترض أن كل مشروع مولّد يركّب Coordinator أو GameSessionController canonical.
3. README الحالي يذكر غياب تركيب Coordinator/Session canonical في host المولّد في الحالة الموثقة، وغياب Level 2 runtime asset mounting. إذا تغير المصدر، حدّث الحالة مع commit واختبار.
4. Renderer clear/present لا يثبت mesh/material/scene renderer كاملاً.
5. Audio library أو device لا يثبتان أن gameplay ينتج صوتاً صحيحاً.
6. Activity launch أو Logcat marker أو `is_ready` لا يثبت وحده قابلية اللعب.

استخدم في تقارير الحالة `IMPLEMENTED` و`PARTIAL` و`MISSING` و`NOT TESTED` مع دليل لكل حالة. لا تحول NOT TESTED إلى PASS.

## 3. مكان AndroidHost في المستويات

| المستوى | المالك | علاقة AndroidHost |
|---|---|---|
| Level 2 – Project/Asset Cooking/Android Exporter | المشروع، cooking، runtime manifest، Gradle/Manifest/CMake، ABI والتعبئة | يمد المضيف بالـ manifest وAssetStore والمكتبات وإعدادات التطبيق |
| Level 5 – Rendering | GPU device، Vulkan/GLES، surface/swapchain، resources وrender graph | يستدعي renderer adapter لعمليات attach/detach/resize/render |
| Level 6 – Runtime | GameSession، simulation، scene/world، input routing وlifecycle-neutral APIs | يملك Coordinator وSession contracts |
| Level 7 – Audio | device/mixer/voices/streaming/focus | يستدعي audio adapter |
| Level 10 – Studio UI | إعدادات التصدير وتجربة المستخدم والتقارير | لا يعتمد AndroidHost على الواجهة؛ تعرض Level 10 نتائج Level 2/6 |
| Diagnostics/Tests | logs وtraces وcrash evidence | يستقبل أحداث المضيف ويربطها بالـ build/session/device |

**قاعدة الملكية:** AndroidHost ينسق ولا ينقل إليه منطق مستوى آخر. لا تضع shader compiler أو asset cooking أو scene serializer أو audio mixer أو gameplay policy فيه.

## 4. مسؤوليات AndroidHost

### يملك
- نقطة الدخول الأصلية التي يستدعيها GameActivity.
- تسجيل callback واحد متسلسل لأوامر التطبيق.
- ترجمة أوامر Android إلى LifecycleEvents.
- ترتيب إنشاء adapters وCoordinator والموارد التابعة للمضيف.
- إدارة ارتباط native window بالـ renderer واحترام عمر ANativeWindow.
- تمرير timestamps إلى frame scheduler وLevel 6.
- تحويل GameActivity key/motion events إلى عقد Input ثابت.
- إرسال display/configuration/focus/low-memory notifications.
- ترتيب shutdown وإتلاف الموارد بترتيب عكسي.
- diagnostics وحالة host وأسباب الفشل.

### لا يملك
- قواعد اللعبة أو simulation policy أو إدارة world.
- GPU resources أو shader compilation أو render graph.
- audio mixing أو gameplay audio policy.
- استخراج ملفات المشروع أو cooking.
- بناء APK/AAB أو التوقيع.
- Game Loop ثانياً أو busy loop موازياً لآلية GameActivity/Choreographer.

## 5. البنية الداخلية المقترحة

الأسماء التالية تنظيم مقترح، وليست إلزاماً بإنشاء ملفات جديدة إذا كانت العقود الحالية تؤدي الغرض. أعد استخدام canonical headers ولا تنشئ نسخاً متضاربة.

```text
AndroidHost/
  README.md
  include/
    AndroidHost.hpp
    AndroidHostConfig.hpp
    AndroidHostDiagnostics.hpp
  src/
    AndroidHost.cpp
    AndroidHostBootstrap.cpp
    AndroidHostLifecycleBridge.cpp
    AndroidHostInputBridge.cpp
    AndroidHostDisplayBridge.cpp
    AndroidHostShutdown.cpp
  adapters/
    AndroidGameSessionAdapter.cpp
    AndroidRendererHostAdapter.cpp
    AndroidAudioHostAdapter.cpp
  tests/
    AndroidHostLifecycleTests.cpp
    AndroidHostInputTests.cpp
    AndroidHostRecoveryTests.cpp
    AndroidHostBootstrapTests.cpp
```

طبقات التنفيذ:
- **Entry adapter:** يستقبل android_app/GameActivity ويثبت callback.
- **Bootstrap:** يتحقق من المكتبات والـ ABI والـ manifest والأصول.
- **Coordinator:** ينسق lifecycle/session/renderer/audio ولا يملك loop.
- **Input bridge:** يحول أحداث Android إلى GPlatform input contract.
- **Display bridge:** يرسل الحجم والكثافة والاتجاه والخصائص المدعومة.
- **Frame scheduler:** يستخدم مصدر توقيت واحداً ويمنع تكرار callbacks.
- **Diagnostics:** يسجل transition وsession/surface/frame IDs.
- **Shutdown owner:** يوقف callbacks ثم يفصل السطح ويوقف session/audio ويغلق handles.

يمكن أن تبقى الواجهات العامة في `AndroidGameRuntime/include/GPlatform/Runtime/Android/`، بينما تفاصيل التنفيذ في هذا المجلد أو في قالب Level 2 وفق قرار ملكية موثق. لا تكرر Coordinator أو ABI headers.

## 6. عقود الواجهات وملكية الموارد

### 6.1 IAndroidGameSession

العقد الحالي يتضمن:
- `Start()`: بدء جلسة Runtime واحدة.
- `Pause()`: تعليق آمن دون إتلاف world بلا داع.
- `Resume()`: استئناف الجلسة القائمة لا إنشاء أخرى.
- `Stop()`: إنهاء الجلسة وإطلاق مواردها.
- `AdvanceFrame(deltaSeconds)`: تمرير تقدم الإطار إلى Level 6.

يجب تحديد سلوك التكرار والفشل. لا تسمح بـ Start ثانية فوق جلسة حية. لا تجعل Pause مرادفاً لـ Stop.

### 6.2 IAndroidRendererHost

يشمل إعداد validation قبل attach عند الحاجة، وAttach/Detach/Resize/RenderFrame. النافذة الممررة إلى AttachWindow مستعارة؛ إذا احتفظ backend بها بعد عودة الدالة، فعليه أخذ reference صريحاً عبر NDK وإطلاقه عند detach/destroy. لا تحتفظ بمؤشر مستعار بلا ضمان عمر.

يجب ربط attach/detach بـ surface generation. لا تسمح بتغيير Validation profile بعد attach إذا كان backend يشترط الإعداد قبل إنشاء instance/device. لا تدّعِ وجود validation layer ما لم يؤكد backend تفعيلها فعلياً.

### 6.3 IAndroidAudioHost

يدعم Start/Pause/Resume/Stop وFocus changes. يجب أن تكون عمليات الإيقاف idempotent، وألا يؤدي فقدان Audio Focus إلى إتلاف Runtime أو Renderer. يظل ducking/muting وسياسة الأصوات في Level 7.

### 6.4 C ABI

عند تحميل المكتبات ديناميكياً:
- تحقق من ABI version و`struct_size` قبل استعمال أي struct/function.
- تحقق من جميع الرموز المطلوبة؛ الرمز المفقود فشل صريح.
- لا تمرر C++ classes أو STL عبر حدود المكتبات.
- استخدم أنواعاً ثابتة العرض وopaque handles.
- وثق من ينشئ كل handle ومن يدمره.
- لا تستخدم مؤشرات error strings بعد انتهاء عمرها الموثق.
- افصل ABI الخاص بـ Runtime وRenderer وAudio.

## 7. Bootstrap الإنتاجي

اجعل bootstrap آلة حالات صريحة، لا استدعاءات مبعثرة داخل `android_main`.

التسلسل المقترح:
1. تحقق من `android_app*` وثبّت userData وcallback مرة واحدة.
2. ابدأ diagnostics واربط build ID وdevice metadata.
3. أنشئ Android AssetStore من AssetManager وفق عقد Level 2.
4. افتح Runtime library وتحقق من الرموز وإصدار ABI.
5. اقرأ runtime manifest من المسار المعبأ وتحقق من schema/version/hash.
6. تحقق من توافق ABI والمكتبات والأصول والـ entry scene.
7. أنشئ Runtime واربط Asset API/AssetStore.
8. افتح Renderer library وتحقق من ABI والرموز وأنشئ handle.
9. افتح Audio library وتحقق من ABI والرموز وأنشئ handle.
10. أنشئ adapters وCoordinator بعد تحقق الاعتماديات.
11. سجل app-command callback وجهز input axes المطلوبة.
12. انتظر Surface وResume قبل الرسم.
13. نفذ Start/Resume وAttach وفق الحالة، ثم ابدأ frame scheduling بعد تحقق جميع الشروط.

يجوز تعديل ترتيب الخطوات إذا فرضت العقود ذلك، لكن يجب توثيق dependencies وcleanup المقابل. لا تبدأ gameplay قبل التحقق من الأصول والـ manifest والـ entry scene.

### فشل bootstrap

عند فشل شرط حرج:
- لا تسجل RUNTIME_READY.
- أوقف frame scheduling.
- نفذ cleanup عكسياً للموارد التي أنشئت.
- احتفظ بسبب دقيق: missing library/symbol، ABI mismatch، invalid manifest، asset mount failure، runtime/renderer/audio init failure.
- اعرض خطأ مفهوماً عند توفر UI، واكتب تقريراً بلا أسرار.
- لا تستبدل مكتبة مفقودة بـ stub/dummy كي ينجح packaging.

## 8. Lifecycle state machine

يجب فصل حالات Activity وSurface وFocus وRuntime session؛ لا تختزلها في Boolean واحد اسمه running.

| الحدث | الإجراء | الأثر |
|---|---|---|
| APP_CMD_START | Start | تحديث حالة Activity |
| APP_CMD_RESUME | Resume | تشغيل أو استئناف Session/Audio حسب الحالة |
| APP_CMD_PAUSE | Pause | إيقاف جدولة الإطارات وتعليق Session/Audio |
| APP_CMD_STOP | Stop | تطبيق سياسة الاحتفاظ/تحرير الموارد |
| APP_CMD_GAINED_FOCUS | FocusGained | تحديث focus |
| APP_CMD_LOST_FOCUS | FocusLost | تحديث focus وسياسة الصوت/الإدخال |
| APP_CMD_INIT_WINDOW | SurfaceCreated(window) | attach مرة واحدة للـ generation |
| APP_CMD_TERM_WINDOW | SurfaceDestroyed | إيقاف الرسم وفصل backend |
| APP_CMD_WINDOW_RESIZED | Resize | تحديث swapchain/viewport/metrics |
| APP_CMD_CONFIG_CHANGED | Configuration update | تحديث orientation/density |
| APP_CMD_LOW_MEMORY | LowMemory | إشعار cache/renderer/runtime |
| APP_CMD_DESTROY | Destroy | shutdown نهائي |

طابق أسماء الأوامر ودلالاتها مع إصدار GameActivity/Prefab المثبت في Level 2؛ لا تفترض API غير موجود.

قواعد إلزامية:
- تكرار INIT_WINDOW لا ينشئ attach ثانياً.
- Surface generation الجديدة تميز عن القديمة.
- لا RenderFrame قبل وجود Session started وRenderer attached وSurface available.
- لا Gameplay Input في حالة غير مسموح بها.
- بعد Destroy لا تقبل أحداثاً جديدة.
- فشل attach لا يترك state وكأن السطح متصل.
- فشل Start/Audio Start يعيد الحالة لوضع متسق.
- SurfaceDestroyed لا يعني بالضرورة Destroy للـ Runtime.
- Pause/Resume لا ينشئان جلسة ثانية.
- كل الأحداث تمر عبر مالك واحد للحالة أو serialization موثق.

## 9. Surface وANativeWindow وGPU lifecycle

Surface مورد مؤقت وقد يعاد إنشاؤه أثناء بقاء Activity.

عند الإنشاء:
1. تحقق من الحالة والنافذة.
2. خصص generation جديدة.
3. نفذ إعداد backend المطلوب قبل attach.
4. مرر النافذة إلى renderer adapter.
5. اجعل backend يأخذ reference مستقلاً إن احتفظ بها.
6. أنشئ swapchain/context والموارد المرتبطة بالسطح.
7. انشر أبعاد النافذة.
8. ابدأ الجدولة بعد تحقق الشروط.

عند الإزالة:
1. أوقف جدولة callbacks الجديدة.
2. امنع أي frame من استعمال السطح.
3. زامن GPU work وفق backend contract.
4. حرر swapchain/framebuffers/surface-bound resources.
5. افصل renderer.
6. حرر ANativeWindow reference الذي يملكه backend.
7. أبطل generation القديمة.

لا تحتفظ بمؤشر `app->window` بعد انتهاء callback كأنه ملك للمضيف. لا تفترض أن resize يعني Surface جديدة أو العكس.

## 10. Frame scheduling والتوقيت

استخدم مصدر جدولة واحداً واضحاً، مثل Choreographer callback المتوافق مع GameActivity. لا تنشئ busy loop أو poll loop موازياً.

قواعد التنفيذ:
- استخدم `framePosted` أو ما يعادله لمنع callback مزدوج.
- لا تنشر callback إذا لم تكن Activity resumed وSurface متاحة وSession started وRenderer attached.
- أوقف/أهمل callback pending بأمان عند Pause/SurfaceDestroyed/Destroy.
- احسب delta من timestamps monotonic لا wall-clock.
- تحقق من finite وpositive delta، وحد الفاصل الكبير بعد background/debugger stall.
- لا تجعل clamp بديلاً عن fixed timestep داخل Level 6.
- مرر frame index موحداً إلى renderer/diagnostics إن كان العقد يدعمه.
- عند فشل AdvanceFrame أو RenderFrame أوقف سلسلة الجدولة أو اتبع recovery policy؛ لا تكرر الفشل في حلقة غير محدودة.

Level 6 يملك fixed timestep/interpolation. AndroidHost يمرر توقيت الإطار. Level 5 يملك GPU submission/present. لا تضع physics أو scene traversal أو draw calls في المضيف.

## 11. Input bridge

AndroidHost ناقل لأحداث المنصة وليس مكان تفسيرها كلعبة.

أنواع الأحداث:
- Key: action/keyCode/source/deviceId/modifiers/repeat/timestamps.
- Motion: action/pointer IDs/x-y/pressure/size/axes/buttons/source/timestamps.
- Controller: axes/buttons مع device identity؛ dead-zone policy في Input System.
- Text/IME: عبر عقد النص المناسب، لا تختزل composition إلى key events.
- Multi-touch: احتفظ بهوية pointer مستقلة؛ لا تستخدم index كهوية دائمة.

قواعد التحويل:
- انسخ payload إلى struct versioned قبل انتهاء عمر Android event.
- تحقق من pointer count وحدود المصفوفات.
- لا تحتفظ بمؤشرات input buffers بعد clear.
- حافظ على الترتيب الزمني عند دمج key/motion queues، وحدد سياسة تساوي timestamps.
- أفرغ queues حتى أثناء Pause/Unfocused عند الحاجة لمنع stale replay.
- لا تمرر gameplay input قبل جاهزية session.
- وحّد timestamp units وcoordinate space.
- لا تفسر keyCode إلى فعل لعبة داخل AndroidHost؛ Level 6 Input System يملك mapping.
- اختبر density/orientation وتحويل إحداثيات اللمس إلى viewport.

حدد سعة queues وسلوك overflow مع counters وتشخيص. لا تسمح بتخصيص غير محدود داخل callback أو payload غير صالح يؤدي إلى memory corruption.

## 12. Display وFocus وMemory pressure

أرسل البيانات التي يحتاجها Runtime فقط: pixel width/height، density، orientation، rotation/refresh rate عند توفرهما، surface generation، وdisplay identity عند دعمها.

- لا ترسل metrics قديمة بعد generation أحدث.
- أعد حساب viewport/projection في المالك المناسب.
- تعامل مع orientation كتغير configuration قد يصاحبه resize أو surface recreation.
- لا تربط Focus بعمر Runtime.
- عند LOW_MEMORY اطلب تحرير cache/موارد قابلة لإعادة البناء بأمان.
- اجعل notifications قابلة للتكرار.
- اجعل diagnostics محدودة ولا تسجل معلومات غير لازمة.

## 13. التكامل مع Level 2 Android Exporter

Level 2 ينتج التطبيق القابل للتثبيت، وAndroidHost أحد مكوناته. يجب أن يحدد Exporter:
- GameActivity dependency وPrefab glue وإصداراتهما.
- Manifest وActivity declaration والـ metadata.
- CMake entry ومصادر native.
- runtime manifest schema/version وموقعه في assets.
- أسماء المكتبات native وC ABI versions.
- ABIs المنتجة فعلياً.
- AssetStore/AssetProvider ومراجع الأصول.
- project identity وentry scene وbuild variant.
- Debug symbols/profiling settings.
- Android API ومتطلبات page-size compatibility.

### منع اختلاف القالب عن المصدر

يجب أن يتوافق `GameActivityHost.cpp` المولّد مع عقود Level 6. تجنب نسخ كود host إلى Level 2 وترك نسختين تتباعدان.

اختر نمطاً واحداً:
1. **Shared implementation:** بناء AndroidHost implementation من Level 6 داخل التطبيق المصدّر.
2. **Generated thin adapter:** يبقى القالب رقيقاً ويستدعي مكتبة Level 6 ذات ABI ثابت.

لا تنفذ lifecycle أو frame scheduling مرتين. يجب أن يفشل التصدير إذا تعذر تحديد مصدر التنفيذ أو ظهرت نسخ متعارضة.

بعد Gradle/AGP packaging تحقق من:
- وجود Runtime/Renderer/Audio libraries لكل ABI.
- ELF architecture/dependencies/symbols/ABI versions.
- runtime manifest وentry scene.
- hashes وأحجام الأصول.
- عدم وجود absolute build paths أو أسرار.
- page-size compatibility.
- APK/AAB النهائي، لا intermediates فقط.

## 14. التكامل مع Level 5 Renderer

AndroidHost يمرر Surface lifecycle وفرصة الإطار فقط. العقد المطلوب:
- Validation configuration قبل attach عند الحاجة.
- attach/detach/resize آمنة ومرتبطة بالـ generation.
- RenderFrame لا يعمل دون resources صالحة.
- Renderer errors تعود كأسباب قابلة للتشخيص.
- backend يحرر موارد GPU عند surface/device loss.
- لا يستخدم المضيف handle بعد destroy.

مرحلة clear/present هي surface smoke test فقط. قبول Renderer إنتاجي يتطلب mesh/material/texture/shader/scene draw فعلياً وفق دليل Renderer رقم 28.

## 15. التكامل مع Level 6 Runtime

Level 6 يملك GameSession وsimulation وworld/scene lifecycle. على AndroidHost:
1. إنشاء Runtime من project configuration validated.
2. ربط Asset API/AssetStore من Level 2.
3. طلب تحميل entry scene عبر Runtime API.
4. بدء Session بعد نجاح bootstrap.
5. تمرير frame delta إلى AdvanceFrame.
6. تمرير Input events إلى Input API.
7. إرسال display/focus/memory notifications.
8. Pause/Resume/Stop دون إنشاء عالم ثانٍ.
9. إغلاق Runtime مرة واحدة عند Destroy أو فشل نهائي.

لا تنفذ scene loading أو gameplay داخل app-command callback؛ اجعل الأعمال الثقيلة asynchronous أو عبر job system مملوك لـ Runtime مع cancellation ونتيجة تقدم واضحة.

## 16. التكامل مع Level 7 Audio

- ابدأ Audio device وفق lifecycle/session policy.
- مرر Focus changes فوراً.
- طبّق pause/resume وفق policy واضحة.
- لا تسمح لفشل Audio بتلويث Runtime state.
- وثق thread affinity لكل API.
- عند device recreation أعد بناء موارد الصوت مع الحفاظ على gameplay state.
- اختبر focus loss/gain وpause/resume وshutdown أثناء تحميل الصوت.

## 17. Threading وSynchronization

الأكثر أماناً أن يملك event pump واحد حالة lifecycle وCoordinator. عند وجود threads إضافية:
- وثق thread affinity لكل API.
- لا تستدعِ GameActivity glue APIs من thread غير موثق.
- لا تتزامن surface operations مع detach.
- لا تدمر Runtime بينما job/callback يستخدمه.
- استخدم bounded queues وcancellation token/generation لمنع نتيجة قديمة من تعديل حالة جديدة.
- لا تمسك locks أثناء blocking I/O أو GPU waits أو callbacks خارجية.
- أوقف producers ثم ألغِ/أكمل consumers قبل تحرير objects.
- أضف stress tests وThreadSanitizer حيث تدعمه البيئة عند تغيير thread model.

## 18. الأخطاء والاسترداد

استخدم error taxonomy ثابتاً، مثل:
`HOST_INVALID_ARGUMENT`, `HOST_INVALID_STATE`, `HOST_LIBRARY_LOAD_FAILED`, `HOST_SYMBOL_MISSING`, `HOST_ABI_MISMATCH`, `HOST_MANIFEST_INVALID`, `HOST_ASSET_MOUNT_FAILED`, `HOST_RUNTIME_CREATE_FAILED`, `HOST_SESSION_START_FAILED`, `HOST_RENDERER_CREATE_FAILED`, `HOST_SURFACE_ATTACH_FAILED`, `HOST_AUDIO_CREATE_FAILED`, `HOST_FRAME_ADVANCE_FAILED`, `HOST_PRESENT_FAILED`, `HOST_SHUTDOWN_INCOMPLETE`.

أعد استخدام error model الموجود إن كان معتمداً، ولا تخلق taxonomy موازية.

سياسة recovery:
- Surface lost: أوقف presentation وافصل موارد السطح وانتظر generation جديدة.
- Renderer device lost: أبلغ Runtime وحاول إعادة الإنشاء فقط إذا كان backend يدعم ذلك.
- Audio failure: اسمح بالاستمرار فقط إذا كانت سياسة المنتج تسمح، وسجل degraded capability.
- Asset missing/corrupt: لا تعلن جاهزية المشروع.
- Runtime frame failure: أوقف callback chain واحتفظ بالسبب.
- Low memory: نفذ cache trim آمن.
- Destroy أثناء callback: امنع إعادة الجدولة والوصول لموارد محررة.

لا تكرر المحاولة بلا حد. استخدم retry budget/backoff عند وجود recovery مدعوم، واحتفظ بالخطأ الأصلي.

## 19. الأمان والاعتمادية

- اعتبر manifest وasset metadata مدخلات غير موثوقة.
- تحقق من schema/version/hash/الأحجام والحدود.
- ارفض path traversal وabsolute paths وsymlink escapes.
- لا تنفذ scripts أو native code من أصول اللعبة.
- لا تسجل signing keys أو tokens أو بيانات شخصية.
- افحص function pointers قبل الاستدعاء.
- امنع use-after-free للـ ANativeWindow والـ opaque handles.
- لا تحمل مكتبات من مسار يمكن لمحتوى اللعبة تعديله.
- طبق least privilege على Android Manifest.
- اجعل logs bounded مع rate limiting.
- اربط العطل بـ build/ABI/version لتسهيل إعادة إنتاجه.

## 20. الأداء والذاكرة

يجب أن يبقى AndroidHost خفيفاً. لا تنفذ parsing أو file I/O أو shader compilation أو allocations كبيرة داخل lifecycle/input/frame callbacks.

قِس:
- app-command callback duration.
- input dispatch duration وعدد الأحداث.
- frame callback lateness.
- Runtime AdvanceFrame CPU time.
- Renderer submit/present time.
- callbacks المعلقة أو المتكررة.
- native heap/RSS/GPU memory حسب المتاح.
- asset mount/load latency.
- audio underruns/recovery.

استخدم ATrace/Perfetto واربط القياسات بـ build ID وABI وdevice/GPU/driver. لا تضع أهداف أداء رقمية بلا baseline من أجهزة فعلية ممثلة.

## 21. CMake وNDK وGradle وGameActivity

يجب أن يضمن CMake:
- وجود implementation native فعلية عند الحاجة، لا INTERFACE target فقط.
- إدراج مصادر AndroidHost أو ربط المكتبة الصحيحة.
- فصل public/private include directories.
- ربط Level 2/5/6/7 عبر public contracts.
- C++ standard موحد.
- compile definitions حسب variant.
- عدم وجود unresolved symbols أو dummy exports.
- فصل host-side tests عن Android device integration tests.

ويجب أن يضمن Gradle/AGP:
- GameActivity AAR وPrefab dependency مثبتتي الإصدار ومتوافقتين.
- CMake arguments وNDK version وABI filters متوافقة مع Toolchain Lock.
- وضع native libraries في المسار الصحيح لكل ABI.
- عدم تحميل مكتبة غير موجودة في variant.
- حفظ debug symbols وmapping artifacts وفق release policy.
- عدم تضمين debug tools أو permissions غير مطلوبة في Release.

لا تخلط GameActivity Prefab native glue مع نسخة أخرى من native_app_glue أو event loop مزدوج.

## 22. استراتيجية الاختبار

### Unit tests
- كل LifecycleEvent من الحالات الصالحة وغير الصالحة.
- duplicate Start/Resume/SurfaceCreated/Destroy.
- فشل session start/audio start/renderer attach وrollback.
- surface generation ورفض stale events.
- delta NaN/Inf/zero/negative/large.
- frame index overflow.
- input pointer count/queue overflow/timestamp ordering.
- focus وlow-memory.
- shutdown idempotency.

### Contract tests
- Runtime C ABI version/struct_size/symbols.
- Renderer C ABI وvalidation profile.
- Audio C ABI.
- Asset API وmanifest schema.
- ownership/lifetime للـ handles والـ window.
- ABI closure لكل architecture.
- generated template مقابل canonical contracts.

### Integration tests
- GameActivity startup وnative entry.
- Runtime create + asset mount + entry scene load.
- Resume قبل Surface والعكس.
- Pause/Resume مع Session واحدة.
- Surface destroy/recreate.
- resize/orientation/configuration.
- touch/key/controller إلى Runtime.
- renderer/audio failure injection.
- background/foreground وmemory pressure.
- destroy أثناء تحميل assets أو callback pending.

### Device acceptance
على Emulator وأجهزة فعلية تمثل ABIs وGPU وفئات الأداء:
1. تثبيت APK والتحقق من package/ABI.
2. تشغيل GameActivity وتحميل المكتبات.
3. قراءة manifest وmount assets.
4. تحميل entry scene فعلية.
5. عرض mesh/material/texture حقيقية لا clear frame فقط.
6. إدخال touch/key/controller يغير game state.
7. gameplay event ينتج audio output عند تفعيل الصوت.
8. Pause/Resume وFocus loss/gain.
9. resize/orientation وSurface recreation.
10. memory pressure وasset failure.
11. الإغلاق دون crash أو native leak ظاهر.
12. حفظ Logcat/tombstone/Perfetto/screenshot/runtime report.

Coordinator mocks لا تثبت GameActivity integration على جهاز فعلي.

## 23. بوابات الإنتاج

| البوابة | دليل النجاح | ما لا يكفي |
|---|---|---|
| H0 Contract | ABI/ownership/threading/state machine | README |
| H1 Host build | implementation تبنى لكل ABI | INTERFACE target |
| H2 Bootstrap | libraries + manifest + AssetStore verified | Activity launch |
| H3 Session | Runtime/GameSession وentry scene | mock session |
| H4 Surface | attach/detach/resize/recreate بلا stale handles | clear frame |
| H5 Rendering | scene draw حقيقي | clear/present |
| H6 Input | Android events تغير game state | callback موجود |
| H7 Audio | gameplay audio يعمل ويتعافى | audio library موجودة |
| H8 Lifecycle | pause/resume/focus/destroy stress tests | تجربة واحدة |
| H9 Package | APK/AAB verified لكل ABI | Gradle success |
| H10 Device | تقارير جهاز وأداء واستقرار | Emulator فقط |
| H11 Release | signing آمن وsymbols وأدلة قابلة للإعادة | APK محلي |

لكل بوابة status وartifact hash وsource revision وtoolchain fingerprint ووقت التنفيذ. أي NOT RUN أو BLOCKED يمنع إعلان الجاهزية الكاملة.

## 24. خطة التنفيذ المرحلية

1. **Contract audit:** مراجعة lifecycle وCoordinator وRuntime C ABI وRenderer/Audio APIs وGameActivity template.
2. **Canonical composition:** اختيار موضع تنفيذ واحد ومنع duplicate implementations.
3. **Bootstrap/teardown:** بناء transaction للإقلاع والتنظيف العكسي والفشل الجزئي.
4. **Lifecycle correctness:** استكمال state machine واختبارات duplicate/out-of-order.
5. **Surface correctness:** generation tracking وANativeWindow ownership وrecovery.
6. **Frame scheduler:** مصدر واحد وdelta monotonic وcancellation وfailure policy.
7. **Input/display bridge:** نقل الأحداث والقياسات بحدود payload وthread rules.
8. **Cross-level wiring:** Level 2 assets/manifest وLevel 6 session وLevel 5 renderer وLevel 7 audio.
9. **Build/package:** مكتبات حقيقية لكل ABI والتحقق من ELF والحزمة.
10. **Device validation:** مشهد حقيقي وإدخال وصوت ودورة حياة على أجهزة فعلية.
11. **Hardening:** stress/memory/performance/security/diagnostics gates.

كل مرحلة يجب أن تنتهي بكود واختبارات وأدلة، لا بمجرد تعديل README.

## 25. Definition of Done

لا يعد AndroidHost مكتملاً إلا إذا:
- توجد implementation حقيقية وليست headers أو INTERFACE targets فقط.
- يوجد event pump واحد ولا يوجد game loop موازٍ.
- Bootstrap يتحقق من المكتبات والـ ABI والـ manifest والأصول.
- GameSession واحدة مرتبطة بـ Level 6.
- Surface lifecycle وANativeWindow ownership صحيحان.
- Level 5 renderer وLevel 7 audio متصلان عبر adapters فعلية.
- Input وdisplay/focus/memory notifications تصل إلى الأنظمة المالكة.
- مسارات الفشل والتنظيف مختبرة.
- كل ABI معلن يحتوي المكتبات الصحيحة.
- APK/AAB مبني ومتحقق منه ومثبت.
- لعبة فعلية تحمل entry scene وتعرض محتوى حقيقياً وتستجيب للإدخال.
- تقارير الجهاز والأداء والاستقرار قابلة لإعادة الإنتاج.

## 26. الوثائق المرتبطة

- `18_Android_GameActivity_Native_Runtime_Integration_and_Production_Guide.md`: GameActivity وnative glue ودورة الحياة.
- `27_Android_Game_Runtime_Architecture_Implementation_and_Production_Guide.md`: Runtime/GameSession وLevel 6.
- `28_Android_Complete_3D_Renderer_Architecture_Implementation_and_Production_Guide.md`: Level 5 Renderer.
- `29_Level_10_Android_Game_Export_UI_Architecture_and_Production_Guide.md`: واجهة التصدير في Level 10.
- `26_Android_Studio_Integration_Gap_Report.md`: جرد الفجوات والأدلة.
- وثائق SDK/NDK/CMake/Gradle: toolchain والبناء.

عند التعارض، المصدر والاختبارات وعقود ABI الحالية تحدد الحالة المنفذة. هذا الدليل يحدد التصميم ومعايير التنفيذ ولا يمنح شهادة جاهزية تلقائية.

## 27. مراجع Android الرسمية

- Android GameActivity: https://developer.android.com/games/agdk/game-activity
- GameActivity setup: https://developer.android.com/games/agdk/game-activity/get-started
- Android NDK native app glue: https://developer.android.com/ndk/guides/android_mk
- ANativeWindow: https://developer.android.com/ndk/reference/group/a-native-window
- Android Choreographer: https://developer.android.com/ndk/reference/group/choreographer
- Android input: https://developer.android.com/ndk/reference/group/input
- Android performance/Perfetto: https://developer.android.com/topic/performance/tracing

---

**الخلاصة:** AndroidHost هو نقطة التقاء Android مع Runtime GPlatform. نجاحه لا يقاس بفتح Activity أو رسم خلفية، بل بإنشاء جلسة واحدة صحيحة وربط المشروع والأصول والإدخال والرسوميات والصوت واحترام lifecycle وSurface ownership والتعافي من الفشل وإثبات ذلك على حزمة وأجهزة فعلية.
