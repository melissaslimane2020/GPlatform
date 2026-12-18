# دليل Android GameActivity: التكامل الأصلي ودورة حياة اللعبة والإنتاج مع GPlatform

## 1. الهدف والنطاق

يوضح هذا الدليل كيفية إدخال AndroidX GameActivity في تطبيقات الألعاب التي تصدرها GPlatform، وربط Android lifecycle ونافذة العرض والإدخال والأحداث الأصلية بمحرك اللعبة C/C++، وتحويل هذا الربط إلى تكامل قابل للبناء والاختبار والتصحيح والنشر.

GameActivity ليست محرك ألعاب، ولا game loop، ولا renderer، ولا طبقة صوت. إنها AndroidX library توفر Activity مهيأة لألعاب C/C++ وتقدم واجهات أصلية للتعامل مع دورة الحياة والإدخال والنصوص والنافذة. يظل GPlatform مسؤولاً عن منطق اللعبة والـ Runtime والرسوميات والصوت وإدارة الأصول.

الهدف الإنتاجي أن يستطيع مشروع مصدره GPlatform توليد Android application module متوافق، وحل dependency AAR وإصداراتها بصورة قابلة للتكرار، وربط CMake/NDK بالمكتبة الأصلية، وتعريف Activity وManifest وnative library loading بصورة صحيحة، واستقبال lifecycle/window/input events دون فقد أو ازدواج أو سباق، وإعادة إنشاء renderer/audio resources عند الحاجة، وإصدار readiness وdiagnostics يمكن لـ Level 2 وEmulator/ADB orchestration استخدامها.

**قاعدة معمارية:** GameActivity هي Android host adapter. لا تنقل إليها game loop أو renderer أو asset cooker أو audio mixer، ولا تنشئ داخلها Runtime ثانياً موازياً لـ Level 6.

## 2. موضع GameActivity داخل GPlatform

| المكون | مسؤوليته |
|---|---|
| Level 2 Android Exporter | توليد Android project وManifest وGradle configuration وpackaging metadata |
| Level 2 Dependency/Toolchain Resolver | حل GameActivity AAR وPrefab/CMake وNDK/AGP/Gradle المتوافقة |
| Level 2 AssetCooking | تجهيز الأصول وصيغة الحزم وasset manifest |
| Level 5 Renderer | Vulkan/GLES device وsurface/swapchain/context وGPU resource lifecycle |
| Level 6 AndroidGameRuntime | Android host composition وgame session وlifecycle/input/window integration |
| Level 6 AndroidHost | نقطة الدخول وربط GameActivity بالـ native runtime |
| Level 6 AndroidLifecycle | تحويل callbacks إلى lifecycle state machine |
| Level 6 AndroidInput | ترجمة أحداث GameActivity إلى input abstraction في GPlatform |
| Level 6 AndroidWindow | ملكية وتسليم native window وsurface notifications |
| Level 7 Audio | Android audio backend وfocus/interruption/stream lifecycle |
| Level 10 UI | إعداد export profile وعرض أخطاء التكامل ونتائج البناء والاختبار |
| AndroidX GameActivity | توفير Activity وC/C++ glue APIs الخاصة بمنصة Android |

Level 6 هو مالك سلوك التطبيق الأصلي. Level 2 يولد المشروع ويضمن dependency والتعبئة والتوافق، ولا يعيد تنفيذ Android lifecycle داخل Exporter.

## 3. GameActivity مقابل NativeActivity

توصي وثائق Android للألعاب الجديدة التي تستخدم C/C++ بالنظر إلى GameActivity بدلاً من NativeActivity.

NativeActivity هي framework Activity لاستضافة تطبيق native، وغالباً ما تستخدم android_native_app_glue لتقديم callbacks. هذا glue ليس محرك اللعبة، ويجب فهم event loop والـ looper integration الخاص به.

GameActivity مكتبة AndroidX/Jetpack تقدم Activity موجهة للألعاب وتكاملاً C/C++ يشمل lifecycle وinput وtext input وsurface وفق APIs الإصدار المستخدم.

إذا كان قالب GPlatform يستخدم NativeActivity وandroid_native_app_glue كنموذج أولي، فالانتقال يجب أن يكون migration صريحاً:
1. جرد callbacks الحالية.
2. تحديد مالك event loop الحالي.
3. تحديد مكان إنشاء AndroidGameRuntime.
4. نقل Activity integration إلى GameActivity.
5. توصيل callbacks بعقود Level 6.
6. إزالة glue القديم بعد إثبات عدم وجود مستهلكين له.
7. منع تشغيل event loop ثانية أو تكرار lifecycle delivery.

لا تخلط GameActivity وNativeActivity glue في Activity واحدة ولا تحتفظ بمسارين يستقبلان نفس أحداث النظام.

## 4. مكونات التوزيع والتكامل

GameActivity تصل عادة إلى مشروع Android كـ AAR dependency من Google Maven، مع C/C++ headers/native integration عبر آلية Prefab التي توفرها المكتبة وفق إصدارها.

يجب التفريق بين:
- AndroidX GameActivity artifact: اعتماد Android/Gradle.
- AAR: حزمة Android library.
- Prefab package: وصف ومكونات C/C++ التي يستهلكها CMake.
- CMake: يبني مكتبة GPlatform native ويربطها بالمكونات المطلوبة.
- NDK: compiler/linker/sysroot وأدوات بناء native.
- AGP: ينسق Android variants وexternalNativeBuild وpackaging.
- GameActivity Java/Kotlin class: Activity التي تدخل عبر Android framework.
- Native shared library: مكتبة GPlatform التي يتم تحميلها داخل عملية التطبيق.

لا تنسخ headers أو .so من AAR يدوياً إلى مجلدات source. استخدم مسار integration الموثق للمكتبة وإصدارها، حتى تبقى ABI وpackaging وtransitive dependencies صحيحة.

## 5. إدارة الإصدارات والاعتماديات

يجب أن يثبت مشروع التصدير:
- إصدار AndroidX GameActivity.
- AGP وGradle Wrapper وJDK.
- NDK وCMake.
- compileSdk/minSdk/targetSdk.
- Kotlin/AndroidX dependencies عند الحاجة.
- طريقة Prefab والاستهلاك native.

يجب التحقق من التوافق من المصادر الرسمية عند اعتماد baseline جديد. لا تفترض أن أحدث GameActivity يتوافق تلقائياً مع كل AGP/NDK.

مثال توضيحي لنمط Gradle dependency، وليس تثبيتاً لإصدار بعينه:

\`\`\`kotlin
dependencies {
    implementation("androidx.games:games-activity:<pinned-version>")
}
\`\`\`

يجب استبدال placeholder بإصدار ثابت تمت مراجعته واعتماده في Toolchain Lock. لا تتركه في مشروع قابل للبناء.

إذا احتاج CMake إلى Prefab، فعّل إعداد Prefab وفق تعليمات نسخة GameActivity المستخدمة، وتأكد أن package/module names التي يطلبها CMake تطابق ما تصدره تلك النسخة. لا تخمن imported target أو package path من مثال قديم.

### 5.1 Dependency governance

- استخدم dependency locking أو version catalog.
- امنع dynamic versions مثل +.
- سجل repository origin.
- تحقق من dependency graph وtransitive dependencies.
- لا تضع AAR binaries في Git إذا كان Gradle repository هو المصدر المعتمد.
- تحقق من checksums ومصدر artifacts في offline cache.
- اختبر clean build دون الاعتماد على cache المطور.
- لا تسجل credentials الخاصة بمستودعات Maven في Git أو build logs.

## 6. بنية Android application module

المشروع الناتج يجب أن يضم منطقياً:
- AndroidManifest.xml.
- Activity implementation التي ترث GameActivity.
- Gradle module configuration.
- CMakeLists.txt أو CMake subproject.
- native library target.
- assets/cooked content packaging rules.
- ProGuard/R8 rules عند الحاجة.
- Debug/Release variants.
- ABI filters/splits.
- test hooks المسموح بها في debug/test variants.

يجب أن يكون المشروع ناتج Exporter وقابلاً لإعادة التوليد. لا تجعل تعديلات Android Studio اليدوية على generated files المصدر الوحيد للحقيقة؛ أي تغيير مطلوب يجب أن ينعكس في Exporter templates/configuration أو extension mechanism.

## 7. تعريف GameActivity في Manifest

يجب أن يعلن Manifest Activity الصحيحة ويضبط خصائص التطبيق وفق متطلبات اللعبة.

مثال هيكلي مبسط:

\`\`\`xml
<application
    android:allowBackup="false"
    android:label="@string/app_name"
    android:hasCode="true">

    <activity
        android:name=".GPlatformGameActivity"
        android:exported="true"
        android:screenOrientation="unspecified"
        android:configChanges="orientation|screenSize|keyboardHidden"
        android:theme="@style/GameActivityTheme">

        <intent-filter>
            <action android:name="android.intent.action.MAIN" />
            <category android:name="android.intent.category.LAUNCHER" />
        </intent-filter>
    </activity>
</application>
\`\`\`

هذا مثال هيكلي فقط. يجب أن تتطابق attributes مع متطلبات Android وGameActivity وإعدادات اللعبة. لا تنسخ configChanges أو screenOrientation عشوائياً.

Activity التي تحمل MAIN/LAUNCHER intent filter يجب أن تكون exported وفق قواعد Android الحديثة. لا تجعل Activities داخلية exported دون حاجة. تحقق من manifest merger النهائي لكل variant، وليس ملف المصدر وحده.

يجب اتخاذ قرار صريح بشأن orientation/screenSize/keyboard/configuration handling. إذا أعلنت Activity أنها تتعامل مع تغييرات معينة بنفسها، فعليها معالجة التغيير وإعادة تهيئة الموارد اللازمة. لا تستخدم configChanges لتجنب إعادة إنشاء Activity دون فهم تأثيره على Surface وDisplay metrics وInput وRenderer وText input.

## 8. Activity subclass وربط نقطة الدخول

يمكن أن يكون هناك Java/Kotlin Activity class صغيرة ترث GameActivity، مع ترك منطق المحرك في C++.

مثال توضيحي:

\`\`\`kotlin
package com.example.gplatform

import com.google.androidgamesdk.GameActivity

class GPlatformGameActivity : GameActivity()
\`\`\`

اسم package/class يجب أن يولده Exporter وفق Android application ID وnamespace الفعليين، مع الانتباه إلى أن namespace وapplicationId مفهومان مختلفان في Gradle.

يجب أن تتفق Activity class مع Manifest activity name وnative library load configuration وpackage namespace وR8 rules وlaunch component الذي يستخدمه ADB/Emulator orchestrator.

لا تضع engine initialization الثقيل في static initializer أو constructor الخاص بـ Activity. اجعل تهيئة المحرك مرتبطة بإشارات lifecycle/window التي يملكها Level 6.

## 9. Native library loading

يجب أن يطابق اسم المكتبة الأصلية الذي تتوقع GameActivity تحميله اسم artifact الناتج من CMake/NDK.

قواعد أساسية:
- اسم target في CMake لا يساوي دائماً اسم الملف النهائي؛ تحقق من OUTPUT_NAME.
- تأكد أن المكتبة موجودة لكل ABI معلن.
- تحقق من dependencies الديناميكية باستخدام أدوات NDK.
- لا تعتمد على working directory ثابت.
- لا تفترض أن native library موجودة في مسار ملفات قابل للكتابة.
- حافظ على سياسة libc++ واحدة متوافقة بين shared libraries.
- تحقق من 16KB ELF page-size compatibility حيث تنطبق متطلبات Android الحديثة.
- افحص symbol visibility وJNI exports وnative entrypoints.
- احتفظ debug symbols وBuild IDs كـ artifacts منفصلة وآمنة.

يجب أن يكون اسم المكتبة ومعلومات تحميلها جزءاً من Export Manifest، ويجب أن يفشل Artifact Validator مبكراً إذا لم تطابق الملفات الحقيقية التوقعات.

## 10. CMake وPrefab والربط الأصلي

CMake مسؤول عن بناء GPlatform native target وربطه بالواجهات الأصلية التي توفرها GameActivity.

نمط تصوري فقط:

\`\`\`cmake
cmake_minimum_required(VERSION 3.22)
project(GPlatformAndroid LANGUAGES C CXX)

add_library(gplatform_game SHARED
    src/android_entry.cpp
    src/android_host_bridge.cpp
)

# Resolve and link the GameActivity Prefab target using
# the exact package/target exported by the pinned dependency.
# Do not guess the target name from another library version.

target_compile_features(gplatform_game PRIVATE cxx_std_20)
\`\`\`

هذا المثال لا يكفي لبناء المشروع؛ يجب إضافة include paths وlink targets والـ source files الفعلية وفق Prefab package المثبتة.

عند استخدام AGP externalNativeBuild، تمرر Gradle معلومات ABI وAndroid platform إلى CMake وفق آلية AGP. تجنب تكرار ضبط ABI/platform يدوياً بطريقة تتعارض مع Gradle.

اختبر clean configure، كل ABI، Debug وRelease، Prefab resolution، native link، packaging للـ .so، وعدم إدراج مكتبات غير لازمة.

### 10.1 C++ runtime

حدد هل تعتمد اللعبة على libc++_shared أم static runtime وفق سياسة NDK المعتمدة. إذا كانت عدة shared libraries تستخدم C++ runtime، امنع تضارب نسخ/سياسات runtime. افحص packaged libraries ولا تعتمد على نجاح linker فقط.

## 11. Native lifecycle: النموذج الصحيح

Android lifecycle لا يساوي game session lifecycle. يجب على Level 6 أن يفصل بين وجود Activity، وnative window، وrenderer، وaudio device/stream، وgame session، وحالة foreground/background، وحالة process.

قد تبقى game session منطقياً مع فقد surface، وقد تنتهي Activity بينما process لا يزال حياً، وقد يموت process دون callback نهائي. لذلك لا تختزل كل شيء في bool واحد مثل isRunning.

### 11.1 State model مقترح

حالات Activity:
- Created
- Started
- Resumed
- Paused
- Stopped
- Destroyed

حالات Window:
- NoWindow
- WindowAvailable
- SurfaceReady
- SurfaceLost
- SurfaceRecreated

حالات Runtime:
- Uninitialized
- Initializing
- Ready
- Suspended
- Recovering
- ShuttingDown
- Terminated
- Failed

حالات Game Session:
- NotCreated
- Loading
- Active
- Suspended
- Saving
- Completed
- Aborted

هذه حالات منفصلة مرتبطة بأحداث انتقال، لا enum واحدة ضخمة. يجب أن تحدد السياسة كيفية اشتقاق gameplay state من مجموعة الحالات.

### 11.2 قواعد الانتقال

- onCreate: إعداد host object والـ callbacks الآمنة، ولا تفترض وجود window.
- onStart: Activity بدأت، وقد يبدأ تجهيز موارد غير معتمدة على surface.
- onResume: استئناف التفاعل، لكن لا تفترض أن renderer surface جاهزة.
- onPause: إيقاف/تخفيض التفاعل، حفظ الحالة الضرورية، إدارة audio focus ومنع إدخال متأخر.
- onStop: التطبيق لم يعد مرئياً؛ حرر الموارد المؤقتة وفق policy.
- onDestroy: فك ارتباط host وبدء shutdown آمن، ولا تعتمد عليه لحفظ كل شيء.
- surface created/changed/destroyed: إشارات مستقلة تصل إلى Level 5/6 بالترتيب الصحيح.

يجب أن تكون handlers قصيرة وغير حاجبة لخيط UI. لا تنفذ تحميل عالم ضخم أو compile shaders أو blocking GPU wait داخل lifecycle callback.

## 12. Threading وملكية event loop

أخطر أخطاء التكامل أن يكون لكل من GameActivity وGPlatform Runtime event loop مستقل يقرأ الأحداث أو يدير lifecycle بشكل متضارب.

يجب أن تحدد المعمارية:
- أي thread يستقبل Android callbacks.
- أين تحفظ event queue.
- من يملك game loop.
- كيف تصل الأحداث إلى runtime thread.
- كيف يتم تسلسل window/surface transitions.
- كيف يتم إيقاف worker threads عند shutdown.

قاعدة آمنة:
1. Android callback يستقبل الحدث ويحول payload إلى رسالة صغيرة.
2. يرسل الرسالة إلى queue مملوكة لـ Level 6.
3. Runtime يستهلكها وفق ordering contract.
4. subsystem المعني ينفذ transition.
5. يصدر acknowledgement/telemetry عند الحاجة.

لا تمرر raw pointers إلى كائنات Activity/Window عبر threads دون ownership contract. ولا تحتفظ بكائنات Java Activity بعد onDestroy.

لا تحجب UI thread بعمليات disk IO كبير أو asset decompression طويل أو انتظار GPU fence غير محدود أو تحميل شبكة أو انتظار game thread أو shutdown غير محدود. استخدم asynchronous work وtimeouts وإشارات completion. نفذ Android UI APIs على thread المناسب عبر bridge آمن.

## 13. Surface وNative Window lifecycle

GameActivity تقدم مساراً للتعامل مع surface/native window، لكن Level 6 وLevel 5 يجب أن يحددا الملكية والعمر بدقة.

أي native window أو ANativeWindow reference لا يجوز افتراض بقائه صالحاً بعد surface destruction أو Activity transition. يجب أن تكون هناك سياسة reference acquisition/release واضحة.

عند وصول window:
- تحقق من عدم null.
- اكتسب المرجع إذا كان API contract يتطلب ذلك.
- سجل generation ID.
- أرسل window availability إلى Renderer.
- هيئ renderer خارج UI thread.
- لا تعلن Runtime ready قبل تحقق الشروط المطلوبة.

عند فقد window:
- امنع تقديم frames جديدة إلى surface القديمة.
- أوقف/ألغ عمليات العرض المرتبطة بها وفق backend.
- حرر swapchain/EGL surface والموارد التابعة.
- حرر native window reference في الوقت الصحيح.
- احتفظ بموارد اللعبة التي لا تعتمد على surface إذا سمحت policy.
- انتظر surface generation جديدة لإعادة التهيئة.

استخدم generation counter لكل window/surface incarnation. أي asynchronous task يعود بنتيجة مرتبطة بجيل قديم يجب رفضها إذا تغير generation. هذا يمنع إنشاء swapchain متأخر على surface تم تدميرها.

Level 5 يملك Vulkan surface/swapchain وEGL surface/context وGPU queues/synchronization وrender target resources وdevice loss handling وsurface format/present mode negotiation. GameActivity لا يجب أن يحتوي Vulkan code أو GLES renderer implementation.

## 14. Input integration

تقدم GameActivity native input APIs للأحداث الشائعة في الألعاب. يجب على AndroidInput في Level 6 أن يحولها إلى input model مستقل عن Android.

أنواع الإدخال المحتملة: touch/multi-touch، mouse/pointer، keyboard، game controller/gamepad، text input/IME، motion/joystick axes بحسب دعم API والجهاز.

قواعد التحويل:
- حافظ على event ordering.
- استخدم pointer IDs لا index ثابتاً.
- تعامل مع cancel events.
- حول coordinates وفق viewport وdisplay density/orientation.
- لا تفترض أن screen coordinates تساوي game viewport coordinates.
- سجل device/source identity حيث تسمح APIs.
- لا تحتفظ بمؤشرات إلى event buffers بعد انتهاء صلاحيتها.
- انسخ البيانات المطلوبة قبل إعادة الحدث إلى المكتبة.
- تعامل مع فقد focus وإلغاء gestures.
- اختبر keyboard/IME منفصلاً عن game keyboard input.

يجب أن يميز Text input بين gameplay key events وtext composition وcommitted text وIME visibility وselection/composition ranges. لا تبن text input عن طريق تحويل كل keycode إلى character؛ فهذا يفشل مع لغات متعددة وIME وcomposition. استخدم GameActivity APIs المناسبة لإصدار المكتبة وصمم bridge إلى Text subsystem في GPlatform.

## 15. Display metrics وorientation وrefresh rate

يجب أن يوفر Android host إلى Runtime:
- pixel dimensions.
- density.
- logical size.
- refresh rate إذا توفر.
- rotation/orientation.
- insets/cutout/safe area.
- display configuration generation.

عند تغير القياسات:
1. حدّث AndroidWindow/Display state.
2. أعد حساب viewport وinput transform.
3. أخطر Level 5 لتعديل swapchain/render targets.
4. أخطر game UI systems عند الحاجة.
5. لا تفقد scene/game state بسبب تغير الشاشة.

لا تفترض 60 Hz أو نسبة أبعاد ثابتة أو أن rotation تعني Activity recreation دائماً.

## 16. Game loop وframe pacing

GameActivity لا تنشئ game loop خاصاً بـ GPlatform تلقائياً. Level 6 يملك تشغيل وتوقيت game loop.

يجب أن يحدد Runtime tick/update policy وrender scheduling وframe pacing integration وpause/suspend behavior وvsync/display timing integration عند توفرها وbackpressure عند عدم وجود surface.

لا تنفذ loop غير محدود على UI thread. ولا تستمر في تقديم frames إلى surface مفقودة. افصل simulation time عن wall-clock pauses كي لا تقفز اللعبة زمناً هائلاً بعد resume.

عند pause أوقف أو علّق simulation حسب game policy، ولا تراكم frames، وأوقف render scheduling، وعالج audio focus، واحفظ state الضروري. عند resume أعد ضبط time origin/delta، واستعد rendering فقط بعد surface readiness، ولا تفترض أن GPU resources ما زالت صالحة.

## 17. Asset loading وAndroid storage

Level 2 يجهز الأصول وLevel 6 يقرأها من Android runtime. GameActivity ليست Asset Manager.

يجب التمييز بين packaged APK assets وAndroid AssetManager access وapp internal files وapp-specific external storage وcontent URIs عبر Storage Access Framework وdownloadable/streamed content.

لا تفترض أن APK assets ملفات عادية يمكن فتحها بمسار POSIX. استخدم Android AssetManager أو access layer المخصصة، مع streaming/decompression على worker threads.

يجب أن يتضمن export manifest asset bundle IDs وcontent hashes وcompression/encoding وrequired/optional assets وversion/schema وlocation/package mapping وstreaming policy وminimum free-space requirements.

عند فشل asset load لا تتسبب في crash غير موصوف؛ أصدر error code وasset ID، واعرض diagnostic قابل للربط بجلسة التصدير، وتعامل مع missing optional assets حسب سياسة اللعبة.

## 18. Audio focus والتكامل مع Level 7

GameActivity لا تستبدل Audio backend. Level 7 يملك streams/mixer/device integration.

على Android host أن يرسل lifecycle/focus/interruption events إلى Level 7:
- focus gain/loss/transient loss.
- pause/resume.
- audio device route changes عند توفرها.
- headset/Bluetooth changes وفق APIs.
- audio permission/device availability.
- shutdown.

يجب ألا يوقف Level 6 audio streams مباشرة بطرق خاصة بالمحرك. استخدم Audio service contract.

اختبر incoming interruption وapp background/navigation إلى Activity أخرى/focus regained/stream teardown-recreate وعدم تسرب audio threads وعدم حدوث deadlock بين audio callback وruntime shutdown. قياس latency وجودة الصوت يجب أن يشمل أجهزة حقيقية، لا Emulator فقط.

## 19. Permissions وAndroid services

يجب أن يكون طلب الأذونات مرتبطاً بميزة اللعبة وبوقت استخدامها، لا عند startup دون حاجة.

GameActivity لا تمنح تلقائياً صلاحيات microphone أوcamera أوlocation أوBluetooth أوnotifications أوmedia/files.

Level 6 AndroidServices أو service adapters يجب أن يملكا permission state وresult mapping. لا تطلب إذناً من native thread مباشرة دون المرور عبر Activity/UI bridge الموثوق.

تحقق من permission قبل بدء العملية، وتعامل مع denial وpermanent denial وrevocation أثناء تشغيل اللعبة. لا تخزن permission state في cache دائم بلا تحقق، ولا تجعل غياب permission يؤدي إلى crash، وقلل الصلاحيات في Manifest.

## 20. Back navigation وfocus وmulti-window

يجب تحديد سلوك زر Back وفق Android APIs الحديثة وGameActivity integration: هل يفتح pause menu؟ هل يطلب تأكيد الخروج؟ هل ينهي Activity؟ كيف يتصرف عند وجود modal/game UI؟

لا تتجاوز نظام Back navigation بآليات قديمة دون مراجعة target SDK والسلوك الموصى به. يجب أن يحول host الحدث إلى input/navigation contract.

اختبر Back وHome وRecents وnotification shade وapp switch وmulti-window/resizable behavior إذا كان مدعوماً وkeyboard focus loss وexternal Activity return.

## 21. Process death وstate restoration

onDestroy ليس ضماناً أن تحصل اللعبة على فرصة حفظ نهائي. قد يقتل Android العملية تحت ضغط الموارد.

لذلك احفظ state المهمة أثناء نقاط تقدم آمنة، ولا تجعل save game يعتمد على onDestroy وحده، واستخدم atomic file writes أو storage transaction المناسبة، وافصل persistent game save عن transient renderer state، وأعد بناء GPU resources بعد process restart، وأعد تحميل assets/scene وفق manifest، وتعامل مع incomplete save recovery. لا تحفظ raw pointers أو GPU handles أو thread state في save file.

Level 6 يملك lifecycle/session restoration contract، وLevel 2 يضمن أن مسارات التخزين والتعبئة متاحة وفق سياسة Android.

## 22. JNI وJava/C++ boundary

GameActivity توفر مسار native integration، لكن قد يحتاج المشروع إلى JNI لاستدعاء Android services أو Java/Kotlin helpers.

قواعد JNI production:
- لا تخزن JNIEnv* بين threads.
- احصل على JNIEnv لكل thread بالطريقة الصحيحة.
- استخدم global references عند الحاجة وبملكية واضحة.
- حرر local/global refs.
- لا تحتفظ Activity object بعد destruction.
- تعامل مع Java exceptions بعد كل استدعاء مناسب.
- لا تمرر Java object عبر native threads دون إدارة references.
- حافظ على JNI method signatures وProGuard/R8 rules.
- قلل عبور JNI في hot path مثل كل frame أو كل input sample.

لا تضع JNI calls في renderer inner loop إذا كان يمكن نقل البيانات إلى native state مرة واحدة.

## 23. Native crash handling والتصحيح

يجب أن تكون الرموز والـ build IDs متاحة لفريق التصحيح:
- unstripped .so محفوظة لكل build.
- mapping من artifact إلى source revision.
- tombstones وnative backtrace.
- symbols matching بواسطة Build ID.
- Android logcat مع process/package/session.
- LLDB debug configuration.
- debug assertions وsanitizers في builds المناسبة.

لا تخلط symbols من build مختلف حتى لو كان اسم المكتبة متطابقاً.

التكامل مع دليل LLDB رقم 15 يجب أن يسمح attach إلى process الصحيح، وnative breakpoints، وsource mapping، وsymbol loading، وتصحيح lifecycle callback وrender thread. لا تضع debugger أو verbose diagnostics في Release builds دون سياسة واضحة.

## 24. Gradle variants وABI وPackaging

يجب أن ينتج Gradle variants واضحة: debug وrelease وtest/benchmark عند الحاجة.

لكل variant يجب أن تكون dependency resolution ثابتة وmanifest placeholders صحيحة وnative build flags صحيحة وsymbol policy معتمدة وasset packaging مضبوط وsigning policy منفصلة وR8/ProGuard rules صحيحة وpackage ID/version metadata واضحان.

ABI list يجب أن تعكس ما تم بناؤه فعلياً. لا تعلن ABI إذا لم تكن كل native dependencies متاحة له.

تحقق من APK/AAB contents وnative libraries per ABI وduplicate .so files وlibc++ policy وELF alignment/page-size requirements وsignature وpackage manifest وnative library loading on device.

## 25. Security وRelease hardening

- لا تضع debug server أو unauthenticated control socket في Release.
- لا تترك test-only JNI exports أو commands فعالة في الإنتاج.
- لا تسجل tokens أو user content.
- لا تسمح لرسائل Java/native غير الموثوقة بالوصول إلى arbitrary file paths.
- تحقق من input sizes وserialized payloads.
- لا تفترض أن JNI boundary آمن من memory corruption.
- راجع exported components وintent filters.
- قلل permissions.
- افصل debug/release symbols.
- استخدم compiler hardening options المتوافقة.
- اختبر obfuscation/R8 دون كسر GameActivity entry points.
- اختبر signing وupgrade path.
- تحقق من 16KB ELF alignment للمكتبات المطلوبة حيث تنطبق متطلبات النشر.

## 26. Exporter contract في Level 2

يجب أن يولد Android Exporter ملف metadata يحدد على الأقل:
- applicationId.
- namespace.
- GameActivity class.
- GameActivity dependency version.
- native library name.
- CMake target/output name.
- ABI set.
- min/target/compile SDK.
- Gradle/AGP/JDK/NDK/CMake lock.
- asset bundle manifest.
- launch component.
- runtime readiness protocol.
- debug symbol artifact reference.
- packaging/signing mode.

يجب أن يتحقق Exporter من اتساق Manifest Activity وGradle dependency وPrefab package وCMake target وnative library name وpackaged ABI files.

أي عدم تطابق يجب أن ينتج validation error قبل تسليم المشروع للمطور.

## 27. Runtime readiness وEmulator/ADB

يجب أن يستطيع Emulator Orchestrator وADB Orchestrator إثبات أن التطبيق بدأ فعلاً.

مراحل منفصلة:
1. package installed.
2. Activity launched.
3. process alive.
4. GameActivity native bridge initialized.
5. Level 6 Runtime initialized.
6. required assets loaded.
7. renderer initialized.
8. first frame submitted/presented.
9. game session ready.

لا تستخدم ظهور process أو Activity كدليل على اكتمال اللعبة. يجب أن يقدم Level 6 readiness event أو test-only local channel موثقاً وآمناً.

التكامل مع دليل Emulator رقم 17: يحدد profile/API/ABI، ويثبت artifact، ويشغل Activity، وينتظر readiness، ويرسل lifecycle/input test events، ويجمع logs/screenshots، ويصنف SKIPPED إذا capability غير متاحة.

التكامل مع دليل ADB رقم 16: اختيار serial صريح، install/launch/logcat، عدم التأثير على أجهزة أخرى، وحفظ install/launch diagnostics.

## 28. واجهة Level 10

يجب أن تعرض واجهة Android export/test:
- GameActivity integration status.
- dependency version.
- native library name.
- ABI coverage.
- Manifest validation.
- Prefab/CMake link status.
- Runtime readiness milestones.
- lifecycle/input test status.
- native crash reports.
- artifact/signature/build metadata.

لا تعرض checkbox باسم GameActivity = enabled باعتباره دليلاً على التكامل. اعرض مراحل تحقق فعلية: Dependency resolved، Manifest merged، Native target linked، ABI packaging passed، Activity launched، Native runtime initialized، First frame rendered، Lifecycle tests passed.

## 29. الاختبارات المطلوبة

### 29.1 Build/Packaging tests

- Gradle clean build.
- dependency lock verification.
- Prefab package resolution.
- CMake configure/build لكل ABI.
- Debug/Release variants.
- manifest merger assertions.
- native library packaged exactly once لكل ABI.
- JNI/entrypoint symbol validation.
- AAB/APK artifact inspection.

### 29.2 Lifecycle tests

- create/start/resume.
- pause/resume.
- stop/start.
- destroy/recreate.
- rotation/configuration.
- surface create/destroy/recreate.
- home/recents/back.
- process death/relaunch.
- shutdown during asset loading.
- shutdown during renderer initialization.

### 29.3 Input tests

- single/multi-touch.
- pointer cancel.
- keyboard.
- IME composition.
- gamepad axes/buttons.
- focus loss.
- orientation coordinate transform.
- input queue pressure.

### 29.4 Renderer tests

- first surface.
- resize.
- surface loss.
- swapchain recreation.
- GLES fallback.
- Vulkan capability failure.
- device lost recovery where feasible.
- shader compile errors.
- repeated create/destroy without leaks.

### 29.5 Runtime/asset tests

- startup scene.
- required/optional assets.
- corrupted asset.
- missing bundle.
- slow IO.
- low storage.
- interrupted loading.
- save/restore.
- repeated session start/stop.

### 29.6 Audio tests

- focus loss/gain.
- pause/resume.
- interruption.
- stream recreation.
- audio thread shutdown.
- missing device handling.

### 29.7 Security/release tests

- R8/minification.
- exported component checks.
- no debug control endpoint.
- secrets scan.
- native symbols policy.
- signing verification.
- ABI/ELF validation.

يجب تنفيذ الاختبارات على Emulator ثم على أجهزة فعلية ممثلة. اختبارات Emulator لا تثبت OEM driver behavior أو audio latency أو thermal/power behavior.

## 30. Observability وdiagnostics

كل Android session يجب أن يكون قابلاً للتشخيص عبر correlation ID يربط:
- GPlatform project/export ID.
- source commit.
- build ID.
- artifact hash.
- package/version.
- GameActivity dependency.
- device/API/ABI.
- lifecycle event sequence.
- window generation IDs.
- renderer backend.
- asset loading milestones.
- audio state.
- crash/tombstone.

يجب أن تتضمن diagnostics timestamp monotonic وwall-clock عند الحاجة، وthread ID/name، وevent name، وold/new state، وoperation duration، وfailure code، وresource generation، وredacted context.

لا تسجل كل frame أو كل touch event في Release افتراضياً. استخدم sampling وlog levels وopt-in diagnostics.

## 31. الأخطاء المعمارية التي يجب منعها

1. وضع game loop داخل GameActivity.
2. تشغيل event loop ثانية بجانب Level 6.
3. إنشاء Renderer أو Audio backend داخل Activity.
4. الاحتفاظ Activity أو native window بعد انتهاء عمرها.
5. التعامل مع surface كأنها دائمة.
6. تنفيذ عمليات طويلة على UI thread.
7. افتراض أن onDestroy سيحدث دائماً.
8. اعتبار process alive دليلاً على Runtime readiness.
9. نسخ GameActivity native libraries يدوياً إلى المشروع.
10. خلط NativeActivity glue وGameActivity glue.
11. تمرير JNIEnv* بين threads.
12. استخدام raw pointers بلا ownership/generation model.
13. افتراض أن Android assets مسارات ملفات عادية.
14. تجاهل ABI splits أو اختلاف المكتبات بين ABI.
15. اختبار Vulkan على Emulator فقط ثم إعلان دعم كل الأجهزة.
16. وضع test hooks أو debug sockets في Release.
17. تعديل generated Gradle/Manifest يدوياً دون تحديث Exporter.
18. اعتبار نجاح Gradle Sync أو APK build دليلاً على تشغيل لعبة.

## 32. خطة التنفيذ المرحلية

### المرحلة A: Runtime audit

- فحص AndroidGameRuntime الحالي.
- فحص AndroidHost وAndroidLifecycle وAndroidInput وAndroidWindow.
- فحص AndroidApplication وTemplates.
- تحديد NativeActivity/android_native_app_glue usage.
- جرد event loops وthread ownership.
- جرد surface/window ownership.
- مراجعة lifecycle tests الحالية.

**بوابة القبول:** خريطة موثقة للـ entrypoints والـ callbacks والـ state owners، مع قائمة تعارضات migration.

### المرحلة B: Dependency and build integration

- اختيار GameActivity version مدعومة.
- تثبيت dependency.
- تفعيل Prefab حسب الإصدار.
- تحديث Gradle/CMake integration.
- بناء native library لكل ABI.
- التحقق من manifest merged output.

**بوابة القبول:** clean build متكرر دون تنزيلات غير محددة أو targets تخمينية.

### المرحلة C: Host bridge

- إنشاء Activity subclass.
- ربط native entrypoint.
- بناء Android host adapter في Level 6.
- توحيد lifecycle delivery.
- إزالة glue القديم بعد تحقق عدم استخدامه.
- تعريف thread/queue ownership.

**بوابة القبول:** callback واحد لكل transition، دون event loop مزدوج.

### المرحلة D: Window/input/runtime

- surface lifecycle.
- generation IDs.
- renderer notification.
- input translation.
- display metrics.
- runtime readiness.
- process restoration.

**بوابة القبول:** لعبة اختبار تصل إلى أول frame، وتنجو من pause/resume وsurface recreation.

### المرحلة E: Audio/assets/services

- asset access.
- audio focus.
- permission bridge.
- storage/services.
- shutdown/recovery.

**بوابة القبول:** لا توجد تسريبات أو crashes في دورة التشغيل المتكررة والانتقالات الأساسية.

### المرحلة F: Production hardening

- ABI/ELF/signing.
- release/R8.
- crash symbols.
- security review.
- Emulator matrix.
- physical device matrix.
- CI test reports.

**بوابة القبول:** APK/AAB Release مثبت ومشغل على أجهزة ممثلة، مع أدلة قابلة للتدقيق.

## 33. Definition of Done

- [ ] GameActivity dependency مثبتة الإصدار ومصدرها موثق.
- [ ] Prefab/CMake integration تعمل مع نسخة المكتبة المعتمدة.
- [ ] Activity subclass وManifest متطابقان.
- [ ] native library loading name يطابق CMake artifact.
- [ ] كل ABI معلن يبنى ويحتوي المكتبات المطلوبة.
- [ ] لا يوجد NativeActivity glue متضارب أو event loop مكرر.
- [ ] Level 6 هو المالك الوحيد لـ game session/lifecycle integration.
- [ ] callbacks لا تحجب UI thread.
- [ ] lifecycle state machine تغطي transitions المطلوبة.
- [ ] native window ownership وsurface generation مضبوطتان.
- [ ] Level 5 يعيد إنشاء swapchain/context بعد surface recreation.
- [ ] input mapping يدعم cancel/multi-touch/focus/IME.
- [ ] display metrics وorientation تصل إلى Runtime.
- [ ] audio focus events تصل إلى Level 7.
- [ ] assets تقرأ عبر Android-aware abstraction.
- [ ] process death لا يؤدي إلى فقد غير مقصود للبيانات.
- [ ] JNI references وthread attachment تدار بأمان.
- [ ] LLDB symbols وBuild IDs قابلة للمطابقة.
- [ ] Emulator smoke/lifecycle tests تنفذ فعلياً.
- [ ] جهاز Android فعلي يثبت ويشغل لعبة ثلاثية الأبعاد.
- [ ] Release build ينجح مع R8/signing/ABI/ELF checks.
- [ ] لا توجد test hooks غير محمية في Release.
- [ ] تقارير export/build/runtime تربط artifact بالـ source revision.
- [ ] لا يعتبر وجود الوثيقة أو dependency وحدهما دليلاً على اكتمال التكامل.

## 34. المراجع الرسمية

- [Android GameActivity overview](https://developer.android.com/games/agdk/game-activity)
- [Get started with GameActivity](https://developer.android.com/games/agdk/game-activity/get-started)
- [GameActivity reference](https://developer.android.com/reference/games/game-activity)
- [Android games development guides](https://developer.android.com/games)
- [Android NDK CMake guide](https://developer.android.com/ndk/guides/cmake)
- [Use native dependencies with Prefab](https://developer.android.com/build/native-deps)
- [Android Activity lifecycle](https://developer.android.com/guide/components/activities/activity-lifecycle)
- [Android app process lifecycle](https://developer.android.com/guide/components/activities/process-lifecycle)
- [Input compatibility for games](https://developer.android.com/games/sdk/game-controller)
- [Android native debugging](https://developer.android.com/ndk/guides/ndk-stack)
- [Android ABI management](https://developer.android.com/ndk/guides/abis)
- [Android 16 KB page size](https://developer.android.com/guide/practices/page-sizes)

يجب الرجوع إلى وثائق إصدار GameActivity المثبت فعلياً عند اختيار dependency وPrefab targets وnative entrypoints؛ قد تتغير أسماء targets أو متطلبات الربط بين الإصدارات.

## 35. الخلاصة

GameActivity هي بوابة Android إلى محرك GPlatform الأصلي، وليست المحرك نفسه. Level 2 يولد مشروع Android ويثبت الاعتماديات ويتحقق من artifacts. Level 6 يملك Android host وlifecycle/input/window integration. Level 5 يملك renderer وGPU resources. Level 7 يملك audio backend. Level 10 يعرض إعدادات التصدير والاختبار.

يصبح التكامل إنتاجياً عندما تكون دورة حياة Android مترجمة إلى state transitions صحيحة، وتكون ملكية Activity/window/threads/resources واضحة، وتعمل المكتبة الأصلية لكل ABI، ويصل التطبيق إلى Runtime readiness وأول frame، وتنجح اختبارات lifecycle/input/rendering/audio على Emulator وأجهزة فعلية. مجرد إضافة dependency أو تغيير Manifest إلى GameActivity لا يحقق ذلك.
