# دليل Android GPU Inspector (AGI): تحليل أداء GPU واكتشاف اختناقات الرسوميات والتكامل الإنتاجي مع GPlatform

## 1. الغرض والنطاق

يحدد هذا الدليل كيفية إدخال Android GPU Inspector (AGI) في دورة تطوير ألعاب Android التي تصدرها GPlatform، وكيفية استخدامه لتحليل الإطارات والـ GPU workload واكتشاف الاختناقات الرسومية، وكيفية تحويل نتائج القياس إلى قرارات هندسية واختبارات قبول قابلة للتكرار.

لا يهدف التكامل إلى تضمين AGI داخل اللعبة أو APK، ولا إلى تشغيل أداة التحليل على هاتف اللاعب. AGI أداة تطوير وتحليل تعمل على محطة المطور، وتتصل بجهاز Android عبر ADB، وتجمع traces وفق قدرات الجهاز وبرنامج تشغيل GPU. أما اللعبة المنشورة فتحتوي Renderer وRuntime وAssets فقط، ولا تعتمد على AGI كي تعمل.

يجب أن يغطي التكامل الإنتاجي أربعة مسارات منفصلة ومترابطة:

1. **إعداد الأداة والجهاز:** تثبيت AGI على محطة التطوير، اكتشاف ADB، التحقق من دعم الجهاز والتعريف، وإدارة صلاحيات USB debugging.
2. **التقاط البيانات:** System profiling عند الحاجة، وFrame profiling لتحليل أوامر الرسم والـ pipeline والموارد.
3. **التحليل وربط الأدلة:** ربط trace بإصدار اللعبة وExport ID وRenderer backend وGPU/driver وShader/Asset IDs.
4. **التحسين والتحقق:** تحويل الملاحظة إلى فرضية، تغيير واحد قابل للقياس، إعادة الالتقاط بنفس workload، ومقارنة النتائج مع baseline وحدود الأداء.

**المبدأ الحاكم:** AGI أداة تشخيص خارج Runtime وليست جزءاً من محرك GPlatform. لا تُعلن ميزة GPU على أنها محسّنة اعتماداً على لقطة واحدة أو متوسط FPS وحده، ولا تعتبر نجاح فتح trace إثباتاً لصحة Renderer أو أداء اللعبة على جميع الأجهزة.

## 2. ما هو AGI وما الذي يقدمه؟

Android GPU Inspector هو Profiler مخصص لألعاب وتطبيقات Android. تتضمن قدراته الموثقة:

- **Frame Profiler:** تحليل إطار محدد بعمق، بما في ذلك Vulkan API calls، محتوى framebuffer، draw calls/geometry، بيانات الذاكرة المرتبطة بالأوامر، GPU performance data، pipeline state، shaders وtextures.
- **System Profile:** جمع بيانات أوسع عن النظام والتطبيق، مثل CPU scheduling وATrace وGPU activity/counters وmemory وbattery، بحسب الدعم.
- **Trace analysis:** عرض التسلسل الزمني وأوامر الرسم والموارد ذات الصلة ومعلومات الأداء والأخطاء التي أبلغت عنها عملية التحليل.
- **Graphics API capture:** التقاط Vulkan مباشرة، ودعم مسار OpenGL ES عبر OpenGL on ANGLE حيث تسمح بيئة AGI والجهاز بذلك.

تختلف البيانات المتاحة حسب GPU vendor وdriver وAndroid release ونوع الالتقاط. لا تفترض أن كل عداد GPU أو كل ميزة Frame Profiler متاحة على كل جهاز.

### 2.1 تنبيه حول System Profiling

توثيق Android الحالي يذكر أن **Android Performance Analyzer (APA) هو الأداة الموصى بها حديثاً لتحليل النظام**. لذلك يجب أن يصمم GPlatform تكامله بحيث لا يربط مفهوم System Profiling حصرياً بـ AGI:

- استخدم AGI Frame Profiler عندما تكون المهمة تحليل إطار رسومي وأوامر API والموارد والـ pipeline.
- قيّم APA كمسار System Profiling الموصى به حالياً، وتحقق من حالته وتوفره وملاءمته قبل اعتماده.
- يمكن استخدام AGI System Profiler حيث يكون متاحاً ومفيداً، مع توثيق أن مسار الأداة قد يتغير.
- لا تكتب abstraction باسم AGISystemProfiler ثم تجعلها تمثل كل أدوات التحليل؛ استخدم عقوداً عامة مثل SystemTraceProvider وFrameTraceProvider مع adapters مستقلة.

يجب إعادة مراجعة حالة الأدوات عند كل تحديث سنوي لسلسلة Android Developer Tools.

## 3. ما الذي لا يفعله AGI؟

AGI لا:

- يحل محل Vulkan Validation Layers أو RenderDoc أو LLDB أو Android Studio Profiler.
- يثبت أن اللعبة صحيحة بصرياً أو أن كل shaders سليمة.
- يقيس أداء كل أجهزة Android من جهاز واحد.
- يضمن أن GPU counters متاحة أو قابلة للمقارنة بين الشركات المصنعة.
- يحدد تلقائياً السبب الجذري لكل frame spike.
- يحول OpenGL ES إلى Vulkan في Runtime الخاص باللعبة؛ مسار OpenGL on ANGLE المستخدم في بعض عمليات الالتقاط هو مسار capture خاص بالأداة وليس قراراً بتغيير Backend اللعبة.
- يثبت أن Vulkan أفضل من OpenGL ES أو العكس دون benchmark مضبوط على الأجهزة المستهدفة.
- يجب ألا يضاف إلى APK/AAB أو إلى Release dependencies.

يجب الحفاظ على الفصل بين profiling، وAPI correctness validation، وvisual correctness، وperformance benchmarking، وthermal/power testing.

## 4. موقع AGI في معمارية Android داخل GPlatform

| المكوّن | مسؤوليته في تكامل AGI |
|---|---|
| Level 2 - AssetCooking | توفير Asset IDs وShader artifact IDs وCook manifest ونسخة الأصول التي تساعد في تفسير trace |
| Level 2 - Android Exporter | توليد Debug/Profile build variants، وحفظ Export ID وBuild ID وربطهما بالحزمة |
| Level 2 - Toolchain Resolver | اكتشاف ADB وAGI installation عند الحاجة، والتحقق من الإصدارات والمسارات دون افتراضها |
| Level 2 - ADB Device Orchestrator | تعداد الأجهزة، واختيار serial صريح، والتحقق من authorization والاتصال، وجمع معلومات الجهاز |
| Level 5 - Rendering and 3D Engine | توفير Renderer diagnostics وGPU markers وframe identifiers وبيانات backend والموارد |
| Level 5 - Vulkan Backend | ربط أوامر Vulkan وpipeline/shader/resource metadata بسياق المحرك، ومعالجة validation قبل profiling |
| Level 5 - OpenGL ES Backend | توفير markers وframe identity وبيانات draw/state، مع مراعاة حدود OpenGL on ANGLE capture |
| Level 6 - Runtime and Execution | تحديد frame boundaries، lifecycle transitions، surface recreation، app state ووقت الالتقاط |
| Level 7 - Audio | توفير مؤشرات underruns/latency عند تحليل تداخل ضغط CPU/GPU مع الصوت |
| Level 10 - Android Export UI | عرض Profile build، الجهاز، حالة الاتصال، بدء الالتقاط، فتح trace، وربط النتائج بالتقرير |
| Android Studio / LLDB | تصحيح CPU/native issues التي تظهر كسبب غير مباشر لضعف الأداء |
| AGI / APA / أدوات خارجية | تنفيذ القياس والتحليل خارج اللعبة، وإرجاع ملفات traces وتقاريرها |

### 4.1 حدود المسؤولية

- Level 2 مسؤول عن orchestration والتغليف والهوية والتقارير، وليس تفسير semantics لكل Vulkan draw call.
- Level 5 مسؤول عن Renderer instrumentation والـ resource/shader metadata، وليس تثبيت AGI أو إدارة USB.
- Level 6 مسؤول عن lifecycle/frame context، وليس حساب GPU counters.
- Level 10 واجهة تدير العملية، ولا ينبغي أن تنفذ ADB shell commands أو parsing للـ traces داخل UI thread.
- أدوات Google الخارجية لا تصبح مكتبات Runtime في GPlatform، ولا ينبغي نسخ implementation خاص بها إلى المشروع.

## 5. تثبيت AGI وإدارة نسخته

### 5.1 مكان التثبيت

AGI برنامج Host-side يثبت على Windows أو macOS أو Linux وفق الحزم المدعومة في صفحة التنزيل الرسمية. يجب أن يكون خارج Git repository، وألا تضاف ملفات التثبيت أو executables أو user settings إلى المستودع.

روابط البدء:
- AGI overview/download: https://developer.android.com/agi
- Quickstart: https://developer.android.com/agi/start
- GitHub releases: https://github.com/google/agi

لا تكتب رقم إصدار ثابتاً في الدليل على أنه الأحدث دائماً. يجب أن يسجل Toolchain Lock النسخة التي اختبرها الفريق، مع مصدر التنزيل وchecksum عند توافره.

### 5.2 AGI Tool Resolver

ينبغي أن يوفر Level 2 أو طبقة أدوات التطوير خدمة اكتشاف لا تفترض مساراً واحداً:

`AGIToolDescriptor = (path, version, hostOS, architecture, provenance, checksum)`

المسؤوليات:

1. قبول مسار AGI اختياري من إعدادات المطور أو مسار مثبت معروف.
2. التحقق من وجود executable وصلاحيته للتشغيل.
3. قراءة version/build identity بالطريقة التي تدعمها النسخة المثبتة، دون افتراض CLI flags غير موثقة.
4. حفظ مصدر التثبيت ووقت التحقق ونتيجته.
5. اكتشاف التغيير في الملف التنفيذي وإعادة التحقق.
6. إظهار حالات Missing وUnsupportedHost وPermissionDenied وVersionUnknown وIntegrityMismatch.
7. عدم تنزيل executable أو تشغيل installer بصلاحيات مرتفعة تلقائياً.
8. عدم تغيير PATH العام أو إعدادات النظام.
9. عدم حفظ إعدادات AGI الشخصية مثل ملف .agic في Git.

إذا لم يقدم إصدار AGI واجهة CLI مستقرة أو version command موثوقاً، يسجل Resolver هذه الحقيقة ويعتمد على package metadata أو تحقق يدوي موثق بدلاً من اختراع أمر غير موجود.

### 5.3 توافق الإصدارات

يجب تسجيل:
- AGI version/build.
- Host OS/version/architecture.
- ADB Platform-Tools version.
- Android version/API level للجهاز.
- GPU vendor/model.
- GPU driver version.
- GPlatform build ID وGit revision.
- Renderer backend وshader/pipeline schema versions.

لا تفرض تحديث AGI على جميع المطورين تلقائياً. التحديث يمر عبر smoke test على أجهزة مرجعية، ثم اعتماد نسخة معروفة.

## 6. متطلبات الجهاز وADB والأمان

### 6.1 متطلبات الجهاز

بحسب Quickstart الرسمي، يتطلب AGI جهاز Android مدعوماً يعمل بنظام Android 11 أو أحدث، واتصال USB، وتفعيل ADB debugging، وتعريف GPU متوافقاً مع آلية الالتقاط.

هذه ليست ضمانة أن كل جهاز Android 11+ مدعوم. دعم GPU driver شرط مستقل. ينفذ AGI device validation عند الاتصال الأول، وقد يعيد التحقق بعد تغيير Android version أو GPU driver أو إعداد الجهاز.

### 6.2 Device preflight

قبل السماح بالالتقاط يجب تنفيذ فحوص مستقلة:

- ADB executable موجود وقابل للتشغيل.
- `adb devices -l` يعرض الجهاز المطلوب.
- الجهاز في حالة `device` وليس `unauthorized` أو `offline`.
- تم اختيار serial محدد عند اتصال أكثر من جهاز.
- package/application موجودة ومثبتة.
- التطبيق قابل للتصحيح في Profile/Debug configuration وفق متطلبات AGI.
- Android version وABI وGPU/driver metadata مسجلة.
- AGI device validation ناجح.
- الجهاز غير مشغول بعملية profiling أخرى.
- طاقة الجهاز وحرارته وحالة الشحن موثقة بما يكفي لتفسير القياس.

لا تنفذ `adb -s <serial>` قبل التحقق من serial، ولا تستخدم `adb -d` أو `adb -e` كبديل عن اختيار صريح عندما تكون عدة أجهزة متصلة.

### 6.3 حماية ADB

- USB debugging صلاحية تطوير حساسة، وليست ميزة للمستخدم النهائي.
- لا تطلب من المستخدم تعطيل حماية الجهاز أو تثبيت APK مجهول المصدر.
- لا تحفظ ADB private keys أو بيانات تفويض الجهاز داخل GPlatform.
- لا تسجل محتوى shell أو بيانات شخصية غير لازمة.
- لا تفتح ADB TCP/IP على الشبكة تلقائياً.
- لا تنفذ أوامر cleanup عامة قد تؤثر على تطبيقات أخرى.
- يجب أن تكون كل تغييرات GPU debug settings قابلة للعكس ومحددة باسم package.

## 7. إعداد تطبيق GPlatform لالتقاط AGI

### 7.1 Profile build variant

يجب إنشاء variant مخصص للتحليل، منفصل عن Release، ويحتوي على:

- Native symbols متوافقة مع المكتبات المشمولة.
- Source revision وBuild ID ثابتان.
- Renderer diagnostics وGPU markers.
- عدم حذف shader/resource identity اللازمة للتحليل.
- Debuggable configuration عندما تتطلبها أداة الالتقاط.
- عدم إدراج مفاتيح توقيع Release أو أسرار أو بيانات إنتاج حساسة.
- عدم تشغيل logging كثيف في hot paths.
- إعدادات قريبة من Release في optimization قدر الإمكان عندما يكون الهدف قياس الأداء، مع توثيق أي اختلاف.

لا تعتبر Debug build التقليدي مرجع أداء صالحاً إذا كانت compiler optimization أو assertions أو validation layers تغير workload بشكل كبير. افصل بين:
1. Diagnostic Profile build لاكتشاف correctness/state.
2. Performance Profile build أقرب إلى Release لقياس الأداء.
3. Release build للتحقق النهائي من السلوك والتعبئة.

### 7.2 AndroidManifest

قد يتطلب AGI أن يكون التطبيق debuggable حتى يستطيع Driver instrumentation وVulkan layer الخاصة بالأداة العمل. يجب أن يقتصر ذلك على Debug/Profile variants.

مثال توضيحي في manifest الخاص بملف التطوير فقط:

```xml
<application
    android:debuggable="true"
    ... />
```

لا تضع `android:debuggable="true"` في Release manifest ولا تستخدم manifest placeholder يسمح بتسربه إلى AAB المنشور. أضف اختباراً آلياً يفحص manifest النهائي لكل variant ويرفض Release إذا كان debuggable.

### 7.3 Vulkan requirements

عند استخدام Vulkan native، يذكر Quickstart متطلبات تتعلق بتفعيل Vulkan validation layers وعدم وجود validation warnings/errors قبل profiling. يجب مراجعة تعليمات النسخة الحالية من AGI؛ لا تفترض أن كل إصدار أو جهاز يحتاج الإعداد نفسه.

- أصلح أخطاء Vulkan validation قبل تفسير trace على أنها مشكلة أداء.
- لا تقارن trace مع validation layers enabled بمرجع Release بدون تسجيل هذا الاختلاف.
- لا تشحن validation layers أو AGI APK أو debug layer في اللعبة النهائية.
- إذا تطلبت جلسة التحليل تفعيل GPU debug layer عبر إعدادات Android، احفظ الحالة السابقة، وحدد package والـ layer المقصودين، ثم أزل الإعدادات بعد الجلسة.
- لا تنفذ أوامر تعطيل عامة قبل التأكد من أنها تخص الإعدادات التي أنشأتها الجلسة.

مثال أوامر من Quickstart لتفعيل Vulkan validation layer على جهاز تطوير، مع استبدال القيم والتحقق من ABI والتطبيق:

```bash
app_package=com.example.game
abi=arm64v8a

adb shell settings put global enable_gpu_debug_layers 1
adb shell settings put global gpu_debug_app "$app_package"
adb shell settings put global gpu_debug_layer_app "com.google.android.gapid.$abi"
adb shell settings put global gpu_debug_layers VK_LAYER_KHRONOS_validation
```

تعطيل الإعدادات بعد الجلسة يجب أن يتبع الحالة التي سجلتها الجلسة، وبحسب تعليمات AGI الحالية:

```bash
adb shell settings delete global enable_gpu_debug_layers
adb shell settings delete global gpu_debug_app
adb shell settings delete global gpu_debug_layers
adb shell settings delete global gpu_debug_layer_app
```

هذه أمثلة لأجهزة تطوير فقط. لا تنفذها على جهاز لاعب أو في Release deployment، ولا تجعلها جزءاً من startup الخاص باللعبة.

## 8. التقاط Frame Profile خطوة بخطوة

1. ابنِ Profile variant وسجل Build ID وExport ID.
2. ثبت الحزمة على جهاز Android مرجعي باستخدام ADB Orchestrator.
3. تحقق من package/activity والـ renderer الفعلي.
4. وصل الجهاز عبر USB وافتح AGI.
5. حدد مسار ADB executable عند أول تشغيل.
6. اختر الجهاز والتطبيق الصحيحين.
7. اختر Graphics API المطابق لما تستخدمه اللعبة:
   - Vulkan عندما يستخدم التطبيق Vulkan مباشرة.
   - OpenGL on ANGLE لتطبيق OpenGL ES عندما يكون هذا مسار الالتقاط المناسب المدعوم.
8. اختر نقطة بدء الالتقاط: بداية التطبيق، يدوي، بعد مدة، أو frame محدد، حسب السيناريو.
9. ابدأ workload معروفاً، مثل فتح مستوى محدد أو تشغيل benchmark scene.
10. التقط الإطار المطلوب وانتظر انتهاء عملية capture.
11. افتح trace وتحقق من عدم وجود capture errors.
12. احفظ trace مع manifest metadata خارج Git.
13. سجل أي تدخل يدوي أو تغير في إعدادات الجهاز أثناء الالتقاط.

اختيار Graphics API الخاطئ قد ينتج trace بلا أوامر رسومية مفيدة. لا تفسر trace فارغاً على أنه غياب draw calls في المحرك قبل مراجعة نوع الالتقاط.

### 8.1 Startup frame مقابل steady-state frame

التقاط أول إطار مفيد لفحص:
- إنشاء Vulkan instance/device.
- تحميل shaders/pipelines.
- إنشاء الموارد الأولية.
- تحميل المشهد.
- أول surface presentation.

لكنه لا يمثل الأداء المستقر. لقياس gameplay:
- انتظر انتهاء تحميل المشهد.
- نفذ warm-up ثابتاً.
- التقط إطاراً من workload متكرر.
- سجل frame index ووقت اللعب وحالة الكاميرا والـ scene seed إن أمكن.
- تجنب قوائم البداية أو شاشة التحميل إذا كان الهدف قياس gameplay.

## 9. التقاط System Profile ومتى نستخدمه

System profile يفيد في فهم تداخل GPU مع CPU والذاكرة والطاقة والجدولة، عندما تكون هذه البيانات مدعومة. لكن يجب مراعاة توصية Android الحديثة باستخدام Android Performance Analyzer كخيار موصى به لتحليل النظام.

يستخدم System profiling للتحقيق في:
- CPU thread scheduling وتأخر render thread.
- GPU activity/counters حيث يدعمها الجهاز.
- memory pressure وعمليات تحميل الأصول.
- تداخل عمل التطبيق مع خدمات النظام.
- battery/energy behavior وفق البيانات المتاحة.
- علاقة frame spikes بعمليات أخرى.

لا تخلط بين system trace وframe trace؛ لكل منهما نطاق وأدوات عرض وحدود مختلفة. اربطهما باستخدام timestamps وscenario ID وdevice identity إذا كانت دقة التزامن تسمح بذلك.

## 10. منهجية قراءة Frame Profiler

### 10.1 Commands

راجع تسلسل Vulkan API calls أو الأوامر الرسومية المعروضة. ابحث عن:
- عدد draw calls غير المتوقع.
- تكرار bind/pipeline/descriptor operations.
- انتقالات الموارد والـ barriers.
- command buffers كثيرة أو submissions غير ضرورية.
- انتظار CPU أو synchronization يوقف تدفق العمل.
- render passes/subpasses أو dynamic rendering boundaries.
- عمليات clear/copy/resolve غير مبررة.

لا تعتبر كثرة API calls وحدها دليلاً على GPU bottleneck؛ قد تكون المشكلة CPU submission overhead.

### 10.2 Framebuffer

افحص نواتج render targets بين المراحل:
- هل resolution أعلى من المطلوب؟
- هل هناك overdraw كبير؟
- هل يتم رسم مناطق مخفية؟
- هل post-processing يقرأ ويكتب أهدافاً كاملة دون حاجة؟
- هل توجد passes تنتج نفس المحتوى أو لا تؤثر على الناتج؟
- هل format وMSAA مناسبين للجهاز؟

استخدم framebuffer inspection لتحديد أين تغيرت الصورة أو أين تضيع عمليات الرسم، وليس كبديل عن اختبارات الصورة المرجعية.

### 10.3 Geometry وDraw Calls

راجع:
- عدد vertices/indices لكل draw.
- mesh complexity مقارنة بالمسافة والحجم على الشاشة.
- instancing/batching.
- عدد objects والـ material switches.
- culling effectiveness.
- LOD transitions.
- shadow caster geometry.
- vertex attribute formats وstride.

التحسينات المحتملة تشمل LOD، frustum/occlusion culling، instancing، mesh simplification، وتقليل تكرار المواد. يجب إثبات عدم تدهور الجودة البصرية عبر screenshot/reference tests.

### 10.4 Pipeline وRender State

راجع:
- pipeline switches.
- blend/depth/stencil state.
- cull mode وfront face.
- viewport/scissor.
- attachment formats.
- sample count.
- descriptor bindings.
- dynamic state changes.
- pipeline creation أو cache misses إن ظهرت في البيانات.

تغيير pipeline state يجب أن يتم في Level 5، مع الحفاظ على contracts بين shader reflection وpipeline layout وmaterial system.

### 10.5 Shader

افحص shader stage والموارد والتعليمات أو مؤشرات الكلفة التي تعرضها الأداة:
- fragment workload مرتفع بسبب overdraw أو shader complexity.
- texture sampling كثيف أو divergent access.
- branching غير ملائم.
- precision أو register pressure عندما تكشفه أدوات GPU المتاحة.
- shader variants زائدة.
- texture formats أو sampling settings غير مناسبة.

لا تستنتج عدد registers أو occupancy أو سبب بطء shader من واجهة لا تعرض هذه المعلومات. بعض التفاصيل vendor-specific وتتطلب profiler خاصاً بالشركة المصنعة.

### 10.6 Textures وMemory

افحص:
- texture dimensions وformat.
- mipmap availability/use.
- compression format المناسب للـ GPU.
- حجم render targets.
- lifetime وتكرار إنشاء الموارد.
- transient attachments.
- bandwidth الناتج عن القراءة والكتابة.
- تحميل textures أثناء gameplay.

اربط الموارد بـ Asset ID وCooked artifact hash من Level 2. لا تضع أسماء ملفات المستخدم أو مساراته الخاصة في trace report المنشور.

## 11. تحديد نوع الاختناق: CPU أم GPU أم Memory أم Synchronization؟

يجب أن يصنف التقرير السبب كفرضية مدعومة بالأدلة، لا كحكم آلي قطعي.

| النمط المرصود | فرضية محتملة | ما يجب التحقق منه |
|---|---|---|
| GPU frame duration مرتفع مع CPU submission منخفض نسبياً | GPU-bound | shader cost، overdraw، bandwidth، render resolution |
| CPU render thread يتأخر قبل submission | CPU-bound | draw submission، scene traversal، asset/driver overhead |
| spikes عند تحميل المشهد | streaming/IO/asset bottleneck | Level 2 loading، decompression، allocations |
| stalls حول fences/semaphores | synchronization bottleneck | queue dependencies، ownership transfers، waits |
| ارتفاع زمن الإطار مع ارتفاع الحرارة | thermal throttling | temperature trend، clocks، sustained workload |
| GPU busy منخفض مع frame time مرتفع | CPU wait/present/scheduling أو قياس غير مكتمل | thread scheduling، swapchain pacing، capture validity |
| ارتفاع bandwidth أو memory pressure | memory-bound محتمل | texture formats، render targets، cache behavior |
| shader compilation/pipeline creation أثناء اللعب | runtime compilation/cache miss | Level 5 pipeline cache وLevel 2 shader cooking |

يجب عدم مساواة GPU busy percentage مع نسبة استخدام GPU الشاملة دون معرفة تعريف العداد لدى الشركة المصنعة.

## 12. Frame Budget وقياس النجاح

يحدد GPlatform target frame rate لكل فئة جهاز أو quality tier. أمثلة حسابية:

| الهدف | ميزانية الإطار النظرية |
|---|---:|
| 30 FPS | 33.33 ms |
| 60 FPS | 16.67 ms |
| 90 FPS | 11.11 ms |
| 120 FPS | 8.33 ms |

هذه ميزانية frame pacing وليست وعداً بأن GPU وحده يملك كامل الزمن. يجب أن تشمل CPU/GPU overlap وpresent cadence والـ compositor والتوقيت الحراري.

لا تعتمد على FPS average وحده. احفظ:
- p50/p90/p95/p99 frame time حيث يمكن قياسها.
- عدد frames التي تجاوزت budget.
- GPU duration وCPU duration كل على حدة إذا توفرت.
- stutter count وlong-frame distribution.
- thermal state/temperature trend.
- battery/energy observation في جلسات sustained.
- جودة الصورة والـ resolution والـ quality settings.

يجب مقارنة نفس المشهد ونفس الجهاز ونفس build configuration ونفس renderer ودرجة الحرارة الأولية قدر الإمكان.

## 13. Instrumentation داخل Level 5 وLevel 6

### 13.1 GPU markers

يجب أن يوفر Renderer markers ذات أسماء ثابتة ومفيدة، مثل:
- Frame/Begin
- Shadows
- DepthPrepass
- GBuffer
- Lighting
- Transparent
- PostProcess
- UI
- Present

استخدم API markers المتاحة والمناسبة للـ backend. في Vulkan يمكن استخدام debug utils labels عند توفر الامتداد والدعم. لا تجعل marker calls إلزامية في Release إذا كانت تكلفتها أو توفرها غير مناسب؛ يمكن التحكم بها عبر build/profile configuration.

### 13.2 CPU trace sections

أضف ATrace/Perfetto-compatible sections أو نظام trace داخلياً للمناطق:
- MainThread.Update
- RenderThread.BuildCommands
- AssetStreaming
- ShaderPipelineCache
- Audio.Mix
- AndroidHost.SurfaceLifecycle

لا تضع أسماء ديناميكية غير محدودة أو بيانات شخصية داخل marker labels. لا تسجل كل object باسم فريد لأن ذلك يرفع حجم trace ويصعب التحليل.

### 13.3 Frame identity

يجب أن ينشئ Level 6/5 frame identity مستقراً داخل build:
- monotonically increasing frame index.
- scene/scenario ID.
- renderer backend.
- quality tier/resolution.
- camera/test state.
- build/export identity.

إذا لم تستطع AGI استهلاك marker أو metadata مباشرة، احتفظ بها في sidecar manifest يربط trace بالـ frame scenario دون تعديل صيغة trace الداخلية.

## 14. الربط مع Level 2: Toolchain وADB وAssetCooking وExporter

### 14.1 Toolchain Resolver

AGI اختياري في بعض workflows، لذلك يجب أن يميز Resolver بين:
- Required: ADB/SDK/NDK لبناء ونشر Android.
- Optional profiling: AGI أو APA أو أدوات vendor.
- Unsupported: Host/device combination غير مدعوم.

غياب AGI لا يمنع تصدير APK/AAB ولا تشغيل اللعبة. لكنه يمنع أو يعطل فقط workflow التحليل الذي يحتاج AGI.

### 14.2 ADB Orchestrator

يوفر API داخلياً على مستوى المفهوم:
- enumerateDevices()
- inspectDevice(serial)
- validateAuthorization(serial)
- installProfileBuild(serial, artifact)
- launchScenario(serial, scenario)
- collectDeviceMetadata(serial)
- restoreProfilingSettings(serial, session)

هذه أسماء عقود تصميمية وليست ادعاءً بأنها APIs موجودة حالياً في GPlatform. يجب مواءمتها مع واجهات ADB الفعلية الموجودة في Level 2 عند التنفيذ.

### 14.3 AssetCooking

يجب أن ينتج AssetCooking metadata تساعد في تفسير trace:
- Asset stable ID.
- source revision/hash.
- cooked artifact hash.
- texture dimensions/format/mip levels.
- mesh vertex/index counts.
- material/shader IDs.
- compression/streaming settings.

لا حاجة إلى إدراج كل metadata في APK إذا كان حجمها أو خصوصيتها غير مناسب؛ يمكن حفظها في profile manifest خارجي مرتبط بـ Export ID.

### 14.4 Exporter

يجب أن يولد Exporter profile build reproducible:
- variant name وbuild type.
- package/application ID.
- ABI list.
- backend selection.
- shader compiler/target versions.
- native symbols identity.
- manifest debuggable state.
- Build ID وExport ID.
- toolchain lock identity.

يجب ألا يغير Profile export إعدادات Release export أو يترك GPU debug flags على الجهاز.

## 15. التكامل مع Level 5: Vulkan وOpenGL ES وShader Pipeline

### 15.1 Vulkan

AGI Frame Profiler يقدم فحصاً عميقاً لأوامر Vulkan وpipeline/resources. يجب أن يربط Level 5:
- Vulkan device/driver identity.
- queue family وsubmission context عند توافره.
- render pass أو dynamic rendering region.
- pipeline/shader IDs.
- descriptor/resource identities.
- synchronization events.
- swapchain format/extent/present mode.

لا تضف Vulkan debug layer إلى Release. ولا تجعل AGI شرطاً لتشغيل Vulkan backend.

### 15.2 OpenGL ES

قد يستخدم AGI مسار OpenGL on ANGLE لالتقاط تطبيق OpenGL ES عبر تحويل أوامر الرسوميات إلى Vulkan لأغراض tracing. هذا لا يعني أن اللعبة نفسها تعمل على Vulkan، ولا أن trace يطابق تماماً مسار GLES الأصلي من ناحية الكلفة.

لذلك:
- سجل أن backend الأصلي هو OpenGL ES.
- سجل أن capture path هو OpenGL on ANGLE.
- لا تقارن أرقام هذا trace مباشرة مع Vulkan trace وتستنتج تفوق backend.
- استخدم device/vendor profiling وbenchmarks مستقلة لتقييم GLES الحقيقي.
- احتفظ بمسار fallback للتحليل عندما لا يكون ANGLE capture متاحاً.

### 15.3 Shader Toolchain

اربط كل Shader artifact بـ:
- shader source hash.
- compiler/version/arguments.
- target environment.
- SPIR-V version عند Vulkan.
- variant defines.
- reflection schema.
- pipeline cache identity.

إذا كشف trace كلفة shader مرتفعة، يجب أن يستطيع المطور العودة إلى المصدر والـ variant والـ material الذي أنتجه. لا تعتمد على أسماء shaders وحدها؛ استخدم stable IDs.

## 16. التكامل مع Level 6: Lifecycle وSurface وFrame Pacing

قد يتغير سلوك Renderer عند:
- إنشاء Activity/GameActivity.
- إنشاء أو فقد Android Surface.
- pause/resume.
- تغيير orientation أو resolution.
- app background/foreground.
- تبديل refresh rate.
- thermal/power state changes.

يجب أن يسجل Runtime lifecycle transitions مع timestamps وframe identity. ولا يجوز أن يستمر profiling session في افتراض أن surface أو swapchain صالح بعد فقده.

يجب اختبار:
- بدء الالتقاط أثناء gameplay وليس أثناء إعادة إنشاء surface.
- إيقاف/استئناف التطبيق أثناء جلسة القياس.
- إعادة إنشاء swapchain.
- تغيير دقة العرض أو refresh rate.
- إغلاق التطبيق أثناء capture.
- فشل ADB أو انقطاع USB أثناء الجلسة.

إذا حدث lifecycle transition أثناء الالتقاط، ضع علامة على trace session وقد تحتاج إلى استبعادها من المقارنة.

## 17. التكامل مع Level 7: Audio وCPU contention

AGI ليس Audio Profiler، لكن GPU load قد يتزامن مع:
- audio callback deadline misses.
- underruns.
- زيادة CPU scheduling latency.
- streaming/decompression.
- memory bandwidth contention.

يجب ربط audio diagnostics مع trace timestamps دون تسجيل الصوت نفسه. لا تنفذ profiling أو logging ثقيل داخل real-time audio callback. إذا تزامن GPU saturation مع audio underruns، افحص CPU scheduling وmemory pressure والـ thread priorities، ولا تفترض أن خفض shader complexity وحده سيحل المشكلة.

## 18. تكامل Level 10: واجهة Profiling احترافية

يجب أن توفر الواجهة workflow واضحاً:

1. اختيار Android project/export.
2. اختيار Profile build أو artifact موجود.
3. اختيار جهاز محدد والتحقق من ADB authorization.
4. عرض Android version وGPU/driver وABI.
5. اختيار backend وcapture type.
6. اختيار scenario وframe capture trigger.
7. بدء AGI أو فتح الأداة بالطريقة المدعومة رسمياً.
8. عرض حالة الالتقاط والأخطاء.
9. حفظ trace في workspace مخصص.
10. إنشاء report يربط trace بالـ build/device/scenario.
11. فتح trace في AGI أو أداة العرض المناسبة.
12. مقارنة القياس مع baseline.

### 18.1 حالات الواجهة

- NotConfigured
- ToolMissing
- DeviceNotConnected
- DeviceUnauthorized
- DeviceUnsupported
- DriverValidationPending
- DriverValidationFailed
- Ready
- Capturing
- CaptureFailed
- TraceReady
- AnalysisPending
- AnalysisComplete
- CleanupRequired

كل حالة يجب أن تعرض سبباً وخطوة علاجية. لا تستخدم Ready لمجرد أن ADB يرى الجهاز؛ يجب أن تنجح متطلبات AGI والجهاز.

### 18.2 عدم تجميد UI

تشغيل AGI أو انتظار ADB أو نسخ trace أو تحليل metadata يجب أن يتم خارج UI thread. استخدم cancellation tokens وtimeouts وprogress events، واحفظ session state بحيث يمكن استعادة التقرير بعد إغلاق الواجهة.

إذا لم يوفر AGI API/CLI مستقراً لإدارة capture، فلا تحاول أتمتة واجهته عبر click scripting هش. ابدأ بفتح AGI على trace/session directory وإرشاد المستخدم للخطوات اليدوية، ثم أضف adapter آلياً فقط عندما يكون مدعوماً وموثقاً.

## 19. Trace Artifact وReport Schema

يجب أن يحتفظ GPlatform بملف manifest جانبي لكل trace. مثال توضيحي:

```json
{
  "schemaVersion": 1,
  "tool": {
    "name": "Android GPU Inspector",
    "version": "recorded-tool-version"
  },
  "capture": {
    "type": "frame",
    "graphicsApi": "Vulkan",
    "scenarioId": "scene_city_day",
    "frameIndex": 1842,
    "timestampUtc": "2026-01-01T12:00:00Z"
  },
  "application": {
    "packageName": "com.example.game",
    "buildId": "build-id",
    "exportId": "export-id",
    "gitRevision": "source-revision",
    "rendererBackend": "Vulkan"
  },
  "device": {
    "model": "device-model",
    "androidApi": 35,
    "abi": "arm64-v8a",
    "gpuVendor": "vendor",
    "gpuModel": "gpu-model",
    "driverVersion": "driver-version"
  },
  "environment": {
    "profileVariant": "profile",
    "resolution": "recorded-resolution",
    "refreshRateHz": 60,
    "thermalState": "recorded-state"
  },
  "artifacts": {
    "traceFile": "capture.trace",
    "traceSha256": "sha256",
    "assetManifestId": "asset-manifest-id",
    "shaderManifestId": "shader-manifest-id"
  }
}
```

القيم أعلاه placeholders وليست بيانات جهاز أو نتيجة حقيقية. يجب التحقق من schema، ومنع مسارات مطلقة أو أسرار أو بيانات شخصية. احفظ trace وmanifest في workspace غير متعقب بـ Git افتراضياً، مع سياسة retention وحجم.

### 19.1 Trace identity

لا يكفي اسم الملف مثل trace1. استخدم session ID فريداً، وhash للملف بعد اكتمال الكتابة، ووقت الالتقاط، وBuild ID. لا تعدل trace الأصلي بعد حساب hash. أي نسخة منقحة أو compressed يجب أن تحمل artifact identity جديداً.

## 20. Workflow تشخيص وتحسين قابل للتكرار

1. **تحديد المشكلة:** frame time spike أو GPU saturation أو stutter أو power regression.
2. **تحديد السيناريو:** مشهد/كاميرا/حركة/دقة/مدة ثابتة.
3. **تحديد baseline:** جهاز وdriver وbuild وbackend وإعدادات ثابتة.
4. **Preflight:** ADB، package، AGI validation، thermal state، workload readiness.
5. **التقاط أول trace:** لا تغير عدة إعدادات في الوقت نفسه.
6. **تصنيف الاختناق:** CPU/GPU/memory/synchronization/thermal أو غير محسوم.
7. **صياغة فرضية:** مثال: fragment workload مرتفع بسبب overdraw في طبقة شفافة.
8. **تحديد المالك:** Level 5 أو Level 2 أو Level 6 أو Level 7.
9. **تغيير واحد:** تعديل قابل للمراجعة والاختبار.
10. **إعادة الالتقاط:** نفس الجهاز والسيناريو والظروف قدر الإمكان.
11. **مقارنة:** p95 frame time وGPU duration وvisual output وthermal trend.
12. **قرار:** قبول التحسين أو رفضه أو طلب بيانات إضافية.
13. **حفظ الدليل:** trace hashes وmanifest وقرار المراجعة.

لا تقبل optimization إذا تحسن benchmark واحد وتدهورت جودة الصورة أو استقرار اللعبة أو جهاز آخر ضمن مصفوفة الدعم.

## 21. مصفوفة الاختبارات

| المجال | الاختبار | معيار القبول |
|---|---|---|
| Tool Resolver | AGI موجود/مفقود/نسخة غير معروفة | حالات دقيقة دون منع Android export |
| ADB | جهاز واحد ومتعدد الأجهزة وunauthorized/offline | اختيار serial صحيح ورسائل واضحة |
| Device validation | جهاز مدعوم وجهاز غير مدعوم | لا يبدأ capture قبل تحقق الدعم |
| Vulkan | Frame capture لمشهد معروف | أوامر وموارد قابلة للفحص ولا توجد capture errors |
| OpenGL ES | OpenGL on ANGLE capture | توثيق capture path وعدم نسبه خطأ إلى backend |
| Lifecycle | pause/resume/surface recreation | trace session معلّمة أو ملغاة بأمان |
| Shader | shader variants متعددة | trace metadata تربط shader IDs بالـ manifest |
| Assets | texture/mesh workload | ربط الموارد بـ cooked asset IDs |
| Performance | baseline مقابل candidate | workload ثابت ومقاييس قابلة للمقارنة |
| Thermal | جلسة قصيرة وأخرى sustained | تسجيل حالة الحرارة وعدم خلط النتائج |
| Audio | ضغط رسومي مع تشغيل الصوت | لا audio callback blocking أو underruns غير مفسرة |
| Security | Profile مقابل Release manifest | Release غير debuggable ولا يحتوي أدوات profiling |
| Cleanup | نجاح وفشل وانقطاع USB | استعادة الإعدادات التي غيرتها الجلسة فقط |
| Storage | trace كبير أو مساحة غير كافية | فشل آمن مع عدم تلف artifacts السابقة |

### 21.1 أجهزة الاختبار

اختر أجهزة فعلية تمثل:
- GPU vendors المختلفة ضمن نطاق الدعم.
- الفئة المنخفضة والمتوسطة والعالية.
- إصدارات Android المدعومة.
- تعريفات GPU مختلفة.
- أحجام ذاكرة ودقات شاشة مختلفة.

لا تعتبر Emulator بديلاً عن GPU هاتف حقيقي لقياس الأداء. يمكن استخدامه لاختبارات تشغيل أو workflow محدودة، لكن القياس النهائي يجب أن يعتمد على الأجهزة المستهدفة.

## 22. Performance Baselines وRegression Gates

ينبغي أن تكون baselines لكل combination مهم من:
- device/GPU/driver family.
- Android version.
- renderer backend.
- quality tier/resolution.
- scenario.
- app build profile.

لا تقارن counter خاصاً بـ Adreno مباشرة بعداد Mali يحمل الاسم نفسه دون فهم semantics. لا تجمع كل الأجهزة في رقم متوسط يخفي regressions على الفئة الضعيفة.

Regression gate يمكن أن يرفض التغيير إذا:
- تجاوز p95 frame time الحد المعتمد.
- زادت نسبة frames المتجاوزة للميزانية.
- زاد GPU duration أو bandwidth فوق tolerance.
- حدثت visual regressions.
- زادت thermal throttling أو power impact.
- ظهرت Vulkan validation errors.
- فشل capture integrity أو لم تتطابق Build IDs.

يجب تحديد thresholds من بيانات فعلية على أجهزة مرجعية، لا اختراع نسب عامة في الوثيقة. لا تجعل AGI شرطاً إلزامياً لكل CI run إذا كانت الأجهزة أو التعريفات أو الأداة غير مستقرة؛ يمكن أن يكون device lab job مجدولاً أو gated على عتاد متاح.

## 23. التعامل مع حدود AGI ومشكلات الالتقاط

### 23.1 Device validation failure

- تحقق من Android version وUSB debugging وADB authorization.
- تحقق من أن GPU driver ضمن الأجهزة المدعومة.
- أعد اختيار الجهاز لإعادة validation وفق التعليمات.
- سجل GPU driver version وأي تحديث حدث.
- لا تتجاوز validation وتعرض trace على أنه موثوق.

### 23.2 Trace لا يحتوي draw calls

- تحقق من اختيار Vulkan أو OpenGL on ANGLE الصحيح.
- تحقق من process/package المستهدف.
- تحقق من أن التطبيق بدأ فعلاً وأن المشهد وصل إلى rendering.
- تحقق من أن Profile build يتيح instrumentation المطلوبة.
- راجع capture errors وdriver compatibility.

### 23.3 Trace غير قابل للمقارنة

- تحقق من اختلاف driver/OS/build/ABI.
- تحقق من اختلاف resolution/refresh rate/quality settings.
- تحقق من أن thermal state مختلف.
- تحقق من validation layers أو debug instrumentation.
- تحقق من اختلاف startup frame عن steady-state.
- تحقق من أن trace لم يتم التقاطه على workload مختلف.

### 23.4 أثر أداة القياس

أي profiler قد يغير سلوك التطبيق أو driver. قارن:
- تشغيل عادي دون profiler.
- Profile build دون capture.
- Profile build مع capture.

استخدم الفرق لتقدير overhead. لا تستخدم trace كمرجع وحيد لقياس latency النهائية إذا كانت آلية الالتقاط تغير التنفيذ.

## 24. الأمن والخصوصية وإدارة artifacts

- لا تضع AGI executable أو ADB keys أو device authorization material في Git.
- لا ترفع traces إلى خدمات خارجية دون سياسة وموافقة واضحة.
- قد تحتوي traces على أسماء عمليات وبيانات موارد ومعلومات عن التطبيق والجهاز؛ تعامل معها كبيانات تطوير حساسة.
- احذف المسارات المطلقة وأسماء المستخدمين من التقارير المشتركة.
- لا تحفظ بيانات حسابات أو أسرار أو بيانات مستخدمين داخل markers.
- افصل Debug/Profile signing عن Release signing.
- امنع إدخال AGI APK أو debug layers أو validation tooling في Release APK/AAB.
- حدد retention وaccess control للـ trace repository الداخلي.
- احتفظ بـ hashes للتحقق من سلامة artifacts.

## 25. خطة التنفيذ داخل GPlatform

هذه خطة تنفيذ معمارية، وليست ادعاءً بأن هذه المكونات موجودة بالفعل.

### المرحلة A: الأساسيات

- جرد ADB Orchestrator وToolchain Resolver الحاليين في Level 2.
- تحديد Profile build variant وBuild ID.
- إضافة Device metadata contract.
- إضافة Renderer frame markers وscenario identity.
- كتابة smoke test يثبت إمكانية التقاط frame على جهاز مرجعي.

### المرحلة B: AGI workflow

- إضافة AGI optional tool descriptor/resolver.
- إضافة preflight وdevice validation status.
- إضافة Profile session manager.
- فتح AGI بالطريقة المدعومة، أو إبقاء capture يدوياً إذا لم توجد واجهة أتمتة مستقرة.
- حفظ trace وsidecar manifest.
- إضافة cleanup/recovery.

### المرحلة C: التحليل والتكامل

- ربط shader/asset IDs بالـ trace manifest.
- ربط lifecycle وCPU trace markers.
- إضافة report UI في Level 10.
- إضافة baseline comparison.
- دعم APA كـ System Profiling provider منفصل وفق حالته الرسمية.

### المرحلة D: الإنتاج

- اختبار مصفوفة أجهزة فعلية.
- التحقق من عدم تسرب debuggable/debug layers إلى Release.
- توثيق حدود دعم GPU/driver.
- قياس profiler overhead.
- إضافة performance regression gates إلى device lab عند توفر العتاد.
- اعتماد toolchain versions وتحديثها باختبارات توافق.

## 26. Definition of Done

لا يعتبر تكامل AGI إنتاجياً حتى تتحقق جميع البنود ذات الصلة:

- [ ] AGI resolver يكتشف الأداة ويعرض version/provenance دون افتراض مسارات ثابتة.
- [ ] غياب AGI لا يمنع Android export أو تشغيل اللعبة.
- [ ] ADB preflight يختار الجهاز الصحيح ويعالج unauthorized/offline/multiple devices.
- [ ] دعم الجهاز وGPU driver validation واضح قبل capture.
- [ ] Profile variant منفصل عن Release.
- [ ] Release manifest لا يحتوي debuggable=true.
- [ ] Vulkan frame capture ينجح على جهاز مرجعي مدعوم.
- [ ] OpenGL ES capture path موثق على الأجهزة التي تدعمه.
- [ ] trace يرتبط بـ Build ID وExport ID وdevice/driver/scenario metadata.
- [ ] Level 5 markers وshader/resource IDs قابلة للربط.
- [ ] Level 6 lifecycle transitions تسجل وتتعامل مع surface recreation.
- [ ] لا يحدث blocking أو logging ثقيل في render/audio hot paths.
- [ ] trace storage آمن وله retention وhash.
- [ ] cleanup يستعيد الإعدادات التي غيرتها الجلسة.
- [ ] baseline comparison يستخدم workload وجهازاً وإعدادات قابلة للمقارنة.
- [ ] اختبارات الأداء تشمل أجهزة فعلية وحرارة مستدامة.
- [ ] توثيق APA/System profiling provider محدث حسب توصية Android.
- [ ] لا توجد ادعاءات دعم أوسع من الأجهزة التي تم التحقق منها فعلياً.

**إثبات الإنتاج** يتطلب traces فعلية محفوظة مع manifests على أجهزة مرجعية، وإظهار أن الفريق استخدمها لاكتشاف bottleneck ثم قياس التحسن بعد إصلاحه. وجود هذا الدليل أو تثبيت AGI وحده لا يثبت أن تكامل GPlatform أصبح جاهزاً.

## 27. مراجع رسمية

1. Android GPU Inspector overview and downloads: https://developer.android.com/agi
2. AGI quickstart and device requirements: https://developer.android.com/agi/start
3. Frame profiling overview and captured data: https://developer.android.com/agi/frame-trace/frame-profiler
4. System profiling overview and current APA recommendation: https://developer.android.com/agi/sys-trace/system-profiler
5. Android game development tools and profilers: https://developer.android.com/games/develop/vulkan/tools-and-advanced-features
6. AGI source/releases: https://github.com/google/agi

يجب مراجعة الروابط الرسمية قبل تحديث متطلبات AGI أو APA أو دعم الأجهزة؛ فهذه الأدوات وواجهاتها وتوصيات Android تتغير بمرور الوقت.
