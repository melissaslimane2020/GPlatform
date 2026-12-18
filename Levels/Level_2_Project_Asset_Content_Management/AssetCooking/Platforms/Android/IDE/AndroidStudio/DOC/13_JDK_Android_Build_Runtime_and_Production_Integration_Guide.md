# Java Development Kit (JDK): التكامل الإنتاجي الشامل مع Android وGPlatform

> **العنصر:** Java Development Kit (JDK)  
> **الدور الأساسي:** تشغيل Gradle وAndroid Gradle Plugin (AGP) وأدوات Java، وتوفير JVM وأدوات الترجمة والاختبار اللازمة لعملية البناء.  
> **الأهمية:** أساسي.  
> **المالك التشغيلي في GPlatform:** Level 2 Android Toolchain Resolver وBuild Orchestrator، بالتنسيق مع Android Studio وGradle.  
> **المبدأ الحاكم:** JDK جزء من بيئة بناء المضيف (Host Build Environment)، وليس Runtime اللعبة على هاتف Android. يجب تثبيت JVM التي تشغّل Gradle بصورة حتمية، وفصلها عن Java Toolchain التي تترجم المصدر، وعن Java APIs المتاحة للتطبيق على Android.

---

## 1. لماذا يعد JDK عنصراً أساسياً؟

JDK هو حزمة تطوير Java تتضمن JVM ومكتبات وأدوات، من أهمها:

- **Java Virtual Machine (JVM):** تشغّل تطبيقات Java، ومنها Gradle وعمليات Gradle Daemon وبعض أدوات البناء.
- **Java Compiler (javac):** يترجم ملفات Java المصدرية إلى bytecode.
- **Javadoc:** يولد التوثيق من مصادر Java.
- **أدوات الأرشفة والتوقيع والتحليل:** مثل jar وأدوات أخرى حسب توزيع JDK.
- **Java platform APIs:** واجهات المكتبات التي قد تحتاجها أدوات البناء أو الشيفرة التي تُترجم.

في مسار Android الخاص بـ GPlatform، يحتاج JDK إلى تشغيل Gradle، والذي يحمّل AGP وplugins الأخرى، ويهيئ مشروع Android، ويشغّل مهام الترجمة والتعبئة. وقد يستخدم البناء JDK أيضاً لترجمة شيفرة Java أو تشغيل الاختبارات وأدوات التوليد.

من دون JDK متوافق لا يمكن الاعتماد على Gradle/AGP في بناء المشروع، حتى لو كانت Android SDK وNDK وCMake مثبتة بصورة صحيحة.

لكن لا ينبغي وصف JDK بأنه محرك اللعبة أو بيئة تشغيل اللعبة على الهاتف. تطبيق Android النهائي يعمل ضمن Android Runtime (ART) ويستخدم واجهات Android المتاحة وفق API level، ولا يشغّل JVM الخاصة بمحطة التطوير.

## 2. التمييز الضروري بين طبقات Java الأربع

أكثر أخطاء إعداد Android تأتي من التعامل مع كلمة Java وكأنها إصدار واحد يؤدي كل الوظائف. هناك أربعة قرارات منفصلة:

| الطبقة | وظيفتها | أين تعمل؟ | من يحددها؟ |
|---|---|---|---|
| Gradle Runtime JDK | تشغيل Gradle وAGP وGradle Daemon | جهاز التطوير أو البناء | Gradle JVM selection / Daemon JVM criteria |
| Java Toolchain JDK | توفير compiler وأدوات Java للترجمة والاختبارات | جهاز البناء | Gradle Java Toolchains |
| Java source/bytecode target | تحديد خصائص لغة المصدر وصيغة bytecode الناتجة | أثناء بناء التطبيق | compileOptions وKotlin compiler settings |
| Android Java APIs / ART | واجهات Java المتاحة للتطبيق وتنفيذ bytecode على الجهاز | جهاز Android | compileSdk وminSdk وAndroid platform |

هذه الطبقات مترابطة لكنها ليست مترادفة:

1. اختيار JDK 17 لتشغيل Gradle لا يعني تلقائياً أن كل مصدر Java يجب أن يستهدف Java 17.
2. Java Toolchain قد تكون مختلفة عن JVM التي تشغل Gradle، بشرط توافقها مع Gradle والـ plugins والمهام.
3. sourceCompatibility وtargetCompatibility لا يغيران JVM التي تشغل Gradle.
4. compileSdk يحدد واجهات Android التي يمكن الرجوع إليها أثناء الترجمة، ولا يحول Android إلى JDK مكتبي.
5. هاتف Android لا يحتاج تثبيت JDK المضيف كي يشغل APK الناتج.

**قاعدة GPlatform:** يجب تسجيل كل طبقة في Toolchain Lock وBuild Report بشكل منفصل. لا تستخدم حقلاً عاماً باسم javaVersion لتمثيل جميع القرارات.

## 3. مسار JDK داخل عملية Android Export

المسار المنطقي:

    GPlatform Export Request
             |
             v
    Level 2 Toolchain Resolver
      - detect host OS/architecture
      - resolve approved JDK distribution
      - validate version/vendor/path
      - validate Gradle/AGP compatibility
             |
             v
    Generated Android Project
      - Gradle Wrapper
      - Gradle JVM criteria / project configuration
      - Java toolchain policy
      - Android build scripts
             |
             v
    Gradle Wrapper
             |
             v
    Gradle Client -> Gradle Daemon (JDK Runtime)
             |
             +--> Android Gradle Plugin
             +--> Kotlin/Java plugins
             +--> build logic and convention plugins
             +--> Java compiler toolchain when required
             +--> tests and code-generation tools
             |
             v
    Android SDK / AGP tasks / CMake-NDK tasks
             |
             v
    APK / AAB
             |
             v
    Android Runtime (ART) on device

JDK يهيئ بيئة تنفيذ عملية البناء، لكنه لا ينفذ Renderer أو Game Runtime الخاص بـ GPlatform على الهاتف. ولا يحل محل SDK أو NDK أو CMake.

## 4. اختيار إصدار JDK: لا تختَر الرقم بمعزل عن بقية الأدوات

### 4.1 قاعدة التوافق

إصدار JDK المقبول يجب أن يحقق جميع الشروط التالية:

- مدعوم لتشغيل إصدار Gradle الموجود في Wrapper.
- يحقق الحد الأدنى لمتطلبات إصدار AGP المستخدم.
- متوافق مع Kotlin Gradle Plugin وplugins الخارجية وbuild logic.
- متوافق مع Android Studio عند استخدام IDE لتشغيل Gradle.
- متاح على أنظمة التشغيل والمعماريات التي يدعمها GPlatform.
- يمكن تثبيته أو اكتشافه بصورة موثوقة في بيئة المطور وبيئة البناء النظيفة.

لا يكفي أن تعمل أداة `java -version` بنجاح. فقد تكون نسخة Java على PATH غير مناسبة لإصدار Gradle أو AGP.

### 4.2 مرجع التوافق الرسمي وقت إعداد هذه الوثيقة

بحسب مراجع Android وGradle الرسمية التي تمت مراجعتها في 18 ديسمبر 2026:

- إصدار AGP 9.6.0 يحدد JDK 17 كحد أدنى وكإصدار افتراضي في جدول توافقه، ويحدد Gradle 9.9.3.
- مصفوفة Gradle الحالية توضح أن تشغيل Gradle يتطلب JVM من 17 إلى 27 للإصدار المعروض في الوثائق، وأن دعم تشغيل Gradle يختلف حسب إصدار Gradle نفسه.
- لذلك لا يجوز تعميم شرط Gradle الحالي على كل إصدارات Gradle القديمة، ولا اختيار JDK 27 لمجرد أن مصفوفة Gradle تعرض دعمه.
- يجب قراءة صفحة متطلبات إصدار AGP المحدد وصفحة توافق إصدار Gradle المحدد قبل اعتماد Toolchain Lock.

المراجع:
- https://developer.android.com/build/releases/gradle-plugin
- https://developer.android.com/build/releases/agp-9-6-0-release-notes
- https://docs.gradle.org/current/userguide/compatibility.html

### 4.3 خط الأساس الموثق في قالب GPlatform

وثيقة Toolchain Governance الحالية تسجل هذه المجموعة:

| العنصر | قيمة القالب الموثقة |
|---|---|
| AGP | 9.4.0 |
| Gradle Wrapper | 9.6 |
| JDK | 17 |
| NDK | 28.2.13676358 |
| CMake | 3.31.6 |
| compileSdk / targetSdk | 36 |
| minSdk | 29 |
| ABIs | arm64-v8a وx86_64 |

هذه المجموعة هي baseline موثق في القالب، وليست شهادة بأن كل التركيبات قد اجتازت بناءً فعلياً أو اختبار جهاز. كما أنها ليست دعوة لترقية AGP إلى 9.6.0 أو تغيير JDK. يجب أن تبقى قيمة JDK 17 معتمدة فقط طالما بقيت متوافقة مع Gradle 9.6 وAGP 9.4.0 وجميع plugins المستخدمة، وبعد اختبار بيئة البناء الفعلية.

**قرار مقترح للحوكمة:** لا تسمح للـ Exporter بتثبيت JDK أحدث تلقائياً أو خفضه تلقائياً عند فشل البناء. يجب إظهار التعارض وسببه، ثم تطبيق Toolchain Lock معتمد.

## 5. JDK الذي يأتي مع Android Studio: JetBrains Runtime (JBR)

توزيع Android Studio يتضمن عادة JetBrains Runtime، وهو توزيع JDK مبني على OpenJDK مع تحسينات تناسب IDE.

### 5.1 استخدام JBR لتشغيل IDE

توصي Android باستخدام JBR المرفق مع Android Studio لتشغيل Android Studio نفسه. فهو الإصدار الذي تختبره Google مع IDE ويحتوي تحسينات متوافقة مع بيئة JetBrains.

لا تضبط `STUDIO_JDK` دون سبب موثق؛ لأن ذلك قد يجبر IDE على استخدام JVM خارج النسخة التي اختبرتها Android Studio.

### 5.2 هل يجب أن يستخدم Gradle JBR؟

يمكن أن يستخدم Gradle JBR إذا كان يحقق متطلبات Gradle وAGP وكل plugins. لكنه ليس قراراً ينبغي تركه للصدفة.

هناك مساران يجب أن يكونا متسقين:

- Gradle الذي يبدأ من أزرار Android Studio يستخدم إعداد Gradle JDK المحدد في IDE أو سياسة Gradle JVM المعتمدة للمشروع.
- Gradle الذي يبدأ من Terminal يعتمد عادة على `JAVA_HOME`، أو على `java` الموجود في `PATH` عند غياب المتغير، مع مراعاة إعدادات Gradle الأخرى.

إذا اختلف JDK بين IDE وTerminal فقد يظهر:
- نجاح Sync وفشل CLI build أو العكس.
- إنشاء Gradle Daemons متعددة.
- اختلاف سلوك plugins أو compiler.
- صعوبة إعادة إنتاج أخطاء البناء.

لذلك يجب على GPlatform أن يحدد اختيار JVM للمشروع بطريقة مدعومة ومعلنة، وأن يجعل IDE وCLI وخدمة Level 2 تتبع السياسة نفسها.

### 5.3 اختيار JDK في Android Studio

المسار المعتاد:
`Settings > Build, Execution, Deployment > Build Tools > Gradle`

ثم Gradle JDK.

قد تتضمن الخيارات:
- `GRADLE_LOCAL_JAVA_HOME`
- `JAVA_HOME`
- JBR مثل `jbr-17`
- JDK مكتشف محلياً.
- مسار JDK محدد أو JDK يتم تنزيله وفق إمكانات IDE.

في إصدارات Android Studio الحديثة، قد تستخدم المشاريع الجديدة Gradle Daemon JVM criteria. يجب التحقق من إعداد المشروع وإصدار Gradle، لا الاعتماد على اسم خيار ثابت في كل إصدار IDE.

توصي وثائق Android الحديثة غالباً باستخدام `GRADLE_LOCAL_JAVA_HOME للمشاريع المدعومة؛ فهو يقرأ `java.home` من `.gradle/config.properties` ويمكن أن يوفر اختياراً خاصاً بالمشروع دون تضمين مسار مطور مطلق في ملفات البناء المشتركة.

## 6. طرق تحديد JVM: الأولوية ومصادر الالتباس

يجب أن يفهم Resolver أن هناك مصادر إعداد مختلفة، ولا يفترض أن متغيراً واحداً يحكم جميع عمليات Java.

### 6.1 متغيرات البيئة

- `JAVA_HOME`: يحدد JDK الذي تستخدمه أدوات Java وGradle في كثير من حالات CLI.
- `PATH`: قد يحتوي على `java` من تثبيت مختلف إذا لم يضبط `JAVA_HOME`.
- `STUDIO_JDK`: يؤثر في JVM التي يبدأ بها Android Studio، ولا ينبغي ضبطه بلا حاجة.
- `JDK_HOME`: قد تستخدمه بعض الأدوات، لكنه ليس بديلاً عن توثيق مصدر JVM الفعلي.
- `GRADLE_OPTS` و`JAVA_OPTS`: قد يضيفان JVM arguments أو إعدادات تؤثر في عملية Gradle، لكن لا تستخدمهما لتجاوز توافق النسخ.

### 6.2 إعداد Gradle المحلي

قد يحتوي `gradle.properties` على:

    org.gradle.java.home=/absolute/path/to/jdk

هذا الإعداد مفيد في بعض البيئات، لكنه غير مناسب إذا أُضيف مسار مطور مطلق إلى ملفات Git أو قالب المشروع العام. لا تكتب Level 2 مساراً محلياً خاصاً بالمستخدم إلى ملفات المشروع المشتركة.

إذا استُخدم، فيجب أن يكون في إعداد محلي خارج النسخة المشتركة، أو أن تتم إدارته بواسطة بيئة البناء المعزولة، مع توثيق مصدره وعدم تسريبه إلى المشروع المولد القابل للنقل.

### 6.3 Gradle Daemon JVM criteria

في إصدارات Gradle التي تدعمها، تتيح Daemon JVM criteria تحديد خصائص JVM المطلوبة لتشغيل Gradle Daemon من خلال إعدادات المشروع. هذا المسار يساعد على جعل اختيار JVM قابلاً للتكرار بين IDE وCLI، ويقلل الاعتماد على البيئة الشخصية.

لكن لا تنشئ ملف criteria يدوياً وفق تخمين. يجب استخدام صيغة Gradle المدعومة في إصدار Wrapper المحدد، والتحقق من أن IDE وإصدار Gradle يتعرفان عليها.

### 6.4 سياسة حل التعارض

إذا تعارضت القيم، لا تختَر واحدة بصمت. يجب أن يعرض تقرير Toolchain:

- JVM التي شغّلت Gradle فعلياً.
- مسارها وvendor/version.
- مصدر الاختيار: IDE أو JAVA_HOME أو daemon criteria أو إعداد محلي أو غيره.
- JDK المطلوب حسب Toolchain Lock.
- سبب التعارض.
- الإجراء التصحيحي المقترح.

## 7. تثبيت JDK وإدارته على أنظمة التشغيل

### 7.1 Windows

1. اختر توزيعة JDK موثوقة وإصداراً يطابق Toolchain Lock.
2. ثبتها في مسار ثابت لا يحتوي على اسم مستخدم أو مجلد مؤقت.
3. اضبط `JAVA_HOME` إلى جذر JDK، وليس إلى مجلد `bin`.
4. أضف `%JAVA_HOME%\bin` إلى PATH عند الحاجة.
5. افتح Terminal جديداً بعد تعديل المتغيرات.
6. تحقق من المسار والإصدار.

PowerShell:

    $env:JAVA_HOME
    Get-Command java
    java -version
    javac -version
    .\gradlew.bat --version

تحقق من أن `java.exe` الذي يجري تشغيله ينتمي إلى JDK المقصود، لا إلى نسخة قديمة سابقة في PATH.

### 7.2 macOS

بعد تثبيت JDK المعتمد:

    /usr/libexec/java_home -V
    echo "$JAVA_HOME"
    which java
    java -version
    javac -version
    ./gradlew --version

إذا استُخدمت عدة نسخ، اضبط `JAVA_HOME` في إعداد shell أو بيئة التشغيل المقصودة، ولا تفترض أن Android Studio يرث إعداد Terminal نفسه.

### 7.3 Linux

تحقق من البدائل والمسارات:

    echo "$JAVA_HOME"
    command -v java
    readlink -f "$(command -v java)"
    java -version
    javac -version
    ./gradlew --version

تجنب تبديل Java الافتراضية للنظام بالكامل لمجرد مشروع واحد. الأفضل استخدام اختيار مشروع أو بيئة بناء معزولة عندما تكون هناك مشاريع تتطلب إصدارات مختلفة.

### 7.4 قواعد التثبيت في GPlatform

- لا تخزن JDK داخل Git أو داخل مجلد مصدر اللعبة.
- لا تضع نسخة JDK كاملة داخل Android SDK أو NDK.
- لا تعتمد على مسار ثابت خاص بمحطة مطور.
- لا تنزل JDK من URL غير موثوق أو غير مثبت checksum.
- لا تغير PATH أو متغيرات النظام بصمت.
- لا تحذف نسخ JDK الأخرى التي قد تحتاجها مشاريع مختلفة.
- يجب أن يكون التثبيت خارج المستودع، مع تسجيل المسار والإصدار ومصدر التوزيعة.
- يجب دعم مسارات تحتوي مسافات وأحرف Unicode حيث يسمح نظام التشغيل بذلك.

## 8. اختيار توزيعة JDK والمورد (Vendor)

لا يكفي اختيار رقم الإصدار. قد تختلف توزيعات OpenJDK في دورة الدعم والتحديثات والتوقيعات وطريقة التوزيع.

يجب أن يسجل Toolchain Lock:

- Vendor/distribution.
- JDK feature version.
- Runtime version/build number.
- Architecture: x64 أو arm64 حسب host.
- Operating system.
- Download origin.
- SHA-256 أو آلية تحقق موثوقة من التوزيعة.
- License/redistribution obligations.
- Update channel وسياسة التصحيح الأمني.

اعتمد مورداً موثوقاً ومحدداً، ولا تسمح باستبدال vendor أو build بصمت. يمكن السماح بأكثر من توزيعة إذا أثبتت الاختبارات تكافؤها وكانت سياسة GPlatform تسمح بذلك صراحة.

لا تخلط بين JDK الذي يأتي مع Android Studio وJDK مستقل يثبته المستخدم وJDK الذي توفره صورة CI. كلها خيارات ممكنة، لكن يجب أن تكون محددة ومتحققاً منها.

## 9. Gradle Runtime JDK وGradle Daemon

Gradle Wrapper هو نقطة الدخول المفضلة للبناء. لكنه لا يحتوي JDK كاملاً؛ بل يحتاج JVM مناسبة كي يبدأ Gradle.

عند بدء البناء، ينشئ Gradle عادة Gradle Daemon لتنفيذ العمل. يمكن إعادة استخدام Daemon عندما تتوافق خصائصه، ومنها JDK ونسخة Gradle وبعض JVM arguments.

### الآثار التشغيلية لاختلاف JDK

- قد ينتج أكثر من Daemon للمشروع أو للمشاريع المفتوحة.
- يزداد استهلاك الذاكرة ووقت بدء البناء.
- قد تختلف سلوكيات JVM أو plugins بين عمليتي بناء.
- قد يفشل daemon startup عند استخدام JVM غير مدعومة.
- قد تتغير نتائج أدوات Java أو الاختبارات إذا لم تكن toolchain مثبتة.

### متطلبات GPlatform

- استخدم Gradle Wrapper المولد مع المشروع، لا Gradle عالمي غير مضبوط.
- اعرض `./gradlew --version` أو `gradlew.bat --version` في تشخيص Toolchain.
- سجل JVM الفعلية التي يشغّل بها Gradle.
- اضبط Daemon JVM criteria عند دعمها واعتمادها.
- لا تستخدم خيارات JVM عشوائية لزيادة الذاكرة قبل قياس المشكلة.
- لا تقتل كل عمليات Java في الجهاز؛ أوقف فقط عمليات البناء التابعة لعملية Export وبطريقة آمنة.
- لا تعتبر إعادة استخدام Daemon دليلاً على صحة إعداد JDK.

## 10. Java Toolchains: فصل المترجم عن JVM المشغلة لـ Gradle

Gradle Java Toolchains تسمح باختيار JDK الذي تستخدمه مهام الترجمة والاختبار، بصورة مستقلة عن JVM التي تشغل Gradle.

مثال Kotlin DSL توضيحي:

    java {
        toolchain {
            languageVersion = JavaLanguageVersion.of(17)
        }
    }

هذا المثال يطلب Java toolchain ذات feature version 17. لا يثبت JDK ولا يضمن تنزيله ما لم توجد آلية resolver مناسبة ومصرح بها.

### فوائد Toolchains

- تقليل اختلاف نتائج البناء بين أجهزة المطورين وبيئة CI.
- توحيد compiler version.
- فصل تشغيل Gradle عن ترجمة Java.
- تحديد JDK المستخدمة في Javadoc والاختبارات والمهام الداعمة.
- منع الاعتماد العرضي على Java الموجودة في PATH.

### قواعد التطبيق

1. حدد toolchain version في build logic أو convention plugin مركزي.
2. تحقق من وجود JDK مناسبة على الجهاز أو من resolver موثوق.
3. قيد مصادر التنزيل والتحقق من checksum حيث تدعم الآلية ذلك.
4. لا تترك اختيار JDK لأفضل نسخة متاحة عشوائياً.
5. افحص توافق كل plugin ومهمة مع toolchain المختارة.
6. سجل JDK التي استخدمتها المهام فعلياً في Build Report.

إذا لم يحتو مشروع اللعبة على Java source، فقد لا يحتاج module إلى Java compilation toolchain صريحة، لكن Gradle نفسه وAGP سيظلان بحاجة إلى JVM لتشغيل البناء.

## 11. Java language level وbytecode target وKotlin

هناك ثلاثة إعدادات شائعة ينبغي ألا تختلط:

### 11.1 sourceCompatibility

يحدد ميزات لغة Java التي يقبلها compiler لمصادر Java. لا يحدد JDK التي تشغل Gradle، ولا يحدد Android API المتاحة.

### 11.2 targetCompatibility

يحدد مستوى bytecode الناتج لمصادر Java، ويجب ألا يكون أقل من sourceCompatibility. يجب أن تتفق سياسة Java وKotlin على target متوافق.

### 11.3 Kotlin JVM target

إعداد مستقل لمخرجات Kotlin. يجب أن يكون متوافقاً مع Java target ومع قيود Kotlin Gradle Plugin وAGP.

مثال Android DSL توضيحي:

    android {
        compileOptions {
            sourceCompatibility = JavaVersion.VERSION_17
            targetCompatibility = JavaVersion.VERSION_17
        }
    }

إعداد Kotlin يتغير وفق إصدار Kotlin Gradle Plugin. في الإصدارات الحديثة يفضل استخدام تكامل Java Toolchain وواجهات Kotlin المدعومة بدلاً من نسخ إعداد قديم إلى كل قالب. إذا كان المشروع يستخدم Kotlin أقل من 2.2 فقد تتطلب الإعدادات `kotlinOptions` وفق وثائق الإصدار؛ لا تنقل هذا المثال إلى إصدار أحدث دون مراجعة API.

**لا ترفع bytecode target لمجرد أن Gradle يعمل على JDK أحدث.** يجب أن يكون القرار مبنياً على متطلبات التطبيق وAndroid API وdesugaring وKotlin/AGP compatibility.

## 12. Android APIs ليست مكتبات JDK المكتبية

هذه نقطة حاسمة في تصميم GPlatform:

- `compileSdk` يحدد Android SDK APIs المتاحة أثناء الترجمة.
- `minSdk` يحدد أقل إصدار Android يمكن تثبيت التطبيق عليه.
- Android Runtime (ART) ينفذ التطبيق على الجهاز.
- Java language level يحدد ميزات اللغة.
- bytecode target يحدد صيغة class files الناتجة.
- Core library desugaring قد يوفر بعض واجهات Java الحديثة على إصدارات Android أقدم، ضمن قائمة مدعومة وإعداد صحيح.

لا تستخدم مكتبات JDK المكتبية أو APIs الخاصة بنظام تشغيل سطح المكتب على أنها متاحة تلقائياً في Android. يجب فحص API availability لكل استدعاء، ومراجعة متطلبات desugaring وminSdk.

كما أن رفع compileSdk لا يعني أن كل API أصبحت متاحة على كل الأجهزة. قد يحتاج التطبيق إلى فحص إصدار Android في runtime أو استخدام بديل متوافق.

## 13. الذاكرة والأداء واستقرار JVM

JDK يؤثر في أداء بناء Gradle واستقرار Daemon، لكنه ليس العامل الوحيد.

العوامل التي يجب قياسها:

- Heap size وMetaspace.
- عدد Gradle workers.
- Parallel execution.
- Configuration Cache وBuild Cache.
- عدد Daemons وعمليات Java المتزامنة.
- plugins التي تستهلك الذاكرة أثناء configuration.
- حجم المشروع وعدد variants والمهام native.
- الذاكرة المتاحة على جهاز البناء.

قد يحتوي `gradle.properties` على إعداد مثل:

    org.gradle.jvmargs=-Xmx4g -Dfile.encoding=UTF-8

القيمة هنا مثال توضيحي وليست توصية ثابتة لكل جهاز. لا تفرض 4GB على كل المستخدمين. يجب أن يختار Level 2 سياسة ذاكرة قابلة للضبط حسب موارد المضيف، مع حدود تمنع استنزاف الجهاز.

### تشخيص الأداء

اجمع:
- Gradle build scan أو تقارير الأداء المسموح بها.
- Daemon logs.
- وقت configuration وexecution.
- Heap/GC metrics عند الحاجة.
- عدد Daemons.
- JDK vendor/version/architecture.
- حالة Configuration Cache وBuild Cache.

لا تعالج بطء CMake/NDK تلقائياً بزيادة Heap الخاص بـ Gradle؛ قد تكون المشكلة في compiler native أو I/O أو عدد عمليات البناء.

## 14. الأمان وسلسلة توريد JDK

JDK أداة تنفيذ ذات امتيازات على جهاز البناء. اختراق مصدر تنزيلها قد يساوي اختراق بيئة البناء كلها.

سياسة الإنتاج:

1. مصادر تنزيل معتمدة ومحددة.
2. تحقق من HTTPS وشهادات المصدر.
3. تحقق من SHA-256 أو التوقيع الرسمي وفق ما يقدمه المورد.
4. سجل vendor/version/build/architecture.
5. لا تستخدم روابط latest غير المثبتة.
6. لا تثبت JDK من سكربت مجهول أو artifact غير موثق.
7. حدّث تصحيحات الأمان ضمن نافذة تغيير مع اختبارات توافق.
8. امنع JDK غير المعتمدة من تشغيل Release Build.
9. اعزل عملية البناء وصلاحياتها.
10. لا تسجل أسرار التوقيع أو متغيرات بيئة حساسة في Gradle logs.
11. راجع تراخيص التوزيعة وسياسة إعادة التوزيع.
12. احتفظ بسجل provenance يربط artifact بإصدار JDK المستخدم.

لا تضع JDK binary أو cache أو ملفات تثبيت ضخمة في مستودع GPlatform. المستودع يحفظ سياسة النسخ والتحقق والإعداد، لا نسخة runtime كاملة.

## 15. JDK في CI والبناء غير التفاعلي

يجب أن ينجح بناء GPlatform من CLI دون Android Studio، لأن IDE لا ينبغي أن يكون شرطاً لإنتاج APK/AAB.

بيئة CI يجب أن:

- تستخدم صورة host موثوقة أو runner مضبوطاً.
- تثبت JDK المعتمد أو تستخدم صورة تحتويه.
- تتحقق من vendor/version/architecture.
- تضبط Gradle JVM بطريقة متسقة مع CLI.
- تستخدم Gradle Wrapper.
- تتحقق من checksum للتوزيعة عند التنزيل.
- تفصل caches بين البيئات غير المتوافقة.
- لا تعتمد على إعداد Android Studio محلي.
- تجمع logs وBuild Report وartifact hashes.
- تمنع تسريب signing secrets.

مثال تحقق عام:

    java -version
    javac -version
    ./gradlew --version
    ./gradlew help

هذه الأوامر تتحقق من جوانب مختلفة. `java -version` وحده لا يثبت أن Gradle استخدم نفس الملف التنفيذي. `./gradlew --version` أقرب إلى إثبات JVM التي استعملها Gradle Wrapper في تلك العملية.

لا تعتبر نجاح `help` دليلاً على نجاح Android build؛ إنه اختبار أولي لتشغيل Gradle وقراءة المشروع فقط.

## 16. مسؤوليات Level 2: JDK Resolver وBuild Orchestrator

يجب أن يكون Level 2 المالك الوحيد لحل JDK وإدارة تشغيل Gradle في مسار Android Export.

### 16.1 واجهة resolver المقترحة

مدخلات:
- host OS وarchitecture.
- toolchain lock ID.
- Gradle Wrapper version.
- AGP version.
- JDK vendor/version policy.
- Java toolchain requirement إن وجدت.
- build purpose: sync/configure/debug/release/test.
- هل البيئة تفاعلية أم CI.

مخرجات:
- resolved JDK path.
- vendor/version/build/architecture.
- runtime feature version.
- selection source.
- compatibility result.
- checksum/provenance عند توفرهما.
- diagnostics وremediation.

### 16.2 حالات التوافق

استخدم حالات واضحة مثل:

- `Compatible`: النسخة والمسار يطابقان السياسة.
- `Missing`: لم يتم العثور على JDK مطلوبة.
- `IncompatibleVersion`: الإصدار أقل أو أعلى من نطاق مدعوم.
- `UnsupportedVendor`: التوزيعة ليست ضمن السياسة.
- `ArchitectureMismatch`: JDK لا تطابق معمارية المضيف.
- `UnverifiedDistribution`: مصدر التوزيعة أو سلامتها غير مثبت.
- `ConflictingConfiguration`: IDE وCLI أو إعدادات Gradle تشير إلى JVM مختلفة.
- `ToolchainUnavailable`: لا توجد Java Toolchain مطلوبة لمهمة ترجمة.
- `PermissionDenied`: لا يمكن تشغيل JDK أو قراءة مسارها.

لا تحول كل هذه الحالات إلى رسالة عامة مثل Java not found.

### 16.3 سلوك Resolver

- اكتشاف JDK دون تعديل النظام.
- عدم تنزيل JDK إلا بعد موافقة سياسة التثبيت ومصدر موثوق.
- عدم الكتابة فوق JDK موجودة.
- عدم تغيير PATH على مستوى النظام.
- عدم تخزين المسارات الشخصية في القوالب.
- عزل إعدادات كل Export.
- فحص `java` و`javac` من نفس التوزيعة.
- التحقق من Gradle JVM الفعلية بعد بدء Wrapper.
- إلغاء عملية البناء التابعة للـ Export عند طلب المستخدم، دون قتل عمليات Java الأخرى.
- حفظ تقرير تشخيص قابل للتصدير.

## 17. التكامل مع بقية عناصر Android

| العنصر | كيف يؤثر في JDK؟ | كيف يؤثر JDK فيه؟ |
|---|---|---|
| Android Studio / JBR | يحدد IDE JVM المتاحة وقد يؤثر في Gradle JDK عند التشغيل من IDE | JDK متوافق يسمح بتشغيل Gradle Sync وIDE integrations |
| Gradle Wrapper | يحدد نسخة Gradle التي تفرض نطاق JVM المدعوم | JDK تشغّل Wrapper/Gradle وتؤثر في Daemon |
| Gradle | يحدد آلية Daemon وToolchains وJVM selection | JDK تنفذ build scripts والمهام |
| AGP | يحدد الحد الأدنى لـ JDK حسب إصداره | JDK تشغّل plugin وعمليات Android build |
| Java/Kotlin plugins | تحدد احتياجات compiler/toolchains | JDK توفر compiler وأدوات Java عند الحاجة |
| Android SDK | لا تستبدل JDK ولا تعتمد عليها كحزمة واحدة | JDK تشغل أدوات البناء التي يستدعيها Gradle/AGP |
| NDK | مستقل عن JDK من حيث compiler native الأساسي | بعض orchestration/build tools قد تعمل ضمن JVM، لكن Clang/LLD أدوات native |
| CMake | لا يستخدم JDK لترجمة C/C++ نفسها | Gradle/AGP قد يستدعيان CMake ضمن عملية البناء |
| GameActivity | قد تحتاج Gradle/AGP وAAR/Prefab إلى JVM أثناء إعداد المشروع | JDK تشغّل آلية حل dependency وبناء المشروع، لا GameActivity في runtime |
| Level 5 Renderer | لا يعتمد Renderer على JDK أثناء تشغيله على Android | JDK قد تشغّل أدوات توليد shaders أو build plugins إن كانت Java-based |
| Level 6 Android Host | لا يحتاج Host إلى JDK على الجهاز لتشغيل native runtime | JDK تشغّل بناء/تجميع المشروع الذي يضم Host |
| Level 7 Audio | backend الأصلي لا يحتاج JDK لتشغيل الصوت | JDK قد تشغّل مهام البناء أو توليد bindings إن وجدت |
| Level 10 Export UI | لا يختار UI مسار Java مباشرة | يعرض حالة resolver وJDK والتوافق ونتائج البناء |

### 17.1 Level 2: AssetCooking وAndroid Exporter

- يتحقق من JDK قبل بدء Gradle.
- يربط JDK المعتمدة بـ Toolchain Lock.
- يولد إعدادات Gradle JVM القابلة للنقل.
- يمنع تضمين مسار المطور المطلق.
- يضمن أن مشروع التصدير يعمل عبر Wrapper.
- يضيف JDK details إلى Export Manifest/Build Report.
- يميز فشل JDK عن فشل AGP أو SDK أو NDK.

### 17.2 Level 5: Rendering and 3D Engine

Renderer وVulkan/OpenGL ES على Android مكونات native. JDK لا تنفذ أو تستبدل Vulkan driver أو shader execution أو GPU resource management.

قد يستخدم مسار البناء Java-based Gradle plugins أو أدوات توليد، لكن يجب ألا يفرض Level 5 اعتماداً على JDK وقت تشغيل اللعبة. تبقى عقود Renderer مع Level 2 مبنية على native artifacts وABI وassets وruntime interfaces.

### 17.3 Level 6: Game Runtime and Execution

Android Host وGameActivity وnative runtime تعمل على Android Runtime والنظام الأصلي، ولا تحتاج JDK التطوير على الجهاز. JDK تدخل فقط في بناء المشروع أو تشغيل أدوات Java الخاصة بالبناء والاختبارات.

لا تخلط بين Java code داخل Android application وبين تشغيل Gradle. وجود Activity مكتوبة بـ Java لا يعني أن الهاتف يشغّل JDK المكتبية.

### 17.4 Level 7: Audio

Audio backend الأصلي لا يحتاج JDK كي يعمل على الهاتف. قد يحتاج مشروع Android إلى Gradle/JDK لحل AAR أو بناء module أو تنفيذ مهام إعداد، لكن latency وaudio focus وrouting وnative audio behavior لا تقاس بإصدار JDK.

### 17.5 Level 10: Export UI

يجب أن تعرض الواجهة:
- JDK المطلوبة والمكتشفة.
- vendor/version/build/architecture.
- مسار JDK ومصدر الاختيار دون كشف أسرار.
- JVM الفعلية التي شغلت Gradle.
- Java Toolchain المستخدمة للترجمة إن وجدت.
- توافق JDK مع Gradle وAGP.
- الفرق بين IDE JBR وGradle JDK.
- سبب الرفض وخطوات الإصلاح.
- حالة التنزيل/التحقق إذا كانت سياسة التنزيل مفعلة.

يجب أن تستدعي الواجهة Level 2 service غير متزامنة، ولا تنفذ عمليات Java أو Gradle مباشرة على UI thread.

## 18. بناء مشروع Android قابل للنقل

المشروع المولد يجب ألا يحتوي على:

- مسار مثل `C:\Users\Developer\...` أو `/home/name/jdk`.
- اعتماد إلزامي على JDK مثبتة في مسار شخصي.
- متغيرات بيئة خاصة بمطور واحد.
- ملف محلي يحوي مسارات أو بيانات حساسة ثم يُرفع إلى Git.
- تعليمات تفترض أن Android Studio موجود في مسار معين.

ينبغي أن يحتوي على:
- Gradle Wrapper.
- سياسة Gradle JVM مدعومة للمشروع.
- Toolchain declaration عند الحاجة.
- توثيق متطلبات JDK.
- آلية تحقق مبكرة ورسالة خطأ مفهومة.
- نسخة Gradle/AGP مثبتة ومتوافقة.
- عدم تضمين JDK binary داخل المشروع.

اختبر المشروع في مجلد جديد وعلى حساب مستخدم مختلف أو runner نظيف. نجاحه على جهاز المطور الذي أنشأه ليس اختبار قابلية نقل.

## 19. الاختبارات المطلوبة

### 19.1 اختبارات اكتشاف JDK

- JDK صحيحة موجودة في JAVA_HOME.
- JDK صحيحة موجودة في PATH فقط.
- JAVA_HOME يشير إلى مسار غير موجود.
- java وjavac من توزيعتين مختلفتين.
- نسخة JDK أقل من الحد الأدنى.
- نسخة JDK أعلى من النطاق المدعوم.
- JDK لمعمارية غير مناسبة.
- مسار يحتوي مسافات أو Unicode.
- صلاحيات تشغيل/قراءة غير كافية.
- أكثر من JDK مثبتة.
- JBR مرفق مع Android Studio.
- غياب Android Studio بالكامل.

### 19.2 اختبارات Gradle/AGP

- `gradlew --version` يعرض JVM المتوقعة.
- Gradle Daemon يعمل بالـ JDK المعتمدة.
- Gradle Sync من IDE يستخدم الاختيار نفسه.
- CLI build يستخدم الاختيار نفسه.
- AGP plugin resolution وconfiguration ينجحان.
- فشل متوقع وواضح عند JDK غير متوافقة.
- عدم إنشاء مسارات شخصية في ملفات المشروع المشتركة.
- اختبار Gradle Daemon reuse دون تسرب إعداد بين المشاريع.

### 19.3 اختبارات Java/Kotlin Toolchains

- compiler JDK المطلوبة متاحة.
- Java source وbytecode targets متوافقة.
- Kotlin target متوافق مع Java target.
- الاختبارات وJavadoc تستخدم Toolchain المتوقعة.
- لا يعتمد build على JDK عشوائية من PATH.
- لا يتم تنزيل JDK دون مصدر موثوق وموافقة السياسة.

### 19.4 اختبارات Android Export

- بناء مشروع Android مولد من CLI دون IDE.
- بناء Debug وRelease وفق variants المدعومة.
- بناء كل ABI المعلن.
- التأكد من أن تغيير JDK لا يكسر NDK/CMake integration.
- فحص APK/AAB والـ Manifest والمكتبات native والأصول.
- تثبيت وتشغيل artifact على جهاز Android.
- اختبار مشهد 3D فعلي وLifecycle/Input/Audio.
- ربط كل نتيجة بـ JDK/Gradle/AGP versions المستخدمة.

نجاح `java -version` لا يثبت نجاح Gradle. نجاح Gradle configuration لا يثبت نجاح assemble. نجاح APK packaging لا يثبت تشغيل اللعبة على الجهاز.

## 20. تشخيص الأعطال الشائعة

| العرض | السبب المحتمل | إجراء التشخيص |
|---|---|---|
| Gradle requires JVM 17 أو أحدث | JDK أقدم من المطلوب | افحص JVM الفعلية بـ Wrapper وراجع AGP/Gradle matrix |
| Android Studio Sync يعمل وCLI يفشل | اختلاف Gradle JDK وJAVA_HOME | قارن IDE selection مع `./gradlew --version` |
| CLI يعمل وIDE Sync يفشل | IDE تستخدم JDK أخرى أو criteria غير متوافقة | افحص Gradle JDK وإعداد المشروع |
| Unsupported class file major version | JVM أو bytecode/plugin غير متوافق | حدد أي عملية أنتجت/قرأت class file، ثم افحص نسخ JDK/Gradle/plugins |
| Could not determine Java version | Java قديمة أو مسار java غير صحيح | افحص PATH وJAVA_HOME وjava executable |
| أكثر من Gradle Daemon | اختلاف JDK أو Gradle/JVM args | افحص daemon registry وبيئة كل مشروع |
| Toolchain installation not found | JDK compiler المطلوبة غير مثبتة أو resolver غير متاح | افحص Java toolchains وسياسة resolver |
| JDK download/checksum failure | مصدر أو شبكة أو checksum غير صحيح | أوقف التثبيت ولا تتجاوز التحقق |
| OutOfMemoryError | heap أو workers أو plugin أو تسرب | افحص daemon logs والذاكرة قبل تعديل JVM args |
| Build ينجح محلياً ويفشل في CI | اختلاف vendor/version/OS/architecture أو environment | قارن Toolchain Reports وGradle JVM الفعلية |

لا تعالج الخطأ بتبديل كل نسخ Java أو تنزيل JDK عشوائية. حدد العملية التي فشلت والـ JVM التي شغّلتها.

## 21. نموذج Toolchain Lock خاص بـ JDK

النموذج التالي توضيحي، ويجب دمجه في schema الحقيقي الذي يعتمده Level 2 بدلاً من إنشاء مصدر حقيقة ثانٍ:

    {
      "jdk": {
        "runtime": {
          "vendor": "<approved-vendor>",
          "featureVersion": 17,
          "runtimeVersion": "<pinned-runtime-build>",
          "architecture": "<host-architecture>",
          "selectionPolicy": "project-daemon-criteria"
        },
        "toolchains": {
          "javaCompiler": {
            "required": false,
            "vendor": "<approved-vendor>",
            "featureVersion": 17
          }
        },
        "distribution": {
          "source": "<approved-origin>",
          "sha256": "<verified-checksum>",
          "licenseId": "<reviewed-license>"
        }
      }
    }

القيم بين الأقواس placeholders. لا تعتبر `required: false` قراراً عاماً لكل المشاريع؛ يجب أن يحدد Export Profile ما إذا كان يحتوي Java source أو مهاماً تحتاج Java compiler.

يجب أن يسجل Build Report أيضاً:
- runtime JDK الفعلية.
- toolchain JDK الفعلية لكل مهمة مهمة عند توفر البيانات.
- Gradle وAGP versions.
- host OS/architecture.
- selection source.
- verification result.
- build timestamp وsource revision.
- artifact hashes.

## 22. خارطة إدخال JDK بصورة إنتاجية

### المرحلة A: جرد الوضع الحالي

- جرد Android Studio/JBR وإعدادات Gradle JDK.
- جرد Gradle Wrapper وAGP وKotlin plugins.
- تحديد JDK الفعلية في IDE وCLI وبيئات البناء.
- مراجعة ملفات gradle.properties وJAVA_HOME وأي إعدادات محلية.
- تحديد ما إذا كانت Java Toolchains مستخدمة.

**بوابة القبول:** تقرير يحدد كل JVM/JDK الفعلية ومصدرها، لا مجرد رقم مكتوب في وثيقة.

### المرحلة B: سياسة النسخ والتوزيعات

- اعتماد JDK vendor/version/architecture.
- التحقق من توافق Gradle وAGP.
- تحديد سياسة تصحيحات الأمان والتحديث.
- اعتماد مصادر التنزيل والتحقق من integrity.
- تحديث Toolchain Lock وADR.

**بوابة القبول:** JDK معتمدة واحدة واضحة لكل build profile مع مسار تحديث موثق.

### المرحلة C: Resolver

- اكتشاف JDK من البيئة وAndroid Studio وGradle criteria.
- التحقق من java وjavac والمسارات.
- فحص التوافق والإصدار والمورد والمعمارية.
- كشف تعارض IDE/CLI.
- توفير رسائل إصلاح محددة.
- عدم تعديل النظام أو تنزيل الأدوات بصمت.

**بوابة القبول:** اختبارات اكتشاف وتعارض وفشل متوقعة ناجحة.

### المرحلة D: Gradle JVM governance

- اعتماد Gradle Daemon JVM criteria حيث يدعمها Wrapper.
- ضبط Android Studio على سياسة متوافقة.
- توحيد CLI وLevel 2 build process.
- إزالة المسارات المطلقة من القوالب.
- تسجيل JVM الفعلية في Build Report.

**بوابة القبول:** IDE وCLI وبيئة البناء تستخدم JDK متوافقة ويمكن تفسير مصدر اختيارها.

### المرحلة E: Java Toolchains and compilation

- تحديد احتياجات Java/Kotlin الحقيقية.
- ضبط toolchain/compiler targets مركزياً.
- التحقق من API availability وdesugaring.
- اختبار plugins والمهام التي تحتاج JDK.
- تجنب فرض Java module على Runtime native بلا مبرر.

**بوابة القبول:** بناء قابل للتكرار دون اعتماد عرضي على Java الموجودة في PATH.

### المرحلة F: CI وRelease

- تثبيت JDK معتمدة في runner.
- تحقق checksum/provenance.
- بناء CLI clean وincremental.
- حفظ تقارير JDK وGradle.
- فحص APK/AAB والتوقيع.
- تنفيذ device tests على Android.

**بوابة القبول:** artifact مرتبط بسجل موثوق يثبت JDK وأدوات البناء ونتيجة الاختبارات.

## 23. Definition of Done: متى يصبح JDK تكاملاً إنتاجياً؟

- [ ] JDK runtime vendor/version/architecture محددة في Toolchain Lock.
- [ ] JDK تحقق متطلبات Gradle Wrapper وAGP وكل plugins.
- [ ] JBR المستخدمة لتشغيل Android Studio مفصولة مفاهيمياً عن Gradle JVM.
- [ ] JVM الفعلية التي تشغل Gradle قابلة للاكتشاف والتسجيل.
- [ ] IDE وCLI لا يستخدمان JDK متعارضة دون تشخيص واضح.
- [ ] Gradle Daemon JVM criteria مضبوطة إذا كانت مدعومة ومعتمدة.
- [ ] لا توجد مسارات JDK شخصية مطلقة في الملفات المشتركة.
- [ ] لا يعتمد البناء على Gradle أو JDK عالميين غير مضبوطين.
- [ ] Java Toolchains محددة عند الحاجة إلى ترجمة Java أو الاختبارات.
- [ ] Java source/target وKotlin target متوافقة.
- [ ] Android APIs وcompileSdk وminSdk وdesugaring مفهومة ومختبرة.
- [ ] مصادر JDK موثوقة والتحقق من سلامة التوزيعة موثق.
- [ ] لا توجد JDK binaries داخل Git.
- [ ] Resolver يكتشف النقص والتعارض وعدم التوافق برسائل دقيقة.
- [ ] CLI build يعمل دون Android Studio.
- [ ] CI تستخدم JDK المعتمدة وتنتج Build Report.
- [ ] APK/AAB يجتاز فحوص المحتوى والتوقيع والاعتماديات.
- [ ] اللعبة الفعلية تثبت وتعمل على أجهزة Android ممثلة.
- [ ] لا يعلن دعم Android إنتاجياً بناءً على `java -version` أو Gradle Sync فقط.

## 24. أخطاء هندسية يجب منعها

1. الخلط بين JDK وJRE وJVM وAndroid Runtime.
2. الاعتقاد أن JDK تعمل على الهاتف لتشغيل اللعبة.
3. اعتبار JBR وGradle JDK وJava Toolchain شيئاً واحداً.
4. اختيار JDK الأحدث دون فحص توافق Gradle وAGP.
5. افتراض أن `JAVA_HOME` يحكم تشغيل Android Studio نفسه.
6. افتراض أن IDE وTerminal يستخدمان JVM نفسها.
7. وضع مسار JDK مطلق في Git.
8. تنزيل JDK من مصدر غير موثوق أو تجاهل checksum.
9. تغيير PATH أو JDK النظام بصمت.
10. استخدام Java APIs المكتبية غير المتاحة في Android.
11. رفع bytecode target دون مراجعة minSdk وdesugaring.
12. ترك Java/Kotlin targets غير متوافقة.
13. فرض JDK compiler toolchain على كل module دون حاجة.
14. قتل كل عمليات Java عند إلغاء Export.
15. زيادة Gradle heap دون تحليل سبب استهلاك الذاكرة.
16. اعتبار `java -version` دليلاً على أن Gradle استخدم JDK نفسها.
17. تضمين JDK binaries أو caches في المستودع.
18. اعتبار نجاح Gradle configuration دليلاً على تشغيل اللعبة.

## 25. قرارات يجب تسجيلها في ADR

1. JDK vendor/distribution المعتمدة.
2. JDK runtime feature version وruntime build.
3. host architectures المدعومة.
4. سياسة JBR وAndroid Studio.
5. Gradle JVM selection mechanism.
6. استخدام Gradle Daemon JVM criteria.
7. سياسة Java Toolchains.
8. Java source/bytecode target.
9. Kotlin JVM target.
10. Android API/desugaring policy.
11. مصادر تنزيل JDK وchecksum verification.
12. سياسة تحديثات الأمان.
13. سياسة CI/container images.
14. طريقة تسجيل JDK في Build Report.
15. آلية إلغاء Gradle process tree بأمان.

## 26. المراجع الرسمية

- [Java versions in Android builds](https://developer.android.com/build/jdks)
- [Android Gradle Plugin release notes](https://developer.android.com/build/releases/gradle-plugin)
- [AGP 9.6.0 release notes and compatibility](https://developer.android.com/build/releases/agp-9-6-0-release-notes)
- [Gradle compatibility matrix](https://docs.gradle.org/current/userguide/compatibility.html)
- [Gradle Java Toolchains](https://docs.gradle.org/current/userguide/toolchains.html)
- [Gradle Daemon](https://docs.gradle.org/current/userguide/gradle_daemon.html)
- [Gradle build environment](https://docs.gradle.org/current/userguide/build_environment.html)
- [Gradle Wrapper](https://docs.gradle.org/current/userguide/gradle_wrapper.html)
- [Java toolchains in Android builds](https://developer.android.com/build/jdks#jdk-toolchain)
- [Android Java API desugaring](https://developer.android.com/studio/write/java8-support)

مصفوفات التوافق وسياسات Android Studio وGradle تتغير. راجع صفحات الإصدار المحدد في كل تحديث، ولا تعتمد على أرقام هذه الوثيقة بديلاً عن اختبارات GPlatform.

## 27. الخلاصة التنفيذية

JDK هو أساس تشغيل Gradle وAGP وأدوات Java في بيئة بناء Android. إدخاله بصورة احترافية لا يعني تثبيت Java ثم ضبط `JAVA_HOME` فقط؛ بل يتطلب فصل Gradle Runtime JDK عن Java Toolchain وعن Java language/bytecode targets وعن Android APIs/ART، ثم تثبيت سياسة توافق مع Gradle وAGP وAndroid Studio، والتحقق من مصدر التوزيعة وسلامتها، وتوحيد IDE وCLI وCI، وتسجيل JVM الفعلية في Build Report.

في GPlatform، Level 2 يملك اكتشاف JDK والتحقق منها وتشغيل Gradle. Android Studio/JBR توفر بيئة IDE. Gradle وAGP يستهلكان JVM لبناء Android. أما Levels 5 و6 و7 فتنتج مكونات اللعبة الأصلية التي تعمل على Android ولا تعتمد على JDK التطوير وقت التشغيل.

**لا يصبح تكامل JDK إنتاجياً بمجرد تثبيتها أو نجاح `java -version`.** يصبح إنتاجياً عندما يستطيع مشروع Android المولد استخدام JDK معتمدة بصورة قابلة للتكرار عبر IDE وCLI وCI، ثم ينتج APK/AAB سليماً وموقعاً، وتثبت اللعبة الفعلية وتعمل على أجهزة Android المستهدفة، مع سجل واضح يثبت سلسلة الأدوات التي أنتجت ذلك الملف.
