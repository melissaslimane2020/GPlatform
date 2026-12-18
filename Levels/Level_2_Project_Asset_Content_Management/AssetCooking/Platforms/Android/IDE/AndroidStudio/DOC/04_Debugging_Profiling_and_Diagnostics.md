# التصحيح والتنميط وتحليل الأعطال في Android Studio

## 1. أهداف التصحيح

يجب أن يوفر تكامل Android Studio للمطور القدرة على تحديد هل العطل من:
- Android Activity/GameActivity.
- JNI أو native library loading.
- Level 6 lifecycle/input.
- Level 5 renderer/GPU.
- Level 7 audio.
- Asset loading/serialization من Level 2.
- Gradle/packaging/signing.

## 2. Debug variants

- فعّل symbols المناسبة لمكتبات C++ في Debug.
- احتفظ بخريطة symbols متوافقة مع كل APK/AAB.
- لا تخلط symbols من build مختلف.
- اجعل optimization وstripping في Release متوافقين مع سياسة التشخيص.
- لا تضع بيانات حساسة في logs أو crash metadata.

## 3. Logcat

استخدم tags موحدة ومحددة، مثل:
- GPlatform/AndroidHost
- GPlatform/Runtime
- GPlatform/Renderer
- GPlatform/Assets
- GPlatform/Audio
- GPlatform/Exporter

كل log مهم يجب أن يحمل severity وsubsystem وcorrelation/export ID عند الحاجة. لا تنفذ logging synchronous أو كثيفاً داخل audio callbacks أو render hot paths.

## 4. Native debugging

يجب أن يتمكن المطور من إرفاق native debugger بمكتبات C/C++ مع symbols الصحيحة. تحقق من:
- ABI للجهاز والحزمة.
- وجود debug symbols.
- تطابق source revision.
- تحميل المكتبة والـ symbols.
- JNI boundary وthread ownership.

## 5. Profiling

استخدم Android Studio Profiler والأدوات المناسبة لقياس:
- CPU time وthread scheduling.
- memory allocations وnative heap.
- frame pacing وjank.
- GPU/renderer timings وفق دعم الجهاز.
- startup time وasset loading.
- audio underruns/latency.
- thermal throttling وbattery impact.

لا تعتمد على أرقام Emulator باعتبارها أداء هاتف فعلي. اختبر على أجهزة مستهدفة متعددة، وسجل طراز الجهاز وإصدار Android وGPU/driver وABI.

## 6. Crash triage

لكل crash سجّل:
- app version/build ID.
- export manifest ID.
- Android version/device model.
- ABI وrenderer backend.
- thread name.
- native stack trace.
- آخر lifecycle transitions.
- asset/shader IDs ذات الصلة عند توفرها.

احمِ البيانات الخاصة، ولا ترفع رموز المستخدم أو ملفات ذاكرته دون موافقته.

## 7. تشخيص مشاكل البناء

اجمع Gradle task path وexit code وstdout/stderr وJDK/AGP/Gradle/NDK/CMake versions. لا تستنتج النجاح من نص log أو من فتح IDE. اجعل رسائل الفشل actionable: السبب، المكون المتعارض، الخطوة المقترحة.

## 8. مراجع

- Android Studio debugging: https://developer.android.com/studio/debug
- Android Studio Profiler: https://developer.android.com/studio/profile
- APK Analyzer: https://developer.android.com/studio/build/apk-analyzer
