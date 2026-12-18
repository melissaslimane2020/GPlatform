# ADB: تثبيت ألعاب Android وتشغيلها والتواصل مع الأجهزة والتكامل الإنتاجي مع GPlatform

> **العنصر:** Android Debug Bridge (ADB)  
> **الوصف:** قناة أدوات المطور الرسمية للتواصل مع جهاز Android أو Emulator، والتحقق من الاتصال، وتثبيت APK، وتشغيل التطبيق وإيقافه، ونقل الملفات، وتنفيذ أوامر shell المصرح بها، وجمع السجلات، وإدارة port forwarding/reverse، وتشغيل اختبارات الأجهزة.  
> **الأهمية:** أساسي  
> **المالك الوظيفي:** Android SDK Platform-Tools يوفر ADB؛ Level 2 يملك Device/Deployment Orchestrator وToolchain Resolver وعمليات install/launch/collect؛ Level 10 يقدم واجهة الاستخدام؛ بقية المستويات تملك سلوك Runtime وRenderer وAudio وAssets الذي يجري اختباره.  
> **النطاق:** Android Studio، SDK Platform-Tools، ADB client/server/adbd، Gradle/AGP، APK/APK sets، ABI، Android Package Manager، Activity Manager، Logcat، USB/Wi-Fi debugging، device farm، الأمن والخصوصية.

---

## 1. الهدف ولماذا ADB أساسي في GPlatform

ADB هو الجسر بين بيئة التطوير على الحاسوب وبين جهاز Android الحقيقي أو المحاكي. في GPlatform لا تنتهي عملية Android Export عند إنتاج APK أو AAB؛ يجب أن تكون هناك آلية موثوقة لاكتشاف جهاز اختبار، والتحقق من توافقه، وتثبيت الحزمة الصحيحة، وتشغيل اللعبة، ومراقبة الإقلاع ودورة الحياة، وجمع logs وتقارير الأعطال، ثم إيقاف جلسة الاختبار وتنظيف الموارد بأمان.

ADB أداة من Android SDK Platform-Tools. وهي برنامج client/server يتواصل مع daemon يعمل على الجهاز (adbd). يسمح هذا التصميم لأدوات المطور بإرسال أوامر إلى الجهاز دون أن يصبح ADB جزءاً من اللعبة المنشورة. راجع [Android Debug Bridge الرسمي](https://developer.android.com/tools/adb) و[Platform-Tools release notes](https://developer.android.com/tools/releases/platform-tools).

**الهدف الإنتاجي:** أن ينفذ GPlatform عملية Deploy قابلة للتكرار والتدقيق من artifact محدد إلى جهاز محدد، ثم يثبت أن الحزمة ثبتت وأن Activity المطلوبة بدأت وأن Runtime وصل إلى حالة جاهزة، مع تقرير واضح يميز بين نجاح التثبيت ونجاح التشغيل ونجاح اختبار اللعبة.

ADB ليس:
- Android Runtime ولا محرك ألعاب ولا جزءاً من APK الذي يوزع على اللاعبين.
- بديلاً عن Gradle/AGP أو Build Tools أو bundletool.
- بديلاً عن Android Studio؛ يمكن لـ Android Studio استخدام ADB داخلياً.
- وسيلة لتجاوز حماية Android أو تثبيت التطبيقات دون موافقة/صلاحيات الجهاز.
- ضماناً بأن اللعبة تعمل لمجرد أن أمر install أعاد exit code صفراً.
- أداة اختبار أداء دقيقة وحدها؛ instrumentation وPerfetto وAndroid Studio Profiler وأدوات GPU تكمل الصورة.

## 2. المعمارية: كيف يعمل ADB؟

يتكون ADB من ثلاثة أطراف:

1. **ADB Client:** الأمر الذي يستدعيه المطور أو Level 2 من جهاز التطوير.
2. **ADB Server:** خدمة على جهاز التطوير تنسق اتصالات العملاء والأجهزة. يستخدم المنفذ المحلي الافتراضي 5037.
3. **adbd:** daemon على جهاز Android ينفذ الأوامر التي يسمح بها نظام الجهاز وسياسة التصحيح.

التدفق العام:

```text
GPlatform Level 10 UI
        |
        v
Level 2 Device / Deployment Orchestrator
        |
        v
ADB Client  --->  ADB Server (host)
                       |
                       | USB / authenticated TCP transport
                       v
                 adbd (Android)
                       |
             +---------+----------+
             |         |          |
             v         v          v
       Package Mgr  Activity Mgr  logd / shell / files
             |
             v
       Installed GPlatform Game
```

لا ينبغي أن تتصل واجهة Level 10 مباشرة بـ adbd أو تنفذ shell strings عشوائية. كل عملية تمر عبر خدمة مركزية تتحقق من الجهاز والهدف والـ artifact والسياسة والصلاحيات.

## 3. حدود المسؤوليات داخل GPlatform

| المكون | المسؤولية | علاقته بـ ADB |
|---|---|---|
| SDK Platform-Tools | توفير adb executable | مصدر الأداة وإصدارها |
| ADB Server/adbd | النقل وتنفيذ أوامر الجهاز | قناة الاتصال |
| Android Studio | Run/Debug وDevice Manager وLogcat | يستخدم ADB لتشغيل التطبيق والتواصل |
| Gradle/AGP | إنتاج variants وAPKs | مصدر artifacts وinstall tasks |
| bundletool | توليد/تثبيت APK sets من AAB | يحول bundle إلى APKs مناسبة للجهاز |
| Level 2 Exporter | توليد الحزمة وبياناتها | يوفر package ID وlaunch metadata وartifact manifest |
| Level 2 Device Orchestrator | اكتشاف الجهاز والنشر والتحقق | المالك الأساسي لتدفق ADB |
| Level 6 Android Host | Activity/GameActivity وlifecycle | يحدد launch Activity وحالات الجاهزية |
| Level 5 Renderer | Vulkan/GLES | يمد الاختبارات بإشارات renderer/device diagnostics |
| Level 7 Audio | Audio backend | يمد الاختبارات بإشارات بدء/إيقاف الصوت |
| Asset Cooking | محتوى اللعبة | يضمن وجود الأصول داخل الحزمة أو مساراتها الصحيحة |
| Level 10 UI | واجهة Deploy/Run/Logs | تعرض الجهاز والتقدم والنتيجة |

ADB لا يقرر كيف تعمل اللعبة. هو ينقل أوامر الاختبار إلى الجهاز ويعيد النتائج. ملكية كل subsystem تبقى في مستواه.

## 4. تثبيت Platform-Tools واكتشاف ADB

ADB جزء من Android SDK Platform-Tools، وليس من NDK ولا CMake ولا JDK. يجب تثبيته/تحديثه من SDK Manager أو تثبيت الحزمة المستقلة وفق سياسة المؤسسة.

على Level 2 Toolchain Resolver:
- يحدد Android SDK root من إعداد المستخدم/البيئة/SDK locator المعتمد.
- يحل المسار إلى `platform-tools/adb` مع مراعاة Windows وmacOS وLinux.
- يتحقق من وجود الملف وصلاحيته للتنفيذ.
- يشغل `adb version` ويحلل الإصدار.
- يسجل المسار والإصدار وSHA-256 عند الحاجة إلى supply-chain governance.
- يمنع الاعتماد على نسخة adb عشوائية أسبق في PATH.
- يتحقق من توافق Platform-Tools مع Android Studio/SDK policy المعتمدة.
- يعيد خطأ typed عند missing executable أو permission denied أو unsupported version.
- لا ينزل binary من رابط غير موثوق ولا يستبدل أدوات SDK بصمت.

أمثلة اكتشاف يدوي:

```bash
adb version
adb help
adb devices -l
```

المسار النموذجي:
- Windows: `<Android SDK>\\platform-tools\\adb.exe`
- macOS/Linux: `<Android SDK>/platform-tools/adb`

هذه أمثلة للمسار وليست مسارات ثابتة. لا تكتب مساراً محلياً لمطور بعينه داخل قوالب GPlatform أو Git.

## 5. إعداد جهاز Android فعلي

### 5.1 تفعيل Developer Options وUSB debugging

على جهاز الاختبار:
1. افتح Settings ثم About phone.
2. فعّل Developer options بالطريقة التي توفرها الشركة المصنعة وإصدار Android.
3. افتح Developer options.
4. فعّل USB debugging عند استخدام كابل USB.
5. صِل الجهاز بكابل يدعم نقل البيانات.
6. افتح شاشة الهاتف واقبل RSA authorization prompt للحاسوب الموثوق.
7. تحقق من ظهور الجهاز في `adb devices -l`.

لا تطلب من المستخدم تعطيل حماية الجهاز أو قبول مفاتيح مجهولة. يجب أن يراجع بصمة الحاسوب/الجهة التي تطلب التفويض ويوافق فقط على جهاز تطوير موثوق.

### 5.2 Windows وmacOS وLinux

- Windows قد يحتاج OEM USB driver مناسباً لبعض الأجهزة.
- Linux قد يحتاج udev rules وصلاحيات المجموعة التي توصي بها وثائق التوزيعة/Android.
- macOS عادة يتعرف على USB devices دون تثبيت OEM driver، لكن يجب التحقق من الكابل والتفويض.
- في جميع الأنظمة، افصل بين مشكلة USB transport ومشكلة ADB authorization ومشكلة التطبيق نفسه.

مرجع إعداد الجهاز: [Run apps on a hardware device](https://developer.android.com/studio/run/device).

### 5.3 حالات الجهاز

مخرجات `adb devices -l` قد تعرض:
- `device`: اتصال مفوض وجاهز للأوامر.
- `unauthorized`: لم تتم الموافقة على RSA authorization.
- `offline`: transport موجود لكن daemon غير جاهز/الاتصال غير مستقر.
- `no devices`: لا يوجد جهاز متاح.
- أكثر من جهاز: يجب تحديد serial صراحة.

لا تعتبر `unauthorized` أو `offline` فشلاً في بناء APK. صنف الخطأ ضمن DeviceConnection/Authorization.

## 6. إدارة أجهزة متعددة واختيار الهدف الصحيح

من الأخطاء الخطرة تنفيذ install أو uninstall على أول جهاز يظهر في القائمة. عند وجود هاتف ومحاكي أو عدة هواتف، يجب أن يكون اختيار الهدف صريحاً.

أوامر أساسية:

```bash
adb devices -l
adb -s <serial> get-state
adb -s <serial> shell getprop ro.build.version.sdk
adb -s <serial> shell getprop ro.product.cpu.abilist
adb -s <serial> shell getprop ro.product.model
```

- `-s <serial>`: الاختيار الدقيق للجهاز.
- `-d`: الجهاز الفيزيائي الوحيد عندما يكون هذا التحديد غير ملتبس.
- `-e`: المحاكي الوحيد عندما يكون هذا التحديد غير ملتبس.

في GPlatform يجب أن يحمل كل Device Session:
- device serial أو identifier داخلي غير مكشوف بالكامل في تقارير عامة.
- transport type: USB/Wi-Fi/Emulator.
- manufacturer/model/API level.
- supported ABIs.
- screen density/resolution عند الحاجة.
- GPU/renderer identity عند توفرها.
- connection state وlast-seen timestamp.
- authorization state.
- test profile والـ capabilities.

لا تعتمد على اسم الجهاز وحده كهوية. لا ترسل أوامر إلى جهاز مبهم.

## 7. اكتشاف توافق الجهاز قبل التثبيت

قبل Deploy يجب فحص:
- Android API level مقابل minSdk.
- ABI المطلوب مقابل ABI المدعوم في الجهاز.
- package ID وversionCode وversionName.
- split APK requirements.
- signing certificate compatibility عند تحديث تطبيق مثبت.
- مساحة التخزين المتاحة إن أمكن التحقق منها.
- نوع الجهاز: emulator/physical.
- متطلبات Vulkan/GLES أو الميزات التي يحتاجها Export Profile.
- 16 KB page-size compatibility عندما تنطبق متطلبات النظام/الأجهزة المستهدفة.
- صلاحيات/ميزات Manifest الضرورية.
- هل الجهاز authorized وonline؟

لا تستخدم `adb install --abi` كحل لإخفاء خطأ ABI في الحزمة. يجب أن يختار Exporter ABI صالحاً أو يولد splits مناسبة. خيار ABI في ADB للاستخدامات التشخيصية المحددة وليس بديلاً عن هندسة packaging الصحيحة.

## 8. تثبيت APK على الجهاز

### 8.1 APK واحد

```bash
adb -s <serial> install <path-to-apk>
```

لترقية تثبيت موجود مع الاحتفاظ ببيانات التطبيق عادة:

```bash
adb -s <serial> install -r <path-to-apk>
```

خيار `-r` يستبدل التطبيق المثبت، لكنه لا يعني أن جميع بيانات المستخدم ستحذف أو أن كل حالات الترقية سليمة. يجب اختبار upgrade path الحقيقي.

خيار `-t` يسمح بتثبيت test APK عندما يكون ذلك مطلوباً، وليس خياراً عاماً لكل الحزم.

### 8.2 APKs متعددة وSplit APKs

عند استخدام split APKs لجهاز محدد:

```bash
adb -s <serial> install-multiple <base.apk> <split_config_abi.apk> <split_config_density.apk>
```

يجب أن تكون الملفات من نفس package/version/signing lineage ومجموعة متوافقة. لا تجمع split من builds مختلفة.

### 8.3 AAB ليس ملفاً يثبت مباشرة بواسطة adb install

Android App Bundle صيغة نشر/توزيع وليست APK قابلاً للتثبيت مباشرة. يجب توليد APK set مناسب للجهاز باستخدام bundletool أو مسار التوزيع المعتمد، ثم تثبيت APKs الناتجة. راجع [bundletool](https://developer.android.com/tools/bundletool).

### 8.4 التثبيت عبر Gradle أو Android Studio

Android Studio وGradle يوفران مسارات Run/Install مريحة، ويستخدم Android Studio ADB داخلياً. في GPlatform:
- Gradle مسؤول عن build variants وinstall tasks المرتبطة بها.
- ADB Device Orchestrator مسؤول عن عمليات deploy التي يديرها GPlatform خارج IDE.
- يجب ألا ينفذ المساران تثبيتاً متزامناً على نفس الجهاز/package دون تنسيق.

### 8.5 نتيجة التثبيت

بعد أمر install، تحقق من:
- exit code.
- نص Package Manager.
- وجود package عبر `pm path`.
- versionCode/installer metadata عند الحاجة.
- أن package المثبت هو الذي يتوقعه Export Manifest.

مثال:

```bash
adb -s <serial> shell pm path <applicationId>
adb -s <serial> shell dumpsys package <applicationId>
```

لا تسجل كل مخرجات dumpsys كاملة في telemetry بشكل افتراضي؛ قد تتضمن بيانات غير لازمة.

## 9. تشغيل اللعبة والتحقق من الإقلاع

التثبيت لا يعني التشغيل. يجب أن يعرف Export Manifest ما يلي:
- applicationId.
- launch Activity component.
- هل توجد Activity exported أو launcher intent مناسبة؟
- هل يستخدم التطبيق GameActivity أو Activity مخصصة؟
- launch arguments/intent extras المسموح بها.
- runtime readiness signal أو health check.

يمكن تشغيل launcher activity باستخدام:

```bash
adb -s <serial> shell monkey -p <applicationId> 1
```

هذا مفيد لتشغيل launcher intent في سيناريو بسيط، لكنه ليس بديلاً عن launch contract صريح. في الاختبارات الاحترافية، استخدم component معلوم أو instrumentation test entry point:

```bash
adb -s <serial> shell am start -n <applicationId>/<activityClass>
```

صيغة component يجب أن تطابق package وActivity الفعلية. لا تفترض اسم Activity ثابتاً في جميع مشاريع GPlatform.

### 9.1 مراحل التحقق

اعتمد حالات منفصلة:
1. DeviceSelected.
2. DeviceAuthorized.
3. ArtifactValidated.
4. InstallStarted.
5. InstallSucceeded.
6. LaunchRequested.
7. ProcessObserved.
8. ActivityResumed.
9. NativeRuntimeInitialized.
10. GameReady.
11. SmokeTestPassed.

لا تدمجها في حالة واحدة اسمها Deployed. قد ينجح install ويفشل launch بسبب manifest أو crash مبكر أو missing native library.

### 9.2 إيقاف اللعبة وإعادة تشغيلها

```bash
adb -s <serial> shell am force-stop <applicationId>
adb -s <serial> shell monkey -p <applicationId> 1
```

force-stop إجراء قوي يوقف العملية ويضع التطبيق في حالة stopped حتى تشغيله مجدداً. لا تستخدمه كبديل عن اختبار lifecycle الطبيعي pause/resume أو Activity recreation.

## 10. نقل الملفات والبيانات

أوامر أساسية:

```bash
adb -s <serial> push <local-file> <device-path>
adb -s <serial> pull <device-path> <local-path>
adb -s <serial> shell ls <device-path>
```

استخدم push/pull فقط لمسارات مصرح بها. Android يفرض sandbox وscoped storage وسياسات SELinux، لذلك لا تفترض أن كل المسارات قابلة للقراءة أو الكتابة.

في GPlatform:
- لا تنقل assets إلى مجلد عام ثم تعتمد عليه كبديل عن packaging الصحيح.
- استخدم app-specific storage أو test fixtures مصممة لهذا الغرض.
- لا تجمع ملفات المستخدم الخاصة تلقائياً.
- لا تنفذ pull لمجلدات كاملة دون موافقة ونطاق واضح.
- تحقق من hash بعد النقل عند اختبار ملفات كبيرة أو assets حساسة للسلامة.
- نظف ملفات الاختبار التي أنشأتها الخدمة فقط، ولا تحذف بيانات التطبيق الحقيقية.

## 11. ADB Shell وPackage/Activity Manager

يوفر `adb shell` الوصول إلى أوامر النظام المسموح بها وفق صلاحيات الجهاز. من الأدوات الشائعة:
- `pm` أو `cmd package`: معلومات وتثبيت/إزالة الحزم وفق صلاحيات النظام.
- `am`: إدارة Activity وعمليات التطبيق.
- `getprop`: خصائص النظام.
- `dumpsys`: تقارير خدمات النظام.
- `logcat`: سجلات النظام والتطبيق.
- `input`: إدخال أحداث اختبار في بيئات مناسبة.

أمثلة قراءة:

```bash
adb -s <serial> shell getprop ro.build.version.release
adb -s <serial> shell getprop ro.product.cpu.abilist
adb -s <serial> shell pm list packages
adb -s <serial> shell pidof <applicationId>
adb -s <serial> shell dumpsys activity activities
```

**سياسة التنفيذ:** لا تبنِ أوامر shell من نصوص حرة قدمتها واجهة المستخدم. استخدم argument arrays، allowlist للأوامر والعمليات، escaping صحيحاً، timeouts، وحدود output. لا تشغل أوامر root أو تغييرات إعدادات النظام كجزء من Deploy العادي.

## 12. Logcat وجمع سجلات اللعبة

Logcat أساسي لمعرفة سبب فشل launch أو native load أو Activity lifecycle:

```bash
adb -s <serial> logcat -c
adb -s <serial> logcat
adb -s <serial> logcat -d
adb -s <serial> logcat -d -v threadtime
```

تنظيف السجل بـ `logcat -c` يؤثر على سجلات الجهاز المشتركة وقد يمحو أدلة من تطبيقات أخرى؛ لا تنفذه افتراضياً على جهاز شخصي أو مشترك. الأفضل التقاط timestamp/session boundary واستخدام filters أو buffers مناسبة.

يجب أن يدعم GPlatform:
- بدء capture قبل launch.
- حفظ وقت UTC monotonic/wall-clock مع معرف الجلسة.
- التقاط سجل مفلتر للتطبيق وعمليات النظام ذات الصلة.
- حفظ crash/tombstone diagnostics عند السماح.
- وقف capture عند نهاية الجلسة.
- redaction للأسرار والبيانات الشخصية.
- حدود لحجم الملفات والمدة.
- عدم رفع logs تلقائياً إلى خدمة خارجية دون سياسة وموافقة.

مثال:

```bash
adb -s <serial> logcat -v threadtime
```

لا تفترض أن PID ثابت طوال الجلسة؛ قد يعاد تشغيل العملية. اربط logs بـ package/process/time وsession ID.

## 13. Port Forwarding وReverse

ADB يوفر forwarding لتمرير اتصالات بين host وdevice.

### 13.1 Forward

```bash
adb -s <serial> forward tcp:6100 tcp:7100
adb -s <serial> forward --list
adb -s <serial> forward --remove tcp:6100
```

هذا ينقل اتصالات من منفذ على المضيف إلى منفذ على الجهاز. يمكن استخدامه لخدمة profiling/debug محلية أو test endpoint، بشرط أن تكون الخدمة مصممة وآمنة.

### 13.2 Reverse

```bash
adb -s <serial> reverse tcp:8080 tcp:8080
adb -s <serial> reverse --list
adb -s <serial> reverse --remove tcp:8080
```

Reverse يتيح للتطبيق على الجهاز الوصول إلى خدمة تعمل على host عبر المنفذ المعكوس. قد يفيد في بيئة تطوير تتصل فيها اللعبة بخدمة محلية أو test server.

### 13.3 قواعد أمان الشبكة

- لا تفتح منافذ عامة أو تستمع على جميع واجهات الشبكة دون ضرورة.
- استخدم loopback أو نطاق شبكة معزولاً حيث أمكن.
- لا تمرر خدمات إنتاجية أو قواعد بيانات حساسة عبر ADB.
- سجل كل mapping أنشأته الجلسة.
- أزل mappings عند نهاية الجلسة أو فشلها.
- لا تفترض أن إغلاق واجهة GPlatform يزيل كل forwarding تلقائياً؛ نفذ cleanup موثوقاً.
- لا تترك reverse/forward mappings غير معروفة على أجهزة مشتركة.

## 14. Wireless Debugging

الأجهزة الحديثة تدعم Wireless debugging من Developer options عبر pairing. في التدفق المعتاد:
1. فعّل Wireless debugging على الهاتف.
2. اختر Pair device with pairing code.
3. استخدم عنوان/منفذ pairing الذي يعرضه الهاتف.
4. نفذ `adb pair`.
5. اتصل بمنفذ الاتصال الذي يعرضه الجهاز باستخدام `adb connect`.
6. تحقق من `adb devices -l`.

مثال توضيحي:

```bash
adb pair <device-ip>:<pairing-port>
adb connect <device-ip>:<connect-port>
adb devices -l
```

منفذ pairing ليس بالضرورة منفذ الاتصال. لا تفترض أن المنفذين متطابقان أو أن عنوان IP ثابت.

سياسة GPlatform:
- USB هو المسار الافتراضي المفضل للاختبارات الموثوقة/المتكررة عند توفره.
- Wireless debugging اختياري ومصرح به من المستخدم.
- لا تحفظ pairing codes أو مفاتيح ADB في المشروع أو logs.
- لا تنفذ `adb tcpip` أو تفتح اتصال TCP غير مقيد تلقائياً.
- تحقق من الشبكة والهوية والجهاز قبل إرسال أوامر.
- أوقف الاتصال عند نهاية الجلسة إذا أنشأه GPlatform.
- لا تستخدم Wi-Fi deployment كبديل عن اختبارات USB/physical device coverage.

مرجع الاتصال اللاسلكي ضمن [ADB documentation](https://developer.android.com/tools/adb).

## 15. Emulator مقابل جهاز فعلي

Emulator مفيد للتغطية السريعة والاختبارات الآلية، لكنه لا يحاكي جميع خصائص الهاتف:
- GPU driver وVulkan extensions تختلف.
- audio hardware وlatency تختلف.
- thermal behavior واستهلاك الطاقة يختلفان.
- camera/sensors/input devices قد تختلف.
- الأداء والذاكرة وstorage throughput تختلف.
- OEM customizations وAndroid builds تختلف.

لذلك يجب أن يوفر GPlatform Device Matrix تجمع:
- Emulator API images للـ API levels المطلوبة.
- أجهزة فعلية ممثلة لمعالجات ARM64 وGPU vendors.
- أحجام شاشة وكثافات مختلفة.
- Android versions المدعومة.
- اختبارات USB وWireless عند دعمها.
- اختبارات install/upgrade/uninstall وcold/warm start.

يجب اختبار لعبة فعلية على جهاز فعلي قبل اعتبار Android export جاهزاً للإنتاج. راجع [Run apps on a hardware device](https://developer.android.com/studio/run/device).

## 16. تكامل LLDB مع ADB

ADB يوفر transport وdevice targeting وعمليات install/launch، بينما LLDB يوفر native debugging. لا تخلط بين المسؤوليتين.

تدفق تصحيح نموذجي:
1. بناء Debug APK مع native symbols.
2. التحقق من ABI وapplicationId.
3. تثبيت APK على serial محدد.
4. تشغيل اللعبة.
5. انتظار ظهور process.
6. Android Studio/LLDB attach إلى process الصحيح.
7. تحميل symbols المطابقة.
8. جمع Logcat بالتوازي.
9. بعد انتهاء الجلسة، detach وإزالة أي forwarding أنشأته الخدمة.

ADB لا ينشئ symbols ولا يضمن تطابقها. تفاصيل ذلك في [دليل LLDB](15_LLDB_Native_Cpp_Debugging_Integration_and_Production_Guide.md).

## 17. تكامل ADB مع Gradle وAGP وBuild Tools

المسؤوليات:
- Gradle/AGP يبني variant ويحدد applicationId وversion وmanifest وAPKs.
- Build Tools تنفذ resource processing وpackaging/signing/validation.
- bundletool يحول AAB إلى APK set مناسب.
- ADB ينقل APKs إلى الجهاز ويطلب التثبيت والتشغيل.
- Device Orchestrator يتحقق من النتيجة ويجمع evidence.

يجب أن يستهلك ADB فقط artifacts مكتملة اجتازت validation:
- الملف موجود وغير فارغ.
- package metadata مطابق للـ Export Manifest.
- التوقيع صالح.
- ABI/splits متوافقة.
- artifact hash مسجل.
- build/export ID معروف.
- artifact ليس partial أو stale من build سابق.

لا تستخدم `adb install` كبديل عن فحص التوقيع أو package validation. ولا تسمح للـ Deploy باختيار APK عشوائي من آخر مجلد build.

## 18. عقد Device/Deployment Orchestrator في Level 2

الخدمة المقترحة تملك lifecycle عملية النشر كاملة، وتستخدم ADB كـ transport adapter.

### المدخلات
- artifact reference + SHA-256.
- package ID/version/build ID.
- launch component أو launch intent contract.
- target device serial.
- device capability requirements.
- install policy: fresh install أو replace/upgrade.
- log capture policy.
- timeout/retry policy.
- permissions/test setup policy.
- cleanup policy.

### المخرجات
- device snapshot.
- ADB version/transport info.
- install result.
- launch result.
- process/activity observations.
- runtime readiness/smoke-test result.
- filtered logs/crash evidence.
- transfer/forwarding records.
- cleanup result.
- deployment report مرتبط بـ Export ID.

### حالات العملية

```text
Created
  -> ResolvingAdb
  -> DiscoveringDevices
  -> AwaitingDeviceSelection
  -> ValidatingDevice
  -> ValidatingArtifact
  -> Installing
  -> VerifyingInstall
  -> Launching
  -> WaitingForProcess
  -> WaitingForRuntimeReady
  -> RunningSmokeTests
  -> CollectingDiagnostics
  -> CleaningUp
  -> Completed | Failed | Cancelled
```

يجب دعم الفشل الجزئي والتعويض:
- إذا فشل install، لا تنفذ launch.
- إذا فشل launch، احتفظ بسجل install ولا تصفه بفشل التثبيت.
- إذا انقطع الجهاز، أوقف الأوامر وأعد المحاولة وفق سياسة محدودة.
- إذا ألغى المستخدم العملية، أوقف subprocess المحلي ونفذ cleanup الآمن.
- إذا فشل cleanup، سجل الموارد المتبقية ولا تخفِ المشكلة.
- لا تنفذ uninstall أو clear-data كتعويض افتراضي.

## 19. تصميم واجهات خدمة ADB

لا تعرض ADB كحقل shell مفتوح للمستخدم في واجهة Level 10. وفر عمليات محددة مثل:

- ListDevices
- GetDeviceDetails
- ValidateDevice
- InstallArtifact
- InstallApkSet
- LaunchApplication
- StopApplication
- CaptureLogcat
- PullApprovedArtifact
- PushApprovedTestFixture
- ForwardPort
- ReversePort
- RunInstrumentationTests
- CollectDeploymentReport
- CleanupSession

كل عملية يجب أن:
- تستقبل structured arguments لا command string حر.
- تستخدم executable path الذي حلّه Toolchain Resolver.
- تمرر arguments كمصفوفة إلى process runner.
- تحدد working directory وenvironment بشكل مضبوط.
- تضع timeout وoutput size limits.
- تفصل stdout عن stderr وتحفظ exit code.
- تسجل correlation/session ID.
- تدعم cancellation.
- تمنع concurrent conflicting operations على نفس الجهاز/package.
- تحجب بيانات حساسة من logs.

## 20. الأمان والخصوصية وحوكمة الأجهزة

ADB يمنح وصولاً قوياً إلى جهاز التطوير ضمن حدود Android authorization. لذلك:
- لا تفعّل USB debugging تلقائياً.
- لا تقبل RSA authorization نيابة عن المستخدم.
- لا تخزن private ADB keys في Git أو ملفات المشروع.
- لا تشارك ADB server مع مستخدمين غير موثوقين.
- لا تعرض TCP port 5037 على الشبكة العامة؛ اجعله محلياً ومحمياً.
- لا تستخدم shell/root أو أوامر تمس بيانات الجهاز دون موافقة صريحة.
- لا تنفذ uninstall أو clear data دون سياسة واختيار واضح.
- لا تجمع SMS أو contacts أو الصور أو بيانات شخصية لا تحتاجها اختبارات اللعبة.
- لا تحفظ logs كاملة إلى الأبد.
- لا ترفع tombstones أو ملفات المستخدم تلقائياً.
- احذف artifacts المؤقتة وفق retention policy.
- افصل أجهزة المختبر عن أجهزة المستخدمين الشخصية قدر الإمكان.
- اعرض للمستخدم الجهاز المستهدف قبل أي install أو uninstall.
- اجعل العمليات المدمرة تتطلب تأكيداً واضحاً.

ADB debugging يجب أن يبقى ميزة تطوير/اختبار، ولا يوضع daemon أو خدمة ADB داخل لعبة GPlatform المنشورة.

## 21. الاعتمادية والأداء

### 21.1 Timeouts
حدد مهلات مستقلة لـ:
- بدء ADB server.
- اكتشاف الأجهزة.
- انتظار authorization.
- نقل APK.
- Package Manager install.
- Activity launch.
- Runtime readiness.
- log collection.
- cleanup.

لا تستخدم timeout واحداً كبيراً لكل المراحل.

### 21.2 Retries
- أعد المحاولة لأخطاء transport المؤقتة فقط.
- لا تكرر install بلا حدود.
- لا تعِد launch إذا كانت العملية تعمل بالفعل دون التحقق من الحالة.
- لا تعِد تنفيذ أمر غير idempotent دون معرفة أثره.
- ضع exponential backoff وحداً أقصى للمحاولات.

### 21.3 النقل الكبير
- راقب حجم APK ومعدل النقل والوقت.
- تجنب نقل ملفات assets منفردة إذا كانت يجب أن تكون ضمن الحزمة.
- لا تستخدم fastdeploy إلا إذا كان مدعوماً ومختبراً في السيناريو المستهدف.
- سجل ما إذا كان التثبيت streaming أو push-then-install عند الحاجة للتشخيص.

### 21.4 التزامن
- جهاز واحد قد يخضع لجلسة deploy واحدة لكل package في اللحظة نفسها.
- قفل الجهاز/الحزمة يجب أن يكون lease محدوداً ينتهي عند تعطل المنسق.
- لا تشغل install وuninstall وlog cleanup بالتوازي على نفس package.
- اجعل جمع logs مستقلاً لكن بحدود واضحة.

## 22. الأخطاء الشائعة وكيفية تشخيصها

| الخطأ/العرض | السبب المحتمل | الإجراء |
|---|---|---|
| adb not found | Platform-Tools غير مثبتة أو SDK path خاطئ | Resolver يعيد اكتشاف SDK ويعرض المسار |
| no devices/emulators found | USB/Wi-Fi/Emulator غير متصل | تحقق من transport والكابل وتشغيل المحاكي |
| unauthorized | لم تقبل RSA prompt | افتح الهاتف ووافق على الحاسوب الموثوق |
| offline | adbd أو transport غير مستقر | أعد الاتصال بعد التحقق من الجهاز |
| more than one device | لم يتم تحديد serial | اطلب اختياراً صريحاً ولا تخمن |
| INSTALL_FAILED_UPDATE_INCOMPATIBLE | توقيع مختلف عن النسخة المثبتة | تحقق من signing lineage وسياسة التحديث |
| INSTALL_FAILED_VERSION_DOWNGRADE | versionCode أقل من المثبت | استخدم build صحيحاً؛ لا تتجاوز الحماية تلقائياً |
| INSTALL_FAILED_NO_MATCHING_ABIS | ABI غير مدعوم | أصلح ABI splits أو أعد بناء الحزمة |
| insufficient storage | مساحة الجهاز غير كافية | اعرض المساحة ولا تحذف بيانات المستخدم تلقائياً |
| Activity class does not exist | launch component خاطئ | استخرج Activity من manifest/Export metadata |
| app installs but exits | crash أثناء startup أو missing dependency | اجمع Logcat وtombstone وnative symbols |
| native library not found | ABI/package/loader configuration خاطئ | افحص APK contents وABI وSystem.loadLibrary |
| device disconnected during install | USB/Wi-Fi transport انقطع | أوقف العملية وسجل حالة artifact والجهاز |
| logs missing | capture بدأ متأخراً أو filters خاطئة | ابدأ capture قبل launch واختبر filters |
| reverse/forward remains | cleanup لم ينفذ | اعرض mappings ونفذ إزالة آمنة |

## 23. الاختبارات المطلوبة

### A. Toolchain
- [ ] Platform-Tools مثبتة ويكتشفها Resolver.
- [ ] إصدار adb معروف ومسجل.
- [ ] لا توجد تبعية إلى PATH عالمي غير مضبوط.
- [ ] Windows/macOS/Linux paths تعمل.
- [ ] فشل الأداة المفقودة يظهر كخطأ واضح.

### B. Device discovery
- [ ] USB device authorized.
- [ ] USB device unauthorized.
- [ ] Emulator.
- [ ] عدة أجهزة مع اختيار serial.
- [ ] offline/disconnected device.
- [ ] Wi-Fi pairing/connect/disconnect عند دعمها.
- [ ] لا يتم اختيار أول جهاز عشوائياً.

### C. Install/package
- [ ] تثبيت APK Debug.
- [ ] replace install مع الاحتفاظ بالبيانات وفق expected behavior.
- [ ] تثبيت split APKs المتوافقة.
- [ ] رفض artifact من build مختلف أو hash غير مطابق.
- [ ] رفض ABI غير مدعوم.
- [ ] التحقق من package path/version بعد install.
- [ ] اختبار توقيع update compatibility.
- [ ] عدم التعامل مع AAB كأنه APK.

### D. Launch/runtime
- [ ] launcher Activity تبدأ.
- [ ] process يظهر.
- [ ] Activity تدخل resumed state.
- [ ] native library يتم تحميلها.
- [ ] Game Runtime يعلن Ready.
- [ ] smoke test لمشهد 3D حقيقي.
- [ ] اختبار pause/resume/rotation/background/foreground.
- [ ] اختبار force-stop منفصل عن lifecycle الطبيعي.

### E. Diagnostics
- [ ] logcat capture يبدأ قبل launch.
- [ ] native crash يجمع stack/tombstone المتاح.
- [ ] logs مرتبطة بـ session/build/device IDs.
- [ ] redaction وحدود حجم ومدة تعمل.
- [ ] pull/push مقتصران على مسارات مصرح بها.
- [ ] forwarding/reverse cleanup مثبت.

### F. Security/reliability
- [ ] لا يوجد shell input حر.
- [ ] لا تُخزن مفاتيح ADB أو pairing codes.
- [ ] لا يتم clear-data/uninstall دون اختيار وموافقة.
- [ ] cancellation توقف subprocess.
- [ ] timeouts/retries محدودة.
- [ ] جلسات متزامنة لا تتعارض.
- [ ] لا يعمل أي ADB component داخل Release game package.

## 24. تأثير ADB على بقية أجزاء منصة Android

### Level 2: Project Asset Content Management / AssetCooking
ADB هو منفذ التوصيل بين artifact الذي أنتجه Exporter والجهاز. Level 2 يجب أن:
- يختار APK الصحيح أو APK set الناتج من AAB.
- يربط artifact بالـ export/build ID.
- يتحقق من package/ABI/signature.
- يدير التثبيت والتحديث والتشغيل.
- يجمع تقارير deployment وlogs.
- لا يخلط بين deploy success وruntime success.

### Level 5: Rendering and 3D Engine
ADB يمكّن اختبار renderer على أجهزة حقيقية:
- Vulkan/GLES capability discovery.
- driver-specific crash reproduction.
- جمع logs عند إنشاء instance/surface/swapchain.
- اختبار surface recreation وbackground/foreground.
- جمع GPU/renderer metadata.
لكن ADB لا يحلل GPU commands ولا يستبدل validation layers أو vendor GPU tools.

### Level 6: Game Runtime and Execution
ADB يختبر:
- بدء Activity/GameActivity.
- تحميل native library.
- JNI bridge.
- lifecycle callbacks.
- process restart وcold/warm launch.
- input/surface transitions.
- crash/restart behavior.
يجب أن يوفر Level 6 readiness signal قابلاً للاختبار بدلاً من الاعتماد على تأخير زمني ثابت بعد launch.

### Level 7: Audio
ADB يشغل اللعبة على جهاز حقيقي ويجمع audio backend logs ويختبر focus/interruption/background transitions. لا يثبت install أو launch صحة الصوت؛ يلزم test signal أو audio loopback/measurement في بيئة اختبار مناسبة.

### Level 10: Android Export UI
يجب أن تعرض الواجهة:
- قائمة الأجهزة وحالتها ونوع الاتصال.
- API/ABI/capabilities.
- artifact المختار وhash/package/version.
- install/launch/runtime readiness stages.
- log capture وcrash report links.
- إلغاء العملية وحالتها.
- تحذيرات العمليات المدمرة.
- النتيجة النهائية مع الأدلة.

### Android Studio
Android Studio يستخدم ADB لإدارة الأجهزة وتشغيل التطبيقات وLogcat وdebugging. يجب تجنب تشغيل GPlatform orchestrator وAndroid Studio deploy متزامنين على نفس package/device دون قفل أو تنسيق.

## 25. تقرير Deploy موحد

يجب أن يحتوي تقرير النشر على:
- schemaVersion.
- deploymentSessionId.
- project/export/build ID.
- artifact path/reference وSHA-256.
- package ID/version/signing certificate fingerprint.
- ADB path/version.
- device serial hash أو identifier وفق سياسة الخصوصية.
- manufacturer/model/API/ABI.
- connection transport/state.
- install command category وexit code وduration.
- install verification result.
- launch component وlaunch result.
- process/activity/runtime-ready observations.
- smoke test results.
- log/tombstone references.
- forwarding/reverse resources created and removed.
- cleanup status.
- error stage/code/message.
- timestamps وcorrelation IDs.

لا تحفظ pairing secrets أو مفاتيح خاصة أو محتوى ملفات شخصية في التقرير.

نموذج JSON توضيحي:

```json
{
  "schemaVersion": 1,
  "deploymentSessionId": "<session-id>",
  "exportId": "<export-id>",
  "artifact": {
    "sha256": "<sha256>",
    "packageId": "<application-id>",
    "versionCode": 100,
    "type": "apk"
  },
  "device": {
    "serialRef": "<redacted-device-id>",
    "apiLevel": 35,
    "abi": "arm64-v8a",
    "transport": "usb"
  },
  "stages": {
    "deviceAuthorized": true,
    "artifactValidated": true,
    "installSucceeded": true,
    "launchSucceeded": true,
    "runtimeReady": false,
    "smokeTestPassed": false
  },
  "status": "runtime_not_verified"
}
```

القيم أمثلة توضيحية وليست وصفاً لجهاز أو build حقيقي.

## 26. خطة التنفيذ المرحلية في GPlatform

### المرحلة A: جرد الوضع الحالي
- تحديد Android Exporter ومخرجاته.
- جرد Gradle install tasks وapplicationId وlaunch Activity.
- تحديد Toolchain Resolver ومكان SDK discovery.
- فحص أي Device/ADB abstraction موجود.
- جرد Logcat/crash collection.
- تحديد artifact naming وhash/build metadata.

**بوابة القبول:** تقرير يصف التنفيذ الفعلي والفجوات، لا مجرد أسماء ملفات أو وثائق.

### المرحلة B: ADB Toolchain Integration
- اكتشاف Platform-Tools.
- فحص الإصدار والتشغيل والصلاحيات.
- إدارة ADB server lifecycle بحذر.
- typed errors وprocess runner.
- اختبارات على أنظمة المضيف المدعومة.

**بوابة القبول:** resolver يشغل adb الحقيقي ويقرأ الإصدار وحالة الأجهزة.

### المرحلة C: Device Discovery
- تعداد الأجهزة.
- تحليل state/transport/serial.
- اختيار صريح عند تعدد الأجهزة.
- فحص API/ABI/capabilities.
- إدارة USB/Wi-Fi sessions.

**بوابة القبول:** لا ينفذ deploy على جهاز غير محدد أو unauthorized.

### المرحلة D: Install & Launch
- validation للـ APK/APK set.
- install/replace policy.
- split APK support.
- launch component metadata.
- process/activity verification.
- runtime readiness contract.

**بوابة القبول:** تثبيت وتشغيل لعبة GPlatform حقيقية على جهاز Android ممثل.

### المرحلة E: Diagnostics & Lifecycle
- Logcat capture.
- crash/tombstone collection.
- lifecycle smoke tests.
- forward/reverse lifecycle.
- cancellation/retry/cleanup.

**بوابة القبول:** تقرير deploy يميز install وlaunch وruntime readiness، ويجمع الأدلة الصحيحة.

### المرحلة F: Level 10 UX وDevice Matrix
- واجهة اختيار الجهاز.
- عرض capabilities وحالة المراحل.
- progress/cancel/error recovery.
- تقارير قابلة للتصدير.
- اختبار emulator وأجهزة حقيقية متعددة.

**بوابة القبول:** تجربة Deploy كاملة قابلة للتكرار مع سجل تدقيق.

## 27. Definition of Done: متى يصبح ADB إنتاجياً؟

- [ ] Platform-Tools resolver يعمل فعلياً.
- [ ] ADB version/path موثقان.
- [ ] Device discovery يدعم USB وEmulator، وWi-Fi عند تفعيله.
- [ ] اختيار الجهاز صريح وآمن.
- [ ] API/ABI/capability checks تعمل.
- [ ] APK install وsplit install يعملان على الأجهزة المدعومة.
- [ ] AAB يتحول عبر bundletool إلى APK set مناسب قبل التثبيت.
- [ ] التحقق بعد install يؤكد package/version.
- [ ] launch contract صحيح ومولد من Exporter.
- [ ] runtime readiness لا يعتمد على sleep ثابت.
- [ ] Logcat/crash diagnostics مرتبطان بجلسة النشر.
- [ ] forwarding/reverse resources تنظف بعد الجلسة.
- [ ] عمليات shell مقيدة وstructured.
- [ ] لا توجد مفاتيح/بيانات حساسة في Git أو التقارير.
- [ ] لا يوجد ADB داخل اللعبة المنشورة.
- [ ] smoke test لمشهد 3D حقيقي ينجح على جهاز فعلي.
- [ ] اختبار lifecycle والصوت والأصول والرسوميات موثق.
- [ ] CLI deployment يعمل دون فتح Android Studio.
- [ ] واجهة Level 10 تعرض أدلة كل مرحلة ولا تدعي نجاحاً غير مثبت.

لا تعلن ADB Production Ready لمجرد نجاح `adb devices` أو `adb install`. معيار الإنتاج هو Deploy قابل للتكرار، على جهاز محدد، مع تحقق من Runtime اللعبة الفعلي وسلامة البيانات والأمن والتنظيف.

## 28. قرارات معمارية يجب تثبيتها

1. مصدر Platform-Tools المعتمد وإدارة إصداراته.
2. سياسة ADB server ownership وport 5037.
3. دعم أنظمة المضيف.
4. USB/Wi-Fi policy.
5. Device identity/privacy model.
6. ABI/API capability schema.
7. APK مقابل split APK مقابل AAB/bundletool workflow.
8. install/upgrade/uninstall/data reset policy.
9. launch Activity/runtime-ready contract.
10. logcat/crash retention/redaction.
11. forward/reverse allowlist.
12. timeout/retry/cancellation policy.
13. concurrent device/package locking.
14. deployment report schema.
15. physical-device test matrix.

## 29. المراجع الرسمية

- [Android Debug Bridge (adb)](https://developer.android.com/tools/adb)
- [SDK Platform-Tools release notes](https://developer.android.com/tools/releases/platform-tools)
- [Run apps on a hardware device](https://developer.android.com/studio/run/device)
- [Build your app from the command line](https://developer.android.com/build/building-cmdline)
- [Build and run your app](https://developer.android.com/studio/run/)
- [bundletool](https://developer.android.com/tools/bundletool)
- [Test from the command line](https://developer.android.com/studio/test/command-line)
- [Android Studio debugging](https://developer.android.com/studio/debug)
- [Android GameActivity](https://developer.android.com/games/agdk/game-activity)
- [ADB command reference / upstream manual](https://android.googlesource.com/platform/packages/modules/adb/+/refs/heads/master/docs/user/adb.1.md)

تختلف تفاصيل الأوامر والسلوك حسب Platform-Tools وإصدار Android وسياسة OEM. يجب أن يتحقق GPlatform من `adb help` والـ capabilities الفعلية، وألا يعتمد على افتراضات ثابتة حول المنافذ أو خصائص الجهاز.

## 30. الخلاصة التنفيذية

ADB هو قناة النشر والتشغيل والتشخيص بين GPlatform وجهاز Android، وليس مجرد أمر لتثبيت APK. تكامله الإنتاجي يتطلب Platform-Tools resolver، وإدارة أجهزة متعددة، والتحقق من ABI/API والتوقيع، وتثبيت APK أو APK sets الصحيحة، وتشغيل Activity معلومة، والتحقق من جاهزية Runtime، وجمع Logcat/crash evidence، وتنظيف الاتصالات والموارد.

Level 2 يملك Device/Deployment Orchestrator والـ artifact/device contract. Level 10 يقدم واجهة شفافة. Level 6 يحدد launch/lifecycle/readiness. Levels 5 و7 وبقية المحرك توفر اختبارات السلوك الفعلي. Android Studio يستفيد من ADB لكنه ليس شرطاً لتشغيل CLI deployment.

**النتيجة المطلوبة:** اختيار هاتف محدد، نشر artifact موثق، تشغيل لعبة GPlatform ثلاثية الأبعاد، إثبات جاهزية Runtime، جمع التشخيصات، ثم إنهاء الجلسة دون ترك بيانات أو اتصالات أو موارد غير مقصودة.
