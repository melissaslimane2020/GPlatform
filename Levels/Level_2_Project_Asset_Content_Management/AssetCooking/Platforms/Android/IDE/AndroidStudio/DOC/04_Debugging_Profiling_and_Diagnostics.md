# التصحيح والتنميط وتحليل الأعطال في Android Studio

## 1. هدف التكامل وحدود المسؤوليات

يجب أن يكون التشخيص قادراً على ربط العطل بالطبقة المالكة له، لا الاكتفاء بتجميع Logcat. التقسيم المرجعي:
- Activity وGameActivity وnative glue: Level 6 Android Host.
- JNI وdynamic linker وملفات .so: Android packaging/NDK وطبقة Host.
- lifecycle/input/session: Level 6.
- Vulkan/OpenGL ES/EGL/swapchain/GPU resources: Level 5.
- audio device/callback/underruns: Level 7.
- project snapshot/assets/serialization/shader packages: Level 2.
- Gradle/AGP/CMake/signing/packaging: Level 2 build pipeline.

كل تقرير تشخيص يربط `exportId` و`buildId` و`sourceRevision` وABI وrenderer backend بالـ artifact والـ symbols. لا تعتمد على اسم الملف وحده لتحديد تطابق symbols.

## 2. Debug symbols وBuild identity

قالب Android يضبط Debug على `isDebuggable=true` وC++ `-O0 -g3` و`debugSymbolLevel=FULL`. Release يستخدم تحسيناً `-O2` مع `-g` ويطلب FULL native debug symbols archive من AGP. يجب حفظ archive الناتج بجانب APK/AAB وتسجيل SHA-256 لهما ولـ export manifest وsource revision. لا تخلط archive من build مختلف حتى لو كان اسم المكتبة متطابقاً.

للتصحيح المحلي:
- استخدم APK من variant Debug وABI مطابقاً للجهاز.
- افتح Native Debugging في Run/Debug Configuration، واترك Android Studio يستخدم LLDB مع مصادر C++ المطابقة.
- تحقق من ABI المثبت عبر `adb shell getprop ro.product.cpu.abi` وABI الفعلية داخل APK عبر APK Analyzer أو `unzip -l`.
- تأكد أن مكتبة `.so` محمّلة وأن symbols تخص نفس build ID. لا تعتمد على symbols stripped من نسخة Release.
- افصل symbols عن الحزمة المنشورة، لكن احتفظ بها في مخزن build محمي ومحدد الصلاحيات.

## 3. Logcat وعقد الرسائل

قالب Android يضيف `GPlatformAndroidDiagnostics`، وهو واجهة Native صغيرة ذات severity وsubsystem وcorrelation ID وthread hash وevent. الـ tag الأساسي هو `GPlatform/AndroidHost`. أسماء الأنظمة المسموحة:
`AndroidHost`, `Runtime`, `Renderer`, `Assets`, `Audio`, `Exporter`.

نمط الرسالة:
`severity=INFO subsystem=AndroidHost correlation_id=<id> thread=<hash> event=native_surface_created detail=...`

تُرسل الأحداث عبر Android log API من مسارات التحكم فقط. الواجهة محدودة الحجم وتمنع النصوص غير المحدودة، لكنها تستخدم قفلاً لقراءة correlation ID وتنسيق الرسالة؛ لذلك يمنع استدعاؤها من audio callbacks أو render hot paths أو signal handlers. يجب على كل subsystem استخدام واجهته غير المتزامنة أو ring buffer خاصاً به إذا احتاج telemetry في المسارات الحساسة.

لا تسجل tokens أو كلمات مرور أو absolute user paths أو محتوى ملفات المستخدم أو بيانات شخصية. استخدم IDs معتمة للأصول والشيدرز.

## 4. JNI وNative library loading

عند فشل تحميل المكتبة، صنّف الحالة من Logcat:
- `UnsatisfiedLinkError`: تحقق من تطابق `System.loadLibrary("gplatform_android_game")` مع CMake target واسم .so.
- `dlopen failed` أو `cannot locate symbol`: افحص ABI وELF dependencies ونسخة libc++ والاعتماديات المشتركة.
- `JNI DETECTED ERROR`: افحص thread ownership وJNIEnv المحلي وعدم مشاركة JNIEnv بين threads، وصحة global/local references.
- لا تنفذ JNI calls على thread لا يملك JNIEnv صالحاً. استخدم JavaVM للحصول على JNIEnv لكل thread عند الحاجة.

لا تعتبر ظهور Activity دليلاً على تحميل native library أو تشغيل runtime.

## 5. Lifecycle وInput

استخدم أحداث Host: start/resume/pause/stop/focus/surface create/destroy مع ترتيب زمني وcorrelation ID. اربطها بحالة Level 6 LifecycleState وبـ surface generation. عند surface recreation يجب أن ينشئ Level 5 swapchain/resources جديدة، وألا يستخدم handles قديمة. افصل input eligibility عن presentation eligibility: فقدان focus قد يوقف gameplay input دون افتراض أن surface دمرت.

التشخيص المطلوب عند العطل: آخر transitions، thread الذي استقبل callback، حالة started/resumed/focused/surface، generation، وهل runtime session موجودة. لا تطبع أحداث input الخام أو نصوص المستخدم في logs افتراضياً.

## 6. Renderer وGPU

- Vulkan: اجمع validation layer messages وVkResult وdevice/driver identifiers وswapchain generation. استخدم Android GPU Inspector عند دعم الجهاز لالتقاط frame وGPU counters.
- OpenGL ES: تحقق من EGL error/context loss وGL vendor/renderer/version، واربطها بمعلومات الجهاز.
- سجل frame timing وmissed deadlines باستخدام Android FrameTimeline/Perfetto أو أدوات Android Studio المتاحة، لا باستنتاج FPS من حلقة اللعبة.
- لا تسجل كل draw call أو كل frame في Logcat. اجمع counters وtrace events بعينات محدودة.
- GPU profiling يختلف باختلاف vendor/driver، وقد لا تتوفر كل counters على كل جهاز.

## 7. Audio

يجب أن يملك Level 7 counters غير متزامنة لعدد underruns، callback duration، queue depth، output latency ومعدل إعادة التهيئة. لا تنفذ log أو تخصيص ذاكرة أو قفلاً محتملاً للحجب داخل audio callback. اقرأ counters خارج callback وصدّرها في diagnostic snapshot. اربط أخطاء audio بالـ device route وsample rate دون تسجيل محتوى صوتي.

## 8. Assets وSerialization

عند فشل تحميل asset سجل asset GUID/content hash/type ومرحلة pipeline وسبب الفشل، لا المسار المطلق أو محتوى الملف. يجب أن يميز التقرير بين:
- asset غير موجود في package.
- hash غير مطابق.
- serialization/schema غير مدعوم.
- shader variant غير متاح للـ renderer/ABI.
- Asset Pack لم يكتمل تنزيله.
اربط كل ذلك بـ export manifest ID وasset cooking revision.

## 9. Crash triage والخصوصية

يجب أن يحتوي crash bundle على build ID وversionCode/versionName وexportId وsourceRevision وAndroid API/device model/ABI وrenderer backend وthread name وnative stack وآخر lifecycle transitions، ومعرفات assets/shaders ذات الصلة عند توفرها. لا تجمع heap dumps أو ملفات المستخدم أو tokens أو محتوى المشاهد تلقائياً. اجعل جمع ملفات الذاكرة opt-in، مع موافقة صريحة ومكان تخزين محمي وسياسة retention.

استخدم tombstones وAndroid bugreport/NDK stack tools لتحليل native crashes. لا تثبت signal handlers مخصصة في قالب Host؛ التعامل مع الإشارات يتطلب async-signal-safe code، ويمكن أن يفسد crash reporter إذا تم بشكل غير صحيح.

## 10. Android Studio Profiler وPerfetto

قِس على جهاز فعلي مستهدف، لا تعتبر Emulator ممثلاً لأداء الهاتف:
- CPU: main/render/audio threads، scheduling، stalls، lock contention.
- Memory: Java heap وnative heap وallocation rate وpeak RSS.
- Graphics: frame pacing وjank وGPU duration وsurface queue.
- Startup/assets: cold/warm startup وasset decode/upload/streaming.
- Audio: callback duration وunderruns وoutput latency.
- Power/thermal: battery impact وthermal status/throttling.

احفظ device model وAndroid version وGPU vendor/renderer/driver وABI وpower/thermal state مع كل benchmark. استخدم Perfetto/system trace وAndroid Studio Profiler وAGI وفق capability الجهاز. لا تقارن أرقام جهازين مختلفين دون metadata.

## 11. تشخيص Gradle/Packaging

يجب أن يتضمن build report Gradle task path وexit code وstdout/stderr log path وWrapper/Gradle/AGP/JDK/NDK/CMake versions وABI وvariant وartifact hashes. عند فشل Sync أو Build، صنف المشكلة إلى dependency resolution أو toolchain mismatch أو CMake configure/compile/link أو manifest merge أو signing أو packaging. لا تعرض كلمة "success" لمجرد أن Android Studio فتح المشروع أو أن Gradle Sync اكتمل.

## 12. اختبارات القبول

- Debug APK: native symbols متاحة، LLDB attach ممكن، وsource revision مطابق.
- Release APK/AAB: native symbols archive محفوظ ومربوط ببصمة artifact.
- ABI: مكتبات كل ABI معلن موجودة ومتوافقة.
- Logcat: lifecycle events مصنفة ومرتبطة بالـ correlation ID دون أسرار.
- Crash: stack trace يمكن symbolicate بالـ symbols الصحيحة.
- Profiler: trace قابل لإعادة الإنتاج مع device metadata.
- Audio/Renderer/Assets: counters وتقارير تشخيصية من المكونات المالكة لها.
- Gradle: failure report actionable مع كامل السجل.
- Device matrix: نتائج أجهزة حقيقية متعددة، وتسجيل NOT RUN لأي اختبار لم ينفذ.

## 13. المراجع الرسمية

- [Android Studio Debugging](https://developer.android.com/studio/debug)
- [Android Studio Profiler](https://developer.android.com/studio/profile)
- [APK Analyzer](https://developer.android.com/studio/build/apk-analyzer)
- [Android NDK debugging](https://developer.android.com/ndk/guides/debug)
- [Android log API](https://developer.android.com/ndk/reference/group/logging)
- [Perfetto](https://perfetto.dev/docs/)
