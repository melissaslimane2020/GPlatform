# GameActivity وNative Runtime والرسوميات في Android

## 1. لماذا GameActivity؟

تطبيق اللعبة الأصلي يحتاج Activity تستضيف Surface وتوصل lifecycle/input إلى C/C++. توصي Android باستخدام GameActivity للألعاب الجديدة ذات C/C++ بدلاً من NativeActivity. المكتبة جزء من AndroidX/Jetpack وتوفر واجهة C/C++ ونسخة متوافقة من `android_native_app_glue`.

المراجع الرسمية:
- https://developer.android.com/games/agdk/game-activity/get-started
- https://developer.android.com/games/agdk/game-activity/migrate-native-activity

**قاعدة الدمج:** يجب استخدام `game-activity/native_app_glue/android_native_app_glue.h` والـ glue المرفق مع AAR. يمنع خلطه مع `$ANDROID_NDK/sources/android/native_app_glue`. يربط CMake المكتبة عبر Prefab `game-activity::game-activity_static`. يجب تطابق اسم المكتبة بين `System.loadLibrary` وManifest metadata وCMake target.

## 2. الوضع الحالي في GPlatform

- يستخدم مولّد Level 2 اعتماد AndroidX GameActivity 4.4.2 وPrefab static library.
- Java Activity تحمّل `gplatform_android_game`.
- تم تصحيح Manifest generator لإضافة `android.app.lib_name=gplatform_android_game` داخل Activity، حتى يتطابق اسم native library الذي يتوقعه GameActivity مع اسم CMake.
- GameActivity host المولّد يحمّل `libgplatform_renderer.so` و`libgplatform_audio.so` عبر C ABI versioned، ويربط نافذة GameActivity وvsync بعملية clear/present في Level 5، ويربط resume/pause/focus بمحرك Level 7.
- المضيف لا ينشئ حالياً GameSessionController ولا يحمّل Project/Scene/Timeline/Asset Provider من Level 2. الإطار المعروض حالياً لون مسح فقط، وليس مشهداً ثلاثي الأبعاد أو لعبة قابلة للعب.
- Level 6 أصبح يملك `AndroidHostCoordinator` كعقد composition قابل للاختبار، لكنه لم يُربط بعد بمصدر GameActivity المولّد.
- Level 5 أضاف مسار Android native surface bring-up: Vulkan surface/swapchain transfer-clear/present مع fallback إلى EGL/OpenGL ES 3 عندما لا تتوفر قدرات Vulkan المطلوبة لهذا المسار. يستهلكه GameActivity host فعلياً عبر C ABI، لكنه ليس بعد scene renderer أو 3D pipeline.
- Level 7 أضاف `AndroidAudioDevice` و`libgplatform_audio.so` C ABI؛ GameActivity host يرسل إليه pause/resume/focus. لا يضيف mixer ثانياً ولا يختار Oboe بجانب miniaudio.
- Level 2 يملك توليد Gradle project وmanifest/assets/native libraries، لكن يجب ألا يرفع `playableRuntimeReady` قبل تركيب العقود واختبارها فعلياً.

## 3. Level 6 Runtime وGameActivity Host

Level 6 يملك:
- بدء وإيقاف GameSessionController.
- lifecycle transitions وإدارة حالة التركيز.
- input mapping وتحويل أحداث Android إلى دلالات GPlatform.
- استقبال ANativeWindow وتسليم عمره إلى renderer.
- إدارة التطبيق وخدمات المنصة.

`AndroidHostCoordinator` يعرّف منافذ منفصلة لـ game session وrenderer وaudio. يستقبل أحداث lifecycle من المضيف ويمنع تقديم الإطارات عندما تكون Activity متوقفة أو السطح غير متاح. يعيد استخدام الجلسة عبر pause/resume ولا ينشئ thread أو game loop ثانياً. يجب أن يستدعي المضيف `OnFrame` من frame scheduler واحد، وليس من حلقة busy-loop مستقلة.

**حد التكامل الحالي:** هذا coordinator موجود ومختبر كوحدة Level 6، لكن GameActivity host المولّد لا ينشئه بعد ولا يربطه بـ GameSessionController الفعلي. لذلك لا يجوز وصف هذا الجزء بأنه runtime composition مكتمل.

## 4. Level 5 Renderer

Android Studio ليس renderer. Level 5 يملك:
- Vulkan instance/device/queue selection.
- Android surface/swapchain وعمليات presentation.
- EGL/OpenGL ES fallback.
- GPU resource lifetime وdevice loss.
- shader variant compatibility وscene/model submission.

### المسار الموجود حالياً

`VulkanBackend/AndroidGraphicsBackend.cpp`:
- يحاول إنشاء Vulkan instance وAndroid surface.
- يبحث عن physical device وqueue family تدعم presentation.
- يتحقق من VK_KHR_swapchain وsurface formats وTRANSFER_DST usage.
- ينشئ swapchain وcommand pool وsemaphores وfence.
- ينفذ transfer clear ثم present باستخدام FIFO.
- إذا تعذر هذا المسار، يسجل السبب ويحاول إنشاء EGL OpenGL ES 3 window context.

هذا مسار bring-up واختبار surface فقط. لا ينفذ بعد:
- ربط ModelRendering أو RuntimeRenderer.
- تحميل meshes/materials/textures من Level 2.
- depth/render passes أو shader modules/pipelines أو descriptor/resource binding.
- معالجة تلقائية كاملة لـ OUT_OF_DATE/SUBOPTIMAL أو Vulkan device-loss recovery.
- اختباراً على أجهزة فعلية.

لا تعتبر نجاح clear/present دليلاً على عرض مشهد ثلاثي الأبعاد.

## 5. Level 7 Audio

Level 7 يملك محرك الصوت الحالي. `Engine/include/GPlatform/Audio/AndroidAudioDevice.hpp` يكيّف pause/resume/focus إلى أسباب interruption مستقلة في AudioEngine. يستخدم المحرك backend الجهاز الحالي الذي تديره miniaudio على Android، ولا يضيف Oboe أو mixer جديداً.

يجب الحفاظ على القواعد التالية:
- لا blocking أو file I/O أو allocation أو mutex غير محدود داخل audio callback.
- معالجة focus loss وapp suspension كسببين مستقلين، ولا يستأنف الصوت حتى يزول كلاهما.
- قراءة sample rate/channel format وdevice recovery metrics من AudioEngine.
- قياس latency وunderruns على جهاز فعلي، وعدم ادعاء low-latency دون قياس.
- أي قرار مستقبلي بالانتقال إلى Oboe يجب أن يستبدل device backend عبر عقد Level 7 واختبارات، لا أن يضيف جهاز إخراج ثانياً.

## 6. Android assets وLevel 2

Level 2 يصدر:
- Android AssetManager C ABI لقراءة الملفات المعبأة streaming، مع رفض absolute paths وpath traversal والمقاطع الفارغة.
- GameActivity host يفتح runtime manifest المعبأ ويتحقق من وجوده، لكن لا يحمّل بعد Project/Scene/Timeline داخل GameSessionController.
- cooked assets مع dependency closure وSHA-256.
- Project.gproj والمشاهد والجداول الزمنية.
- runtime manifest وshader manifest.
- native libraries منفصلة حسب ABI مع ownerLevel وrole وartifactId.
- shader artifacts مرتبطة بالـ renderer backend/compiler/target/hash.

لا تفترض أن Android content URI مسار filesystem. ملفات SAF تحتاج حفظ URI permission واستخدام ContentResolver/AssetProvider. لا تخلط assets المضغوطة داخل APK مع streaming files خارج الحزمة. يجب أن يكون mount/load contract جزءاً من runtime composition، لا مجرد نسخ الملفات إلى assets.

## 7. ABI و16 KB pages

يجب التحقق من:
- وجود native artifact لكل ABI معلن.
- كل dependencies الأصلية لكل ABI وعدم خلط ABI.
- ELF PT_LOAD alignment لكل shared library.
- 16 KB page-size compatibility لكل dependency بما فيها الطرف الثالث.
- package/APK/AAB contents بعد البناء.
- الاختبار على جهاز/محاكي يدعم page size المطلوب.

إصدار NDK وحده لا يثبت توافق جميع المكتبات.

## 8. AGDK والاختيار التقني

- **GameActivity:** مطلوب لاستضافة C/C++ lifecycle/input.
- **Oboe:** ليس مضافاً في المسار الحالي لأن AudioEngine يملك backend جهاز عبر miniaudio. لا تضف Oboe إلا ضمن migration صريح يزيل backend الحالي ويقيس التحسن.
- **GameController:** يضاف عند تنفيذ mapping واختبارات gamepad الفعلية.
- **Frame Pacing:** يضاف عندما يتكامل مع frame scheduler والـ renderer بدلاً من إضافة scheduler ثانٍ.
- **Performance Tuner:** يضاف عند وجود telemetry وquality targets حقيقية.

مرجع: https://developer.android.com/games/agdk/get-agdk

## 9. اختبارات التكامل المطلوبة

### Host-independent tests
- lifecycle Start/Resume/Pause/Stop/Destroy.
- duplicate surface notifications وsurface generation.
- عدم تقديم إطار دون session وsurface وresumed state.
- بقاء session واحدة عبر pause/resume.
- ترتيب detach قبل destroy.

### Android NDK/device tests
- GameActivity launch وnative library loading.
- Input keyboard/touch/gamepad مع filters الصحيحة.
- Vulkan device/queue/surface/swapchain وGLES fallback.
- surface recreation، out-of-date، device loss، memory pressure.
- Audio focus/interruption/device removal/recovery.
- Asset mount وفشل/تلف asset وstreaming.
- APK/AAB ABI وELF alignment و16 KB page size.

## 10. بوابة قبول الإنتاج

لا ترفع `playableRuntimeReady=true` إلا بعد تحقق جميع ما يلي:
1. GameActivity يستدعي Level 6 coordinator والجلسة الفعلية.
2. Level 5 backend يقدّم مشهداً حقيقياً من ModelRendering/RuntimeRenderer، لا clear color فقط.
3. Level 7 AudioEngine يعمل من host lifecycle مع interruption/recovery.
4. Level 2 runtime manifest/assets/shaders يتم تحميلها واستخدامها من اللعبة.
5. Gradle build وAPK/AAB verification ينجحان لكل ABI مدعوم.
6. يتم تشغيل مشهد 3D على أجهزة فعلية مع دورة lifecycle وinput والصوت.
7. يتم توثيق الاختبارات والأجهزة والـ GPU وAndroid versions والقيود.

الشفافية إلزامية: الملفات والعقود والاختبارات المضيفة لا تعني وحدها أن التطبيق أصبح لعبة Android إنتاجية.
