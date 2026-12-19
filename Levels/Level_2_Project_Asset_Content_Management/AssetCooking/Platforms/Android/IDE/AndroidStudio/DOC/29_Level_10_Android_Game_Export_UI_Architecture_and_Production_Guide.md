# معمارية وتنفيذ واجهة تصدير ألعاب Android المستقلة في Level 10

> **نوع الوثيقة:** مواصفة معمارية وتنفيذية تفصيلية وعقد قبول إنتاجي  
> **المالك:** Level 10 — Studio Interface and User Experience  
> **النظام:** AndroidGameExportUI  
> **المستهلكون والمالكون المشاركون:** Level 1 Foundation، Level 2 Project/Asset/Android Exporter، Level 5 Renderer، Level 6 Runtime، Level 7 Audio، Android SDK/NDK/JDK/Gradle/AGP/ADB  
> **الحالة:** دليل تصميم وتنفيذ وقبول. لا يمثل بحد ذاته إثباتاً لاكتمال الواجهة أو جاهزية تصدير لعبة قابلة للعب.

---

## 1. الهدف والنطاق

تحدد هذه الوثيقة كيفية بناء واجهة تصدير Android مستقلة داخل Level 10، وكيف تصبح جزءاً احترافياً من GPlatform Studio، وكيف تتفاعل مع بقية المنصة من دون نقل ملكية وظائفها أو إنشاء مسارات تصدير موازية.

المقصود بواجهة مستقلة أنها مساحة عمل واضحة ومتكاملة داخل Studio، لها نقطة دخول وقائمة مهام وإعدادات وتقارير وسجل عمليات، ويمكن استخدامها دون الحاجة إلى فتح Android Studio. ولا تعني أن Level 10 يعيد تنفيذ Android Exporter أو Gradle أو ADB أو Runtime أو Renderer. هذه الأنظمة تظل في مستوياتها المالكة، والواجهة تستدعي عقودها العامة.

النتيجة المستهدفة ليست زرّاً باسم Export، بل سير عمل موثوقاً يمكن للمستخدم من خلاله:

1. اختيار مشروع GPlatform والتحقق من هويته وحالته.
2. مراجعة المشاهد والأصول والاعتماديات التي ستدخل الحزمة.
3. إعداد ملف Android profile وإصدارات ABI والـ renderer والـ runtime والـ audio.
4. التحقق المسبق من توفر الأدوات والمكونات المطلوبة دون تثبيت أو تعديل بيئة المستخدم بصمت.
5. إنشاء لقطة تصدير ثابتة ذات هوية وبصمات واضحة.
6. تركيب Android export manifest عبر Level 2.
7. توليد مشروع Gradle مستقل وقابل للفتح والبناء.
8. متابعة بناء Debug/Profile/Release كلٌ على حدة، وفحص التقارير والأخطاء.
9. طلب فتح المشروع في Android Studio كعملية مستقلة وصريحة.
10. التحقق من APK/AAB والتوقيع والـ ABI والـ manifest قبل النشر أو التثبيت.
11. نشر APK مختار على جهاز Android محدد بعد موافقة المستخدم.
12. قراءة أدلة التشغيل والـ Runtime والـ Renderer والأداء من تقارير موثقة، دون ترقية نجاح خطوة مبكرة إلى ادعاء أن اللعبة قابلة للعب.

### 1.1 ما لا يدخل في ملكية الواجهة

لا تقوم Level 10 بما يلي:

- بناء أو تعديل Asset Registry أو dependency graph أو cooking pipeline.
- إنشاء Android export manifest أو إعادة حساب dependency closure بنفسها.
- اكتشاف SDK/NDK/JDK كمرجع مستقل عن Level 2 أو تعديل إعدادات النظام.
- إنشاء ملفات CMake/Gradle/Manifest بطريقة موازية لـ Level 2 exporter.
- بناء مكتبات C/C++ أو shader artifacts أو renderer pipelines.
- إدارة GameSession أو دورة حياة اللعبة أو تقديم Runtime readiness من عندها.
- تنفيذ تثبيت APK عبر shell commands مرتجلة أو اختيار جهاز تلقائياً.
- تخزين مفاتيح التوقيع أو كلمات المرور داخل المشروع أو profile أو logs.
- فتح IDE أو تشغيل أدوات خارجية تلقائياً بمجرد اكتمال التوليد.

## 2. الوضع الموجود وحدود الأدلة

توجد في المستودع وحدة `Levels/Level_10_Studio_Interface_and_User_Experience/AndroidGameExportUI/` مع README يصف التكامل الحالي. كما توجد أدوات التوليد والتجهيز في Level 2 Android Exporter، ونافذة Android Devices & Performance Analysis في Level 10 EditorUI.

### 2.1 ما هو موثق في الوحدة الحالية

وفق ملفات الوحدة والعقود الموثقة:

- قائمة File تعرض أوامر استخراج حزمة المشروع إلى Android workspace، وتركيب Android export manifest، وتوليد Gradle project، وفتح مشروع موجود في Android Studio، وإلغاء العمليات النشطة حيث يدعم مسار العملية ذلك.
- استخراج الحزمة يستخدم Level 2 AssetCooker، ويحافظ على sidecar العام `gplatform.export-manifest.v1`.
- تركيب manifest يتم عبر `compose_android_export_manifest.py`، والتوليد عبر `gplatform_android_exporter.py`.
- العملية تمرر `integration.level10.requestId` من Level 10، بينما تظل هوية المشروع والاعتماديات وبيانات الأصول مملوكة لـ Level 2.
- العمليات طويلة الأمد موصوفة كعمليات فرعية غير متزامنة مع ملفات logs منفصلة.
- الواجهة تعرض حالة toolchain وGradle Wrapper وrenderer وABI ومكتبات runtime/renderer/audio المفقودة.
- فتح Android Studio منفصل عن التوليد، ولا يتم إلا بعد اختيار صريح من المستخدم.
- توجد نافذة أجهزة Android وتحليل الأداء تستدعي أدوات Level 2 عبر AndroidExportProcessBridge، مع اختيار صريح للجهاز وتقارير deploy وAPA وPerfetto ومقارنة صور.
- الواجهة لا تعتبر بدء العملية أو إنشاء المشروع أو تشغيل PID دليلاً على أن Runtime جاهز أو أن لعبة فعلية تعمل.

### 2.2 حدود ما لا يجوز استنتاجه

وجود README أو ملف C++ أو target أو test registration لا يثبت وحده أن التطبيق بُني أو أن الاختبارات نجحت. كما أن نجاح Generate Android Project لا يثبت نجاح Gradle Sync أو APK/AAB build أو تثبيت اللعبة أو تشغيل Level 6 أو رسم مشهد ثلاثي الأبعاد بواسطة Level 5.

يجب أن تعرض الواجهة الحالة من تقارير Level 2/5/6/7 وأدلة الجهاز الفعلية، وأن تحفظ الفروق بين الحالات. لا يجوز إنشاء boolean واحد اسمه `success` يجمع كل المراحل.

## 3. الملكية المعمارية واتجاه الاعتماد

| المستوى | الملكية والمسؤولية | ما تستهلكه واجهة التصدير | ما لا تنفذه Level 10 |
|---|---|---|---|
| Level 1 | Jobs، events، logging، configuration، common services | خدمات العمل/الأحداث/السجل العامة | لا تنشئ إطار عمليات موازياً |
| Level 2 | project snapshot، asset registry، dependency closure، cooking، Android manifest، Gradle generation، toolchain، APK validation، ADB CLI | CLI/manifest/report/schema/versioned contracts | لا تعيد تنفيذ exporter أو تتحايل على التحقق |
| Level 3 | Scene/World data | scene inventory وentry-scene identifiers عبر Level 2 snapshot | لا تعدل scene model مباشرة |
| Level 4 | Geometry/model authoring | حالة الأصول المجهزة ومراجعها | لا تحول mesh أو تنشئ geometry |
| Level 5 | Renderer backend، capabilities، native artifacts، shaders | backend/capabilities/artifact metadata لكل ABI | لا تبني renderer أو تخمن backend |
| Level 6 | Game Runtime، GameActivity integration، runtime ABI، readiness | runtime ABI/artifact metadata وتقارير readiness | لا تنشئ Runtime أو تعتبر Activity process لعبة جاهزة |
| Level 7 | Audio engine/backend/artifacts | audio feature profile وartifact status | لا تبني أو تهيئ audio backend |
| Level 10 | UI، navigation، user intent، export request، progress، cancellation orchestration، report presentation | تنسيق العقود السابقة وعرض نتائجها | لا تمتلك domain data أو build semantics |

**اتجاه الاعتماد الإلزامي:** Level 10 يستهلك العقود العامة للمستويات الأدنى. لا يجوز أن تعتمد Levels 1–9 على Level 10 أو على رؤوس UI الخاصة به. لا تنشأ دائرة اعتماد بين EditorUI وAndroid Exporter وRuntime.

### 3.1 الفصل بين الطلب والتنفيذ

- `AndroidExportRequest` مفهوم على مستوى Level 10: ما الذي طلبه المستخدم، وما profile المختار، وما معرف العملية.
- `gplatform.android-export.v1` عقد Level 2: وصف دقيق وقابل للتحقق لمحتوى التصدير.
- `gplatform-generation-report.json` تقرير Level 2 عن التوليد.
- `android-build-report.json` تقرير بناء صادر عن مسار البناء المعتمد.
- `deployment-report.json` تقرير تثبيت وتشغيل صادر عن Level 2 ADB tooling.
- Runtime readiness وrenderer smoke evidence مصدرهما Level 6/5 أو بروتوكول الجهاز المعتمد، لا واجهة Level 10.

لا تحول الواجهة هذه العقود إلى نسخ موازية أو تكتب تقاريرها مكان الأنظمة المالكة.

## 4. تصميم الوحدة المستقلة داخل Level 10

يجب أن تكون AndroidGameExportUI وحدة Level 10 واضحة الحدود، وتُدمج في التطبيق عبر registration/command routing الرسمي في EditorUI. لا تجعلها نافذة Win32 منفصلة لا يعرفها shell ولا شاشة شكلية لا تستدعي عمليات حقيقية.

### 4.1 مكونات الواجهة المقترحة

تقسم الوحدة إلى أجزاء ذات مسؤوليات محددة؛ الأسماء التالية أسماء تصميمية مقترحة وليست ادعاءً بأنها جميعاً موجودة حالياً:

- **AndroidExportWorkspace:** جذر مساحة العمل، التنقل، layout، واستعادة الحالة.
- **AndroidExportController:** تنسيق user intent والتحقق من الانتقالات وحالة المهمة.
- **AndroidExportProcessBridge:** حد تنفيذ العمليات الخارجية غير المتزامنة؛ يستخدم الموجود إن كان هو العقد الفعلي ولا ينشئ bridge ثانية.
- **AndroidExportProfileModel:** نموذج عرض/تحرير profile مع validation presentation، دون أن يصبح validator بديلاً عن Level 2.
- **AndroidExportPreflightPanel:** عرض نتائج فحص الأدوات والـ artifacts والـ ABI والـ capabilities.
- **AndroidExportProjectPanel:** هوية المشروع، snapshot، entry scene، asset/dependency summary.
- **AndroidExportBuildPanel:** variants، build requests، progress، logs، build reports.
- **AndroidExportArtifactsPanel:** APK/AAB/Gradle project والـ hashes والتوقيع والـ ABI.
- **AndroidExportDevicePanel:** قائمة الأجهزة والحالة والاختيار الصريح والنشر.
- **AndroidExportDiagnosticsPanel:** الأخطاء والتحذيرات وروابط التقارير ومسارات الاستعادة.
- **AndroidExportHistoryPanel:** سجل عمليات export وbuild/deploy، مع provenance ونتائجها.

يجب فصل Model عن View وعن Process Adapter. لا تجعل عناصر التحكم تنفذ subprocess مباشرة ولا تجعل الـ view يقرأ ملفات Level 2 الداخلية بنفسه.

### 4.2 واجهة workspace احترافية

تتكون الشاشة من:

1. شريط علوي: المشروع الحالي، حالة snapshot، profile، آخر export ID.
2. شريط مراحل: Project → Profile → Preflight → Package → Generate → Build → Verify → Deploy.
3. مساحة رئيسية تعرض محتوى المرحلة الحالية.
4. لوحة جانبية لملخص Android profile والـ ABI والـ renderer والـ runtime والـ audio.
5. لوحة سفلية للـ task progress وlogs وdiagnostics.
6. منطقة نتائج تعرض الملفات الفعلية وتقاريرها وSHA-256.
7. سجل عمليات يمكن العودة منه إلى workspace أو تقرير عملية سابقة.

لا تعرض كل الخيارات دفعة واحدة. استخدم progressive disclosure مع الاحتفاظ بملخص الإعدادات الحرجة قبل تنفيذ عملية مدمرة أو مكلفة.

### 4.3 حالات العناصر والتفاعل

كل عنصر تحكم له حالات واضحة: Disabled، Ready، Running، Succeeded، Warning، Failed، CancelRequested، Cancelled، Stale. لا تستخدم اللون وحده؛ أضف نصاً وأيقونة ووصفاً قابلاً لقارئ الشاشة.

أي زر ينفذ عملية فعلية يجب أن يعرض:
- ما العملية التي ستبدأ.
- المشروع والـ profile والـ output path المستهدف.
- هل ستكتب ملفات أو تستبدلها.
- هل يمكن إلغاؤها، وما حدود الإلغاء.
- ما الدليل الذي سيصدر عند النجاح.

لا تفعّل زر Build إذا لم يوجد generated project صالح، ولا تفعّل Deploy إذا لم يوجد APK متحقق منه وجهاز اختاره المستخدم صراحة.

## 5. رحلة المستخدم من المشروع إلى حزمة Android

### المرحلة A — اختيار المشروع وتثبيت سياق العمل

- اطلب project context من Level 2 project service أو من السياق الرسمي في Studio.
- اعرض project ID وroot path وproject schema/version وحالة الحفظ.
- تحقق من عدم وجود تغييرات غير محفوظة في مستندات المشروع قبل أخذ snapshot.
- إذا كانت هناك تعديلات مفتوحة، اطلب حفظها أو إلغاء العملية؛ لا تصدر من نسخة قديمة بصمت.
- اعرض المشاهد المتاحة وentry scene من البيانات المرجعية، ولا تستنتج المشهد من اسم ملف.
- أنشئ request ID فريداً لكل عملية تصدير، واربطه بالمشروع والـ snapshot.

**شرط القبول:** يمكن للمستخدم معرفة أي نسخة من المشروع سيتم تصديرها، ويمكن إعادة تحديدها لاحقاً من snapshot identity.

### المرحلة B — مراجعة محتوى الحزمة

تعرض الواجهة ملخصاً للـ assets والمشاهد والـ timelines والاعتماديات التي أعادها Level 2. لا تعيد الواجهة بناء dependency closure من filesystem أو من قائمة ظاهرة في Content Browser.

يجب أن تعرض:
- عدد الأصول بحسب النوع.
- الأصول المفقودة أو غير القابلة للقراءة.
- dependency closure والتحذيرات.
- الملفات غير المدعومة أو التي تحتاج cooking.
- المحتوى الذي سيُدرج أو يستبعد وفق policy صريحة.
- حجم تقديري مع توضيح أنه تقدير قبل cooking/packaging إذا لم يكن الحجم النهائي معروفاً.

أي استثناء من الحزمة يجب أن يتحول إلى قرار profile/Level 2 مدعوم، لا فلتر UI يخفي ملفاً دون تعديل manifest.

### المرحلة C — إعداد Android profile

الـ profile ملف versioned ومتحقق عبر JSON Schema في Level 2. تعرض الواجهة نموذجاً منظماً، ثم تحفظ profile وفق عقد Level 2 أو تطلب من المستخدم اختيار ملف صالح.

الحقول التي يجب عرضها أو تلخيصها بحسب schema الفعلي:

- application/package identity وversionCode/versionName.
- minSdk/targetSdk والسياسات ذات الصلة.
- قائمة ABI مدعومة ومطابقة للـ native artifact map.
- renderer backend والقدرات المطلوبة.
- runtime artifact IDs وABI mapping.
- audio artifact IDs وسياسة تعطيل الصوت إن كانت مدعومة.
- entry scene.
- shader build report/backend/artifact root.
- build variants وسياسة signing.
- toolchain lock والنسخ المطلوبة.
- سياسة asset delivery إن كانت جزءاً من profile/schema.

لا تسمح للواجهة بإضافة حقول غير معروفة إلى manifest أو تجاهل schema validation. عند تغيير schema version يجب أن تكون هناك migration صريحة أو رسالة رفض واضحة.

### المرحلة D — Preflight

Preflight قراءة وفحص قبل التوليد. يجب فصل نتائج الفحص إلى مجموعات:

1. Project snapshot and content.
2. Android profile/schema.
3. JDK/SDK/NDK/CMake/Build Tools.
4. Gradle Wrapper/AGP declarations.
5. ABI coverage.
6. Runtime/Renderer/Audio native artifacts.
7. Shader backend/artifacts.
8. Signing readiness.
9. Output path and filesystem permissions.
10. Optional IDE discovery.

لكل بند اعرض: status، detected value، required value، evidence source، diagnostic code، remediation. لا تعرض كلمة Ready إذا كان الفحص مجرد وجود مجلد أو متغير بيئة.

IDE discovery غير إلزامي لبناء CLI. غياب Android Studio لا ينبغي أن يمنع التوليد أو Gradle CLI إذا كانت بقية المتطلبات متاحة.

Preflight لا ينزل SDK packages ولا يثبت JDK ولا يغير PATH ولا يكتب local.properties machine-specific. أي تثبيت أو تعديل بيئة يجب أن يكون عملية مستقلة يوافق عليها المستخدم، أو يتم خارج هذه الواجهة.

### المرحلة E — إنشاء snapshot وCompose Manifest

يبدأ Level 10 العملية من خلال Level 2 CLI/contract باستخدام argument vector. لا تستخدم shell command concatenation أو shell interpolation.

تسلسل العمل الموثق حالياً:

```text
ProjectExportService
  -> generic gplatform.export-manifest.v1 sidecar
  -> extract project package into workspace/assets
  -> prepare workspace/native and workspace/shaders
  -> select/validate Android profile
  -> compose_android_export_manifest.py
  -> workspace/android-export.json
```

أمثلة استدعاء CLI يجب أن تبقى وفق CLI الفعلي وschema الحالي:

```sh
python <GPlatformRoot>/Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/python/compose_android_export_manifest.py <generic-export-manifest> <android-profile.json> --asset-root <workspace>/assets --output <workspace>/android-export.json

python <GPlatformRoot>/Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/python/gplatform_android_exporter.py <workspace>/android-export.json --output <generated-project>
```

مهم:
- `assets` argument هو project root المستخرج، ويحتوي Project.gproj وScenes وTimelines، وليس مجلد assets الداخلي فقط.
- `native/` و`shaders/` يحتويان artifacts معلنة ومتطابقة مع profile، ولا تملؤهما الواجهة بنسخ عشوائية.
- كل مسار يُمرر منفصلاً كعنصر argument.
- output directory يجب أن يكون غائباً أو فارغاً وفق سياسة Level 2؛ لا تمسح مجلداً موجوداً تلقائياً.
- إذا كان extraction لا يدعم cancellation token، اعرض أن الإلغاء غير متاح أثناء هذه الخطوة وانتظر اكتمالها؛ لا تعرض زر إلغاء يوحي بإيقاف غير ممكن.

### المرحلة F — Generate Gradle Project

Level 2 exporter هو المسؤول عن التحقق من manifest، hashes، sizes، paths، symlinks، ABI maps، artifact roles، ثم staging الذري للمشروع.

تعرض Level 10:
- generation status منفصلاً عن build status.
- output project path.
- generation report path.
- manifest hash وexport ID.
- selected backend وABI list.
- missing runtime/renderer/audio roles.
- toolchain/Wrapper/AGP readiness.
- warnings/errors مع diagnostic codes.

لا تعرض Build Succeeded بعد Generate. لا تعتبر وجود `settings.gradle` أو `gradlew` أو `app/build.gradle` دليلاً على بناء التطبيق.

### المرحلة G — Build variants

يجب أن يدعم التصميم variants بحسب ما يتيحه Level 2 build contract: Debug وProfile وRelease. لا تخترع variant غير موجودة في generator.

قبل كل build:
- تحقق أن generated project ما زال يطابق generation report.
- تحقق من export ID/build inputs وملفات wrapper.
- تحقق من عدم تغير manifest أو native/shader artifacts دون إعادة generation.
- اعرض variant والـ ABI split/output policy.
- تحقق من signing prerequisites للـ Release دون قراءة أو عرض الأسرار.
- أنشئ build ID مستقلاً.

أثناء البناء:
- شغّل Gradle child process في الخلفية.
- اجمع stdout/stderr إلى log bounded أو ملف log.
- حلل progress دون الاعتماد على نصوص غير مستقرة وحدها؛ التقرير النهائي هو المرجع.
- اعرض elapsed time ومرحلة العمل وcancel availability.
- لا تحجب UI thread ولا توقف عملية غير مملوكة للواجهة.

بعد البناء:
- اقرأ build report الصادر من Level 2.
- تحقق من artifacts الفعلية ومواقعها وSHA-256 والحجم والـ variant والـ package identity والـ version.
- لا تحول exit code صفر وحده إلى Build Verified إذا لم يكن التقرير والتحقق من artifact ناجحين.
- احتفظ بالفشل وlogs لأجل التشخيص.

## 6. التفاعل مع Android Studio

فتح Android Studio عملية منفصلة عن التوليد والبناء.

السلوك المطلوب:
1. لا يظهر Open action إلا بعد نجاح generation ووجود project path صالح.
2. يعرض المسار الذي سيفتح.
3. يطلب موافقة المستخدم عند بدء التشغيل الخارجي.
4. يستدعي Level 2 launcher بعقد `--open-existing <generated-project>` لفتح مشروع موجود دون إعادة توليد.
5. لا يعيد تشغيل export ولا يكتب فوق الملفات.
6. إذا لم يُكتشف IDE، يعرض التشخيص مع إبقاء Gradle CLI متاحاً.
7. لا يبحث UI عن مسارات IDE بنفسه ولا يخمن مواقع تثبيت.
8. لا يشغل IDE تلقائياً بعد Build أو Export.

لا تستخدم `--open-android-studio` إلا لعملية generate-and-open واحدة يطلبها المستخدم صراحة، إذا كان هذا الخيار جزءاً من CLI المعتمد.

## 7. التحقق من artifacts قبل النشر

يجب أن تعرض الواجهة artifact verification كمرحلة مستقلة. بحسب artifact type:

- APK: ZIP integrity، manifest metadata، package ID، minSdk، versionCode، ABI، signature/certificate، SHA-256.
- AAB: bundle metadata/signing والـ modules/ABI وفق أداة bundletool المعتمدة. لا تمرر AAB إلى مسار ADB الذي يقبل APK فقط.
- Native libraries: وجود الدور المطلوب لكل ABI، اسم المكتبة، artifact ID، owner level، hash، architecture.
- Shaders: backend match، stage/target، hashes، validation level؛ لا تخلط source-prepared مع driver-compiled أو pipeline-created.
- Gradle project: generation report، wrapper integrity، manifest provenance.

يجب عرض درجات تحقق مختلفة، مثلاً:
- Generated
- Build Completed
- Artifact Integrity Verified
- Signature Verified
- Device Installed
- Process Observed
- Activity Resumed
- Runtime Initialized
- Runtime Ready
- First Gameplay Frame
- Scene Render Smoke Test Passed

لا تختصرها إلى Ready واحدة.

## 8. ADB والأجهزة والنشر

واجهة الأجهزة جزء من تجربة التصدير لكنها لا تملك ADB implementation. تستدعي Level 2 `gplatform_android_adb.py` عبر AndroidExportProcessBridge أو adapter موحد.

### 8.1 قائمة الأجهزة

- Refresh إجراء صريح من المستخدم.
- اعرض online/offline/unauthorized بوضوح.
- لا تحدد أول جهاز تلقائياً.
- لا تعتبر emulator متصلاً ما لم يثبت ADB serial وحالة الجهاز.
- لا تخزن serial على أنه اختيار صالح دائماً؛ أعد التحقق قبل deploy.
- اعرض model/API/ABI/transport حيث تتوفر البيانات.

### 8.2 شروط Deploy

لا تفعّل Deploy إلا إذا:
- اختار المستخدم serial صراحة.
- artifact APK متحقق منه ومحدد دون التباس.
- build report يطابق APK hash وbuild ID وexport ID.
- package/activity/minSdk والـ signer متوافقة مع التقرير.
- الجهاز online وauthorized ويدعم ABI وminSdk.
- Release certificate pin متحقق منه عندما تكون سياسة Level 2 تفرضه.

قبل البدء اعرض APK path/hash/package/version/variant/signing identity والجهاز المحدد. بعد ذلك Level 2 ينفذ التحقق والتثبيت والإطلاق ويرجع deployment report.

### 8.3 مراحل النشر التي تعرضها الواجهة

افصل:
1. Device authorization.
2. Artifact validation.
3. Install request.
4. Install verification.
5. Launch request.
6. Process observation.
7. Activity resumed proof.
8. Native runtime initialization.
9. Level 6 Runtime readiness.
10. Level 5 scene render smoke test.
11. Level 7 audio/lifecycle smoke test إن كان ضمن الاختبار.

الحالات الأخيرة لا تُستنتج من PID أو `am start` أو ظهور نافذة التطبيق. إذا كان التقرير لا يقدم دليلاً على Activity resumed أو Runtime ready، يجب أن تبقى هذه الخانات Unverified/Not Run.

لا تضف واجهة shell عامة تسمح بتنفيذ أوامر arbitrary على الجهاز. لا تنفذ uninstall أو clear-data أو pairing أو port forwarding إلا عبر عمليات Level 2 محددة ومعلنة ومؤكدة من المستخدم.

## 9. الربط الدقيق مع Level 2

Level 2 هو المصدر الوحيد للحقيقة في export semantics. على Level 10 استخدام:

- ProjectExportService أو manifest العام لإنتاج snapshot.
- AssetCooker extraction contract.
- `compose_android_export_manifest.py`.
- `gplatform_android_exporter.py`.
- JSON schemas الخاصة بـ Android profile/export manifest.
- Toolchain resolver/reports.
- Build report contract.
- APK validation/deploy CLI.
- Device/emulator/APA/Perfetto commands المدعومة.

لا تستورد Level 10 private implementation headers أو ملفات Python داخل التطبيق على أنها API داخلية قابلة للتغيير. الأفضل public command contract/versioned JSON schema مع adapter واحد.

كل process invocation يحتاج:
- executable path موثوق ومتحقق منه.
- argument vector مستقل.
- working directory محدد.
- environment allowlist أو وراثة مضبوطة.
- timeout مناسب بحسب العملية.
- stdout/stderr capture bounded.
- exit code.
- start/end timestamps.
- cancellation semantics.
- request/export/build IDs.
- output report path.
- cleanup policy للملفات المؤقتة.

يجب أن يكون CLI version وschema version ظاهرين في diagnostics. عند mismatch لا تحاول الواجهة تخمين شكل JSON الجديد.

## 10. الربط مع Level 5 Renderer

Level 5 يملك backend وGPU resources وshader compilation/selection وrenderer artifacts.

تحتاج واجهة التصدير إلى قراءة:
- backend المتاح: Vulkan أو OpenGL ES وفق الدعم الفعلي.
- renderer ABI/version.
- capabilities المطلوبة والمتاحة.
- native renderer artifact IDs لكل ABI.
- shader build report وartifact root.
- shader backend compatibility.
- device qualification status إذا كان متاحاً.

قواعد مهمة:
- لا تسمح باختيار Vulkan إذا كانت artifacts المعلنة GLES أو العكس.
- لا تعتبر وجود `libgplatform_renderer.so` إثباتاً لوجود mesh/material/scene draw path.
- لا تعتبر shader compile أو SPIR-V validation إثباتاً لإنشاء GPU pipeline على جهاز.
- لا تخفِ ABI ناقصاً خلف قائمة اختيار renderer.
- إذا كانت capabilities ناقصة، اعرض سبب عدم التوافق وخياراً مدعوماً أو امنع التصدير.

Level 10 لا ينفذ shader compiler ولا GPU resource management ولا يختبر rendering بنفسه. يعرض نتائج Level 5 وتقارير smoke test الموقعة بالـ build/device/session identity.

## 11. الربط مع Level 6 Game Runtime

Level 6 يملك GameActivity host contract وGameSession/runtime lifecycle وreadiness. تحتاج الواجهة إلى:

- runtime API version/ABI.
- runtime artifact ID واسم المكتبة لكل ABI.
- required callbacks/features.
- runtime package compatibility.
- startup/ready evidence protocol.
- scene load status وfirst gameplay frame evidence إن توفرت.

يجب أن تمنع الواجهة التصدير أو تخفض الحالة بوضوح إذا كانت مكتبة Runtime المطلوبة غائبة عن ABI مختار. لا تعرض Playable Runtime Ready اعتماداً على:
- نجاح Gradle build فقط.
- تشغيل Activity.
- وجود process PID.
- clear/present frame فقط.
- Logcat marker غير مرتبط بحدث readiness موثوق.

يتطلب إثبات الجاهزية إشارة صريحة من Level 6 بعد تهيئة Runtime وتحميل الحد الأدنى من المحتوى، ويفضل ربطها بـ export ID/build ID/session ID وبـ first gameplay frame. إذا لم يقدم Level 6 هذا البروتوكول بعد، يجب أن تعرض Level 10 أن التحقق غير متاح أو غير منفذ، لا أن تنشئ إشارة بديلة.

## 12. الربط مع Level 7 Audio

Level 7 يملك audio engine والـ backend. تعرض الواجهة:
- audio enabled/disabled policy.
- artifact IDs وABI mapping.
- backend/capability requirements.
- missing libraries أو عدم التوافق.
- حالة smoke test إن كان متاحاً.

إذا كان الصوت اختيارياً في profile، يجب أن يكون تعطيله صريحاً ومدعوماً من manifest/runtime. لا تحذف مكتبة مطلوبة من packaging UI ولا تعتبر غيابها نجاحاً إذا كان runtime يتوقعها.

التحقق الصوتي الحقيقي يتم عبر Level 7/Runtime على جهاز، وليس بمجرد وجود ملف `.so`.

## 13. الربط مع Level 3 وLevel 4 وLevel 2 content

Level 3 يملك scene/world data، وLevel 4 يملك geometry authoring، وLevel 2 يملك asset identity/cooking/package dependencies.

الواجهة تقدم ملخصاً موحداً للمستخدم، لكنها لا تخلط السلطات:
- Entry scene يأتي من مشروع/profile validated.
- Scene serialization/versioning مسؤولية Level 3/2 بحسب العقود.
- Mesh/material/texture cooking مسؤولية Level 2 مع بيانات المصدر من Level 4.
- Asset dependencies تؤخذ من manifest closure.
- Level 5 يقرأ packaged artifacts وقت التشغيل.

إذا كانت Scene تستخدم component أو asset غير مدعوم في Android runtime، يجب أن يظهر validation issue من النظام المالِك مع مرجع إلى الكيان/الأصل. لا تضف قواعد scene serialization إلى Level 10.

## 14. دورة العمليات والـ concurrency

كل عملية طويلة يجب أن تمثل Task object له lifecycle صريح:

```text
Created -> Validating -> Queued -> Running
        -> Succeeded | Failed | CancelRequested -> Cancelled
        -> TimedOut | Abandoned
```

يجب أن تحتوي task metadata على:
- requestId/exportId/buildId/deploymentId عند الاقتضاء.
- operation type وschema/CLI version.
- project snapshot identity.
- profile hash.
- input/output paths.
- start/end time وduration.
- process PID وexit code عند توفرهما.
- cancellation capability/state.
- report/log paths.
- terminal result and diagnostic code.

قواعد التزامن:
- لا تشغل عمليتي كتابة على نفس output directory في الوقت نفسه.
- استخدم workspace lock أو Level 2 lock contract.
- امنع Build من استهلاك project يتغير أثناء generation.
- امنع Deploy من استخدام artifact قيد الكتابة.
- اسمح بعمليات قراءة التقارير بالتوازي مع عمليات أخرى إذا لم تتعارض.
- لا تقتل process لا تملكها الواجهة.
- بعد crash/restart، استعد المهام من reports/lock metadata ولا تفترض أن child process ما زال يعمل.
- لا تعتبر غياب process دليلاً على النجاح؛ افحص report وartifact.

### 14.1 الإلغاء

الإلغاء ليس مجرد تغيير label:
- إذا كان CLI يدعم cancellation، أرسل طلب الإلغاء عبر contract موثق وانتظر terminal state.
- إذا كان extraction API لا يدعم cancellation، اعرض ذلك قبل بدء العملية ولا تعرض زر إلغاء فعالاً.
- إذا كان Gradle child process يمكن إيقافه، استخدم process ownership/tree policy واضحة ولا تترك daemon أو child process يتيمًا دون تسجيل.
- لا تحذف output أو ملفات مؤقتة إلا إذا أثبتت ملكيتها للعملية وأن التنظيف آمن.
- احفظ سبب الإلغاء ومرحلة التنفيذ.

## 15. التقارير والـ provenance

كل عملية تصدير يجب أن تنتج سلسلة provenance قابلة للتدقيق تربط:

`project identity -> snapshot hash -> generic manifest -> Android profile hash -> Android manifest hash -> generation report -> generated project -> build report -> APK/AAB hash -> deployment report -> device/session evidence`

اعرض روابط محلية للملفات والتقارير. لا ترفع logs أو ملفات المستخدم تلقائياً إلى أي خدمة.

يجب أن تكون تقارير Level 2 هي المرجع؛ ويمكن لـ Level 10 حفظ index/metadata لتاريخ المهام، لا نسخ تقرير domain وتعديله.

عند فتح عملية سابقة:
- تحقق من وجود ملفاتها.
- تحقق من hashes قبل وصفها بأنها صالحة.
- علّمها Stale إذا تغير المشروع أو profile أو toolchain.
- لا تسمح بإعادة deploy لتقرير قديم دون إعادة التحقق من artifact والجهاز.

## 16. الأمن وحماية بيانات المستخدم

- لا تخزن keystore أو passwords أو alias secrets في JSON profile أو manifest أو logs.
- اقرأ أسرار التوقيع من secure environment/credential provider الذي يحدده Level 2، ولا تعرض القيم في UI.
- اخفِ قيم الأسرار من stdout/stderr قبل حفظ logs، مع عدم تعديل التقرير الأصلي الذي يجب أن يظل موثوقاً.
- لا تستخدم shell execution.
- طبّق path validation وcanonicalization في Level 2، ولا تعتمد على UI validation كحاجز أمني.
- امنع path traversal وsymlink escape وoverwrite غير المصرح.
- لا تفتح ملفات أو URLs من تقارير غير موثوقة دون تحقق.
- لا تعرض environment dump كاملاً.
- لا ترسل device logs أو crash reports خارج الجهاز دون موافقة صريحة.
- احفظ workspace داخل موقع مشروع/تصدير واضح، وميّز الملفات المولدة عن ملفات المستخدم.

## 17. تجربة الأخطاء والاستعادة

كل خطأ يجب أن يقدم:
1. عنوان مفهوم للمستخدم.
2. diagnostic code ثابت.
3. المرحلة التي فشلت.
4. المصدر المالك للخطأ (Level 2/5/6/7/Toolchain/Device).
5. evidence/report/log location.
6. سبباً تقنياً مختصراً.
7. إجراء استعادة آمن ومحدد.
8. ما إذا كانت إعادة المحاولة آمنة أو تتطلب إعادة generation.

أمثلة:
- Missing ABI artifact: اذكر ABI والدور وartifact ID المفقود؛ لا تخترع مكتبة بديلة.
- Profile schema mismatch: اعرض schema version المطلوبة والفعليّة.
- Wrapper checksum mismatch: أوقف التوليد ولا تتجاوز التحقق.
- IDE not found: احتفظ بالمشروع المولد وقدم Gradle CLI.
- Device unauthorized: اطلب من المستخدم معالجة authorization ثم refresh.
- APK signer mismatch: امنع deploy ولا تقترح تعطيل certificate pin.
- Runtime not ready: اعرض العملية التي وصلت إليها الأدلة، ولا ترفعها إلى Playable.

لا تستخدم رسالة عامة مثل Export failed دون تقرير مفصل.

## 18. التصميم البصري وسهولة الاستخدام

- اتبع ThemeSystem وWidgetStylingEngine في Level 10 بدلاً من ألوان hard-coded.
- استخدم design tokens للون/المسافات/الخطوط/الحالات.
- حافظ على تسلسل بصري واضح: الإجراء الحالي، حالته، النتيجة، ثم التشخيص.
- اعرض progress indeterminate عندما لا توجد نسبة حقيقية؛ لا تصنع نسبة تقديرية.
- وفر keyboard navigation وfocus states وscreen-reader labels حيث تدعم الواجهة.
- اجعل جميع الحالات مفهومة دون الاعتماد على اللون.
- دعم DPI scaling وhigh contrast واللغات الطويلة.
- حافظ على قابلية قراءة logs مع copy/open-location actions.
- لا تجمد النافذة أثناء Gradle/ADB/APA/Perfetto.
- اعرض تأكيداً قبل الكتابة فوق مخرجات أو نشر على جهاز.
- استخدم confirmation dialogs للأفعال التي قد تغير حالة الجهاز أو التوقيع أو الملفات.

## 19. الاختبارات المطلوبة

يجب أن تُضاف اختبارات مع كل طبقة فعلية، ولا يكفي اختبار أن النافذة تفتح.

### 19.1 Unit tests

- request validation وunique IDs.
- state machine transitions.
- schema/CLI version compatibility.
- profile presentation mapping.
- report parsing مع unknown fields وmissing fields.
- diagnostic code mapping.
- cancellation semantics.
- stale report detection.
- output path conflict detection.
- secret redaction.

### 19.2 Process bridge tests

استخدم fake executables أو test fixtures لاختبار:
- argument vector preservation بما في ذلك المسافات والرموز.
- عدم استخدام shell.
- stdout/stderr وlarge output bounds.
- timeout.
- process exit nonzero.
- cancellation وchild process cleanup.
- missing executable/permission denied.
- malformed/missing report.
- process crash قبل report وبعد كتابة artifact جزئي.
- عدم قتل process غير مملوكة.

### 19.3 Contract tests مع Level 2

- generic manifest → Android manifest.
- valid/invalid Android profile.
- dependency closure/hash mismatch.
- ABI map mismatch.
- missing runtime/renderer/audio role.
- backend/shader mismatch.
- output directory not empty.
- symlink/path traversal rejection.
- wrapper checksum mismatch.
- build report ↔ APK hash/metadata consistency.
- deployment report identity consistency.

### 19.4 UI integration tests

- فتح Android Export workspace من Studio navigation.
- حفظ واستعادة layout والحالة غير الحساسة.
- الانتقال بين المراحل.
- disabled/enabled actions بحسب state.
- progress وlogs وdiagnostics.
- إعادة فتح report سابق.
- عدم تجمد UI thread.
- keyboard/focus/accessibility.
- تغيير المشروع أثناء عملية جارية.
- تعطل Level 2 CLI أو عدم توفره.

### 19.5 End-to-end acceptance

على بيئة بناء فعلية:
1. اختيار مشروع test fixture معروف.
2. توليد snapshot وmanifest.
3. Generate project.
4. Gradle sync/build variant.
5. تحقق APK/AAB وhash/signature.
6. تثبيت APK على جهاز محدد.
7. إثبات Activity resumed.
8. إثبات Level 6 Runtime readiness.
9. إثبات Level 5 real-scene render smoke test.
10. Level 7 audio/lifecycle test إذا كان مطلوباً.
11. اختبار فقد الاتصال/إلغاء العملية/إعادة تشغيل Studio.
12. حفظ جميع reports/logs مع build/device identity.

يجب أن تُحفظ نتائج الاختبار كأدلة مستقلة، ولا تُكتب قيم نجاح ثابتة في fixtures على أنها نتائج تشغيل حقيقية.

## 20. مراحل التنفيذ المقترحة

### Phase 0 — Contract audit
- جرد public APIs وCLI schemas والتقارير الحالية.
- توثيق ownership ونسخ schema.
- حصر الفجوات في AndroidGameExportUI/EditorUI/Level 2.
- لا يبدأ بناء UI جديد قبل معرفة نقطة registration الحالية.

### Phase 1 — Workspace shell
- تسجيل Android Export workspace في navigation/command routing.
- إنشاء layout واضح وstate model.
- توحيد process bridge وعدم إنشاء bridge موازية.
- إضافة UI tests للفتح والتنقل والحالات.

### Phase 2 — Project/profile/preflight
- ربط project snapshot وprofile.
- عرض ABI/backend/artifact map.
- قراءة preflight report من Level 2.
- إضافة remediation links والـ validation states.

### Phase 3 — Manifest/generation
- تنفيذ asynchronous compose/extract/generate flow.
- progress/log/report capture.
- cancellation semantics حقيقية.
- workspace locking ومنع overwrite.
- إثبات report/hash provenance.

### Phase 4 — Build and artifact verification
- variants/build IDs.
- Gradle invocation عبر Level 2 contract.
- parse build reports والتحقق من APK/AAB.
- signer/hash/ABI checks.
- فصل Generate عن Build عن Artifact Verified.

### Phase 5 — Android Studio integration
- explicit open-existing.
- IDE discovery من Level 2.
- لا auto-launch.
- اختبارات عدم إعادة التوليد أو overwrite.

### Phase 6 — Device/deployment
- دمج Android Devices & Performance workbench.
- اختيار serial صريح.
- deploy verified APK فقط.
- تقارير install/launch/process.
- منع Ready قبل Runtime evidence.

### Phase 7 — Runtime/renderer/audio evidence
- ربط readiness protocol من Level 6.
- ربط scene-render evidence من Level 5.
- ربط audio evidence من Level 7.
- عرض unsupported/not-run states بوضوح.

### Phase 8 — Production hardening
- concurrency/crash recovery.
- security/redaction/path tests.
- UI accessibility/responsiveness.
- host matrix وdevice matrix.
- reproducible build provenance وrelease signing.
- توثيق Known Limitations وعدم ادعاء دعم غير مثبت.

## 21. Definition of Done

لا تعتبر AndroidGameExportUI إنتاجية إلا عند تحقق جميع ما ينطبق:

- [ ] workspace مستقل مسجل داخل Studio وليس نافذة معزولة غير متكاملة.
- [ ] جميع الأوامر المرئية تنفذ عمليات حقيقية أو تظهر Disabled مع سبب.
- [ ] Level 2 هو المصدر الوحيد لعمليات export/build/package/ADB.
- [ ] لا توجد تبعية عكسية من Levels 1–9 إلى Level 10.
- [ ] profile/schema/CLI versions معروفة ومتحقق منها.
- [ ] project snapshot وmanifest وreports مترابطة بالـ hashes والـ IDs.
- [ ] جميع العمليات الطويلة asynchronous ولا تحجب UI thread.
- [ ] cancellation معبر عنه بصدق حسب إمكانات العملية.
- [ ] لا توجد shell command concatenation أو device auto-selection.
- [ ] Generate وBuild وArtifact Verify وDeploy حالات منفصلة.
- [ ] Android Studio لا يفتح إلا بإجراء صريح.
- [ ] لا تظهر أسرار التوقيع في logs أو UI.
- [ ] تقارير الفشل قابلة للتشخيص والاستعادة.
- [ ] unit/process/contract/UI tests موجودة ونتائجها منفذة ومسجلة.
- [ ] APK/AAB حقيقي تم بناؤه والتحقق منه على البيئة المستهدفة.
- [ ] تم إثبات التثبيت والتشغيل على جهاز Android فعلي أو emulator مؤهل.
- [ ] لا يتم ادعاء Playable Runtime قبل Level 6 readiness.
- [ ] لا يتم ادعاء 3D rendering قبل Level 5 real-scene smoke test.
- [ ] الأداء والتوافق موثقان عبر أجهزة وABI/backend مدعومة.
- [ ] كل capability غير مكتملة تظهر كـ Not Supported أو Not Verified لا كنجاح.

### 21.1 حالات المنتج المسموح عرضها

| الحالة | معناها الدقيق |
|---|---|
| Project Ready | المشروع صالح لأخذ snapshot وفق Level 2 |
| Preflight Passed | المتطلبات التي فحصها Level 2 اجتازت فقط |
| Export Manifest Valid | Android export manifest اجتاز schema/contract validation |
| Project Generated | مشروع Gradle وُلد بنجاح |
| Build Succeeded | build report/artifact تحقق بنجاح |
| Artifact Verified | APK/AAB metadata/hash/signature اجتازت الفحوص المطلوبة |
| Installed | Package Manager أكد تثبيت artifact المحدد |
| Process Observed | تمت ملاحظة process فقط |
| Runtime Ready | Level 6 أعلن readiness وفق ABI contract |
| Scene Render Verified | Level 5 اجتاز real-scene render test |
| Production Qualified | مصفوفة القبول الكاملة المطلوبة موثقة |

لا تعني أي حالة حالةً تالية لها تلقائياً.

## 22. مراجع التنفيذ داخل المستودع

ابدأ بمراجعة هذه الملفات والعقود قبل تغيير الكود:

- `Levels/Level_10_Studio_Interface_and_User_Experience/README.md`
- `Levels/Level_10_Studio_Interface_and_User_Experience/AndroidGameExportUI/README.md`
- `Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/`
- `Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/README.md`
- `Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/python/compose_android_export_manifest.py`
- `Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/python/gplatform_android_exporter.py`
- `Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/schema/`
- `Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/IDE/AndroidStudio/DOC/27_Android_Game_Runtime_Architecture_Implementation_and_Production_Guide.md`
- `Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/IDE/AndroidStudio/DOC/28_Android_Complete_3D_Renderer_Architecture_Implementation_and_Production_Guide.md`

## 23. مبدأ نهائي

AndroidGameExportUI هو **منسق تجربة تصدير موثوقة** وليس exporter ثانياً. قوته تأتي من وضوح العقود، وإظهار حالة كل مرحلة كما أثبتها النظام المالك، وإدارة العمليات الطويلة بأمان، وربط كل artifact بتاريخه ومصدره، وإعطاء المستخدم سيطرة صريحة على IDE والجهاز والتوقيع والنشر.

يجب أن تجعل الواجهة التعقيد التقني مفهوماً دون إخفاء الحقيقة. إذا كان المشروع قد تم توليده فقط، قل Generated. إذا بُني APK، قل Build Succeeded. إذا بدأ process فقط، قل Process Observed. لا تقل إن اللعبة جاهزة حتى يقدم Runtime وRenderer وبقية الأنظمة الأدلة التي تثبت ذلك.
