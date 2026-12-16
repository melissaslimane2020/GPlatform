# الخطة المرجعية الشاملة لنظام DependencyGraph في GPlatform

> **نوع الوثيقة:** تدقيق معماري ثابت + مواصفات مستهدفة + خارطة تنفيذ وقبول.
>
> **المسار القانوني:** `Levels/Level_1_Foundation/DependencyGraph/Subsystems/docs/DEPENDENCY_GRAPH_MASTER_PLAN_AR.md`
>
> **المستودع:** `melissaslimane2020/GPlatform`
>
> **الفرع المرجعي:** `main`
>
> **نسخة المصدر التي بُني عليها التدقيق:** `6f3461cc7702e0e12c17a46d409817c331b5c213`
>
> **حالة الوثيقة:** مرجع تخطيطي وتدقيقي. لا تعني إضافة هذه الوثيقة أن الفجوات البرمجية المذكورة قد أُصلحت.

---

## 1. الملخص التنفيذي

DependencyGraph هو نظام تأسيسي مسؤول عن تحويل علاقات الاعتماد بين الأنظمة الفرعية إلى خطة قابلة للتحقق والتنفيذ. يجب أن يمنع تشغيل نظام قبل جاهزية متطلباته، وأن يضمن ترتيب إيقاف آمن، وأن يوضح سبب فشل الخطة بدقة، وأن يظل مصدر الحقيقة الوحيد لدورة حياة الأنظمة التي تسجل فيه.

يوجد في المستودع تنفيذ C++20 فعلي يتضمن:

- `SubsystemRegistry` لتسجيل أوصاف الأنظمة.
- `SubsystemDescriptor` و`SubsystemDependency` لتعريف الهوية والإصدار والمنصة والاعتماديات.
- `DependencyValidator` للتحقق من التعريفات والإصدارات والمنصات.
- `SubsystemDependencyGraph` و`DependencyGraphBuilder` لبناء الرسم.
- `TopologicalSorter` لإنتاج ترتيب حتمي.
- `DependencyResolver` لبناء خطة التشغيل والإيقاف.
- `LifecycleOrchestrator` لتنفيذ التهيئة والتشغيل والإيقاف.
- آليات أولية للتراجع والتشخيص والقياسات والحالة والاستعادة.
- هدف CMake مستقل واختبارات أساسية.

**الحكم المعماري:** توجد نواة حقيقية وليست مجرد واجهة مرئية، لكنها ليست بعد مدير دورة حياة إنتاجياً مكتمل الضمانات. الأولوية ليست إضافة مزيد من أسماء الأصناف؛ الأولوية هي تصحيح دلالات الاعتماد الاختياري والمنصة، وضبط آلة الحالات والفشل، وحماية التزامن والعمر، ثم إثبات أن مسار تشغيل GPlatform الفعلي يستخدم هذا المنسّق بدلاً من وجود مكتبة مستقلة لا تتحكم في التشغيل الحقيقي.

## 2. نطاق النظام وما لا يدخل في نطاقه

### 2.1 المسؤوليات الأساسية

1. تعريف كل Subsystem بهوية ثابتة وإصدار وعقد تشغيل.
2. تعريف اعتماديات Required وOptional مع قيود التوافق.
3. اختيار مجموعة الأنظمة القابلة للعمل على المنصة والميزات الحالية.
4. اكتشاف الاعتماديات المفقودة وغير المتوافقة والدورات.
5. إنتاج ترتيب تشغيل حتمي يبدأ بالمزوّدات قبل المستهلكين.
6. تهيئة الأنظمة ثم تشغيلها وفق عقد واضح.
7. الإيقاف والإتلاف بترتيب عكسي يحافظ على عمر الاعتماديات.
8. التراجع عند فشل مرحلة، مع توثيق ما نجح وما فشل.
9. نشر حالة قابلة للاستعلام والتشخيص والقياس.
10. توفير عقود تكامل للمستويات الأعلى دون جعل Level 1 يعتمد عليها.

### 2.2 ما لا ينبغي خلطه به

- هذا التنفيذ هو **رسم اعتماديات تشغيل الأنظمة الفرعية** (runtime subsystem dependency graph)، وليس أداة شاملة لتحليل كل `#include` أو روابط CMake أو استدعاءات الدوال في المصدر.
- رسم اعتماديات المشاهد أو الأوامر أو الإضافات له نطاق دلالي خاص. يمكن ربطه بمفاهيم مشتركة عند الحاجة، لكن لا ينبغي دمج كل الرسوم المختلفة في رسم عالمي واحد بلا حدود واضحة.
- لا ينشئ هذا النظام Renderer أو Audio أو Physics أو Storage؛ هو ينسق callbacks حقيقية يقدمها مالك النظام.
- لا ينبغي أن يتحول إلى Service Locator عالمي يسمح لأي طبقة بالوصول العشوائي إلى أي خدمة.

## 3. موضعه في بنية GPlatform

- ينتمي إلى `Level_1_Foundation` لأنه يوفّر آلية تأسيسية تستخدمها المستويات الأعلى.
- لا يعتمد على أي مستوى أعلى.
- يجوز له الاعتماد على عقود أنظمة Level 1 الأخرى فقط إذا كانت هناك ضرورة حقيقية، وباتجاه لا ينشئ دورة.
- الأنظمة الأعلى تسجل نفسها وتعلن اعتمادياتها عبر واجهة عامة؛ لا تنقل منطقها الخاص إلى هذا النظام.
- يجب أن تبقى الملكية الوحيدة لكل ملفات هذا النظام داخل `Levels/Level_1_Foundation/DependencyGraph/`.
- التغييرات في عقود هذا النظام قد تؤثر في كل الأنظمة المسجلة؛ لذلك يلزم توثيق التوافق والإصدارات واختبارات المستهلكين.

## 4. ما يحتويه المستودع فعلياً

المراجعة تمت على الشجرة والملفات المصدرية المتاحة عند commit المذكور في رأس الوثيقة.

### 4.1 طبقة البناء

المسارات الحالية:

- `DependencyGraph/CMakeLists.txt`
- `DependencyGraph/Subsystems/CMakeLists.txt`
- `DependencyGraph/Subsystems/cmake/`

الموجود:

- هدف مكتبة `GPlatformSubsystems` من نوع STATIC.
- واجهة بناء `GPlatform::Subsystems`.
- معيار C++20.
- مسارات include للتطوير والتثبيت.
- إعدادات تحذير للمترجمات.
- إعدادات تثبيت وتصدير CMake.
- خيار اختبارات مستقل `GPLATFORM_SUBSYSTEMS_BUILD_TESTS`.
- واجهة تجميع Level 1 باسم `GPlatformLevel1DependencyGraph` واسم مستعار `GPlatform::Level1::DependencyGraph`.

كما أن `Levels/Level_1_Foundation/CMakeLists.txt` يضيف مجلد DependencyGraph ويربط هدفه ضمن واجهة تجميع Level 1، والجذر يضيف Level 1 إلى تكوين المشروع. هذا يثبت وجود **تكامل على مستوى أهداف CMake**، لكنه لا يثبت وحده أن مسار بدء التشغيل الفعلي لكل تطبيق يمر عبر `LifecycleOrchestrator`.

### 4.2 الواجهة العامة

المسار الرئيسي:

`Subsystems/include/GPlatform/Subsystems/Subsystems.hpp`

ويحتوي فعلياً على تعريفات الهوية والإصدارات والحالات والاعتماديات والأخطاء والنتائج والقيود والمنسّق والسجل والتشخيص والقياسات والمصنع والمقبض.

توجد ملفات رؤوس مركزة مثل:

- `DependencyGraphBuilder.hpp`
- `DependencyPlan.hpp`
- `DependencyResolver.hpp`
- `DependencyValidator.hpp`
- `LifecycleOrchestrator.hpp`
- `SubsystemRegistry.hpp`
- `TopologicalSorter.hpp`

هذه الملفات الصغيرة تعمل حالياً كواجهات include تعيد تضمين الرأس الجامع. هذا مقبول كطبقة توافق/تسهيل مؤقتة، لكنه لا يعني أن كل مفهوم له تطبيق مستقل أو ترجمة مستقلة. يجب الحفاظ على API واحد متسق، وعدم تكرار التعريفات بين الرؤوس.

### 4.3 التنفيذ

المصدر المركزي:

`Subsystems/src/Subsystems.cpp`

يضم حالياً تنفيذ معظم المفاهيم في ملف واحد، ومنها:

- تحليل إصدار رقمي من ثلاثة أجزاء.
- تسجيل وإلغاء تسجيل الأوصاف.
- بناء الرسم والتحقق من عدم وجود دورة.
- ترتيب طوبولوجي حتمي باستخدام هياكل مرتبة.
- التحقق من الاعتماديات المطلوبة والاختيارية وحدود الإصدار والقيود المنصية.
- حل الخطة.
- rollback وإيقاف الأنظمة.
- آلة حالات أولية.
- التشخيص والقياسات.
- الاستعادة والعزل.
- المصنع والمقبض والاستعلام حسب المنصة.

**ملاحظة تنظيمية:** الملف الواحد كبير نسبياً ويجمع مسؤوليات عديدة. تقسيمه إلى وحدات ترجمة متخصصة مستحسن بعد تثبيت العقود، وليس قبل ذلك بطريقة تخلق ملفات شكلية.

### 4.4 الاختبارات الحالية

- `Subsystems/tests/SubsystemsTests.cpp`: اختبارات أساسية للإصدار، وترتيب الاعتماد، والاعتماد المفقود، والدورات، وبعض انتقالات دورة الحياة.
- `DependencyGraph/tests/SubsystemDependencyGraphTests.cpp`: اختبارات لنظامي `GPlatform::Core::SubsystemDependencyGraph` و`GPlatform::Scene::SceneDependencyGraph` الأقدم/المختلفين في النطاق.

يجب عدم احتساب الاختبار الثاني تلقائياً كاختبار للمكتبة الجديدة `GPlatform::Subsystems`؛ فهو يستخدم واجهات ومسارات مختلفة. كما أن وجود ملف اختبار لا يثبت أنه نُفذ بنجاح.

### 4.5 الوثائق والأمثلة

توجد وثائق Architecture وAPI وDependency Model وError Handling وIntegration وLifecycle وTesting وThreading، إضافة إلى أمثلة MinimalRuntime وAdvancedDependencies وملفات خرائط وتغيير.

هذه نقطة إيجابية، لكن الوثائق مختصرة وتحتاج إلى تحويلها إلى عقود قابلة للتحقق، خصوصاً في معنى optional dependency، وسياسة المنصة، وسلوك الفشل، وإعادة المحاولة، وعمر callbacks والمراقبين.

### 4.6 ملفات التكامل

توجد ملفات Adapter تحت `Subsystems/integrations/`، لكن المراجعة تبين أن بعض الرؤوس لا تفعل أكثر من تمرير Descriptor إلى Registry، وأن ملفات التنفيذ قصيرة جداً. هذا ليس بعد تكاملاً وظيفياً مع Runtime أو Renderer أو Scene؛ التكامل الحقيقي يجب أن يسجل callbacks التي تستدعي دورة حياة النظام المضيف الفعلية.

كما أن `Subsystems/integrations/CMakeLists.txt` غير مضاف من `Subsystems/CMakeLists.txt` الحالي. ويحتوي على مراجع مصادر تستحق التصحيح قبل تفعيل الهدف، ومنها مصدر Resource المشار إليه باسم في مستوى مجلد مختلف، وملف Audio المشار إليه لكنه غير ظاهر في شجرة هذا المجلد عند التدقيق. لا ينبغي تشغيل هذا الهدف أو وصفه بأنه مكتمل قبل مطابقة كل مساراته مع الملفات الموجودة.

## 5. نتائج التدقيق: ما يعمل وما يحتاج إلى تحسين

### 5.1 نقاط قوة مؤكدة من قراءة المصدر

1. هوية النظام مميزة بواسطة `SubsystemId`، والتسجيل يرفض التكرار.
2. يوجد تحقق من وجود الاعتماديات المطلوبة.
3. توجد قيود إصدار دنيا وعليا.
4. توجد قيود منصات وقدرات.
5. الدورات والاعتماد الذاتي مرفوضان.
6. الترتيب الطوبولوجي حتمي عند ثبات المدخلات بسبب استخدام حاويات مرتبة.
7. اتجاه الحواف موثق على أنه المستهلك إلى المزوّد؛ ومن ثم يصدر الترتيب المزوّد أولاً.
8. الإيقاف مصمم بترتيب عكسي.
9. توجد محاولة rollback عند فشل التهيئة أو التشغيل.
10. توجد نتائج typed بدلاً من الاعتماد على bool وحده في معظم API.

### 5.2 فجوات حرجة P0

#### P0-01: الاعتماد الاختياري الموجود لا يفرض ترتيباً

`DependencyGraphBuilder::Build` يضيف حواف Required فقط. إذا كان Optional dependency موجوداً فعلاً في Registry، فإن Validator يفحص توافقه، لكن الرسم لا يضمن تشغيله قبل المستهلك.

**المطلوب:** تعريف دلالة صريحة: إذا كان optional provider موجوداً ومقبولاً وتم اختيار تفعيله، فيجب أن يسبق المستهلك عندما يحتاج المستهلك إلى جاهزيته. وإذا لم يكن موجوداً، تسجل ملاحظة تشخيصية ويستمر الحل. لا يجوز أن يعني Optional تجاهل الترتيب عندما يكون المزوّد موجوداً.

#### P0-02: اختيار المنصة مختلط بالتحقق

التحقق الحالي يمر على كل Descriptor في السجل ويرفض الخطة إذا كان أي Descriptor لا يسمح بالمنصة الحالية. هذا لا يناسب Registry قد يحتوي أنظمة Windows وAndroid وDesktop معاً.

**المطلوب:** فصل مرحلتين:
1. اختيار مجموعة الأنظمة المرشحة للمنصة والميزات.
2. التحقق من إغلاق الاعتماديات داخل المجموعة المختارة.

يجب أن يفشل النظام إذا كان subsystem مطلوباً لا يعمل على المنصة، لا لمجرد وجود subsystem آخر غير مطلوب وغير متوافق. ويجب أن تكون سياسة optional dependency غير المتوافقة موثقة.

#### P0-03: callbacks للمراقبين تحت القفل

`ChangeState` يستدعي `OnStateChanged` بينما منسّق دورة الحياة يحتفظ بقفله. إذا حاول Observer استدعاء `State` أو `RemoveObserver` أو عملية أخرى تحتاج القفل نفسه فقد يحدث deadlock. كما أن استثناء Observer قد يقطع عملية الانتقال.

**المطلوب:** جمع أحداث التغيير أثناء حماية الحالة، ثم إطلاق callbacks خارج القفل. يجب عزل استثناءات المراقبين وتحديد ترتيب الأحداث وسياسة إعادة الدخول.

#### P0-04: دورة الحياة لا تملك عقد فشل كاملاً

توجد نقاط غير محسومة في التنفيذ الحالي:
- عند فشل initialize قد يكون callback قد خصص موارد جزئية، لكن لا يوجد عقد واضح لتنظيف الجزء الذي فشل.
- rollback يستدعي stop ثم shutdown للأنظمة التي اكتملت تهيئتها، حتى لو لم تكن قد دخلت مرحلة start.
- عند فشل start تتم إعادة الأنظمة الناجحة إلى Initialized، لكن حالة المنسّق وإمكانية إعادة المحاولة لا تملك سياسة موثقة ومتكاملة.
- `Stop` يسجل استثناءات callbacks ثم يعيد نجاحاً عاماً، ما يخفي فشل الإيقاف عن المستدعي.
- `Shutdown` يتجاهل الاستثناءات بصمت.
- `Recover` يعيد حالة subsystem إلى Registered ويخفض initialized flag، لكنه لا يعيد بناء كل حالة المنسّق والاعتماديات التي بقيت مهيأة.

**المطلوب:** آلة حالات رسمية، ونتيجة مركبة لكل مرحلة، وسياسة cleanup/rollback، وتعريف واضح لإعادة المحاولة والاستعادة. يجب ألا يخفي API فشل callback.

#### P0-05: تغيير Registry بعد بناء الخطة

Registry يسمح بالتسجيل والإلغاء والمسح، بينما المنسّق يحتفظ بخطة مشتقة من Snapshot سابق. يمكن أن يؤدي تغيير Registry بعد Initialize إلى اختلاف بين الخطة والمحتوى الحالي، وقد يتسبب في تخطي callback لنظام أزيل أو عدم إدراج نظام أضيف.

**المطلوب:** تجميد التسجيل بعد إنشاء خطة lifecycle، أو استخدام Registry revision وسنابشوت immutable مرتبط بالخطة. كل تغيير بعد التجميد يجب أن يمر بمعاملة إعادة تكوين صريحة.

#### P0-06: اختبارات التغطية غير كافية

الاختبارات الحالية لا تثبت سلوك optional dependencies الموجودة، أو اختيار المنصة، أو حدود الإصدار، أو أخطاء callbacks، أو deadlock observers، أو إعادة المحاولة، أو تزامن registry، أو إلغاء التسجيل أثناء التشغيل.

**المطلوب:** حزمة اختبارات وحدات وتكامل واختبارات ضغط/تزامن، مع تشغيلها فعلياً وتسجيل نتائجها.

### 5.3 فجوات مهمة P1

1. رسالة الدورة لا تعرض مسار الدورة؛ تعيد رسالة عامة. أضف cycle path أو strongly connected components.
2. لا توجد دلالة موحدة لأسماء IDs: حالة الأحرف، المسافات، الرموز، والتطبيع.
3. لا يتحقق Descriptor من أن minimum version لا يتجاوز maximum version.
4. لا يوجد نموذج قدرات يوفره subsystem ويطلبه subsystem آخر؛ الاعتماد على ID فقط يربط المستهلك بمزوّد محدد.
5. لا توجد سياسة واضحة لإصدارات prerelease أو build metadata؛ الحالي إصدار رقمي بسيط من ثلاثة أجزاء، ويجب توثيق ذلك أو اعتماد SemVer كاملة.
6. `SubsystemQuery::ByPlatform` يفلتر كل Descriptor منفرداً ولا يبني dependency closure ولا يوضح ما إذا كان حذف provider يكسر required consumer.
7. `Unregister` يحمي required dependents لكنه لا يحدد سياسة واضحة للاعتماد الاختياري الموجود.
8. `Clear` لا يفرض أن المنسّق متوقف ولا يملك حارس lifecycle.
9. بعض الحاويات مثل `SubsystemFactory` و`SubsystemConfiguration` ليست متزامنة، ويجب تحديد هل هي thread-confined أم thread-safe.
10. `SubsystemHandle` يحتفظ بمؤشر خام إلى Registry؛ يجب توثيق عمر Registry أو استبداله بمقبض آمن/هوية + weak/shared lifetime مناسب.
11. سجل التشخيص غير محدود الحجم، والقياسات تجمع مددًا تراكمية دون عدد عينات أو توزيعات.
12. لا توجد سياسة timeout أو cancellation أو deadline للـcallbacks.
13. لا توجد آلية صريحة لمنع إعادة الدخول إلى lifecycle من callback نفسه.
14. لا توجد حالة مستقلة واضحة لـ`Initialized` مقابل `Running` في كل حالات الفشل والتراجع والاستعادة.
15. لا توجد revision/hash للخطة لربطها بالتشخيص وملفات التشغيل.

### 5.4 فجوات مهمة P2

- تصدير الرسم إلى DOT وJSON وGraphML.
- واجهة شرح لمسار الاعتماد وسبب اختيار كل نظام.
- تقرير impact analysis: ما الأنظمة التي تتأثر عند تغيير provider.
- قياس fan-in/fan-out والعمق والمكونات شديدة الترابط.
- تحليل strongly connected components على مستوى التقارير، حتى لو رفضت الخطة أول دورة.
- ملفات تعريف تشغيل (profiles) حسب التطبيق والمنصة.
- دعم plugin discovery عبر واجهة منفصلة، مع عدم السماح للإضافات بتجاوز تحقق الرسم.
- قياسات latency لكل مرحلة وعدد retries وفشل rollback.
- اختبار property-based وfuzzing للمدخلات والرسوم.
- Benchmark لأحجام رسم صغيرة ومتوسطة وكبيرة.
- توثيق سياسة التوافق الخلفي وإصدار API.

## 6. أفضل هندسة مستهدفة

### 6.1 مبدأ التصميم

اعتماديات الأنظمة يجب أن تشكل رسماً موجهاً لا دورياً (DAG) داخل كل خطة تشغيل صالحة. لا يكفي أن تكون المجلدات مرتبة أو أن يسجل المطور الأنظمة بالترتيب الصحيح. يجب أن يكون الرسم هو مصدر القرار القابل للفحص، وأن تُفرض قواعده في API والاختبارات.

### 6.2 طبقات داخلية مقترحة

1. **Domain Contracts:** الهوية، الإصدار، أنواع الحواف، Descriptor، القدرات، الأخطاء، الحالة.
2. **Registry & Catalog:** تسجيل descriptors، التحقق من uniqueness، snapshots، revisions، freeze.
3. **Platform Selection:** تحديد الأنظمة المتاحة حسب OS/CPU/graphics/API/features.
4. **Graph Construction:** تحويل descriptors إلى عقد وحواف مع الاحتفاظ بسبب كل edge ومصدرها.
5. **Validation:** missing providers، ranges، duplicate/self edges، platform closure، cycle detection.
6. **Planning:** ترتيب deterministic، phases، shutdown order، optional resolution، plan hash.
7. **Lifecycle Runtime:** initialize/start/stop/shutdown، rollback، cancellation، deadlines، recovery.
8. **Observability:** events، diagnostics، metrics، traces، audit trail.
9. **Integration Adapters:** adapters مملوكة لكل نظام أعلى، تسجل callbacks حقيقية دون نقل ملكية ذلك النظام.
10. **Tooling:** تقارير DOT/JSON، شرح graph، impact analysis، architecture rules.

يجب أن تبقى الطبقات الأولى مستقلة عن أي SDK خاص بالمحرر أو Renderer أو Audio.

### 6.3 اتجاه الحواف والترتيب

يعتمد التنفيذ الحالي اتجاه الحافة:

`consumer -> provider`

أي أن A يعتمد على B، وبالتالي B يجب أن يسبق A. يجب تثبيت هذا الاتفاق في جميع الوثائق والـAPI والاختبارات وأدوات الرسم.

- Startup: providers first.
- Shutdown: reverse startup order.
- عند تساوي عدة عقد مستقلة، يكون الاختيار حتمياً باستخدام ترتيب ID ثابت أو priority موثق.
- لا تستخدم ترتيب التسجيل كبديل عن الاعتماد المعلن.
- لا توازِ تشغيل الأنظمة المستقلة تلقائياً في النسخة الأولى؛ التوازي ميزة لاحقة تتطلب عقد thread-safety وresource affinity.

### 6.4 نموذج الاعتماد المقترح

كل edge ينبغي أن يحمل:

- provider subsystem ID أو capability ID.
- Required / Optional.
- minimum/maximum أو compatibility range.
- مرحلة الحاجة: initialize أو start أو runtime.
- شرط تفعيل اختياري إن وجد.
- platform/feature constraints.
- سبب الاعتماد/وصفه.
- مصدر التصريح (descriptor/plugin/config).
- سياسة عند غياب provider.

بهذا يمكن التمييز بين اعتماد مطلوب للتهيئة واعتماد مطلوب فقط عند التشغيل، وتفسير لماذا وضع planner حافة معينة.

### 6.5 الاعتماد بالقدرات

أضف لاحقاً مفهوم `SubsystemCapability`:

- subsystem يعلن ما يقدمه: مثل `render.device` أو `storage.asset.read`.
- المستهلك يطلب capability مع نطاق إصدار.
- resolver يختار provider واحداً وفق سياسة deterministic: explicit preference ثم priority ثم stable ID.
- لا يسمح بتعدد providers لنفس capability إلا إذا كانت capability مصممة لذلك.
- يحتفظ التقرير بسبب اختيار provider والبدائل المرفوضة.

يجب عدم تطبيق capability resolution قبل إتقان الاعتماد المباشر بالـID؛ فهو تحسين معماري لاحق وليس بديلاً عن إصلاح P0.

## 7. دورة الحياة المستهدفة

### 7.1 حالات النظام

الحالات المقترحة:

- Discovered
- Registered
- Validated
- Planned
- Initializing
- Initialized
- Starting
- Running
- Stopping
- Stopped
- ShuttingDown
- Failed
- Quarantined

لا يلزم أن تكون كل الحالات عامة للمستهلك، لكن يجب أن تكون transitions محددة ومختبرة.

### 7.2 عقد callbacks

ينبغي أن تكون العمليات ذات نتائج typed:

- `initialize(context)`: تخصيص الموارد الأساسية وتجهيز الكائنات دون بدء استقبال العمل.
- `start(context)`: تفعيل النظام وبدء تقديم الخدمة.
- `stop(context)`: إيقاف استقبال أعمال جديدة وانتظار/إلغاء الأعمال وفق deadline.
- `shutdown(context)`: تحرير الموارد نهائياً.
- `rollback(context, completed_phase)`: تنظيف الموارد الجزئية حتى عند فشل callback أثناء المرحلة نفسها.

كل callback يجب أن يوضح هل هو idempotent، وهل يجوز استدعاؤه أكثر من مرة، وما الحد الزمني، وما الذي يحدث إذا رمى استثناءً أو أعاد Failure.

### 7.3 سياسة rollback

- لا تستدعِ `stop` على نظام لم يصل إلى مرحلة start بنجاح إلا إذا كان العقد يصرح بذلك.
- سجّل المرحلة التي اكتملت لكل نظام، لا مجرد قائمة IDs.
- عند فشل initialize: نفّذ cleanup للنظام الذي فشل إذا كان قد أنشأ موارد جزئية، ثم rollback للأنظمة السابقة بترتيب عكسي.
- عند فشل start: أوقف الأنظمة التي بدأت بنجاح بترتيب عكسي، ثم أعدها إلى حالة قابلة للتعريف.
- لا تخفِ أخطاء rollback؛ أرجع الخطأ الأساسي مع قائمة أخطاء التنظيف.
- لا تسمح بإعادة المحاولة حتى تحدد سياسة reset/reinitialize لكل عقدة.

### 7.4 الإيقاف الآمن

- أوقف المستهلكين قبل providers.
- امنع قبول عمل جديد قبل teardown.
- انتظر الأعمال الجارية أو ألغها وفق timeout.
- احتفظ بتقرير الأنظمة التي فشل إيقافها.
- لا تحرر provider إذا كان consumer لا يزال يعمل أو يحتفظ بموارد منه.

## 8. التزامن والعمر وإعادة الدخول

- لا تستدعِ callbacks الخارجية تحت mutex داخلي.
- استخدم snapshot ثابتاً للخطة والـdescriptors أثناء دورة التشغيل.
- حدد نموذج التزامن لكل class: thread-safe أو thread-confined.
- استبدل Observer الخام باشتراك RAII أو token يضمن إلغاء الاشتراك قبل تدمير المستمع.
- لا تجعل callback يعيد الدخول إلى المنسّق بصورة غير محدودة.
- حدد سياسة ترتيب الأحداث إذا تم تجميعها ثم إرسالها خارج القفل.
- ضع اختبارات TSan حيثما كانت البيئة تدعمها، واختبارات stress على register/resolve/observer operations.
- يجب أن تكون ملكية callback captures واضحة؛ لا تحتفظ callbacks بمراجع إلى كائنات قد تنتهي حياتها قبل shutdown.

## 9. المنصات والميزات

يجب أن يدعم resolver catalog متعدد المنصات دون رفضه لمجرد أن بعض الأنظمة غير قابلة للاستخدام في المنصة الحالية.

النموذج المقترح:

1. PlatformContext: النظام، المعمارية، إصدار OS، backend الرسوميات، الميزات المتاحة.
2. Candidate Selection: اختيار الأنظمة التي يمكن تفعيلها.
3. Dependency Closure: التحقق أن كل required provider ضمن المجموعة المختارة.
4. Optional Resolution: تفعيل optional provider إذا كان متاحاً ومتوافقاً، وإلا إضافة diagnostic.
5. Plan Validation: رفض أي required edge لا يمكن تحقيقه.
6. Plan Emission: إنتاج الخطة مع سبب اختيار/استبعاد كل عقدة.

يجب أن تكون قيود المنصة قابلة للاختبار، وألا تكون strings غير موثقة متناثرة في التسجيل.

## 10. الإصدارات والتوافق

- قرر هل العقد يستخدم SemVer كاملة أم إصداراً رقمياً ثلاثياً فقط.
- وثّق inclusive/exclusive range semantics.
- ارفض range معكوساً.
- أضف اختبارات lower bound وupper bound ونسخة خارج النطاق.
- أضف compatibility policy منفصلة عن مقارنة الأرقام إذا كان API قد يحتوي breaking changes.
- أضف contract/API version مستقلاً عن runtime version عند الحاجة.
- لا تعتبر أن تساوي major/minor/patch يضمن التوافق إذا تغيرت دلالات lifecycle.

## 11. التشخيص والمراقبة

كل فشل يجب أن يتضمن:

- subsystem المتأثر.
- المرحلة.
- ErrorCode ثابتاً.
- رسالة بشرية.
- السبب الجذري أو provider المفقود.
- مسار الاعتماد المؤدي إلى الفشل.
- plan revision/hash.
- platform context.
- sequence/time.
- الأخطاء الثانوية الناتجة عن rollback أو shutdown.

القياسات المقترحة:

- مدة resolve/build/validate.
- مدة initialize/start/stop/shutdown لكل نظام.
- عدد نجاحات وفشل callbacks.
- عدد retries وrollback failures.
- عدد العقد والحواف والاختيارية.
- graph depth وfan-in/fan-out.
- مدة انتظار shutdown.
- حجم diagnostics مع سياسة retention.

يجب ألا ينمو سجل الأخطاء بلا حد في التطبيقات طويلة العمر.

## 12. ملفات وبنية مستقبلية مقترحة

هذه **أسماء ملفات مقترحة** لتنظيم التطوير. لا يعني إدراجها هنا أنها موجودة أو يجب إنشاء كل ملف فارغاً. أضف الملف عندما يحتوي مسؤولية فعلية واختبارات مرتبطة بها.

```text
DependencyGraph/
├── CMakeLists.txt
└── Subsystems/
    ├── CMakeLists.txt
    ├── include/GPlatform/Subsystems/
    │   ├── Subsystems.hpp
    │   ├── Types/
    │   │   ├── SubsystemId.hpp
    │   │   ├── SubsystemVersion.hpp
    │   │   ├── SubsystemDescriptor.hpp
    │   │   ├── SubsystemDependency.hpp
    │   │   ├── SubsystemCapability.hpp
    │   │   ├── PlatformContext.hpp
    │   │   └── LifecycleState.hpp
    │   ├── Registry/
    │   │   ├── SubsystemRegistry.hpp
    │   │   ├── RegistrySnapshot.hpp
    │   │   └── RegistryRevision.hpp
    │   ├── Graph/
    │   │   ├── SubsystemDependencyGraph.hpp
    │   │   ├── DependencyGraphBuilder.hpp
    │   │   ├── DependencyValidator.hpp
    │   │   ├── TopologicalSorter.hpp
    │   │   ├── StronglyConnectedComponents.hpp
    │   │   └── DependencyPathExplainer.hpp
    │   ├── Planning/
    │   │   ├── DependencyResolver.hpp
    │   │   ├── DependencyPlan.hpp
    │   │   ├── PlatformSelector.hpp
    │   │   ├── CapabilityResolver.hpp
    │   │   └── PlanFingerprint.hpp
    │   ├── Lifecycle/
    │   │   ├── LifecycleOrchestrator.hpp
    │   │   ├── LifecycleCallbacks.hpp
    │   │   ├── LifecycleContext.hpp
    │   │   ├── StartupTransaction.hpp
    │   │   ├── RollbackManager.hpp
    │   │   ├── ShutdownCoordinator.hpp
    │   │   └── RecoveryManager.hpp
    │   ├── Diagnostics/
    │   │   ├── SubsystemDiagnostics.hpp
    │   │   ├── SubsystemMetrics.hpp
    │   │   ├── SubsystemObserver.hpp
    │   │   └── DiagnosticEvent.hpp
    │   └── Export/
    │       ├── DependencyGraphDotExporter.hpp
    │       └── DependencyGraphJsonExporter.hpp
    ├── src/
    │   ├── Registry/
    │   ├── Graph/
    │   ├── Planning/
    │   ├── Lifecycle/
    │   ├── Diagnostics/
    │   └── Export/
    ├── integrations/
    │   ├── CMakeLists.txt
    │   ├── CoreRuntime/
    │   ├── JobSystem/
    │   ├── EventBus/
    │   ├── MemoryResources/
    │   ├── Configuration/
    │   ├── Renderer/
    │   ├── Audio/
    │   ├── Scene/
    │   └── Plugins/
    ├── tests/
    │   ├── Unit/
    │   ├── Contract/
    │   ├── Integration/
    │   ├── Concurrency/
    │   ├── FailureInjection/
    │   ├── Property/
    │   └── Performance/
    ├── tools/
    │   ├── dependency_graph_report/
    │   └── architecture_rules/
    ├── schemas/
    ├── examples/
    └── docs/
        ├── API.md
        ├── ARCHITECTURE.md
        ├── DEPENDENCY_MODEL.md
        ├── LIFECYCLE.md
        ├── PLATFORM_SELECTION.md
        ├── THREADING.md
        ├── ERROR_HANDLING.md
        ├── INTEGRATION.md
        ├── TESTING.md
        └── DEPENDENCY_GRAPH_MASTER_PLAN_AR.md
```

### قواعد لهذه البنية

- لا تنشئ طبقات include/source لمجرد مطابقة الشجرة؛ انقل الكود عند وجود حدود مسؤولية حقيقية.
- حافظ على رأس جامع للتوافق، لكن اجعل الرؤوس المتخصصة تحتوي عقوداً مستقلة حقيقية.
- لا تجعل كل Integration Adapter يعتمد على جميع أنظمة GPlatform.
- لا تضع implementations للـRenderer أو Audio داخل Level 1.
- لا تكرر نموذج DependencyGraph في مجلدات أخرى؛ استخدم adapters أو واجهات مملوكة للنظام المستهلك.
- ملفات schemas وtools اختيارية إلى أن توجد صيغة تبادل واستخدام فعلي.

## 13. التكامل مع أنظمة GPlatform

### 13.1 ما يجب أن يحدث

كل subsystem مالك في مستواه يوفّر Adapter صغيراً يسجل:

- ID ثابتاً.
- إصدار العقد.
- platform/capability constraints.
- required/optional dependencies.
- callbacks تستدعي initialize/start/stop/shutdown الحقيقية.
- diagnostics خاصة به عند الفشل.

يجب أن يكون التسجيل مركزياً أو موزعاً وفق سياسة واضحة، ثم يُبنى plan واحد لكل runtime host. لا يجوز أن يبني كل تطبيق رسماً متعارضاً أو ينفذ ترتيباً يدوياً موازياً.

### 13.2 أنظمة Level 1

يجب دراسة الاعتماديات الواقعية بين:

- Core Engine Runtime
- Job System
- Event Bus
- Memory Resources
- Configuration
- Logging & Diagnostics
- Tracing & Profiling
- DependencyGraph نفسه

لا تفترض أن جميع هذه الأنظمة تعتمد على بعضها؛ استخرج الاعتماد من عقودها الفعلية. يجب أن تكون خدمات التشخيص والـlogging متاحة مبكراً بما يكفي لتسجيل فشل بدء التشغيل، مع تجنب دورة يكون فيها DependencyGraph معتمداً على خدمة لا يمكن تهيئتها قبله.

### 13.3 المستويات الأعلى

أمثلة مرشدة وليست قائمة dependencies جاهزة:

- Renderer يحتاج platform/device/context/resources بحسب التصميم.
- Scene Runtime قد يحتاج memory, events, job scheduling.
- Editor يحتاج project/configuration/assets/runtime APIs.
- Audio يحتاج device/platform/audio resources.
- Plugin host يحتاج registry/contracts/version validation قبل تفعيل plugin.

لا تضف أي edge إلا إذا كان مطلوباً في التنفيذ الحقيقي، ووثّق مالك العقد وسبب الاعتماد.

## 14. استراتيجية الاختبار المطلوبة

### Unit

- ID فارغ وطويل وغير صالح.
- duplicate registration.
- dependency مفقودة ومكررة وذاتية.
- دورة مباشرة وغير مباشرة.
- ترتيب حتمي مع عقد مستقلة.
- optional غائبة وموجودة ومتوافقة وغير متوافقة.
- min/max boundaries وrange معكوس.
- capability provider resolution.
- platform selection وdependency closure.

### Lifecycle contract

- initialize/start/stop/shutdown بالترتيب.
- فشل كل callback على حدة.
- callback يرمي exception.
- initialize جزئي يحتاج cleanup.
- rollback متعدد الأخطاء.
- stop failure لا يختفي.
- shutdown idempotency وفق العقد.
- إعادة المحاولة بعد failure.
- recovery بعد quarantine.
- unregister/clear قبل وبعد freeze.

### Concurrency

- observer يعيد استدعاء State.
- observer يلغي اشتراكه أثناء event.
- observer يُدمّر بعد unsubscribe.
- عمليات Registry المتزامنة.
- resolve أثناء محاولة تعديل Registry.
- callback يحاول إعادة دخول lifecycle.
- stress لعدد كبير من الأنظمة والحواف.

### Integration

- مسار startup الحقيقي للتطبيق يمر عبر المنسّق.
- فشل Renderer يؤدي إلى rollback للأنظمة التي تعتمد عليه أو تتبعه وفق الرسم.
- إيقاف التطبيق لا يحرر provider قبل consumer.
- platform desktop/mobile ينتج مجموعة مختلفة صحيحة.
- إضافة subsystem جديد لا تتطلب تعديل قائمة ترتيب يدوية في عدة أماكن.

### Property / Fuzz / Performance

- توليد DAG عشوائي والتحقق أن كل provider يسبق كل consumer.
- توليد cycles عشوائية والتحقق من اكتشافها.
- fuzz لمدخلات IDs والإصدارات والقيود.
- قياس resolve على أحجام 10/100/1000/10000 عقدة.
- مقارنة النتائج بين تشغيلات متكررة لضمان determinism.
- قياس الذاكرة وعدد allocations.

## 15. قواعد جودة البناء والتوزيع

1. هدف مكتبة مستقل باسم ثابت وواجهات include مستقرة.
2. توحيد اسم target في build tree وinstall export.
3. التأكد من أن CMake config يستورد targets فعلياً.
4. لا تفعّل integration target قبل أن تتطابق جميع source paths مع الشجرة.
5. لا تعتمد اختبارات module على include directories عامة غير معلنة.
6. لا تربط اختبارات النظام الجديد بواجهات legacy إلا لاختبار adapter محدد.
7. توفير إعدادات build للاختبارات والوحدات منفصلة وواضحة.
8. التحقق من GCC/Clang/MSVC حيثما كانت هذه المنصات ضمن دعم المشروع.
9. عدم استخدام compiler flags غير متوافقة مع المترجم الحالي.
10. توثيق ABI/API compatibility وسياسة التثبيت.

## 16. خارطة التنفيذ ذات الأولويات

### المرحلة P0 — سلامة صحة الخطة

- إصلاح optional dependency ordering.
- فصل platform candidate selection عن validation.
- تثبيت dependency closure.
- إغلاق callbacks تحت lock وإطلاق observer notifications خارج الأقفال.
- تعريف lifecycle state machine وفشل callbacks وrollback.
- تجميد Registry أو ربط الخطة بـrevision immutable.
- إضافة اختبارات لكل الحالات أعلاه.

**بوابة الخروج:** لا يمكن لخطة صالحة أن تبدأ consumer قبل provider مطلوب أو optional مفعّل، ولا يمكن لمنصة أن ترفض أنظمة غير مرشحة لا تخص تشغيلها، ولا يمكن لفشل callback أن يختفي.

### المرحلة P1 — الاعتمادية التشغيلية

- استكمال error aggregation وrollback diagnostics.
- إصلاح recovery وإعادة المحاولة.
- ضبط observer lifetime وRAII subscriptions.
- إضافة timeout/cancellation contracts.
- توحيد semantics للإيقاف والتنظيف.
- اختبار registry mutation وshutdown edge cases.

**بوابة الخروج:** فشل أي مرحلة يترك النظام في حالة معروفة وقابلة للتشخيص، دون callbacks مكررة أو موارد معلقة غير موثقة.

### المرحلة P2 — تكامل GPlatform الحقيقي

- مراجعة call sites في Runtime وPlayer وCooker.
- إنشاء adapters حقيقية لكل subsystem مالك.
- إلغاء الترتيب اليدوي الموازي فقط بعد إثبات تكافؤ السلوك.
- إضافة end-to-end startup/shutdown tests.
- توثيق graph الفعلي لكل host/platform.

**بوابة الخروج:** يوجد دليل مصدر واختبار يثبت أن التطبيق الحقيقي يستخدم هذا المنسّق.

### المرحلة P3 — التحليل والقدرات

- capability-based dependencies.
- تفسير المسارات وSCC.
- plan fingerprint.
- DOT/JSON export.
- impact analysis وarchitecture reports.
- تقارير metrics متقدمة.

**بوابة الخروج:** يمكن للمطور معرفة لماذا اختير subsystem وما الذي سيتأثر عند تغييره.

### المرحلة P4 — قابلية التوسع

- تشغيل متوازٍ للمستويات المستقلة إذا ثبتت سلامة thread affinity.
- plugin lifecycle integration.
- hot reconfiguration transaction.
- performance tuning وlarge-graph benchmarks.
- compatibility tooling وإصدارات API.

**بوابة الخروج:** أي ميزة توسع لا تضعف determinism أو سلامة lifecycle أو قابلية إعادة الإنتاج.

## 17. معايير القبول النهائية

لا يصنف DependencyGraph على أنه Production Ready حتى تتحقق جميع الشروط:

- [ ] تعريف رسمي لاتجاه الحواف.
- [ ] Required وOptional لهما دلالة صحيحة ومختبرة.
- [ ] platform selection وdependency closure صحيحان.
- [ ] الإصدارات والحدود موثقة ومختبرة.
- [ ] الدورة تُكتشف مع مسار تشخيص واضح.
- [ ] ترتيب startup وshutdown حتمي وصحيح.
- [ ] lifecycle transitions مكتملة ومختبرة.
- [ ] rollback ينظف الفشل الجزئي ويبلغ عن أخطائه.
- [ ] observers لا تُستدعى تحت locks ولا تسبب deadlock.
- [ ] Registry snapshot/freeze يمنع stale plans.
- [ ] recovery/retry لها سياسة صحيحة.
- [ ] integration adapters تستدعي أنظمة حقيقية.
- [ ] Runtime وPlayer وCooker تستخدم المنسّق فعلياً حيث يلزم.
- [ ] اختبارات Unit/Contract/Integration/Concurrency تمر.
- [ ] اختبارات failure injection وstress مناسبة.
- [ ] CMake install/export يعملان.
- [ ] لا توجد مصادر مفقودة في أي target مفعّل.
- [ ] docs وfile map تطابق الشجرة الفعلية.
- [ ] لا توجد ملفات placeholder معلنة على أنها تنفيذ.
- [ ] تم توثيق المنصات التي جرى التحقق منها فعلياً.

## 18. قواعد الحوكمة ومنع التراجع

- لا تُضف dependency لمجرد أن subsystem آخر موجود؛ يجب أن يكون هناك احتياج تنفيذي واضح.
- لا تسمح بمرور cycle بحجة أنها مؤقتة.
- لا تستخدم optional لإخفاء required dependency.
- لا تجعل ترتيب التسجيل أو ترتيب ملفات CMake هو مصدر الحقيقة.
- لا تسمح بتسجيل أو حذف subsystem أثناء lifecycle دون transaction معلنة.
- لا تستدعِ كوداً خارجياً تحت locks.
- لا تدّعِ أن النظام متكامل لمجرد وجود adapter header أو CMake target.
- كل إضافة جديدة يجب أن تأتي مع tests وdocs وتحديث dependency contract.
- أي breaking change يجب أن يذكر أثره على كل مستوى أعلى يستهلك الواجهة.

## 19. حدود هذا التدقيق

هذا التدقيق static review للشجرة والملفات التي تم جلبها من commit المذكور. لم يتم في هذا العمل:

- تشغيل CMake أو compiler.
- تشغيل اختبارات الوحدة أو التكامل.
- تنفيذ runtime startup/shutdown.
- اختبار desktop أو mobile فعلياً.
- تشغيل sanitizer أو fuzzing أو benchmarks.
- إثبات جميع call sites في المستودع أو أن كل host يسجل كل أنظمته.

لذلك تصنف الملاحظات على أنها نتائج قراءة مصدر، لا نتائج اختبار ديناميكي. كما أن غياب دليل تكامل في الملفات التي تمت مراجعتها لا يثبت وحده عدم وجود أي تكامل في مكان آخر.

## 20. المراجع الهندسية

- Acyclic Dependencies Principle وفرض حدود الطبقات: [European Commission — Code Quality Review Guidelines](https://ssg-website-ad5a79.pages.code.europa.eu/docs/guides/development-handbook/software-development-lifecycle-in-simpl-programme/software-production-guidelines/coding-guidelines/code-quality-review-guidelines-refinement/)
- تحليل الاعتماديات من المصدر ومقارنة static/dynamic/change-history: [A practice-driven systematic review of dependency analysis solutions](https://link.springer.com/article/10.1007/s10664-011-9158-8)
- Dependency Structure Matrix وإدارة قواعد التصميم: [Using Dependency Models to Manage Complex Software Architecture](https://web.cs.wpi.edu/Research/trg/public/papers/Sangal_LDM_oopsla05-dsm.pdf)

---

**الخلاصة:** يجب أن يصبح DependencyGraph حارساً فعلياً لعقود الاعتماد ودورة حياة الأنظمة، لا مجرد مكتبة ترتيب. الطريق الأكثر أماناً هو إصلاح P0 أولاً، ثم ربطه بمسار Runtime الحقيقي، ثم بناء القدرات والتحليل والتوازي فوق أساس صحيح ومختبر.
