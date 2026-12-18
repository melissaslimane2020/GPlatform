# LLDB: تصحيح أخطاء C/C++ الأصلي على Android والتكامل الإنتاجي مع GPlatform

> **العنصر:** LLDB (Low-Level Debugger)  
> **الوصف:** تصحيح أخطاء المحرك الأصلي C/C++ أثناء تشغيله على Android، وفحص الذاكرة والخيوط والمكدسات والرموز وربط الأعطال بمصدرها.  
> **الأهمية:** أساسي  
> **المالك الوظيفي:** LLDB/Android Studio وNDK يوفران أداة التصحيح؛ Level 2 يملك إعداد المشروع وتوليد إعدادات التصحيح وإدارة artifacts والرموز والتقارير؛ كل Level يملك صحة كوده الأصلي.  
> **النطاق:** Android Studio، Gradle/AGP، CMake، NDK، ADB، GameActivity، JNI، native libraries، Debug/Release symbols، crash symbolication، الأمن والاختبارات.

---

## 1. الهدف ولماذا LLDB أساسي في GPlatform

GPlatform محرك ألعاب يتضمن مكونات C/C++ تعمل داخل عملية تطبيق Android. أعطال هذه المكونات لا تظهر دائماً كاستثناء Java/Kotlin؛ قد تكون segmentation fault أو abort أو use-after-free أو data race أو deadlock أو stack corruption أو خطأ في التعامل مع GPU/Audio/Asset buffers. في هذه الحالات لا يكفي Logcat أو Java debugger وحدهما.

LLDB هو مصحح أخطاء native الذي يستخدمه Android Studio لتصحيح C وC++ على Android. يتيح إيقاف التنفيذ عند breakpoints، ومشاهدة stack frames والمتغيرات، والتنقل بين التعليمات، وفحص الذاكرة والخيوط، وتنفيذ أوامر LLDB. ويمكن إعداد Symbol Directories وأوامر startup وpost-attach في Run/Debug Configuration. راجع [Android Studio: Debug your app](https://developer.android.com/studio/debug) و[Run/Debug configurations](https://developer.android.com/studio/run/rundebugconfig).

**الهدف الإنتاجي:** أن يستطيع مطور GPlatform الانتقال من عطل مرصود على جهاز Android إلى stack trace قابل للفهم ومطابق تماماً لمصدر البناء والـ ABI والـ symbols، ثم إعادة إنتاجه وتشخيصه دون إفساد التوقيت أو حالة المحرك أو كشف أسرار المستخدم.

LLDB ليس:
- Compiler أو Linker؛ هذه مسؤولية Clang/LLD ضمن NDK.
- نظام logging أو crash reporting بحد ذاته.
- بديلاً عن AddressSanitizer أو HWASan أو ThreadSanitizer أو اختبارات الذاكرة والتزامن.
- أداة لتصحيح GPU driver داخلياً أو ضمان صحة Vulkan/OpenGL ES.
- بديلاً عن Java/Kotlin debugger؛ قد يحتاج المشروع جلسة Dual لتصحيح طبقتي Android وnative معاً.
- دليلاً على أن اللعبة تعمل لمجرد نجاح attach أو ظهور breakpoint.

## 2. مكونات مسار التصحيح وحدود المسؤولية

| المكون | المسؤولية | علاقته بـ LLDB |
|---|---|---|
| Android Studio | IDE وإدارة Run/Debug Configuration وواجهة Debug | يطلق جلسة LLDB ويعرض frames/variables/watches |
| LLDB | تنفيذ native debugging | يوقف العملية ويفحص C/C++ |
| Android NDK | Clang/LLD وsysroot وأدوات native | ينتج binary وdebug information ويدعم أدوات التصحيح |
| CMake/Ninja | تعريف وبناء native targets | يحدد Debug info وoptimization وtargets |
| Gradle/AGP | تنسيق variants وexternalNativeBuild والتعبئة | يربط native outputs بالمشروع ويولد symbol artifacts وفق الإعداد |
| ADB | اتصال المضيف بالجهاز | تثبيت التطبيق وجمع logs وإتاحة debugging transport |
| Android Debuggable Manifest | السماح بتصحيح التطبيق | يجب ألا يفعّل في Release العام |
| Level 2 Exporter | توليد Android project وbuild/debug metadata | يجهز variant وABI وsymbol manifest وإعدادات IDE |
| Level 6 Runtime/Android Host | Activity/GameActivity وJNI وlifecycle/input | يوفر نقاط عبور بين Java/Kotlin وnative |
| Level 5 Renderer | Vulkan/GLES وGPU resources | يملك كود renderer وخيوطه وموارد GPU |
| Level 7 Audio | audio backend وcallbacks | يملك كود الصوت وخيوطه وقيود realtime |
| Level 10 Export UI | واجهة التصدير والتشخيص | تعرض حالة LLDB والـ symbols والتقارير دون تنفيذ debugger بنفسها |

القاعدة: Level 2 ينسق أدوات التصحيح ويضمن provenance للـ artifacts، لكنه لا يملك منطق المحرك ولا يحق له إخفاء أخطاء المكونات الأخرى أو تعديل سلوكها لتجاوز breakpoint.

## 3. نموذج المعمارية المستهدف في GPlatform

ينبغي أن يكون تدفق العمل:

1. يحدد Export Profile نوع build والـ ABI والـ renderer والميزات.
2. Level 2 يحل Toolchain Lock ويتحقق من JDK/Gradle/AGP/SDK/NDK/CMake.
3. يولد Android project قابل للبناء من Gradle Wrapper دون اشتراط Android Studio.
4. AGP يستدعي CMake/NDK لبناء native targets.
5. Debug variant ينتج مكتبات غير stripped أو مصحوبة ببيانات debug كاملة.
6. يحفظ Level 2 نسخة مطابقة من binaries والـ symbols ومعلومات المصدر والبناء.
7. يثبت Debug APK على جهاز محدد عبر ADB.
8. Android Studio يربط LLDB بعملية التطبيق ويحمل المكتبات والرموز المطابقة.
9. بعد انتهاء الجلسة، تجمع التقارير والـ logs وcrash artifacts مع build ID.
10. Release pipeline يحتفظ برموز منفصلة آمنة لتشخيص أعطال الإنتاج، دون تضمين debugger أو جعل التطبيق debuggable.

لا تنشئ طبقة Debugger مستقلة داخل كل Level. استخدم خدمة تكامل مركزية في Level 2 وعقود metadata مشتركة.

## 4. تثبيت LLDB والتحقق من بيئة الأدوات

في Android Studio، تحقق من وجود أدوات NDK وCMake وLLDB عبر SDK Manager وSDK Tools. تتغير تفاصيل الحزم حسب إصدار Android Studio وNDK؛ لا تثبت مساراً مطلقاً أو رقماً ثابتاً داخل GPlatform.

على Level 2 Toolchain Resolver أن يتحقق من:
- وجود Android SDK root صالح.
- وجود NDK revision معتمد في Toolchain Lock.
- وجود CMake وNinja المتوافقين مع القالب.
- توفر LLDB ضمن توزيع Android Studio/NDK المستخدم.
- توفر ADB وإمكانية اكتشاف الجهاز.
- صلاحية تراخيص SDK المطلوبة.
- host OS وarchitecture المدعومين للأدوات.
- إمكانية تشغيل نسخة الأداة واستخراج إصدارها دون الاعتماد على PATH عالمي غير موثوق.

يجب أن تكون نتيجة resolver typed، مثلاً: ToolMissing، VersionMismatch، LicenseNotAccepted، DeviceUnavailable، DebuggerUnavailable، وليس رسالة عامة من نوع Android setup failed.

**مهم:** لا تخزن Android Studio أو SDK أو NDK أو LLDB binaries داخل Git. توزع وتثبت خارج المستودع، ويكتشفها Resolver.

## 5. إعداد Debug build: الرموز والتحسينات

لكي يتوقف LLDB عند مصدر C++ ويعرض المتغيرات بأسمائها، يحتاج binary إلى debug information متوافقة. مجرد وجود ملفات .cpp في المشروع لا يكفي.

### 5.1 Debug configuration

يجب أن يحقق Debug variant:
- بناء native مع debug information، عادة عبر إعداد CMake build type مناسب مثل Debug.
- عدم إجراء stripping لنسخة المكتبة المستخدمة في جلسة LLDB.
- الاحتفاظ بمسارات source mapping قابلة للحل من بيئة المطور.
- تقليل optimization بما يسمح بتتبع المتغيرات والتدفق، مع فهم أن Debug ليس تمثيلاً لأداء Release.
- تعريف ABI واحد أو أكثر بوضوح.
- تضمين symbols الخاصة بكل native dependency متاحة وقابلة للتصحيح.
- إضافة application debuggable في Debug فقط من خلال AGP/Manifest merger.
- عدم تضمين أسرار أو بيانات شخصية في symbols أو debug metadata.

مثال CMake توضيحي، وليس بديلاً عن إعدادات القالب الفعلية:

```cmake
if(ANDROID)
    # Let the selected CMake build configuration control optimization
    # and debug information. Avoid hard-coding host-specific paths.
endif()
```

يمكن استخدام إعدادات compiler مثل `-g` وتهيئة optimization المناسبة للـ Debug، لكن يجب أن تكون ضمن سياسة موحدة يطبقها CMake target configuration، لا عبر تكرار flags متضاربة في كل target. لا تضف `-O0` عشوائياً إلى كل Release target.

### 5.2 Gradle وCMake

في مشروع Android مبني عبر AGP، يجب أن تكون علاقة Gradle بـ CMake محددة في `externalNativeBuild` وأن تكون Debug/Release variants متسقة بين Gradle وCMake. لا تنشئ مسارات build جانبية يدوية تتجاوز Gradle ثم تتوقع أن يعرف Android Studio أين يجد outputs.

مثال توضيحي لـ Kotlin DSL، يجب مواءمته مع إصدار AGP والقالب المعتمد:

```kotlin
android {
    buildTypes {
        getByName("debug") {
            isJniDebuggable = true
        }
    }
}
```

هذا الإعداد وحده لا يضمن وجود symbols ولا يثبت صحة CMake build. يجب فحص مخرجات المكتبات وملفات debug metadata فعلياً. لا تضع `android:debuggable="true"` يدوياً في Manifest عام يطبق على Release؛ اجعل AGP variant المسؤول عن الخاصية.

### 5.3 فرق Debug وRelease وRelWithDebInfo

| النوع | الغرض | الرموز | Optimization | استخدام LLDB |
|---|---|---|---|---|
| Debug | تطوير وتصحيح تفاعلي | كاملة عادة | منخفضة/محدودة | جلسات التطوير اليومية |
| RelWithDebInfo | إعادة إنتاج أعطال قريبة من Release | debug info محفوظة | أعلى من Debug | تشخيص أخطاء تعتمد على optimization |
| Release | توزيع المنتج | قد تزال الرموز من binary | محسنة | ليس للتصحيح التفاعلي المعتاد؛ يستخدم symbolication منفصل |

قد تختلف أسماء/خصائص variants حسب القالب. لا تفترض وجود RelWithDebInfo كـ Android build type جاهز دون تعريفه واختباره.

## 6. إدارة الرموز: أهم شرط لصحة التشخيص

يجب أن يطابق كل ملف symbols المكتبة الثنائية التي بُني منها حرفياً. استخدام symbols من commit آخر أو ABI آخر أو build variant آخر قد يعطي stack trace مضللاً أو يمنع تحميل الرموز.

### 6.1 أنواع البيانات

- **Unstripped native library:** نسخة .so التي تحتفظ ببيانات debug.
- **Stripped library:** النسخة التي توضع عادة في الحزمة لتقليل الحجم.
- **Debug information:** معلومات ربط العناوين بالوظائف والملفات والأسطر والمتغيرات.
- **Symbol table:** أسماء الرموز المتاحة، وهي أقل تفصيلاً من debug information الكاملة.
- **Build ID:** معرّف يربط binary بالرموز/النسخة الصحيحة عندما يكون متاحاً.
- **Source revision:** commit أو revision الذي أنتج الملف.
- **ABI:** مثل arm64-v8a أو x86_64؛ لا تخلط رموز ABI مختلفة.

### 6.2 Symbol Manifest

ينبغي أن ينشئ Level 2 ملف metadata لكل Export/Build، يتضمن على الأقل:
- schema version.
- project ID وsource revision.
- export ID وbuild ID.
- variant وABI.
- اسم كل shared library وSHA-256.
- ELF build ID إن توفر.
- مسار unstripped binary.
- مسار debug symbols.
- NDK/Clang/CMake/AGP versions.
- compile definitions وrelevant build flags.
- source root mapping.
- dependency identity/version لكل مكتبة خارجية.
- حالة strip وحالة استخراج الرموز.
- artifact retention location وaccess policy.

لا تجعل المسارات المحلية المطلقة جزءاً من هوية artifact؛ استخدم source mapping وrelative paths حيث أمكن.

### 6.3 حفظ الرموز

- احتفظ برموز Debug مع workspace الخاص بالبناء.
- احتفظ برموز Release في مخزن artifacts خاص ومقيد الصلاحيات.
- اربط الرموز بالـ artifact hash وbuild ID.
- لا تخلط الرموز بين إصدارات اللعبة أو بين ABI.
- لا تحذف الرموز بمجرد نشر APK/AAB؛ حدد retention policy مناسبة لدورة دعم الإصدار.
- لا ترفع الرموز الخاصة أو source paths الحساسة إلى مستودعات عامة.
- لا تعتمد على نسخة .so داخل APK باعتبارها المصدر الوحيد للرموز.

Android Gradle Plugin يستطيع إنشاء native debug symbols لنسخ Release. في AGP المدعوم، يمكن ضبط `android.buildTypes.release.ndk.debugSymbolLevel` إلى `SYMBOL_TABLE` أو `FULL` بحسب الحاجة. FULL يوفر تفاصيل ملفات وأسطر أكثر، بينما SYMBOL_TABLE أقل حجماً. يجب التحقق من سلوك الإصدار الفعلي لـ AGP وعدم نسخ DSL دون توافق. راجع [Include native symbols in your release build](https://developer.android.com/build/include-native-symbols).

## 7. إعداد Android Studio Run/Debug Configuration

بعد فتح مشروع Android المولد:
1. اختر module/launch configuration الصحيح.
2. اختر جهاز Android وABI الذي تريد تصحيحه.
3. افتح Run > Edit Configurations.
4. في Debugger حدد Debug type:
   - Detect Automatically للمشاريع التي تجمع managed وnative.
   - Native Only عندما تريد LLDB فقط.
   - Dual (Java + Native) عندما تحتاج تتبع عبور Java/Kotlin وC++ معاً.
5. تحقق من Symbol Directories عند استخدام مكتبات بنيت خارج مسار AGP الافتراضي.
6. أضف فقط مجلدات الرموز الخاصة بالـ ABI/build الحالي، واجعل المسارات المحددة في أعلى القائمة لتقليل البحث.
7. أضف LLDB startup/post-attach commands فقط إذا كانت ضرورية وقابلة للمراجعة.
8. شغّل Debug وليس Run.
9. تحقق من تحميل المكتبات وظهور source files قبل اعتبار الإعداد ناجحاً.

Android Studio يبحث في Symbol Directories بالترتيب، ويبحث داخل المجلدات بصورة recursive. كما يستخدم تلقائياً رموز Gradle المعروفة له. لذلك يجب تجنب إضافة جذر ضخم يحتوي builds قديمة ومختلطة.

عند attach إلى عملية تعمل بالفعل، استخدم Attach debugger to Android process، واختر العملية الصحيحة، وأعد استخدام إعدادات LLDB والرموز الخاصة بها.

## 8. دورة تصحيح JNI وGameActivity

يجب أن يكون التصحيح قادراً على عبور الحدود التالية:
- Android Activity/GameActivity callbacks.
- تحميل المكتبة عبر System.loadLibrary أو آلية GameActivity المعتمدة.
- JNI_OnLoad عند استخدام JNI.
- native entry points.
- إنشاء Game Runtime.
- ربط Android Surface وInput.
- بدء/إيقاف game loop.
- callbacks الخاصة بالـ lifecycle.
- teardown وتحرير الموارد.

نقاط الفحص المطلوبة:
- هل تم تحميل المكتبة الصحيحة للـ ABI؟
- هل JNI signature مطابق للتعريف الأصلي؟
- هل يتم الاحتفاظ بـ JNI global references بصورة صحيحة؟
- هل يتم تحرير local/global references؟
- هل يتم استدعاء JNI من thread مسموح أو مع attach/detach صحيح؟
- هل Activity أو Surface تغيرت أثناء استمرار native loop؟
- هل native callback يحتفظ بمؤشر إلى Java object انتهى عمره؟
- هل GameActivity وNativeActivity glue مستخدمان بطريقة متضاربة؟

يجب أن يظل Level 6 مالك lifecycle/input/host contract. LLDB وسيلة كشف الأخطاء وليس بديلاً عن إصلاح lifecycle architecture.

## 9. تصحيح خيوط المحرك والتزامن

GPlatform متعدد الخيوط غالباً. يجب فحص:
- Main/UI thread.
- Game thread.
- Render thread.
- Asset streaming/IO workers.
- Audio callback/worker threads.
- Job system workers.
- threads التي تنشئها المكتبات الخارجية.

استخدم thread backtrace لفحص stack لكل thread، وراجع lock ownership وتسلسل الأقفال ومواقع الانتظار. عند deadlock، احفظ حالة جميع الخيوط قبل استئناف العملية.

**تحذير audio:** لا توقف Audio callback عند breakpoint في جلسة اختبار حساسة للزمن إلا وأنت تتوقع توقف الصوت/underrun. لا تضع logging أو allocations أو blocking locks داخل realtime callback بهدف التشخيص. استخدم counters وring buffers غير حاجبة أو trace events منخفضة الكلفة.

**تحذير render:** breakpoint على render thread قد يوقف عرض الإطارات ويغير timing أو يؤدي إلى watchdog/driver timeout. استخدم repro صغيراً وbreakpoints محددة، ولا تستنتج أن عطل GPU اختفى لأن debugger غيّر التوقيت.

## 10. تصحيح Level 5 Renderer وGPU

LLDB يصحح كود CPU الأصلي الذي يستدعي Vulkan/OpenGL ES، لكنه لا يحل محل أدوات GPU debugging الخاصة بالمورد أو تحليل GPU captures.

استخدمه لفحص:
- اختيار physical device والـ queues.
- إنشاء Vulkan instance/device/surface/swapchain.
- إدارة handles وownership.
- تسلسل submit/present.
- fence/semaphore lifetime.
- استخدام الموارد بعد تحريرها.
- معالجة surface lost/recreated.
- أخطاء C++ في command recording وresource caches.
- تحميل shader binaries والـ metadata.
- EGL context/thread ownership في GLES.

عند الاشتباه في GPU driver أو shader execution، اجمع validation layers وdriver logs وأدوات GPU vendor المناسبة. لا تخلط بين CPU stack trace وGPU fault report.

## 11. تصحيح Level 2 Asset Cooking والتحميل

تتبع مسار asset من المصدر إلى التشغيل:
1. asset source identity.
2. cooking/import output.
3. serialization/version.
4. package entry/path.
5. runtime lookup.
6. decompression/decoding.
7. allocation/upload.
8. resource lifetime.

نقاط LLDB المهمة:
- buffer length وcapacity.
- alignment وpointer ownership.
- endianness/serialization assumptions.
- lifetime عند async callbacks.
- decompression bounds.
- null/invalid handles.
- thread safety في asset cache.
- توافق manifest مع محتوى APK/AAB.

لا تطبع محتوى ملفات المستخدم أو مفاتيح/بيانات خاصة في debugger logs أو crash reports. استخدم asset IDs أو hashes بدلاً من أسماء قد تكشف معلومات شخصية.

## 12. تصحيح Level 7 Audio

استخدم LLDB لتتبع:
- إنشاء audio engine/backend.
- فتح stream وإعداد sample rate/channel count.
- lifecycle وaudio focus.
- thread ownership.
- callback lifetime.
- buffer bounds وformat conversions.
- underrun/overrun counters.
- shutdown وإغلاق stream أثناء انتقال lifecycle.

لا تجعل breakpoint أو watchpoint داخل callback realtime هو آلية الاختبار الوحيدة. استخدم instrumentation آمن، وكرر الاختبارات دون debugger لقياس latency الفعلي.

## 13. أوامر LLDB العملية

الأوامر التالية أمثلة عامة؛ تختلف إمكانية بعض الأوامر حسب إصدار LLDB والمنصة والسياق:

```lldb
version
help
process status
thread list
thread backtrace all
bt
frame info
frame variable
register read
image list
image lookup -n <symbol_name>
breakpoint set --name <function_name>
breakpoint list
breakpoint disable <breakpoint_id>
breakpoint delete <breakpoint_id>
watchpoint set variable <variable_name>
continue
next
step
finish
thread select <thread_index>
memory read <address>
```

استخدم أسماء الرموز والوظائف الموجودة فعلياً. لا تنفذ أوامر تغيير الذاكرة أو registers على جلسة إنتاج حية إلا ضمن إجراء مصرح به؛ قد يؤدي ذلك إلى إفساد حالة التطبيق.

## 14. Breakpoints وWatchpoints بطريقة احترافية

- ضع breakpoints عند حدود subsystem أو lifecycle transition قبل وضعها في hot loops.
- استخدم conditional breakpoints لتقليل توقفات غير ضرورية.
- استخدم logpoints أو trace instrumentation عندما يكون إيقاف التنفيذ سيغير السلوك.
- استخدم watchpoints لمراقبة متغير/عنوان يتغير بصورة غير متوقعة، مع مراعاة محدودية موارد hardware watchpoints.
- احذف breakpoints المؤقتة بعد انتهاء التحقيق.
- لا تترك LLDB startup scripts غير مراجعة أو ذات أوامر destructive.
- سجل سبب breakpoint وticket/incident ID في جلسات التحقيق الجماعية.

## 15. تحليل الأعطال خارج جلسة LLDB

ليس كل crash قابلاً لإعادة الإنتاج. لذلك يجب أن يدعم GPlatform مسار post-mortem:
- حفظ tombstone أو native crash trace المتاح.
- جمع Logcat حول وقت العطل.
- تسجيل package version وbuild ID وsource revision.
- تسجيل ABI وAndroid version والجهاز وGPU/driver.
- تسجيل renderer/audio backend والـ export ID.
- الحصول على native stack trace.
- symbolicate باستخدام الرموز المطابقة حصراً.
- تصنيف العطل حسب subsystem.
- ربط التقرير بمصدر الكود والـ artifact.

أداة NDK المسماة `ndk-stack` تساعد في تحويل العناوين إلى أسماء وظائف وملفات وأسطر عند توافر المكتبات غير المنزوعة الرموز. مثال عام:

```bash
adb logcat -d > logcat.txt
$ANDROID_NDK_HOME/ndk-stack -sym <unstripped-abi-directory> -dump logcat.txt
```

المسار الفعلي لـ NDK يجب أن يأتي من Toolchain Resolver، وليس من افتراض أن متغير البيئة موجود. راجع [ndk-stack](https://developer.android.com/ndk/guides/ndk-stack) و[NDK debugging](https://developer.android.com/ndk/guides/debug).

## 16. إعداد رموز Release وتشخيص أعطال الإنتاج

Release يجب أن يبقى محسناً وموقعاً وفق سياسة الإصدار. لا تجعل `debuggable=true` ولا توزع unstripped libraries بلا داعٍ.

المطلوب:
- استخراج native symbols قبل/أثناء strip.
- حفظ symbols خارج APK/AAB عند الحاجة.
- إعداد AGP native debug symbol level المناسب.
- رفع/أرشفة الرموز المطابقة لإصدار المتجر وفق سياسة النشر.
- اختبار symbolication على crash trace اصطناعي أو عينة معروفة.
- الاحتفاظ بربط symbols بـ build ID وSHA-256 وsource revision.
- ضبط صلاحيات تنزيل الرموز ومراجعة الوصول.
- منع الرموز من الظهور في public artifact repositories.

عند استخدام Android App Bundle، راجع كيفية تضمين/توليد native debug symbols في إصدار AGP المستخدم. قد تختلف مخرجات APK وAAB وآلية تسليم symbols. لا تفترض أن رفع AAB وحده يعني أن كل رموز native متاحة تلقائياً.

## 17. الأمان والخصوصية

- لا تستخدم debuggable Release في متجر الإنتاج.
- لا تحتفظ بمفاتيح توقيع أو tokens أو بيانات حسابات في LLDB command history أو startup scripts.
- لا تسجل محتوى ذاكرة المستخدم أو الملفات الخاصة في crash reports.
- قيد الوصول إلى unstripped binaries وsymbols.
- افصل artifacts العامة عن artifacts الداخلية.
- لا ترفق core dumps أو tombstones غير منقحة في issues عامة.
- احذف أو اخفِ المسارات المطلقة التي تكشف أسماء المستخدمين أو بنية أجهزة البناء عند مشاركة التقارير.
- لا تضع debugger server أو منافذ تصحيح دائمة في نسخة الإنتاج.
- راجع third-party native libraries وسياسة الاحتفاظ برموزها وتراخيصها.
- سجل من قام بتنزيل symbols أو الوصول إلى crash artifacts وفق سياسة التدقيق.

## 18. تأثير LLDB على بقية مكونات Android في GPlatform

### 18.1 التأثير على Gradle وAGP
- يطلب Debug variant إعدادات native debug symbols.
- يستهلك ناتج CMake/NDK لكل ABI.
- يحتاج توافقاً بين AGP وNDK وCMake وAndroid Studio.
- قد يضيف خطوات حفظ/أرشفة symbols إلى Build Orchestrator.
- Release symbol packaging يؤثر في حجم artifacts ووقت البناء والتخزين.
- يجب أن تبقى CLI build مستقلة عن IDE.

### 18.2 التأثير على NDK وCMake
- compiler flags وoptimization تحدد جودة تجربة التصحيح.
- strip policy تحدد ما يبقى داخل المكتبة.
- كل ABI يحتاج symbols منفصلة.
- third-party native libraries قد تأتي stripped مسبقاً، مما يحد من تفاصيل تصحيحها.
- build IDs وdebug metadata يجب ألا تضيع أثناء post-processing.

### 18.3 التأثير على Level 6
- يساعد على تتبع JNI وGameActivity وnative lifecycle.
- يكشف race بين Activity destruction وruntime shutdown.
- يكشف تسرب global references ومشكلات thread attachment.
- توقف debugger قد يغير توقيت callbacks؛ لذلك يجب إعادة الاختبار دون debugger.

### 18.4 التأثير على Level 5
- يكشف أخطاء C++ في renderer وresource lifetime وsynchronization.
- لا يقدم GPU capture أو shader debugging بذاته.
- توقف render thread يغير frame pacing وقد يؤثر على watchdogs.

### 18.5 التأثير على Level 7
- يساعد على تشخيص memory corruption وstream lifecycle.
- توقف audio callback قد يسبب underruns؛ لا تستخدم breakpoint كقياس أداء.

### 18.6 التأثير على Level 2
- يحتاج Exporter إلى variant وABI وsymbol metadata.
- يحتاج Asset Cooker إلى source/asset IDs قابلة للتتبع في diagnostics.
- يجب أن يربط Build Report بين APK/AAB وnative libraries وsymbols.
- يجب ألا يعتبر نجاح build نجاحاً في LLDB attach أو symbolication.

### 18.7 التأثير على Level 10
ينبغي أن تعرض الواجهة:
- Debugger availability.
- جهاز/ABI/عملية التطبيق المستهدفة.
- build variant وbuild ID.
- حالة symbol match.
- حالة تحميل native modules.
- مسارات artifacts المتاحة دون كشف أسرار.
- أوامر فتح المشروع/Run Configuration.
- تقارير crash symbolication.
- تمييز واضح بين Debug session وRelease diagnostics.

لا تضع واجهة LLDB كاملة داخل Level 10؛ افتح Android Studio أو وفر integration links/launch actions مناسبة، مع إبقاء orchestration في Level 2.

## 19. عقد خدمة Debug Artifacts في Level 2

يجب تصميم Debug Artifact Registry أو خدمة مكافئة كجزء من Build/Export orchestration، وليس كقاعدة بيانات منفصلة لكل Level.

### المدخلات
- project/source revision.
- export profile وvariant.
- ABI list.
- native targets/libraries.
- Toolchain Lock ID.
- build ID وartifact hashes.
- symbol retention policy.
- source mapping metadata.

### المخرجات
- Android project/run configuration metadata.
- APK أو APK debug قابل للتثبيت.
- native libraries لكل ABI.
- unstripped libraries/debug symbol files.
- Symbol Manifest.
- build log وdiagnostic report.
- crash symbolication inputs.
- device test evidence عند توفره.

### قواعد الخدمة
- كل build معزول عن الآخر.
- لا تعيد استخدام symbols بناء آخر لمجرد تطابق اسم المكتبة.
- التحقق من hashes/build IDs قبل إتاحة symbols.
- تخزين artifacts في مسار immutable أو versioned.
- سياسات retention/cleanup لا تحذف artifacts مرتبطة بإصدار منشور.
- لا تضع secrets داخل manifest.
- دعم إلغاء build دون ترك ملفات جزئية تبدو صالحة.
- أخطاء typed مع stage وABI وtarget وcorrelation ID.

نموذج metadata توضيحي:

```json
{
  "schemaVersion": 1,
  "platform": "android",
  "sourceRevision": "<commit>",
  "exportId": "<export-id>",
  "buildId": "<build-id>",
  "variant": "debug",
  "abi": "arm64-v8a",
  "toolchain": {
    "ndk": "<locked-version>",
    "cmake": "<locked-version>",
    "agp": "<locked-version>"
  },
  "nativeArtifacts": [
    {
      "library": "lib<engine>.so",
      "sha256": "<hash>",
      "elfBuildId": "<build-id>",
      "unstrippedPath": "<artifact-reference>",
      "symbolsPath": "<artifact-reference>"
    }
  ],
  "status": "complete"
}
```

كل القيم بين أقواس الزاوية placeholders، واسم المكتبة مثال لا يثبت وجود مكتبة بهذا الاسم حالياً.

## 20. اختبارات القبول

### Toolchain وProject
- [ ] Resolver يكتشف NDK وCMake وLLDB وADB.
- [ ] المشروع يبنى عبر Gradle Wrapper دون Android Studio.
- [ ] Android Studio يفتح المشروع ويقرأ Run/Debug Configuration.
- [ ] لا توجد مسارات SDK/NDK مطلقة خاصة بمطور.

### Symbols
- [ ] Debug native library تحتوي debug info المتوقعة.
- [ ] unstripped symbols محفوظة خارج APK عند الحاجة.
- [ ] ABI وbuild ID وhash متطابقة.
- [ ] LLDB يعرض source line وfunction names الصحيحة.
- [ ] لا تختلط symbols بين Debug وRelease أو بين commits.
- [ ] third-party stripped libraries تظهر كقيد معروف لا كنجاح زائف.

### جلسة LLDB
- [ ] attach إلى التطبيق Debug على جهاز/محاكي مدعوم.
- [ ] breakpoint في C++ function معروف يتوقف في المصدر الصحيح.
- [ ] variables/stack frames قابلة للفحص.
- [ ] threads/backtraces قابلة للفحص.
- [ ] breakpoint عند JNI/native entry يعمل.
- [ ] يمكن إعادة تشغيل التطبيق وإنهاء جلسة التصحيح دون فساد workspace.

### تكامل المستويات
- [ ] lifecycle start/pause/resume/destroy قابل للتتبع.
- [ ] renderer thread وasset workers وaudio threads معروفة.
- [ ] لا تستخدم breakpoints في audio realtime كاختبار latency.
- [ ] يتم ربط crash report بـ export/build ID.
- [ ] Release symbols يمكن استخدامها في symbolication دون جعل التطبيق debuggable.

### الإنتاج والأمن
- [ ] Release لا يحمل debuggable flag.
- [ ] symbols محفوظة في مخزن مقيد.
- [ ] لا توجد أسرار في logs أو LLDB scripts.
- [ ] crash reports لا تكشف بيانات مستخدم حساسة.
- [ ] symbolication عينة معروفة يعطي الوظائف/الأسطر المتوقعة.
- [ ] توثيق retention/access/cleanup موجود.

## 21. حالات الفشل الشائعة وتشخيصها

| العرض | السبب المحتمل | الإجراء |
|---|---|---|
| Breakpoint لا يتوقف | Java-only debug type أو library غير محملة | اختيار Native/Dual والتحقق من image list |
| تظهر assembly فقط | symbols مفقودة أو binary stripped | إعادة بناء/إضافة symbol directory المطابق |
| أسماء وظائف غير صحيحة | symbols من build مختلف | مطابقة build ID/hash/source revision |
| Source file not found | source mapping أو checkout مختلف | ضبط source mapping وربط revision |
| Attach failed | التطبيق غير debuggable أو process/device غير صحيح | تحقق من Debug variant وADB والجهاز |
| بعض المكتبات لا تظهر | ABI mismatch أو لم تحمل المكتبة | فحص package contents وloader logs |
| Debugger بطيء | symbol directory واسع أو كثرة symbols | إضافة مسارات دقيقة وترتيبها |
| crash يختفي تحت debugger | timing-sensitive race/Heisenbug | tracing/counters/sanitizers وإعادة الاختبار دون debugger |
| audio underruns أثناء التوقف | breakpoint أوقف callback/worker | لا توقف realtime callback واستخدم instrumentation |
| Release crash غير مفهوم | symbols غير محفوظة أو build mapping ضائع | استرجاع symbol archive المطابق |
| native stack لا يحوي source lines | SYMBOL_TABLE فقط أو debug info غير كاملة | FULL symbols أو unstripped build عند السماح |

## 22. خطة التنفيذ المرحلية في GPlatform

### المرحلة A: جرد الموجود
- جرد Android templates وGradle variants.
- جرد CMake targets وNDK outputs.
- تحديد آلية GameActivity/JNI الفعلية.
- تحديد أماكن حفظ native libraries والرموز.
- تحديد دعم Android Studio run configurations.
- لا تفترض وجود LLDB integration قبل فحص الملفات والقوالب الفعلية.

**بوابة القبول:** خريطة فعلية للمشروع ومخرجاته، مع قائمة فجوات قابلة للتنفيذ.

### المرحلة B: Debuggable native build
- توحيد Debug configuration بين Gradle وCMake.
- التأكد من debug info وعدم strip المبكر.
- تعريف ABI matrix.
- اختبار تثبيت Debug APK.
- إعداد LLDB attach وbreakpoint على function حقيقية من المحرك.

**بوابة القبول:** توقف breakpoint في source code الصحيح على جهاز/محاكي.

### المرحلة C: Symbol pipeline
- تصميم Symbol Manifest.
- حفظ unstripped binaries والرموز.
- مطابقة hashes/build IDs.
- دعم source mapping.
- منع خلط artifacts.
- ربط الرموز بتقرير Export.

**بوابة القبول:** فشل متعمد عند mismatch، ونجاح symbol lookup عند التطابق.

### المرحلة D: Cross-level debugging
- JNI وGameActivity وLevel 6 lifecycle.
- Level 5 renderer.
- Level 2 asset loading.
- Level 7 audio.
- إعداد crash triage وthread diagnostics.

**بوابة القبول:** حالات اختبار native حقيقية لكل مسار رئيسي، مع توثيق القيود الزمنية.

### المرحلة E: Release symbolication
- ضبط AGP native debug symbol output.
- أرشفة الرموز بشكل آمن.
- اختبار ndk-stack/symbolication.
- التحقق من Release debuggable=false.
- توثيق retention/access.

**بوابة القبول:** تشخيص crash عينة من Release باستخدام الرموز المطابقة دون كشفها في الحزمة العامة.

### المرحلة F: Level 10 integration
- عرض حالة الأدوات والرموز.
- فتح Android Studio configuration.
- عرض build ID وABI وحالة المطابقة.
- ربط crash report بمصدره.
- عرض أخطاء واضحة وقابلة للإجراء.

**بوابة القبول:** المطور يعرف من الواجهة هل لديه Debug build قابل للتصحيح، وهل symbols متاحة ومطابقة.

## 23. Definition of Done: متى يصبح LLDB تكاملاً إنتاجياً؟

- [ ] Android toolchain resolver يتحقق من LLDB/NDK/ADB.
- [ ] Android project generator ينتج Debug configuration صحيحة.
- [ ] Gradle/CMake يخرجان native binaries مع debug information المطلوبة.
- [ ] كل ABI مدعوم له artifacts ورموز منفصلة.
- [ ] Android Studio Native/Dual debugging يعمل.
- [ ] Source-level breakpoints تعمل في كود GPlatform الفعلي.
- [ ] JNI وGameActivity lifecycle قابلان للتصحيح.
- [ ] symbol manifest يربط symbols بالـ build ID/hash/source revision.
- [ ] Release symbols تحفظ بشكل منفصل وآمن.
- [ ] crash symbolication مجربة على عينة معروفة.
- [ ] Release لا يكون debuggable ولا يتضمن أسرار التصحيح.
- [ ] logs وtombstones تخضع لسياسة الخصوصية.
- [ ] لا تؤثر أدوات التصحيح على قياسات الأداء الرسمية.
- [ ] اختبارات دون debugger تؤكد أن الإصلاحات حقيقية.
- [ ] Level 10 يميز بين toolchain ready وsymbols ready وdebug attach success وdevice runtime test success.

لا تعلن LLDB Production Ready بمجرد ظهوره في Android Studio. يجب إثبات تحميل مكتبة GPlatform الحقيقية، وتطابق الرموز، ونجاح source-level debugging، ومسار Release symbolication.

## 24. قرارات يجب تثبيتها في ADR وToolchain Lock

1. Android Studio/LLDB distribution strategy.
2. NDK revision وClang toolchain.
3. CMake build configurations وdebug flags.
4. Gradle/AGP variants وJniDebuggable policy.
5. ABI matrix.
6. symbol level لنسخ Release.
7. build ID/hash/provenance format.
8. symbol archive storage وaccess control.
9. source mapping strategy.
10. crash/tombstone retention policy.
11. sanitizer policy لكل ABI/device class.
12. LLDB startup command allowlist.
13. Android Studio run configuration generation policy.
14. third-party native symbols/license policy.
15. Level 10 diagnostics schema.

يجب ألا تكرر هذه القرارات بقيم مختلفة في Android templates وExporter وToolchain Resolver وIDE integration.

## 25. المراجع الرسمية

- [Android Studio: Debug your app](https://developer.android.com/studio/debug)
- [Create and edit run/debug configurations](https://developer.android.com/studio/run/rundebugconfig)
- [Include native symbols in your release build](https://developer.android.com/build/include-native-symbols)
- [NDK: Debug your project](https://developer.android.com/ndk/guides/debug)
- [NDK: ndk-stack](https://developer.android.com/ndk/guides/ndk-stack)
- [NDK: ndk-gdb](https://developer.android.com/ndk/guides/ndk-gdb)
- [Android GameActivity](https://developer.android.com/games/agdk/game-activity)
- [Android Gradle external native builds](https://developer.android.com/studio/projects/gradle-external-native-builds)
- [Android 16 KB page-size support](https://developer.android.com/guide/practices/page-sizes)
- [LLDB official documentation](https://lldb.llvm.org/)

إصدارات Android Studio وNDK وAGP تتغير؛ يجب مراجعة الوثائق وملاحظات الإصدار والتوافق عند تثبيت Toolchain Lock جديد. الأمثلة هنا توضح العقود والمبادئ ولا تفرض إصداراً غير مختبر.

## 26. الخلاصة التنفيذية

LLDB هو أداة التصحيح الأساسية لكود C/C++ الأصلي في Android Studio، لكنه لا يصبح مفيداً إنتاجياً إلا عندما ينسق GPlatform بين Debug variants وCMake/NDK وGradle/AGP وABI وsymbols وbuild IDs وsource revisions وAndroid device sessions.

Level 2 مسؤول عن توليد إعدادات التصحيح وإدارة الرموز والـ artifacts وربطها بتقرير التصدير. Level 6 يملك Android host وJNI وlifecycle، وLevel 5 يملك renderer، وLevel 7 يملك audio، وكل مستوى مسؤول عن صحة كوده. Android Studio يقدم واجهة LLDB، ولا يحل محل أنظمة التشخيص والاختبارات الخاصة بالمحرك.

**النتيجة الإنتاجية المطلوبة ليست مجرد فتح نافذة Debug:** بل القدرة على إيقاف محرك GPlatform الحقيقي في المصدر الصحيح على جهاز Android، وتشخيص crash من إصدار Release باستخدام symbols مطابقة ومحفوظة بأمان، مع اختبارات تثبت أن الإصلاح يعمل أيضاً عند إزالة debugger.
