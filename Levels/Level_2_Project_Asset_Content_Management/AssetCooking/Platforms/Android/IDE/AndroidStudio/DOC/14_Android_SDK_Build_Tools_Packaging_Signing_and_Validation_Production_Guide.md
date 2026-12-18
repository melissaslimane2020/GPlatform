# Android SDK Build Tools: التكامل الإنتاجي الشامل للتعبئة والتوقيع والتحقق في GPlatform

> **العنصر:** Android SDK Build Tools  
> **الدور:** تحويل مخرجات البناء إلى حزم Android سليمة، ومعالجة الموارد، ومحاذاة APK، وتوقيع APK والتحقق منه، وفحص artifacts قبل التسليم.  
> **الأهمية:** أساسي.  
> **المالك المعماري:** Level 2 Android Exporter / Packaging Pipeline / Artifact Validator.  
> **قاعدة التصميم:** Gradle وAGP هما المنسق الأساسي للبناء. SDK Build Tools توفر أدوات Android منخفضة المستوى التي يستدعيها AGP عادة. لا تنشئ GPlatform مسار تعبئة موازياً ينافس AGP إلا لحاجة موثقة واختبارات توافق صريحة.

---

## 1. الهدف وحدود المسؤولية

Android SDK Build Tools حزمة أدوات ضمن Android SDK، تثبت عادة تحت:

`<ANDROID_SDK_ROOT>/build-tools/<version>/`

وهي عنصر أساسي لبناء تطبيقات Android. من أدواتها المعروفة:

- **AAPT2:** ترجمة موارد Android وربطها في resource table.
- **apksigner:** توقيع APK والتحقق من صلاحية توقيعه.
- **zipalign:** محاذاة بيانات APK غير المضغوطة لتحسين الوصول إليها.
- **D8/R8:** تحويل bytecode إلى DEX وتقليل/تحسين الشيفرة ضمن مسار AGP، مع ملاحظة أن R8 يرتبط أيضاً بأدوات Android build الموزعة مع منظومة AGP.
- **aidl وملحقات أخرى:** بحسب إصدار الحزمة واحتياجات المشروع.

هذه الأدوات لا تمثل Android SDK كاملاً، ولا تحل محل Gradle أو AGP أو JDK أو NDK أو CMake أو Platform Tools.

الهدف في GPlatform هو إنتاج APK/AAB موثوقين وقابلين للتحقق والتوزيع، مع ضمان أن:
1. كل أداة مستخدمة معروفة الإصدار والمصدر.
2. الحزمة تحتوي ملفات اللعبة الصحيحة وبياناتها ومواردها.
3. التوقيع صحيح ومتوافق مع سياسة الإصدار.
4. لا تتسرب مفاتيح التوقيع أو الأسرار.
5. يجري التحقق من ABI والمكتبات الأصلية وELF alignment والـ Manifest والموارد.
6. يمكن إعادة بناء artifact وتتبع مصدره.
7. لا يعلن نجاح التصدير قبل اجتياز بوابات التحقق المطلوبة.

## 2. أين تقع Build Tools في سلسلة البناء؟

المسار المعتاد:

    GPlatform Export Request
             |
             v
    Level 2 Android Exporter
             |
             v
    Generated Android Gradle Project
             |
             v
    Gradle Wrapper + JDK
             |
             v
    Android Gradle Plugin (AGP)
             |
             +--> SDK Platforms / android.jar
             +--> SDK Build Tools
             |      +--> AAPT2 resources
             |      +--> D8/R8 dexing and shrinking
             |      +--> packaging / alignment / signing integration
             |
             +--> NDK + CMake native build
             +--> dependency resolution (AAR/JAR/Prefab)
             |
             v
    APK / AAB build artifacts
             |
             v
    Level 2 Artifact Validation
             |
             +--> manifest/resources/assets checks
             +--> ABI/native libraries checks
             +--> alignment and page-size checks
             +--> signature and certificate checks
             +--> package metadata and hashes
             |
             v
    Debug delivery / Release candidate / Store upload

AGP يستدعي أدوات Build Tools ضمن مهام البناء. لذلك لا ينبغي عادة أن يشغل Exporter أو UI أو Level 5 أدوات AAPT2 أو D8 أو zipalign يدوياً خارج pipeline الخاص بـ Gradle.

## 3. التمييز بين عناصر Android المتشابهة

| العنصر | وظيفته | ما لا يقوم به |
|---|---|---|
| Android SDK Build Tools | أدوات معالجة الموارد والـ bytecode والحزم والتوقيع | لا يدير مشروع Gradle بالكامل |
| Android SDK Platform | android.jar وواجهات API الخاصة بإصدار Android | لا يوفر كل أدوات التعبئة |
| Platform Tools | adb وأدوات اتصال الأجهزة | لا يبني APK |
| Gradle | تنسيق المهام والاعتماديات والبناء | لا يعرّف وحده قواعد Android |
| AGP | يضيف مهام Android والـ variants والـ packaging | لا يستبدل NDK/CMake |
| JDK | يشغّل Gradle وAGP وأدوات Java | لا ينفذ Android Runtime على الهاتف |
| NDK | compiler/linker ومكتبات native | لا يوقع APK |
| CMake | يصف وينسق بناء native targets | لا يعالج Android resources |
| bundletool | يتعامل مع AAB ويولد APK sets للاختبار والتوزيع | ليس بديلاً عن AGP في البناء المعتاد |
| apksigner | يوقع APK ويتحقق من التوقيع | لا يوقع AAB |
| jarsigner | يوقع ملفات JAR، ويستخدم لتوقيع AAB وفق مسار Android | لا يقوم مقام apksigner لـ APK |
| zipalign | يحاذي محتوى APK وفق متطلبات الأداء/التوافق | لا يوقع الحزمة ولا يثبت سلامة محتواها |

## 4. تثبيت Build Tools وإدارة SDK Manager

### 4.1 عبر Android Studio

من SDK Manager:
1. افتح SDK Tools.
2. فعّل Show Package Details عند الحاجة.
3. اختر إصدار Android SDK Build-Tools الذي تتطلبه سياسة المشروع.
4. تحقق من مسار SDK.
5. راجع Installed Packages وتأكد من تثبيت النسخة المحددة.
6. لا تثبت كل الإصدارات دون حاجة.

### 4.2 عبر sdkmanager

مثال تثبيت إصدار محدد:

    sdkmanager "build-tools;36.0.0"

هذا المثال توضيحي. لا تعتبر 36.0.0 الإصدار المطلوب تلقائياً لكل مشروع. يجب أن يطابق إصدار الحزمة ما يقرره AGP أو buildToolsVersion المعتمد في المشروع.

لعرض الحزم المتاحة والمثبتة:

    sdkmanager --list

قد تختلف طريقة تحديد sdkmanager ومسار SDK باختلاف نظام التشغيل. يجب أن يكتشف Level 2 المسار من إعدادات SDK أو إعدادات المشروع المسموح بها، ثم يتحقق من الملفات التنفيذية الفعلية.

### 4.3 مكان التثبيت

لا تضع Build Tools داخل Git أو مشروع اللعبة. يجب أن تبقى في SDK مستقلة خارج المستودع. ولا تنسخ executable إلى مجلد GPlatform لتجاوز إدارة الإصدارات.

## 5. اختيار الإصدار وربطه بـ AGP

AGP يحدد عادة إصدار Build Tools الافتراضي المناسب له. وفي المشاريع الحديثة لا تحتاج غالباً إلى ضبط `buildToolsVersion` يدوياً. إذا لم يوجد سبب واضح لاستخدام إصدار مختلف، اترك AGP يدير النسخة الافتراضية المتوافقة.

إذا احتاج المشروع إلى تثبيت الإصدار صراحة، استخدم Android DSL المدعوم لإصدار AGP المحدد:

    android {
        buildToolsVersion = "36.0.0"
    }

هذا مثال توضيحي وليس قراراً بتغيير baseline الخاص بـ GPlatform.

### سياسة الحوكمة

- سجل AGP version وBuild Tools revision معاً.
- لا تحدث Build Tools بمعزل عن AGP إلا بعد مراجعة release notes.
- لا تعتمد على مجلد SDK يحتوي عدة نسخ وتترك الاختيار عشوائياً.
- لا تستخدم latest في scripts الإنتاجية.
- افحص وجود الأدوات المطلوبة قبل بدء build.
- احتفظ بمصفوفة host OS/architecture إذا كانت بعض الأدوات تختلف حسب المضيف.
- اجعل Toolchain Lock هو مصدر الحقيقة، ولا تكرر أرقام النسخ في عدة ملفات متعارضة.

### Baseline الموثق في وثائق GPlatform

الوثائق السابقة تسجل AGP 9.4.0 وGradle 9.6 وJDK 17 وcompileSdk/targetSdk 36. لكنها لا تثبت أن Build Tools revision منفصلة قد اختبرت فعلياً أو ثبتت. لذلك لا تخترع رقماً باعتباره baseline. استخرج default revision من AGP المعتمد أو ثبّت revision صريحة بعد مراجعة التوافق واختبارها.

## 6. AAPT2: معالجة موارد Android

AAPT2 (Android Asset Packaging Tool 2) يترجم موارد Android ويربطها في صيغة ثنائية ملائمة للمنصة. تشمل الموارد:
- layouts وdrawables وmipmap.
- strings وcolors وstyles.
- XML resources.
- resource qualifiers حسب اللغة والكثافة والحجم والإصدار.
- resource table وملفات R/المراجع الناتجة حسب مسار AGP.

يعمل AAPT2 عادة في مرحلتين:

1. **Compile:** ترجمة ملفات الموارد بصورة منفصلة إلى نواتج وسيطة.
2. **Link:** ربط الموارد المترجمة وإنتاج resource table والبيانات المطلوبة للتطبيق.

الفصل يسمح بإعادة ترجمة الموارد التي تغيرت فقط، ويساعد على البناء incremental.

### علاقة AAPT2 بـ GPlatform Assets

لا يعني وجود ملفات textures أو models في مشروع اللعبة أنها Android resources. يجب التمييز بين:
- Android resources التي تدخل عبر res/ وتحتاج resource processing.
- Game assets التي تعبأ عادة ضمن assets/ أو ملفات/حزم runtime الخاصة باللعبة.
- Native libraries التي توضع تحت مسارات ABI المناسبة داخل الحزمة.
- shaders وpipelines التي قد تكون assets أو artifacts مخصصة حسب تصميم Renderer.

Level 2 AssetCooking مسؤول عن تحويل أصول اللعبة إلى الصيغة المناسبة، ثم يحدد طريقة تضمينها في Android package. AAPT2 لا يحل محل Asset Cooker ولا ينبغي إجباره على معالجة ملفات اللعبة الكبيرة كموارد Android دون مبرر.

### فحوص AAPT2

- عدم وجود resource name collisions.
- صحة resource qualifiers.
- عدم وجود references مفقودة.
- صحة XML والـ Manifest.
- عدم وجود موارد غير مستخدمة إلا وفق سياسة المشروع.
- تطابق موارد كل variant.
- عدم تحويل أخطاء الموارد إلى warnings مخفية.

استخدم AAPT2 الذي يديره AGP افتراضياً. إذا شغلت AAPT2 يدوياً للتشخيص، يجب استخدام النسخة المتوافقة مع مسار AGP، وعدم جعلها مسار الإنتاج الموازي.

## 7. D8 وR8: DEX وتحسين الشيفرة

### D8

D8 يحول Java bytecode إلى DEX الذي يستطيع Android Runtime التعامل معه. قد تتضمن العملية:
- desugaring لبعض ميزات Java.
- دمج class files.
- إنتاج classes.dex وملفات DEX إضافية عند الحاجة.
- التعامل مع حدود عدد المراجع وفق إعدادات المشروع.

### R8

R8 يختصر ويُحسن الشيفرة، وقد ينفذ shrinking وoptimization وobfuscation وفق إعدادات release. يجب إدارة قواعد keep بدقة للمكونات التي تعتمد على reflection أو JNI أو serialization أو أسماء classes ثابتة.

### أثر ذلك على GPlatform

- JNI bindings قد تتطلب قواعد keep صحيحة.
- GameActivity أو SDKs الخارجية قد تتطلب قواعد ProGuard/R8 منشورة من dependency.
- reflection-based serialization قد يتعطل إذا حذفت classes أو members.
- stack traces تصبح أصعب في القراءة بعد obfuscation ما لم تحفظ mapping files.
- Debug build يجب أن يبقى قابلاً للتصحيح.
- Release build يجب أن يختبر بعد shrinking/obfuscation، لا أن يكتفي ببناء ناجح.

### ضوابط الإنتاج

- استخدم قواعد keep محددة، لا تعطيل R8 بالكامل كحل دائم.
- احتفظ بملف mapping.txt لكل Release artifact.
- اربط mapping بالـ versionCode وartifact hash وbuild ID.
- خزّن mapping في مخزن آمن/مخصص للتشخيص، ولا تنشره عشوائياً.
- اختبر JNI وreflection بعد R8.
- لا تعتبر نجاح DEX compilation إثباتاً لصحة runtime.

## 8. APK وAAB: اختيار مخرجات التوزيع

### APK

APK حزمة قابلة للتثبيت مباشرة على جهاز Android. مناسبة للاختبار الداخلي والتوزيع المباشر والمسارات التي تتطلب APK.

### Android App Bundle (AAB)

AAB صيغة نشر تحتوي compiled code والموارد والبيانات اللازمة، وتؤجل توليد APKs المناسبة للأجهزة إلى Google Play أو bundletool. لا يمكن تثبيت AAB مباشرة باستخدام adb كأنها APK.

### سياسة GPlatform

- Debug APK للاختبار السريع.
- Release APK للتوزيع المباشر إذا كان هذا هو هدف المستخدم.
- Release AAB لمسار Google Play عند اعتماد هذا المسار.
- لا تنتج APK universal ضخماً دون حاجة.
- لا تعلن نجاح AAB بمجرد وجود الملف؛ تحقق من توقيعه ثم ولّد APK sets واختبر تثبيتها.

أوامر Gradle الشائعة (قد يختلف اسم module/task حسب القالب):

    ./gradlew :app:assembleDebug
    ./gradlew :app:assembleRelease
    ./gradlew :app:bundleRelease

لا تفترض أن اسم module هو app في كل مشروع GPlatform. يجب أن يعرف Exporter أسماء modules والـ variants من template metadata.

## 9. zipalign: محاذاة APK

zipalign أداة تحسين APK تضمن محاذاة البيانات غير المضغوطة وفق متطلبات الوصول. وهي مهمة في تسلسل تجهيز APK.

مثال فحص:

    zipalign -c -v 4 app-release.apk

مثال محاذاة ملف غير موقع:

    zipalign -v -p 4 app-unsigned.apk app-aligned.apk

ملاحظات مهمة:
- استخدم zipalign من Build Tools revision المعتمدة.
- لا تعدل APK بعد توقيعه؛ أي تعديل لاحق قد يبطل التوقيع.
- في المسار اليدوي، تتم المحاذاة قبل توقيع APK.
- عندما يتولى AGP عملية packaging، لا تضف خطوة zipalign يدوية فوقها دون سبب موثق.
- تحقق من متطلبات 16 KB page size للمكتبات native بشكل منفصل؛ لا تعتبر zipalign بقيمة 4 وحدها دليلاً على توافق ELF مع 16 KB.

## 10. apksigner: توقيع APK والتحقق منه

apksigner يوقع APK ويتحقق من أن توقيعه قابل للتحقق على إصدارات Android التي يستهدفها التطبيق. يجب أن تكون النسخة المستخدمة من Build Tools حديثة بما يكفي للميزات المطلوبة.

### الترتيب الصحيح في المسار اليدوي

1. إنشاء APK غير موقع.
2. تنفيذ zipalign.
3. توقيع APK باستخدام apksigner.
4. التحقق من التوقيع باستخدام apksigner verify.
5. فحص alignment ومحتوى الحزمة النهائية دون تعديلها.

مثال:

    apksigner sign \
      --ks /secure/path/release.jks \
      --ks-key-alias release \
      --out app-release.apk \
      app-aligned.apk

ثم:

    apksigner verify --verbose --print-certs app-release.apk

لا تمرر كلمات المرور في command line إذا كان ذلك سيجعلها ظاهرة في process list أو logs. استخدم آلية آمنة مدعومة مثل environment/secret provider أو ملفات مؤقتة ذات صلاحيات مقيدة، وراجع خيارات إصدار apksigner المعتمد.

### APK Signature Schemes

توجد مخططات توقيع متعددة مثل v1 وv2 وv3 وv4. اختيار المخطط والتوافق مع Android versions مسؤولية AGP/apksigner وسياسة minSdk والنشر. لا تفرض مخططاً يدوياً دون فهم تأثيره على الأجهزة المدعومة وآليات التحديث.

### التحقق من شهادة التوقيع

سجل:
- certificate SHA-256 fingerprint.
- signer identity/alias reference دون كشف السر.
- signature schemes الموجودة.
- package/application ID.
- versionCode/versionName.
- artifact hash.
- توقيت البناء ومصدره.

يجب مقارنة fingerprint مع Release Signing Policy، لا الاكتفاء برسالة أن التوقيع صالح.

## 11. توقيع AAB مختلف عن توقيع APK

**apksigner لا يوقع AAB.**

AAB يوقع عادة باستخدام jarsigner أو عبر Gradle/AGP signing configuration. أما APK فيستخدم apksigner.

هذا اختلاف جوهري يجب أن يعرفه Packaging Orchestrator:
- APK signing pipeline: zipalign ثم apksigner ثم verify.
- AAB signing pipeline: Gradle/AGP signing أو jarsigner، ثم فحص bundle والتوقيع، ثم bundletool لتوليد APK sets واختبارها.

لا تمرر AAB إلى apksigner ولا تفترض أن نجاح jarsigner يغني عن اختبار APKs الناتجة من AAB.

## 12. مفاتيح التوقيع وإدارة الأسرار

### Debug signing

- يمكن أن يستخدم debug keystore محلياً للاختبارات.
- لا تستخدم debug key لإصدار إنتاجي.
- لا تضع debug keystore الشخصي داخل Git.

### Release signing

- مفتاح Release أصل طويل الأمد؛ فقدانه قد يعطل تحديث التطبيق وفق نموذج التوزيع.
- لا تحفظ keystore أو passwords أو private key في المستودع.
- استخدم secret manager أو HSM/KMS أو خدمة توقيع مؤسسية عند توفرها.
- قيد الوصول إلى عملية التوقيع.
- افصل صلاحيات المطور عن صلاحيات Release.
- استخدم audit trail لكل عملية توقيع.
- خطط للنسخ الاحتياطي المشفر واستعادة المفاتيح.
- لا تطبع secrets أو command lines الحساسة في logs.
- لا تسمح لـ Export UI بإظهار كلمات المرور بعد إدخالها.

### Google Play App Signing

إذا كان النشر عبر Google Play App Signing، فميّز بين upload key الذي يستخدم لرفع الحزمة وapp signing key الذي يستخدمه Google Play لتوقيع APKs الموزعة. يجب أن يشرح GPlatform هذه العلاقة للمستخدم ولا يخلط بين الشهادتين.

### Gradle signing configuration

يمكن إعداد signingConfigs في Gradle، لكن لا تضع الأسرار literal في build.gradle(.kts). اقرأها من secret provider أو environment injected securely. يجب ألا تُكتب القيم الحساسة إلى generated project أو Build Report.

## 13. bundletool: اختبار AAB كما سيصل إلى الجهاز

bundletool يستخدم لإنشاء APK sets من AAB، ويمكنه اختيار splits المناسبة للجهاز.

مثال توليد APK set:

    bundletool build-apks \
      --bundle=app-release.aab \
      --output=app-release.apks

ثم التثبيت على جهاز:

    bundletool install-apks --apks=app-release.apks

يمكن استخدام device specification لتوليد APKs لجهاز/إعداد محدد. يجب أن يختبر GPlatform:
- الجهاز الفعلي أو مواصفاته.
- ABI.
- كثافة الشاشة.
- language/config splits.
- dynamic feature modules إن وجدت.
- install-time assets أو delivery mode إن وجدت.

لا تعتبر AAB سليمة لمجرد أن bundletool استطاع قراءة الملف. يجب تثبيت APK set وتشغيل اللعبة والتحقق من تحميل assets والـ native libraries.

## 14. فحص محتوى الحزم

يجب أن يفحص Artifact Validator ما يلي:

### 14.1 Manifest

- package/applicationId الصحيح.
- versionCode/versionName.
- minSdk/targetSdk.
- exported components.
- permissions.
- activities/services/providers.
- intent filters.
- hardware/software features.
- debuggable flag في Release.
- network security configuration.
- cleartext traffic policy.
- launch activity وGameActivity/Host configuration.

### 14.2 DEX وJava/Kotlin

- وجود DEX files المطلوبة.
- عدم وجود classes أو dependencies مفقودة.
- نجاح R8/D8.
- حفظ mapping files.
- قواعد keep الخاصة بـ JNI وreflection.

### 14.3 Assets

- وجود جميع ملفات اللعبة المطلوبة.
- عدم وجود assets صفرية أو تالفة.
- تطابق asset manifest مع الملفات الفعلية.
- صحة compression/streaming policy.
- عدم إدخال ملفات المصدر أو أدوات التطوير بالخطأ.
- اختبار تحميل assets من المسار الذي يستخدمه Runtime فعلياً.

### 14.4 Native libraries

- وجود المكتبات لكل ABI معلن.
- عدم خلط مكتبات ABI مختلفة.
- التحقق من dependencies والرموز المطلوبة.
- فحص ELF architecture.
- فحص 16 KB page-size compatibility لكل مكتبة native، بما فيها third-party.
- التأكد من عدم فقد shader compiler/runtime dependencies أو native audio backend.

### 14.5 التوقيع والمحاذاة

- APK signature valid.
- certificate fingerprint مطابق للسياسة.
- alignment صحيح.
- artifact لم يتغير بعد التوقيع.
- AAB signature valid وفق المسار المعتمد.
- APKs الناتجة من bundletool صالحة للتثبيت.

## 15. 16 KB page size وELF alignment

يجب عدم الخلط بين:
- ZIP alignment داخل APK.
- ELF segment alignment داخل المكتبة native.
- توافق التطبيق مع أجهزة تستخدم memory pages بحجم 16 KB.

هذه فحوص مستقلة. يجب أن:
1. تفحص كل shared object داخل الحزمة.
2. تشمل مكتبات GPlatform ومكتبات الأطراف الثالثة.
3. تتحقق من ELF LOAD segment alignment.
4. تتحقق من طريقة packaging/compression للمكتبات native.
5. تختبر على جهاز أو Emulator مناسب لـ 16 KB page size.
6. تمنع Release إذا فشلت مكتبة واحدة ضمن ABI مطلوب.

لا يكفي أن Build Tools حديثة أو أن zipalign انتهى بنجاح.

مرجع Android: https://developer.android.com/guide/practices/page-sizes

## 16. Build Tools Resolver داخل Level 2

يجب أن يوفر Level 2 خدمة مركزية لاكتشاف الأدوات والتحقق منها.

### مدخلات

- Android SDK root.
- Host OS/architecture.
- Build Tools revision المطلوبة.
- AGP version.
- build variant.
- artifact type: APK أو AAB.
- signing policy.
- ABI list.
- packaging policy.
- 16 KB validation policy.

### مخرجات

- SDK root resolved.
- Build Tools revision/path.
- paths وإصدارات AAPT2/apksigner/zipalign وغيرها.
- source of resolution.
- compatible/missing/incompatible status.
- required capabilities.
- diagnostics/remediation.
- validation report.

### حالات التوافق

- Compatible
- MissingPackage
- MissingExecutable
- RevisionMismatch
- UnsupportedHost
- SignatureToolTooOld
- InvalidSDKRoot
- PermissionDenied
- IntegrityCheckFailed
- ConflictingToolchainPolicy

لا تختزل كل الأعطال في رسالة Build Tools missing.

## 17. Packaging Orchestrator وتصميم المراحل

قسم عملية التعبئة إلى مراحل مستقلة قابلة للتدقيق:

1. **Preflight:** تحقق من SDK/JDK/AGP/Build Tools وملفات القالب.
2. **Gradle Build:** اطلب assemble أو bundle task من Wrapper.
3. **Artifact Discovery:** حدد الناتج من Gradle output metadata، لا من تخمين اسم الملف فقط.
4. **Structural Validation:** افحص ZIP/manifest/resources/DEX/assets/native libraries.
5. **Native Validation:** ABI وELF و16 KB.
6. **Alignment Validation:** تحقق من alignment حسب نوع artifact.
7. **Signing:** استخدم signing provider وفق Release Policy.
8. **Signature Verification:** افحص signature وcertificate fingerprint.
9. **Installability:** أنشئ APK set من AAB أو ثبت APK على جهاز الاختبار.
10. **Runtime Smoke Test:** ابدأ اللعبة وتحقق من تحميل المشهد والأصول والصوت.
11. **Provenance:** أنشئ manifest للـ artifact مع hashes وtoolchain metadata.
12. **Publish/Export:** سلّم artifact بعد اجتياز gates المطلوبة.

يجب أن تكون المراحل idempotent حيث أمكن، وأن تنتج سجلات واضحة، وألا تعيد توقيع ملف سبق توقيعه دون سبب.

## 18. تكامل Build Tools مع Gradle وAGP

- Gradle ينظم المهام والاعتماديات.
- AGP يعرّف Android variants وtasks وpackaging behavior.
- AGP يختار Build Tools المتوافقة ويستدعيها.
- Build Tools تنفذ وظائف محددة ضمن pipeline.
- Gradle outputs وAGP Artifacts APIs هي الطريقة المفضلة للحصول على المخرجات.
- لا تعتمد على أسماء internal tasks أو مسارات AGP الداخلية التي قد تتغير.
- لا تستخدم `afterEvaluate` أو internal AGP APIs لربط عمليات التحقق إذا توفرت APIs مستقرة.
- أضف custom validation tasks عبر واجهات Gradle/AGP العامة المدعومة.
- لا تنفذ zipalign أو apksigner مرة ثانية إذا كان AGP قد أنتج artifact موقعاً ومحاذى بالفعل، إلا ضمن مسار موثق يفحص الحالة أولاً.

## 19. التكامل مع بقية مستويات GPlatform

| المستوى/العنصر | علاقته بـ Build Tools | ما يجب أن يقدمه أو يستقبله |
|---|---|---|
| Level 2 AssetCooking | المالك الأساسي لتعبئة أصول اللعبة وتوليد Android project | asset manifest، formats، compression، package layout |
| Level 2 Android Exporter | ينسق Gradle/AGP وBuild Tools | build variant، artifact type، toolchain lock |
| Level 2 Signing/Packaging | يدير التوقيع والفحص والتسليم | signing policy، certificates، artifact validation |
| Android SDK | يوفر Build Tools وPlatform APIs | SDK root/revision |
| JDK | تشغل Gradle وAGP | JVM متوافقة |
| Gradle | يشغل مهام البناء والتعبئة | Wrapper/tasks/output metadata |
| AGP | يستدعي Build Tools ويحدد pipeline | variants/resources/packaging/signing |
| NDK/CMake | ينتجان المكتبات native | ABI libraries وsymbols |
| Level 5 Renderer | ينتج shaders/assets وnative renderer dependencies | shader bundles وVulkan/GLES libraries |
| Level 6 Runtime | يحدد Host/Activity وGameActivity وnative loading | manifest entries وnative library names وruntime assets |
| Level 7 Audio | ينتج backend ومكتبات الصوت | audio native libraries وassets |
| Level 10 Export UI | يعرض حالة البناء والتوقيع والتحقق | diagnostics وprogress وartifact paths |
| CI/Release | يبني ويوقع ويحتفظ بالمخرجات | secure secrets وprovenance وrelease gates |

### 19.1 Level 2 AssetCooking

Asset Cooker يقرر الصيغ المناسبة للعبة، مثل textures وmeshes وaudio وshader assets. ثم يقوم Android packaging بإدراجها ضمن هيكل التطبيق. لا تجعل AAPT2 مسؤولاً عن cooking أو ضغط أصول اللعبة المتخصصة.

### 19.2 Level 5 Rendering

يجب أن تتضمن الحزمة renderer libraries الصحيحة لكل ABI، وshader assets، وبيانات GPU المطلوبة. Build Tools لا تتحقق وحدها من صحة Vulkan pipeline أو دعم GPU. أضف runtime/device validation منفصلاً.

### 19.3 Level 6 Runtime

يجب التحقق من AndroidManifest وActivity/GameActivity وnative library loading وlifecycle configuration. قد تكون الحزمة موقعة وصحيحة بنيوياً لكنها تفشل عند بدء Native Host. لذلك يلزم smoke test على جهاز.

### 19.4 Level 7 Audio

يجب التحقق من وجود audio backend لكل ABI وملفات الصوت المطلوبة، ثم اختبار تشغيل الصوت بعد تثبيت artifact. توقيع الحزمة لا يثبت صحة audio initialization أو focus/resume behavior.

### 19.5 Level 10 Export UI

اعرض للمستخدم:
- Build Tools revision.
- artifact type وvariant.
- مراحل packaging.
- alignment result.
- signing result وcertificate fingerprint المختصر.
- ABI/native checks.
- 16 KB compatibility.
- installability/smoke test.
- artifact hash ومكانه.
- سبب الفشل وخطوات الإصلاح.

لا تعرض أسرار التوقيع أو private key أو passwords. لا تسمح للواجهة بتجاوز Release gates بصمت.

## 20. Security Model للتعبئة والتوقيع

- فصل Debug وRelease signing identities.
- تخزين المفاتيح في secret manager أو HSM/KMS عند توفرها.
- تقييد عملية التوقيع إلى خدمة أو runner موثوق.
- منع الأسرار من command line وlogs.
- حماية ملفات keystore المؤقتة بصلاحيات ضيقة.
- تنظيف الملفات المؤقتة بعد انتهاء العملية.
- عدم حفظ signing material في Gradle cache.
- عدم رفع mapping أو symbols أو secrets إلى مكان عام.
- توقيع artifacts من مصدر بناء موثوق.
- إنشاء provenance يربط المصدر والـ toolchain والـ certificate.
- مراجعة dependency integrity وplugin supply chain.
- تدوير upload keys وفق سياسة التوزيع، مع حفظ الاستمرارية والتوافق.

## 21. إعادة الإنتاج وArtifact Provenance

لكل artifact يجب أن يحفظ التقرير:

- project ID/export ID.
- source commit/revision.
- GPlatform exporter version.
- template version.
- Gradle/AGP/JDK versions.
- Android SDK Platform revision.
- Build Tools revision.
- NDK/CMake versions.
- ABI list.
- build variant.
- package/application ID.
- versionCode/versionName.
- signing certificate fingerprint.
- signature scheme details.
- artifact SHA-256.
- R8 mapping reference.
- validation results.
- device test results.
- timestamp وhost environment.

لا تضع private key أو password أو محتوى keystore في التقرير. الهدف هو إثبات سلسلة الإنتاج دون كشف أسرار.

## 22. الاختبارات المطلوبة

### 22.1 Tool discovery

- SDK root غير موجود.
- Build Tools revision غير مثبتة.
- أكثر من revision مثبتة.
- executable مفقود أو غير قابل للتشغيل.
- اختلاف host architecture.
- إصدار Build Tools غير متوافق مع policy.
- SDK path يحتوي مسافات وUnicode.
- فشل checksum/integrity إن كانت آلية التوزيع تتطلبه.

### 22.2 Packaging

- موارد Android صحيحة وخاطئة.
- resource collision.
- Manifest malformed.
- assets مفقودة.
- native library ناقصة لABI.
- DEX multidex عند الحاجة.
- Debug وRelease variants.
- APK وAAB.
- split APK generation.
- عدم تضمين ملفات التطوير غير المطلوبة.

### 22.3 Signing

- توقيع Debug.
- توقيع Release.
- certificate fingerprint متوقع.
- توقيع غير صالح.
- APK تغير بعد التوقيع.
- keystore مفقود أو غير قابل للفتح.
- alias غير صحيح.
- عدم ظهور secrets في logs.
- AAB signing باستخدام المسار الصحيح لا apksigner.
- اختبار تحديث تطبيق مثبت بنفس signing identity.

### 22.4 Device validation

- تثبيت APK.
- تثبيت APK set الناتج من AAB.
- تشغيل GameActivity/Host.
- تحميل مشهد 3D.
- تحميل assets.
- اختبار audio.
- suspend/resume.
- ABI/device compatibility.
- اختبار 16 KB page-size environment.
- التحقق من crash-free startup وruntime logs.

## 23. حالات فشل شائعة وتشخيصها

| العرض | السبب المحتمل | الإجراء |
|---|---|---|
| Build Tools package not found | SDK root خاطئ أو revision غير مثبتة | أعد حل SDK root وافحص sdkmanager |
| AAPT2 resource linking failed | resource/manifest/reference غير صحيح | افحص AAPT2 diagnostics وresource qualifiers |
| apksigner not found | revision ناقصة أو مسار SDK خاطئ | افحص build-tools/<revision> |
| APK signature invalid | تعديل APK بعد التوقيع أو signing configuration خاطئة | أعد بناء artifact ثم sign/verify |
| zipalign check failed | محاذاة غير صحيحة أو ترتيب خطوات خاطئ | أعد المحاذاة قبل التوقيع ضمن المسار اليدوي |
| AAB cannot be installed | محاولة تثبيت AAB مباشرة | استخدم bundletool لتوليد APK set |
| Native library missing | ABI packaging أو dependency ناقصة | افحص Gradle packaging وNDK outputs |
| JNI crash after R8 | قواعد keep غير كافية | راجع mapping وkeep rules |
| 16 KB incompatibility | ELF alignment أو packaging غير مناسب | افحص كل .so واختبر على 16 KB device |
| App installs but crashes on launch | Manifest/Host/native runtime issue | افحص Logcat وGameActivity/native loading |
| Wrong certificate | signing key/variant غير صحيح | قارن fingerprint مع Release Policy |
| APK too large | assets/ABI/resources غير مضبوطة | افحص APK Analyzer وsplits/asset delivery |

## 24. خارطة التنفيذ الإنتاجي

### المرحلة A: الجرد

- تحديد AGP/Gradle/SDK baseline الفعلي.
- اكتشاف Build Tools revision الافتراضية.
- حصر مهام AAPT2/D8/R8/zipalign/apksigner.
- تحديد APK/AAB variants المطلوبة.
- تحديد signing identities والسياسات.

**بوابة القبول:** Toolchain inventory موثق ولا توجد أرقام إصدارات مخمّنة.

### المرحلة B: Resolver

- اكتشاف SDK root.
- التحقق من Build Tools revision.
- التحقق من وجود الأدوات المطلوبة.
- تسجيل path/version/source.
- تشخيص تعارضات النسخ.
- عدم تثبيت أو تحديث الأدوات بصمت.

**بوابة القبول:** اختبارات missing/incompatible/valid ناجحة.

### المرحلة C: Gradle/AGP integration

- اعتماد AGP packaging pipeline.
- استخدام public Variant/Artifacts APIs للتحقق.
- تحديد artifact output metadata.
- ربط build variants بسياسة Export.
- إزالة أي تعبئة يدوية مكررة.

**بوابة القبول:** Gradle build قابل للتكرار عبر CLI دون Android Studio.

### المرحلة D: Signing

- فصل debug/release.
- secret provider.
- certificate fingerprint policy.
- APK/AAB signing routes الصحيحة.
- signature verification.
- audit trail.

**بوابة القبول:** لا أسرار في Git أو logs، وكل artifact موقع يمكن التحقق منه.

### المرحلة E: Artifact validation

- manifest/resources/assets.
- DEX and R8 mapping.
- ABI/native libraries.
- zip alignment.
- ELF 16 KB.
- package metadata/hash.
- bundletool APK set.

**بوابة القبول:** كل فحص يعطي pass/fail وdiagnostics قابلين للتدقيق.

### المرحلة F: Device and release

- تثبيت APK/APK set.
- تشغيل اللعبة الفعلية.
- اختبار Renderer وRuntime وAudio.
- فحص الأداء والاستقرار.
- اعتماد Release gate.

**بوابة القبول:** artifact يثبت ويشغل لعبة GPlatform فعلية على الأجهزة المستهدفة.

## 25. Definition of Done

- [ ] Build Tools revision محددة ومتوافقة مع AGP.
- [ ] SDK root قابل للاكتشاف دون مسارات شخصية hardcoded.
- [ ] الأدوات التنفيذية المطلوبة موجودة وقابلة للتشغيل.
- [ ] AGP هو المسار الافتراضي لمعالجة الموارد والتعبئة.
- [ ] AAPT2 resource pipeline خالٍ من أخطاء الموارد.
- [ ] D8/R8 يعملان مع قواعد JNI/reflection صحيحة.
- [ ] mapping files محفوظة ومربوطة بالـ artifact.
- [ ] APK alignment صحيح.
- [ ] APK موقع باستخدام apksigner عند الحاجة.
- [ ] AAB موقع باستخدام مسار AAB الصحيح.
- [ ] certificate fingerprint يطابق سياسة Release.
- [ ] لا أسرار أو keystores داخل Git أو logs.
- [ ] Manifest وpermissions وapplication ID مفحوصة.
- [ ] assets كاملة ومطابقة للـ asset manifest.
- [ ] كل ABI معلن يحتوي native libraries الصحيحة.
- [ ] ELF/16 KB checks ناجحة لكل المكتبات.
- [ ] AAB يمكن تحويله إلى APK set بواسطة bundletool.
- [ ] APK/APK set قابل للتثبيت على الأجهزة المستهدفة.
- [ ] لعبة ثلاثية الأبعاد فعلية تبدأ وتحمل مشهداً وتعمل.
- [ ] Runtime وRenderer وAudio اجتازت smoke tests.
- [ ] artifact hash وtoolchain provenance محفوظان.
- [ ] Release gate يمنع تسليم artifact عند فشل أي شرط إلزامي.

## 26. أخطاء هندسية يجب منعها

1. اعتبار Build Tools بديلاً عن Gradle أو AGP.
2. تثبيت أحدث revision دون مراجعة توافق AGP.
3. تشغيل AAPT2/D8/zipalign يدوياً بجانب AGP دون سبب.
4. تعديل APK بعد توقيعه.
5. استخدام apksigner لتوقيع AAB.
6. اعتبار AAB ملفاً قابلاً للتثبيت مباشرة.
7. تضمين keystore أو passwords في Git.
8. تسجيل أسرار التوقيع في logs أو command line.
9. اعتبار zipalign دليلاً على توافق ELF مع 16 KB.
10. نسيان mapping files بعد R8.
11. تجاهل JNI/reflection keep rules.
12. فحص ABI واحد فقط مع إعلان دعم عدة ABIs.
13. اعتبار نجاح packaging دليلاً على عمل اللعبة.
14. اعتبار توقيع صالح دليلاً على سلامة التطبيق وظيفياً.
15. ربط pipeline بمسارات AGP الداخلية غير المستقرة.
16. استخراج artifact من اسم ملف مفترض بدلاً من metadata.
17. تخطي device install/runtime smoke tests.
18. تخزين Build Tools binaries داخل مستودع GPlatform.

## 27. المراجع الرسمية

- [Android SDK command-line tools overview](https://developer.android.com/tools)
- [SDK Build Tools release notes](https://developer.android.com/tools/releases/build-tools)
- [AAPT2](https://developer.android.com/tools/aapt2)
- [Build Android apps from the command line](https://developer.android.com/build/building-cmdline)
- [Configure app signing](https://developer.android.com/studio/publish/app-signing)
- [apksigner reference](https://developer.android.com/tools/apksigner)
- [zipalign reference](https://developer.android.com/tools/zipalign)
- [bundletool](https://developer.android.com/tools/bundletool)
- [Android app bundles](https://developer.android.com/guide/app-bundle)
- [Support 16 KB page sizes](https://developer.android.com/guide/practices/page-sizes)

## 28. الخلاصة التنفيذية

Android SDK Build Tools هي مجموعة الأدوات الأساسية التي يعتمد عليها AGP لمعالجة موارد Android وتحويل الشيفرة إلى DEX وتجهيز الحزم ومحاذاة APK وتوقيعه والتحقق منه. لكن الإنتاجية لا تتحقق بمجرد تثبيت الحزمة أو إنتاج ملف APK.

في GPlatform، Level 2 هو المسؤول عن اكتشاف Build Tools وتثبيت سياسة نسخها وتنسيق Gradle/AGP والتعبئة والتوقيع والتحقق. Level 5 و6 و7 تقدم المكونات والأصول التي يجب أن تصل إلى الحزمة بصورة صحيحة، وLevel 10 يعرض حالة العملية ونتائجها.

يجب اعتماد AGP كمسار البناء والتعبئة الأساسي، وتجنب تنفيذ خطوات يدوية مكررة. يجب أن يميز النظام بين APK وAAB، وبين apksigner وjarsigner، وبين ZIP alignment وELF 16 KB compatibility، وأن يحمي مفاتيح التوقيع، وأن يتحقق من كل ABI وكل ملف native، ثم يثبت الحزمة ويشغل اللعبة فعلياً.

**لا يعد التكامل إنتاجياً حتى ينتج GPlatform APK/AAB موثق المصدر، سليم المحتوى، متوافقاً مع الأجهزة المستهدفة، موقعاً بشهادة صحيحة، قابلاً للتثبيت، وتعمل داخله لعبة ثلاثية الأبعاد فعلية.**
