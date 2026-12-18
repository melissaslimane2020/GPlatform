# Android SDK: التكامل الهندسي والإنتاجي الشامل مع GPlatform

> **العنصر:** Android SDK  
> **الوصف:** واجهات Android وأدوات المنصة  
> **الأهمية:** أساسي  
> **المالك المعماري داخل GPlatform:** Level 2، ضمن Android Toolchain، مع عقود استهلاك واضحة لبقية المستويات.

## 1. الهدف والنطاق

يحدد هذا المستند كيفية إدخال Android SDK في منظومة تصدير ألعاب Android في GPlatform، وكيفية تحويله من اعتماد خارجي مثبت على جهاز المطور إلى خدمة Toolchain موثوقة وقابلة للاكتشاف والتحقق والتشغيل وإعادة الإنتاج.

Android SDK ليس ملفاً واحداً ولا مكتبة C++ واحدة. إنه مجموعة حزم مستقلة ذات إصدارات ومسارات ووظائف مختلفة، من أهمها:

- **Android SDK Platforms:** ملفات المنصة وواجهات API اللازمة للترجمة، ومنها `android.jar` وبيانات المنصة.
- **Android SDK Build Tools:** أدوات تحويل الموارد والتغليف والتوقيع والتحقق، مثل AAPT2 وD8/R8 وzipalign وapksigner.
- **Android SDK Platform-Tools:** أدوات التعامل مع الأجهزة، وأهمها ADB.
- **Android SDK Command-Line Tools:** أدوات إدارة الحزم والتحليل وإدارة الأجهزة الافتراضية، بحسب إصدار الحزمة.
- **Android Emulator وSystem Images:** بيئة محاكاة Android للاختبارات، وليسا شرطاً لبناء APK.
- **ملفات الدعم والمستودعات الإضافية:** حزم اختيارية بحسب المشروع وسياسات Google أو الشركات المصنعة.

يجب الفصل بين Android SDK وبين العناصر المجاورة له:

| العنصر | دوره | هل هو جزء من Android SDK؟ |
|---|---|---|
| Android SDK | واجهات Android وأدوات المنصة | نعم، هو مجموعة الحزم المقصودة |
| Android NDK | رؤوس ومكتبات وأدوات بناء native C/C++ | حزمة مستقلة تدار غالباً عبر SDK Manager |
| CMake / Ninja | بناء C/C++ | أدوات مستقلة، وقد توزع حزمها عبر SDK Manager |
| JDK | تشغيل Gradle وAGP وأدوات Java | لا |
| Gradle / Android Gradle Plugin | تنسيق وبناء مشروع Android | لا |
| Android Studio | IDE وواجهة إدارة وتطوير | لا |
| GameActivity | طبقة نشاط/إدخال موجهة للألعاب | اعتماد runtime مستقل، وقد يصل عبر AAR |
| Vulkan / OpenGL ES | واجهات رسوميات وقت التشغيل | واجهات نظام/تعريفات أجهزة، وليست حزم SDK build tools |

**النتيجة المطلوبة:** يستطيع GPlatform اكتشاف SDK مثبت خارج المستودع، تحديد الحزم المطلوبة بدقة، التحقق من توافقها وتراخيصها، تجهيز مشروع Gradle، تنفيذ البناء، نشر التطبيق على جهاز أو محاكي، وجمع التشخيصات، دون نسخ SDK أو أدواته إلى Git ودون جعل Android Studio شرطاً لبناء سطر الأوامر.

## 2. مبادئ معمارية غير قابلة للتفاوض

1. **لا تخزين للحزم الخارجية داخل Git:** لا ترفع SDK أو NDK أو Emulator images أو ملفات JDK أو Gradle distributions إلى المستودع.
2. **لا تثبيت صامت:** لا يثبت GPlatform أو يحذف أو يحدث حزم SDK من تلقاء نفسه. يعرض خطة واضحة ويطلب موافقة المستخدم قبل أي تغيير في جهازه.
3. **لا اعتماد على Android Studio:** يجب أن يعمل Gradle Wrapper من الطرفية أو CI باستخدام SDK معروف ومثبت، حتى لو لم يكن Android Studio موجوداً.
4. **لا استخدام لـ `latest` في البناء الإنتاجي:** أسماء المسارات مثل `cmdline-tools/latest` قد تكون مقبولة في إعداد محطة المطور، لكنها ليست قيد إصدار كافياً لبناء قابل لإعادة الإنتاج. يجب تثبيت رقم إصدار الحزمة الفعلي وتسجيله.
5. **فصل compileSdk وtargetSdk وminSdk:** لكل منها معنى مختلف، ولا يجوز اشتقاق أحدها آلياً من الآخر.
6. **تقرير Toolchain غير قابل للتعديل أثناء عملية البناء:** بعد التحقق، ينشأ snapshot يضم المسارات والإصدارات والحزم والتراخيص وبيئة المضيف. تستخدم جميع مراحل البناء snapshot نفسه.
7. **الأخطاء قابلة للتشخيص:** لا تعرض رسالة عامة مثل "Android SDK غير صالح". حدد الحزمة المفقودة أو الملف غير الموجود أو عدم التوافق أو الترخيص غير المقبول، مع خطوات إصلاح قابلة للتنفيذ.
8. **لا خلط بين النجاح الجزئي والنجاح النهائي:** نجاح Gradle لا يثبت أن APK صالح للتثبيت أو أن اللعبة تعمل أو أن Vulkan متاح.
9. **التحكم في الإصدارات مركزي:** لا تكرر أرقام SDK وBuild Tools وNDK في ملفات متعددة دون مصدر حقيقة واحد.
10. **الترخيص والخصوصية:** لا تقبل التراخيص نيابة عن المستخدم، ولا تسجل بيانات اعتماد أو مسارات شخصية غير لازمة، ولا ترفع سجلات قد تحتوي معلومات حساسة.

## 3. ما الذي يجب أن ينفذه GPlatform؟

يجب أن يكون Android SDK Integration طبقة فعلية داخل Level 2 Toolchain، لا مجرد مجلد اسمي أو توثيق.

### 3.1 المسؤوليات

- اكتشاف SDK عبر إعداد المستخدم وبيئة النظام والمسارات القياسية المدعومة.
- التحقق من أن المسار المختار هو جذر SDK صالح، لا مجلد Android Studio أو مجلد فرعي مثل `platform-tools`.
- قراءة بيانات الحزم المثبتة من ملفات metadata الرسمية مثل `source.properties` وبيانات المنصة.
- فحص الحزم المطلوبة للمشروع والتحقق من وجود ملفاتها التنفيذية الأساسية.
- التحقق من توافق SDK Platform وBuild Tools وPlatform-Tools مع متطلبات قالب المشروع.
- اكتشاف التراخيص المقبولة دون محاولة تجاوزها.
- عرض الحزم الناقصة كخطة تثبيت، مع أمر واضح للمستخدم أو إجراء موافق عليه.
- توفير مسارات الأدوات إلى BuildSystem وExporter وعمليات النشر والتشخيص.
- إنتاج تقرير JSON/نموذج typed ثابت قابل للتخزين المحلي وإعادة الاستخدام.
- دعم Windows وmacOS وLinux مع مراعاة اختلاف أسماء الملفات التنفيذية وفواصل المسارات.
- دعم أكثر من SDK على الجهاز، واختيار نسخة محددة لكل مشروع.
- التمييز بين أخطاء SDK وأخطاء NDK/JDK/Gradle/شبكة التنزيل.

### 3.2 ما لا ينبغي أن يفعله

- لا يبني واجهات Android أو يحل محل Android Runtime.
- لا يملك إدارة الأصول أو يقرر كيفية طبخ textures وmeshes.
- لا يختار Renderer ولا يفترض أن Vulkan متوفر على كل جهاز.
- لا يثبت أن التطبيق يعمل لمجرد وجود `android.jar`.
- لا ينشئ مفاتيح توقيع أو يحفظ كلمات مرورها في ملفات المشروع.
- لا يقوم بتحديث شامل لجميع SDK packages دون تحديد أثر التحديث.
- لا يحذف إصدارات منصات يحتاج إليها مشروع قديم.
- لا يخلط أدوات Emulator وصور النظام مع الحد الأدنى المطلوب للبناء.

## 4. بنية حزم SDK ووظيفة كل جزء

### 4.1 Android SDK Platform

المسار النموذجي:

```text
<ANDROID_SDK_ROOT>/
  platforms/
    android-<API>/
      android.jar
      package.xml
      source.properties
      data/
      optional/
```

هذه الحزمة تقدم واجهات Android التي يترجم التطبيق ضدها. وجودها لا يعني أن التطبيق سيعمل حصراً على هذا الإصدار؛ التوافق الفعلي يتأثر بـ `minSdk` وواجهات runtime التي يستخدمها التطبيق.

يجب أن يتحقق GPlatform من:

- وجود `platforms/android-<compileSdk>`.
- وجود `android.jar` وملفات metadata المتوقعة.
- أن API level المختار متوافق مع Android Gradle Plugin وملفات المشروع.
- عدم الاعتماد على Preview SDK في Release إلا إذا كان ذلك اختياراً صريحاً ومختبراً.
- تسجيل API level واسم الحزمة ومصدرها وإصدارها في التقرير.

### 4.2 Android SDK Build Tools

المسار النموذجي:

```text
<ANDROID_SDK_ROOT>/build-tools/<VERSION>/
```

تتضمن الأدوات التي يستخدمها مسار البناء، بحسب الإصدار، أدوات مثل:

- **AAPT2:** ترجمة ودمج موارد Android وإنشاء resource table.
- **D8:** تحويل bytecode إلى DEX.
- **R8:** تصغير/تحسين/تشويش bytecode عند تفعيل ذلك.
- **zipalign:** محاذاة محتويات APK وفق متطلبات التعبئة.
- **apksigner:** توقيع APK والتحقق من التوقيع.
- **aidl / أدوات مساعدة أخرى:** بحسب إصدار الحزمة ومتطلبات البناء.

يجب ألا يستدعي GPlatform هذه الأدوات عشوائياً إذا كان Gradle مسؤولاً عن دورة البناء. المسار المفضل هو أن يحدد المشروع إصدار Build Tools المتوافق، ثم يدير AGP استدعاء الأدوات. يستخدم GPlatform أدوات التحقق المباشر فقط عند الحاجة إلى فحص artifact أو تشخيص مستقل.

### 4.3 Android SDK Platform-Tools

المسار النموذجي:

```text
<ANDROID_SDK_ROOT>/platform-tools/
  adb[.exe]
  fastboot[.exe]
```

أهم أداة هي ADB، وتستخدم في:

- اكتشاف الأجهزة المتصلة والمحاكيات.
- قراءة حالة الجهاز وخصائصه.
- تثبيت APK وتشغيل Activity.
- جمع Logcat.
- نقل ملفات الاختبار عند الحاجة.
- تنفيذ اختبارات Smoke على جهاز حقيقي.

يجب اعتبار ADB أداة جهاز غير موثوقة بالكامل: قد ينقطع الاتصال أو يتغير الجهاز المستهدف أو تتعدد الأجهزة. لذلك يجب استخدام serial محدد، والتحقق من حالة الجهاز قبل كل عملية، وعدم افتراض وجود جهاز واحد.

### 4.4 Command-Line Tools

المسار النموذجي:

```text
<ANDROID_SDK_ROOT>/cmdline-tools/<VERSION>/bin/
```

تشمل الأدوات بحسب الحزمة وإصدارها:

- أداة إدارة حزم SDK.
- `avdmanager` لإدارة AVD عند توفره.
- `apkanalyzer` لتحليل APK.
- أدوات lint أو أدوات مساعدة أخرى.

**تنبيه تحديث مهم:** توثيق Android الرسمي الحالي يعرض انتقالاً نحو Android CLI، ويذكر أن `sdkmanager` أصبح deprecated في صفحة الأداة. لذلك لا تبنِ واجهة GPlatform على افتراض أن `sdkmanager` سيبقى الواجهة الوحيدة. أنشئ abstraction باسم SDK Package Manager، ثم وفر adapter للأداة الرسمية المدعومة في إصدار Command-Line Tools المكتشف. احتفظ بدعم الإصدارات القديمة عند الحاجة، مع كشف deprecation بوضوح. لا تفترض توفر أمر `android sdk` في كل نسخة قديمة؛ اختبر وجوده وقدرته قبل استعماله.

### 4.5 Emulator وSystem Images

تحتاج المحاكاة إلى مكونات مستقلة، وقد تشمل:

- Emulator package.
- System image متوافقة مع API level وABI.
- ملفات AVD وإعدادات الجهاز الافتراضي.
- تسريع المحاكاة المناسب لنظام المضيف.

لا تجعلها شرطاً لبناء APK. اجعلها capability اختيارية للاختبار. كما لا تعتبر محاكي x86_64 بديلاً عن اختبار arm64-v8a على جهاز فعلي، ولا تعتبر المحاكي دليلاً على توافق تعريفات GPU في أجهزة السوق.

## 5. نموذج الإصدارات: compileSdk وtargetSdk وminSdk

يجب تمثيل هذه القيم كحقول منفصلة في Android Export Profile:

| الخاصية | المعنى | أثرها |
|---|---|---|
| `compileSdk` | منصة API التي تتم الترجمة ضدها | يحدد الواجهات المتاحة أثناء الترجمة |
| `targetSdk` | مستوى API الذي يعلن التطبيق أنه يستهدف سلوكه | يؤثر في سلوك توافق النظام ومتطلبات النشر |
| `minSdk` | أقل API level يسمح بتثبيت التطبيق عليه | يحدد قاعدة الأجهزة المدعومة |

قواعد التنفيذ:

- لا ترفع `targetSdk` لمجرد أن `compileSdk` ارتفع.
- لا تخفض `minSdk` دون فحص APIs المستخدمة والاعتمادات وميزات runtime.
- لا ترفع `minSdk` دون عرض أثر ذلك على الأجهزة المستهدفة.
- يجب أن تتوافق قيمة `compileSdk` مع منصة SDK المثبتة ومع متطلبات AGP.
- يجب أن يراجع فريق Android متطلبات Google Play وسياسات target API الحالية عند كل إصدار إنتاجي.
- يجب دعم إعدادات مختلفة لقنوات Development وQA وRelease عند وجود سبب موثق، مع منع اختلافات خفية بين البناءات.

## 6. اكتشاف SDK واختيار المسار

### 6.1 ترتيب مصادر المسار

يجب أن تكون الأولوية واضحة وقابلة للتفسير، على سبيل المثال:

1. مسار صريح محفوظ في إعدادات GPlatform للمستخدم أو المشروع.
2. متغير البيئة `ANDROID_HOME` بوصفه مرجع SDK موصى به في توثيق Android.
3. `ANDROID_SDK_ROOT` للتوافق مع البيئات القديمة، مع كشف التعارض إن اختلف عن ANDROID_HOME.
4. مسارات Android Studio القياسية حسب نظام التشغيل، كاقتراح فقط لا كحقيقة مضمونة.

لا تستخدم `PATH` وحده لتحديد جذر SDK؛ وجود `adb` في PATH لا يثبت أن بقية الحزم موجودة أو أن المسار ينتمي إلى SDK واحد متسق.

إذا كانت المتغيرات تشير إلى مسارين مختلفين، لا تختَر أحدهما بصمت. اعرض التعارض واطلب الاختيار أو استخدم إعداداً صريحاً سبق للمستخدم تأكيده.

### 6.2 التحقق من الجذر

تحقق من مجموعة أدلة، لا من وجود مجلد فقط:

- مجلدات معروفة مثل `platforms` و`build-tools` و`platform-tools` أو `cmdline-tools`.
- metadata صالحة للحزم المكتشفة.
- صلاحية قراءة الملفات وتنفيذ الأدوات المطلوبة.
- توافق مسار الأدوات مع جذر SDK نفسه.
- عدم وجود symlink أو مسار غير صالح يؤدي إلى خروج غير متوقع عن حدود المجلد المسموح به.

لا تفرض وجود جميع المكونات في كل حالة. قد يكون SDK صالحاً لبناء Java/Kotlin دون Emulator، وقد يكون SDK ناقص Platform-Tools صالحاً للبناء لكنه غير صالح للنشر عبر ADB.

### 6.3 عقد نتيجة الاكتشاف

ينبغي أن يقدم resolver نتيجة typed، على سبيل المثال:

```json
{
  "schemaVersion": 1,
  "sdkRoot": "<resolved-sdk-root>",
  "host": {
    "os": "windows|macos|linux",
    "architecture": "x64|arm64"
  },
  "packages": [
    {
      "kind": "platform",
      "packageId": "platforms;android-<API>",
      "version": "<resolved-version>",
      "path": "<absolute-path>",
      "status": "installed"
    },
    {
      "kind": "build-tools",
      "packageId": "build-tools;<VERSION>",
      "version": "<resolved-version>",
      "path": "<absolute-path>",
      "status": "installed"
    }
  ],
  "capabilities": {
    "compile": true,
    "package": true,
    "adb": true,
    "emulator": false
  },
  "licenses": {
    "status": "accepted|missing|unknown"
  },
  "diagnostics": []
}
```

هذا نموذج توضيحي للعقد وليس ملفاً جاهزاً ينسخ بمسارات فعلية. يجب ألا تسجل مسارات المستخدم في ملفات المشروع المرفوعة إلى Git. التقرير المحلي قد يحتوي المسارات الكاملة مع تقييد مشاركته.

## 7. إدارة الحزم والتثبيت والتراخيص

### 7.1 مبدأ إدارة الحزم

أنشئ واجهة داخلية مستقلة عن أداة Android الرسمية:

- `listAvailablePackages()`
- `listInstalledPackages()`
- `planInstall(packageIds)`
- `install(packageIds, userApproval)`
- `remove(packageIds, userApproval)`
- `checkLicenses()`
- `verifyPackage(packageId)`

يجب أن تتعامل الواجهة مع اختلافات CLI بين إصدارات Android Command-Line Tools. لا تنفذ تركيب أوامر نصية من مدخلات غير موثوقة؛ مرر arguments منفصلة إلى عملية فرعية، وحدد timeout، وحد أقصى لحجم المخرجات، وأوقف العملية بأمان عند الإلغاء.

### 7.2 خطة تثبيت قابلة للمراجعة

قبل التثبيت اعرض:

- الحزم المطلوبة وأسباب الحاجة إليها.
- الحزم الموجودة والإصدارات التي ستبقى.
- الحزم الناقصة أو غير المتوافقة.
- حجم التنزيل التقديري إن أمكن الحصول عليه بثقة.
- أي إزالة أو تحديث مقترح.
- التراخيص التي سيطلب قبولها.
- ما إذا كان التثبيت يؤثر على مشاريع أخرى تشترك في SDK نفسه.

لا تحدث كل شيء افتراضياً. استخدم تثبيتاً محدداً للإصدارات والحزم المطلوبة فقط.

### 7.3 قبول التراخيص

- لا تقبل التراخيص آلياً نيابة عن المستخدم.
- في واجهة رسومية، اعرض نص الترخيص أو الرابط الرسمي وحالة الموافقة وفق الإمكانات المتاحة.
- في CI، يجب أن تكون الموافقة قد تمت عبر إجراء مؤسسي مشروع ومسبق، لا عبر تجاوز تفاعلي مخفي.
- افصل حالة الترخيص عن حالة وجود الحزمة.
- لا تضع ملفات تراخيص SDK أو سجلات قبولها ضمن Git إذا كانت خاصة ببيئة المستخدم.

### 7.4 تثبيت CLI نموذجي

قد تختلف واجهة الأوامر باختلاف نسخة Command-Line Tools. الأوامر التالية توضيحية، ويجب أولاً اكتشاف الأداة المدعومة وإصدارها:

```bash
# مثال لعرض الحزم في الإصدارات التي تدعم sdkmanager
sdkmanager --list

# مثال لتثبيت منصة وأدوات بناء وأدوات أجهزة محددة
sdkmanager "platforms;android-<API>" \
           "build-tools;<VERSION>" \
           "platform-tools" \
           "cmdline-tools;<VERSION>"

# مثال لقبول التراخيص في بيئة تفاعلية/مصرح بها
sdkmanager --licenses
```

إذا كان الإصدار المكتشف يعتمد Android CLI بدلاً من sdkmanager، استخدم أوامر Android CLI المطابقة لذلك الإصدار، ولا تنفذ أمثلة sdkmanager أعلاه دون فحص. لا تضع رقم API أو Build Tools تخميناً داخل الكود؛ استخرجه من إصدار المشروع المعتمد.

## 8. ربط SDK بمشروع Gradle الذي يولده GPlatform

### 8.1 مصدر الحقيقة

يجب أن يحدد Android Export Profile إصدارات المشروع المعتمدة، ويولد منها ملفات Gradle. لا تكتب نسخ SDK في أكثر من مكان يدوياً.

ملفات المشروع المعتادة:

- `settings.gradle(.kts)`
- `build.gradle(.kts)`
- `gradle/libs.versions.toml` عند اعتماد Version Catalog
- `gradle/wrapper/gradle-wrapper.properties`
- `gradle.properties`
- `local.properties` محلياً فقط، عند الحاجة لمسار SDK
- `app/build.gradle(.kts)`

مثال توضيحي لقيم Android داخل Gradle:

```kotlin
android {
    namespace = "com.example.game"
    compileSdk = <COMPILE_SDK_API>

    defaultConfig {
        applicationId = "com.example.game"
        minSdk = <MIN_SUPPORTED_API>
        targetSdk = <TARGET_API>
    }
}
```

هذه placeholders وليست قيماً صالحة للترجمة حتى تستبدل بقيم موثقة ومتحقق منها.

### 8.2 local.properties

قد يحتوي `local.properties` على `sdk.dir` بمسار الجهاز المحلي. يجب:

- توليده محلياً أو ترك Android Studio/Gradle ينشئه عند الحاجة.
- إضافته إلى ignore المناسب.
- عدم تضمين مسار جهاز المطور في قالب مشترك.
- عدم استعماله كمصدر وحيد للحقيقة إذا كان GPlatform يدير أكثر من Toolchain.
- التحقق من أن المسار لا يتعارض مع SDK snapshot الذي اختاره GPlatform.

### 8.3 Gradle Offline وCache

- دعم البناء دون اتصال عندما تكون كل dependencies والحزم المطلوبة مخزنة مسبقاً.
- التمييز بين SDK package cache وGradle dependency cache.
- لا تدّعِ أن Gradle Offline سيقوم بتنزيل حزمة SDK ناقصة.
- أعطِ رسالة واضحة عند فشل تنزيل SDK أو dependency بسبب الشبكة أو proxy.
- لا تشارك cache بين إصدارات متعارضة دون آلية تحقق.

## 9. التكامل مع بنية GPlatform ومستوياتها

### 9.1 Level 2: AssetCooking وAndroid Exporter وToolchain

هذا هو المالك المباشر لتكامل SDK.

مسؤولياته:

1. استقبال Android Export Profile.
2. تحديد متطلبات SDK التي يحتاجها قالب المشروع المختار.
3. استدعاء SDK Resolver وإدارة الحزم.
4. إنشاء Toolchain Snapshot موحد مع JDK وGradle/AGP وNDK وCMake.
5. توليد مشروع Android الذي يستهلك SDK.
6. تشغيل Gradle Wrapper وجمع المخرجات.
7. فحص APK/AAB والتأكد من package ID وABI والتوقيع والمكونات المطلوبة.
8. إنتاج Export Report يوضح SDK Platform وBuild Tools وإصدارات الأدوات التي استخدمت.

يجب ألا يعتمد Level 2 على تفاصيل تنفيذ Level 5 أو Level 6. يستهلك runtime artifacts وواجهات عامة وmanifest إصدارياً.

### 9.2 Level 5: Rendering وVulkan وOpenGL ES وShader Pipeline

تأثير SDK هنا غير مباشر لكنه مهم:

- Android Platform headers وواجهات Java/Kotlin مطلوبة لطبقة التطبيق/الربط، بينما Vulkan headers وأدوات NDK ترتبط غالباً بالـ NDK وليس SDK Platform.
- SDK Platform يحدد واجهات Android التي يمكن استدعاؤها من طبقة Java/Kotlin.
- Build Tools وGradle يعبئان مكتبات renderer وملفات shader والأصول في APK/AAB.
- يجب ألا يفسر وجود Vulkan في SDK على أنه ضمان لتوفر Vulkan على الجهاز.
- يجب إجراء capability detection وقت التشغيل عبر واجهات النظام والتحقق من خصائص الجهاز والامتدادات، ثم اختيار Vulkan أو OpenGL ES وفق سياسة runtime.
- يجب اختبار minSdk وواجهات السطح والنوافذ ودورة الحياة مع إصدارات Android المدعومة.
- يجب اختبار shader variants وasset packaging في بناء Android فعلي، لا الاكتفاء بترجمة desktop shaders.

### 9.3 Level 6: AndroidGameRuntime وGameActivity

- SDK Platform يوفر APIs اللازمة لترجمة طبقة Android المضيفة.
- Platform-Tools/ADB يتيحان نشر التطبيق وجمع Logcat واختبار دورة الحياة.
- SDK لا يوفر وحده GameActivity runtime؛ يجب إدارة GameActivity dependency بشكل مستقل ومثبت الإصدار.
- يجب أن يربط المشروع Activity وNative library وCMake/NDK وManifest وفق عقد واضح.
- اختبر إنشاء/تغيير/تدمير Surface، الإيقاف والاستئناف، فقدان التركيز، تدوير الشاشة عند دعمه، انقطاع التطبيق، واستعادة حالة اللعبة.
- لا تجعل ADB أو SDK جزءاً من runtime الذي يوزع للاعب النهائي.

### 9.4 Level 7: Audio

- SDK APIs قد تتيح طبقة Android Java/Kotlin المساعدة للصوت أو إدارة دورة حياة الأجهزة.
- التنفيذ الصوتي native يعتمد غالباً على NDK وواجهات صوت Android المناسبة، لا على SDK Build Tools.
- Build system يضمن تضمين مكتبات الصوت لكل ABI.
- استخدم ADB/Logcat لجمع أخطاء audio focus وdevice routing عند الاختبار.
- يجب اختبار الانتقال بين التطبيقات، المكالمات/المقاطعات، سماعات Bluetooth، وتغير أجهزة الإخراج على أجهزة حقيقية.

### 9.5 Level 10: Android Export UI

تعرض الواجهة للمستخدم:

- SDK Root المكتشف مع إمكانية اختيار مسار آخر.
- حالة كل حزمة: Installed / Missing / Incompatible / License required / Optional.
- متطلبات المشروع المحدد، لا قائمة عشوائية بكل ما يمكن تثبيته.
- زر فحص وإعادة فحص.
- خطة التثبيت قبل الموافقة.
- تقدم التنزيل والتثبيت مع إلغاء آمن.
- سجل التشخيص دون أسرار.
- اختيار جهاز ADB أو Emulator عند توفره.
- عدم السماح ببدء Build/Deploy إذا كانت المتطلبات الأساسية غير متحققة.

يجب أن تعتمد الواجهة على Toolchain service في Level 2، لا أن تنفذ اكتشاف SDK أو تشغيل أوامر النظام بنفسها.

### 9.6 Android Studio

- SDK Manager داخل Android Studio واجهة إدارة بديلة لنفس SDK المثبت خارج المستودع.
- عند تغيير SDK من Android Studio، يجب أن يعيد GPlatform الفحص قبل البناء التالي.
- لا تنشئ GPlatform SDK ثانياً دون حاجة؛ يمكن أن يستخدم المسار نفسه الذي يختاره Android Studio.
- إذا اختلف SDK الذي يراه Android Studio عن SDK الذي يستخدمه Gradle/Exporter، أظهر المسارين بوضوح.
- لا تعتمد على نافذة IDE أو إعداداته لتحديد Toolchain في CI.

## 10. دورة حياة SDK داخل عملية التصدير

التدفق الإنتاجي المقترح:

1. المستخدم يختار Android Export Profile.
2. Level 2 يقرأ متطلبات القالب والإصدارات المقفلة.
3. SDK Resolver يكتشف SDK ويقرأ metadata.
4. Compatibility Validator يتحقق من الحزم والتراخيص والتوافق.
5. إذا وجدت نواقص، تعرض خطة قابلة للمراجعة. لا يبدأ البناء.
6. بعد موافقة المستخدم وتثبيت الحزم، يعاد الاكتشاف والتحقق من الصفر.
7. ينشأ immutable Toolchain Snapshot.
8. Asset Cooker يجهز الأصول والاعتماديات.
9. Exporter يولد Gradle project وManifest وCMake configuration.
10. Gradle Wrapper يبني باستخدام SDK المحدد.
11. Artifact Validator يفحص APK/AAB وبيانات الحزمة والتوقيع والـ ABIs.
12. إذا كان النشر مطلوباً، يكتشف ADB الأجهزة ويطلب اختياراً واضحاً عند تعددها.
13. ينشر APK، يشغل Activity، يجمع Logcat ونتيجة Smoke Test.
14. يصدر تقريراً يضم ما نجح وما لم يختبر، مع الإصدارات والبصمات اللازمة لإعادة الإنتاج.

يجب أن تكون كل مرحلة قابلة للتشخيص والإلغاء، وأن تكتب نتائجها في سجل عملية مرتبط بمعرف Export Job.

## 11. الأمن وسلامة بيئة المطور

- لا تنفذ أدوات من SDK عبر shell string مركب من مدخلات المستخدم.
- استخدم مسار executable موثوقاً مكتشفاً، وarguments منفصلة، وworking directory مضبوطاً.
- افحص صلاحيات الكتابة قبل التثبيت أو التحديث.
- لا تسمح بمسار SDK داخل مجلد مشروع غير موثوق أن ينفذ أدوات تلقائياً دون تحذير.
- لا ترفع `local.properties` أو مفاتيح التوقيع أو ملفات keystore أو tokens أو بيانات ADB الحساسة.
- نظف متغيرات البيئة الحساسة من سجلات العمليات.
- حدد timeouts وقيود حجم stdout/stderr وأوقف subprocess عند إلغاء المستخدم.
- لا تحذف حزم SDK أو cache تلقائياً لتوفير مساحة.
- تحقق من المسار النهائي بعد حل symlinks لتجنب path traversal.
- لا تقبل metadata غير سليمة أو package IDs غير متوقعة.
- سجل إصدارات الحزم ومصادرها، ولا تسجل أسرار المستخدم.
- تعامل مع تنزيلات الحزم باعتبارها سلسلة توريد برمجية: استخدم مصادر Android الرسمية، وتحقق من metadata والتوقيعات التي توفرها آلية التوزيع، واحتفظ بسجل للحزم.

## 12. الأداء والاعتمادية وإعادة الإنتاج

- افصل فحص المسارات والـ metadata عن فحص صحة تشغيل الأدوات.
- استخدم cache لنتيجة الاكتشاف مع invalidation عند تغيير SDK path أو package metadata أو tool executable.
- لا تعتمد على cache قديم لتقرير أن الحزمة ما زالت مثبتة.
- اجعل الفحص سريعاً في فتح المشروع، واجعل الفحص العميق عند بدء التصدير أو بطلب المستخدم.
- لا تعِد تنزيل حزم موجودة وصالحة.
- لا تشغل عدة عمليات تثبيت متزامنة على SDK root نفسه.
- استخدم lock محلياً لعمليات تعديل SDK لمنع race conditions.
- خزّن بصمة snapshot مع Export Report حتى يمكن مقارنة بناءين.
- اجعل build reproducibility تعتمد على إصدارات الأدوات والاعتماديات ومصادر الأصول، لا على المسار المطلق لجهاز المطور.
- وفر تشخيصاً عند اختلاف SDK بين Android Studio وGradle وGPlatform.

## 13. الاختبارات المطلوبة

### 13.1 Unit Tests

اختبر:

- تحليل `source.properties` وبيانات الحزم الصحيحة والناقصة والتالفة.
- اكتشاف Platform API وBuild Tools وPlatform-Tools.
- اختلاف Windows/macOS/Linux وأسماء الملفات.
- متغيرات البيئة المتعارضة.
- المسارات غير الموجودة والمجلدات الفرعية الخاطئة.
- الإصدارات ذات suffix أو preview.
- التراخيص المقبولة والمفقودة وغير المعروفة.
- تحليل مخرجات package manager وإصدارات CLI المختلفة.
- cache invalidation وSDK snapshot immutability.
- subprocess timeout والإلغاء ومخرجات الخطأ الكبيرة.

### 13.2 Integration Tests

باستخدام SDK حقيقي في بيئة اختبار معزولة:

- اكتشاف SDK root مثبت فعلياً.
- التحقق من منصة compileSdk المختارة.
- التحقق من وجود Build Tools المحددة.
- تشغيل Gradle build لمشروع Android تجريبي.
- تحليل APK الناتج والتحقق من package ID.
- فحص توقيع APK وzip alignment.
- بناء المشروع من CLI دون فتح Android Studio.
- التحقق من أن المشروع لا يعتمد على مسار SDK ثابت داخل Git.

### 13.3 Device Tests

- ADB يكتشف جهازاً واحداً ويحدد serial الصحيح.
- اختبار تعدد الأجهزة دون تثبيت على جهاز خاطئ.
- تثبيت وتشغيل وإيقاف التطبيق.
- جمع Logcat عند نجاح وفشل التشغيل.
- اختبار جهاز arm64 فعلي.
- اختبار GPU/Vulkan وOpenGL ES على أجهزة تدعم كل مسار.
- اختبار lifecycle وAudio وAsset loading.
- اختبار API levels المختلفة ضمن مصفوفة الدعم.

لا تعتبر اختبارات المحاكي بديلاً عن اختبارات الأجهزة الحقيقية في الرسوميات والصوت والأداء.

## 14. معايير القبول الإنتاجية

لا يعد Android SDK Integration مكتملاً حتى تتحقق الشروط التالية:

- [ ] يوجد SDK Resolver حقيقي داخل Level 2 Toolchain.
- [ ] يدعم تحديد SDK Root صراحة واكتشافه من الإعدادات والبيئة.
- [ ] يكتشف التعارض بين ANDROID_HOME وANDROID_SDK_ROOT ولا يخفيه.
- [ ] يقرأ إصدارات الحزم من metadata ولا يعتمد على أسماء المجلدات وحدها.
- [ ] يميز الحزم المطلوبة للبناء عن الاختيارية للنشر/المحاكاة.
- [ ] يتحقق من compileSdk وBuild Tools المتوافقين مع مشروع Gradle.
- [ ] يفصل SDK عن NDK وCMake وJDK وGradle وAndroid Studio.
- [ ] يراعي انتقال Android CLI وعدم افتراض استمرار sdkmanager كواجهة وحيدة.
- [ ] يعرض خطة التثبيت ولا يغير الجهاز دون موافقة.
- [ ] لا يحفظ مسارات SDK الشخصية في Git.
- [ ] ينتج Toolchain Snapshot وتقريراً قابلاً للتشخيص.
- [ ] يبني مشروعاً مولداً من Gradle Wrapper دون فتح Android Studio.
- [ ] يتحقق من APK/AAB بعد البناء ولا يكتفي برمز خروج Gradle.
- [ ] ينجح اختبار ADB على جهاز محدد مع معالجة تعدد الأجهزة.
- [ ] توجد Unit وIntegration Tests موثقة بنتائج فعلية.
- [ ] توجد اختبارات أجهزة حقيقية لمسارات runtime/graphics/audio قبل إعلان دعمها.
- [ ] لا يتم تشغيل GitHub Workflows يدوياً ضمن تنفيذ المهمة.

## 15. خطة تنفيذ مرحلية

### المرحلة A: الجرد والعقود

- فحص بنية Android Toolchain الحالية.
- تحديد أي SDK resolver موجود فعلاً، ومنع إنشاء تنفيذ موازٍ.
- تعريف AndroidSdkRequirements وAndroidSdkPackage وAndroidSdkSnapshot وAndroidSdkDiagnostic.
- تعريف مصدر حقيقة لإصدارات المشروع.

**بوابة القبول:** عقود واضحة واختبارات تحليل metadata.

### المرحلة B: Resolver وValidator

- تنفيذ اكتشاف الجذر.
- تنفيذ package inventory.
- تنفيذ التحقق من platform/build-tools/platform-tools.
- تنفيذ التحقق من التراخيص.
- تنفيذ توافق الإصدارات.
- إنشاء تقرير تشخيصي.

**بوابة القبول:** اجتياز اختبارات SDK الوهمي والـ SDK الحقيقي.

### المرحلة C: Package Manager

- اكتشاف CLI المدعوم.
- إضافة adapter للإصدارات القديمة/الجديدة عند الحاجة.
- عرض خطة تثبيت.
- تنفيذ التثبيت فقط بعد موافقة المستخدم.
- معالجة الإلغاء والأخطاء والشبكة والتراخيص.

**بوابة القبول:** لا توجد عمليات تعديل صامتة، وكل نتيجة تثبيت يعقبها فحص مستقل.

### المرحلة D: Gradle/Exporter Integration

- ربط متطلبات القالب بالـ SDK snapshot.
- توليد Gradle project دون مسارات ثابتة.
- تنفيذ build عبر Gradle Wrapper.
- فحص APK/AAB وإنتاج Export Report.

**بوابة القبول:** بناء تجريبي حقيقي من CLI في بيئة نظيفة.

### المرحلة E: ADB وواجهة Level 10

- اكتشاف الأجهزة وعرضها.
- تحديد serial قبل النشر.
- Install/Launch/Logcat.
- ربط حالات SDK UI مع خدمة Level 2.
- توفير diagnostics قابلة للنسخ والتصدير.

**بوابة القبول:** نشر وتشغيل تطبيق تجريبي على جهاز Android فعلي.

### المرحلة F: Production Hardening

- مصفوفة Windows/macOS/Linux.
- مصفوفة API levels وABIs.
- فحص الأمن والتراخيص.
- اختبارات عدم الاتصال وإعادة الإنتاج.
- توثيق الإصدارات المدعومة وسياسة التحديث.

**بوابة القبول:** اجتياز جميع بوابات القبول دون ادعاء دعم منصة لم تختبر.

## 16. قرارات يجب تثبيتها قبل التنفيذ

1. قائمة API levels المدعومة لكل قناة Release.
2. compileSdk وtargetSdk وminSdk لكل Android Export Profile.
3. إصدار Build Tools الذي يتوافق مع AGP المعتمد.
4. إصدارات Command-Line Tools التي يجري اختبارها، مع adapter للأداة الجديدة والقديمة عند الحاجة.
5. سياسة تثبيت الحزم: SDK Manager داخل Android Studio، أو CLI، أو كلاهما عبر abstraction موحد.
6. هل Emulator مطلوب في محطة المطور فقط أم في بيئة QA أيضاً؟
7. قائمة ABIs المستهدفة، مع اختبار الأجهزة الفعلية.
8. سياسة قبول تراخيص SDK في محطات المطور وCI.
9. سياسة تحديث SDK ومنع التحديثات غير المتوافقة.
10. الحد الأدنى من التشخيصات التي يجب تضمينها في Export Report.

لا ينبغي تثبيت أرقام إصدار مستقبلية أو افتراض أن أحدث إصدار هو الأنسب. يجب مراجعة توافق Android Gradle Plugin وGradle وJDK وSDK Build Tools عند اعتماد كل baseline، وتحديثه من مصدر حقيقة واحد.

## 17. مراجع Android الرسمية

- [Android SDK overview and command-line tools](https://developer.android.com/tools)
- [SDK Manager and package management](https://developer.android.com/tools/sdkmanager)
- [Update Android Studio and SDK tools](https://developer.android.com/studio/intro/update)
- [Android SDK Build Tools](https://developer.android.com/tools/releases/build-tools)
- [Android Platform-Tools](https://developer.android.com/tools/releases/platform-tools)
- [Android Emulator](https://developer.android.com/studio/run/emulator)

يجب مراجعة هذه الصفحات عند تحديث baseline؛ أسماء الحزم وأوامر الإدارة ودعم الإصدارات تتغير بمرور الوقت.

## 18. الخلاصة التنفيذية

Android SDK هو طبقة واجهات وأدوات المنصة التي تجعل مشروع Android قابلاً للترجمة والتغليف والتثبيت والتشخيص. لكنه لا يمثل Android Studio، ولا NDK، ولا Gradle، ولا runtime اللعبة.

التنفيذ الاحترافي في GPlatform يعني أن Level 2 يمتلك خدمة اكتشاف وإدارة وتحقق واضحة، وأن بقية المستويات تستهلك نتائجها عبر عقود ثابتة. كما يعني أن البناء قابل للتكرار من CLI، وأن أدوات الأجهزة اختيارية ومفصولة عن متطلبات البناء، وأن أي تغيير في SDK ظاهر وموافق عليه وقابل للتشخيص.

**لا تعلن أن دعم Android أصبح إنتاجياً لمجرد اكتشاف SDK أو نجاح Gradle.** الإعلان يتطلب بناء artifact والتحقق منه ثم تثبيته وتشغيله واختبار runtime والرسوميات والصوت على أجهزة فعلية ضمن مصفوفة الدعم المعلنة.
