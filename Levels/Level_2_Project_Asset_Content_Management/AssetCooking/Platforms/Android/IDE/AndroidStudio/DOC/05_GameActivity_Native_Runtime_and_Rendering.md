# GameActivity وNative Runtime والرسوميات في Android

## 1. لماذا GameActivity؟

تطبيق اللعبة الأصلي يحتاج Activity تستضيف Surface وتوصل lifecycle/input إلى C/C++. توصي وثائق Android للألعاب الجديدة ذات C/C++ باستخدام GameActivity بدلاً من اعتماد NativeActivity مباشرة. GameActivity جزء من AndroidX/Jetpack، وتوفر C/C++ integration وinput/text/lifecycle plumbing.

مرجع: https://developer.android.com/games/agdk/game-activity/get-started

## 2. الوضع الحالي في GPlatform

قالب Android الأولي يستخدم NativeActivity وandroid_native_app_glue لتجربة callbacks. يجب اعتباره prototype فقط. قبل الإنتاج يجب:
1. اعتماد نسخة GameActivity متوافقة.
2. إضافة dependency AAR من Google Maven/Jetpack.
3. تفعيل Prefab وفق إرشادات النسخة المعتمدة.
4. ربط C/C++ static library أو المصدر من خلال CMake.
5. جعل Activity في Manifest من نوع GameActivity.
6. تحميل native library الصحيحة.
7. ربط callbacks مع Level 6 AndroidGameRuntime.
8. اختبار lifecycle/input/surface على أجهزة فعلية.

لا تجمع GameActivity وNativeActivity glue بشكل متضارب. اتبع integration method واحداً متوافقاً مع إصدار المكتبة.

## 3. Level 6 Runtime

Level 6 يملك:
- بدء وإيقاف game session.
- lifecycle transitions.
- input mapping.
- Android host composition.
- native window handoff.
- app storage/service adapters.

يجب أن يستدعي Android host العقود الموجودة ولا ينشئ game loop ثانياً أو state منفصلة عن runtime الأصلي.

## 4. Level 5 Renderer

Android Studio ليس renderer. Level 5 يملك:
- Vulkan instance/device/queue selection.
- Android surface/swapchain.
- OpenGL ES/EGL fallback.
- GPU resource lifetime.
- shader variant compatibility.

يختار runtime renderer بناءً على capabilities الفعلية. يجب معالجة surface loss وswapchain recreation وdevice loss والذاكرة والحرارة.

## 5. Level 7 Audio

يربط Android audio backend محرك الصوت الموجود بواجهة الجهاز، مع قياس latency/sample rate/underruns. لا تضع mixer أو DSP جديداً داخل Android Studio integration.

## 6. Android assets

Level 2 يصدر ملفات cooked ويضعها في package assets أو مسار streaming مع manifest. لا تفترض أن Android content URI هو filesystem path. ملفات المستخدم المختارة عبر SAF تحتاج URI permission handling.

## 7. 16 KB pages وABI

تحقق من:
- كل ABI مطلوب.
- native libraries dependencies.
- ELF LOAD segment alignment.
- توافق المكتبات الخارجية مع 16 KB pages.
- اختبار package على جهاز/محاكي يدعم page size المعني.

## 8. AGDK

قيّم مكونات AGDK المناسبة فقط، مثل GameActivity وGameController وOboe وFrame Pacing وPerformance Tuner. لا تضف المكتبات كلها لمجرد توفرها؛ اربط كل dependency بميزة ومتطلب واختبار.

مرجع: https://developer.android.com/games/agdk/get-agdk
