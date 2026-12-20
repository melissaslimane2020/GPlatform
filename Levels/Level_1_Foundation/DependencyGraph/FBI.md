# FBI — التقرير الجنائي لنظام DependencyGraph

> **نوع الفحص:** مراجعة ساكنة للمصدر والعقود والتكاملات والاختبارات.  
> **العقد الرسمي:** `README.md` في المجلد نفسه.  
> **المسار:** `Levels/Level_1_Foundation/DependencyGraph`  
> **الفرع:** `main`  
> **Commit المصدر المفحوص:** `60767de1faf58deb1020f7c0750bd92ff5932db3`  
> **تاريخ الفحص:** 2026-12-20  
> **تنبيه الإثبات:** لم يتم تشغيل CMake أو Build أو CTest في هذه الجولة. النتائج أدناه مبنية على الملفات الفعلية ومطابقتها بالعقد؛ ولا تعني نجاح اختبارات تشغيلية.

## طريقة قراءة كل نتيجة

كل نقطة تحدد **اسم المشكلة**، ثم **الملفات الواجب تعديلها أو إنشاؤها**، ثم شرحاً مختصراً لما يجب فعله، وأخيراً **المشكلة التي تواجه المستخدم** بسبب النقص الحالي.

---

## P0 — عيوب مانعة للبناء أو تمنع تحقيق وظيفة المنتج الأساسية

- **المشكلة: مصادر CMake غير موجودة في المسارات المعلنة — P0**
  - **الملفات الواجب تعديلها:**
    - `Subsystems/integrations/CMakeLists.txt`
    - `Subsystems/integrations/MemoryResources/ResourceSubsystemAdapter.cpp`
    - `Subsystems/integrations/MemoryResources/ResourceSubsystemAdapter.hpp`
    - إضافة/ربط مصدر Audio الفعلي في موقعه الصحيح.
  - **ما يجب تعديله:** قائمة المصادر في CMake تشير إلى `ResourceSubsystemAdapter.cpp` و`AudioSubsystemAdapter.cpp` بجوار ملف CMake، بينما Resource موجود داخل `MemoryResources/` ولا يوجد Audio source في مجلد التكاملات هذا. يجب تصحيح المسارات أو نقل الملفات بقرار ملكية واضح، وعدم الإشارة إلى ملفات غير موجودة.
  - **المشكلة التي تواجهني:** تهيئة CMake لهدف `GPlatformSubsystemAdapters` معرضة للفشل قبل الوصول إلى مرحلة التجميع، وبالتالي قد يتعطل بناء المستهلكين الذين يربطون الهدف.

- **المشكلة: النظام المنفذ ليس محرك DependencyGraph العام الموصوف في README — P0**
  - **الملفات الواجب تعديلها/إنشاؤها:**
    - `Subsystems/include/GPlatform/Subsystems/Subsystems.hpp`
    - `Subsystems/src/Subsystems.cpp`
    - إنشاء `GraphNode.hpp` و`GraphEdge.hpp` و`GraphContext.hpp` و`GraphSnapshot.hpp` ضمن `Subsystems/include/GPlatform/DependencyGraph/`.
    - إنشاء ملفات تنفيذ مستقلة مقابلة ضمن `Subsystems/src/DependencyGraph/`.
  - **ما يجب إضافته:** فصل نموذج Graph عام عن نموذج Subsystem Lifecycle. يجب أن يدعم Node وEdge وConstraint وContext وSource وSnapshot بهويات مستقرة، وألا يكون كل عنصر في المنصة مضطراً إلى التحول إلى `SubsystemDescriptor`.
  - **المشكلة التي تواجهني:** لا أستطيع استخدام النظام كمصدر موحد لاعتماديات الأصول والملفات والحزم والإضافات والخدمات والمهام والبناء والتصدير؛ الموجود أساساً مدير اعتماديات وحدات ودورة حياتها.

- **المشكلة: أنواع العلاقات المطلوبة غير ممثلة — P0**
  - **الملفات الواجب تعديلها/إنشاؤها:**
    - `Subsystems/include/GPlatform/Subsystems/Subsystems.hpp`
    - `Subsystems/src/Subsystems.cpp`
    - إنشاء `DependencyGraph/GraphEdgeType.hpp` و`DependencyGraph/GraphConstraint.hpp`.
  - **ما يجب إضافته:** تمثيل علاقات مستقلة ذات دلالة مثل `Requires` و`Uses` و`BuildsOn` و`LoadsAfter` و`InitializesAfter` و`References` و`Contains` و`ConflictsWith` و`Provides` و`OptionalRequires` و`Replaces`. الموجود حالياً `DependencyKind::Required/Optional` فقط.
  - **المشكلة التي تواجهني:** تختلط علاقة الاعتماد الإلزامي بعلاقة الاستخدام أو المرجع أو الترتيب أو الاحتواء؛ وقد ينتج عن ذلك تحليل وترتيب غير صحيحين لمجالات المنصة المختلفة.

- **المشكلة: غياب دورة تحديث ذرية ولقطة معتمدة للرسم — P0**
  - **الملفات الواجب تعديلها/إنشاؤها:**
    - `Subsystems/src/Subsystems.cpp`
    - `Subsystems/include/GPlatform/Subsystems/Subsystems.hpp`
    - إنشاء `DependencyGraph/GraphTransaction.hpp` و`GraphSnapshotStore.hpp`.
  - **ما يجب إضافته:** استقبال التغييرات في معاملة، التحقق منها، بناء نسخة مرشحة، تحليلها، ثم اعتمادها كوحدة واحدة. عند الفشل تبقى آخر لقطة سليمة منشورة. يجب ربط كل نتيجة برقم revision/معرف snapshot.
  - **المشكلة التي تواجهني:** لا توجد طبقة Graph منشورة ذات دورة اعتماد ذرية يمكن للمستهلكين الرجوع إليها؛ الموجود Snapshot للـRegistry وPlan ناتج عن Resolve، وليس تاريخاً أو نسخة Graph معتمدة.

## P1 — عيوب صحة التحليل ودورة الحياة والتكامل

- **المشكلة: Recover يضاعف Registry lifecycle lease — P1**
  - **الملفات الواجب تعديلها:**
    - `Subsystems/src/Subsystems.cpp`
    - `Subsystems/include/GPlatform/Subsystems/Subsystems.hpp`
    - `Subsystems/tests/SubsystemsTests.cpp`
  - **ما يجب تعديله:** عند نجاح `Recover` يتم تعيين `initialized_ = false` دون تحرير `registry_lease_`. إذا أعاد المستهلك استدعاء `Initialize`، يستدعي `BeginLifecycle` مرة أخرى. يجب فرض invariant بامتلاك Lease واحد كحد أقصى، وجعل استرداده جزءاً من عملية Recovery واضحة.
  - **المشكلة التي تواجهني:** قد يبقى Registry مجمداً بعد Shutdown؛ فتفشل عمليات Register/Unregister/Clear برسالة Busy رغم انتهاء دورة الحياة.

- **المشكلة: Recover يعيد التهيئة دون تنظيف الوحدات السابقة — P1**
  - **الملفات الواجب تعديلها:**
    - `Subsystems/src/Subsystems.cpp`
    - `Subsystems/include/GPlatform/Subsystems/Subsystems.hpp`
    - `Subsystems/tests/SubsystemsTests.cpp`
  - **ما يجب تعديله:** بناء Recovery Plan يحدد الوحدات التي تم تهيئتها أو تشغيلها وما يجب إيقافه وتنظيفه قبل إعادة التهيئة. لا يجوز إعادة Initialize لوحدة تحتفظ بموارد من الدورة السابقة إلا إذا كان عقدها يضمن idempotency.
  - **المشكلة التي تواجهني:** احتمال تكرار إنشاء موارد أو threads أو مقابض أو تسجيلات، وظهور تسربات أو حالة داخلية مزدوجة بعد التعافي.

- **المشكلة: فشل Start لا يعوض الوحدة التي فشل callback الخاص بها — P1**
  - **الملفات الواجب تعديلها:**
    - `Subsystems/include/GPlatform/Subsystems/Subsystems.hpp`
    - `Subsystems/src/Subsystems.cpp`
    - `Subsystems/tests/SubsystemsTests.cpp`
  - **ما يجب تعديله:** إضافة عقد cleanup/rollback صريح لبدء التشغيل الجزئي، أو فرض عقد موثق وقابل للاختبار يجعل callback مسؤولاً عن تنظيف موارده قبل إرجاع الفشل. يجب اختبار فشل يحدث بعد تخصيص جزئي.
  - **المشكلة التي تواجهني:** قد تظل موارد الوحدة التي فشل Start فيها محجوزة، بينما يظن المستهلك أن التراجع أعاد النظام إلى حالة سليمة.

- **المشكلة: لا يوجد RAII مضمون لتحرير Registry lease — P1**
  - **الملفات الواجب تعديلها:**
    - `Subsystems/include/GPlatform/Subsystems/Subsystems.hpp`
    - `Subsystems/src/Subsystems.cpp`
    - `Subsystems/tests/SubsystemsTests.cpp`
  - **ما يجب تعديله:** استبدال العلم `registry_lease_` بمالك Lease غير قابل للنسخ يحرر نفسه تلقائياً، مع تحديد سلوك تدمير Orchestrator أثناء وجود callbacks أو أثناء التشغيل.
  - **المشكلة التي تواجهني:** إذا دُمّر Orchestrator دون Shutdown صريح، قد يبقى Registry في حالة تجميد دائمة طوال عمره.

- **المشكلة: كشف الدورة يعيد رسالة عامة ولا يحدد مسارها — P1**
  - **الملفات الواجب تعديلها:**
    - `Subsystems/src/Subsystems.cpp`
    - `Subsystems/include/GPlatform/Subsystems/Subsystems.hpp`
    - إنشاء `DependencyGraph/StronglyConnectedComponents.hpp` وملف التنفيذ والاختبارات.
  - **ما يجب تعديله:** إضافة SCC algorithm وإرجاع العقد والعلاقات المشاركة ومسار دورة مفهوم، مع تصنيف الدورة حسب نوع العلاقة والسياق.
  - **المشكلة التي تواجهني:** عند ظهور Dependency cycle لا أعرف العناصر التي صنعت الدورة ولا العلاقة التي يجب مراجعتها، ويصعب تشخيص المشكلة وإصلاحها.

- **المشكلة: Resolver لا يحل بدائل المزودين أو تعارضات القدرات — P1**
  - **الملفات الواجب تعديلها:**
    - `Subsystems/include/GPlatform/Subsystems/Subsystems.hpp`
    - `Subsystems/src/Subsystems.cpp`
    - إنشاء `DependencyGraph/CapabilityProvider.hpp` و`DependencySolver.hpp`.
  - **ما يجب تعديله:** إضافة قدرات يمكن أن يقدمها أكثر من مزود، وسياسات اختيار حتمية، وبدائل وقيود تعارض واستبدال، واعتماديات انتقالية، وتفسير سبب اختيار مزود أو استبعاده. الموجود حالياً يعتمد على ID لمزود واحد وإصدار ثلاثي.
  - **المشكلة التي تواجهني:** لا يستطيع النظام إيجاد بديل متوافق عند غياب مزود بعينه، ولا حل حالات تتطلب اختياراً بين حزم أو إضافات متعددة.

- **المشكلة: سياق الاعتمادية لا يمثل المشروع والمعمارية وملف البناء — P1**
  - **الملفات الواجب تعديلها/إنشاؤها:**
    - `Subsystems/include/GPlatform/Subsystems/Subsystems.hpp`
    - `Subsystems/src/Subsystems.cpp`
    - إنشاء `DependencyGraph/GraphContext.hpp`.
  - **ما يجب تعديله:** توسيع `SubsystemPlatformConstraints` إلى Context typed يميز المشروع والمنصة والمعمارية ونوع البناء وملف الإعداد وبيئة التشغيل والميزات، مع قواعد صريحة لعزل السياقات.
  - **المشكلة التي تواجهني:** قد تُخلط اعتماديات مشروع أو منصة أو إعداد مع سياق آخر، ولا يمكن التعبير عن قيود التوافق الكاملة التي يطلبها README.

- **المشكلة: لا توجد استعلامات Graph عامة أو تحليل أثر التغيير — P1**
  - **الملفات الواجب إنشاؤها:**
    - `Subsystems/include/GPlatform/DependencyGraph/GraphQueries.hpp`
    - `Subsystems/src/DependencyGraph/GraphQueries.cpp`
    - `Subsystems/tests/DependencyGraphQueryTests.cpp`
  - **ما يجب إضافته:** APIs للـAncestors/Descendants والمسارات والمكونات المتصلة والعقد المؤثرة والمتأثرة وتحليل أثر تغيير متوقع، مع تفسير المسار ومصدر العلاقة.
  - **المشكلة التي تواجهني:** لا أستطيع معرفة ما الذي سيتأثر إذا تغير أصل أو مورد أو إعداد أو إضافة، ولا استكشاف سلسلة الاعتماديات بصورة موثوقة.

- **المشكلة: لا يوجد تحديث تزايدي أو إبطال نتائج — P1**
  - **الملفات الواجب إنشاؤها/تعديلها:**
    - `Subsystems/src/Subsystems.cpp`
    - إنشاء `DependencyGraph/IncrementalUpdater.hpp` و`IncrementalUpdater.cpp`
    - `Subsystems/tests/DependencyGraphIncrementalTests.cpp`
  - **ما يجب تعديله:** تسجيل ChangeSet لكل تعديل، تحديد الجزء المتأثر، إبطال النتائج القديمة، وإعادة تحليل الجزء المتغير، مع fallback لإعادة البناء الشامل. يجب إثبات تكافؤ النتيجة مع Full Rebuild.
  - **المشكلة التي تواجهني:** لا توجد آلية لإعادة تحليل الجزء المتأثر فقط، وقد يضطر المستهلك إلى إعادة حساب الرسم كاملاً أو الاحتفاظ بمنطق cache خاص به.

- **المشكلة: Snapshot الحالي ليس تاريخاً ولا يدعم Diff/Restore — P1**
  - **الملفات الواجب تعديلها/إنشاؤها:**
    - `Subsystems/include/GPlatform/Subsystems/Subsystems.hpp`
    - `Subsystems/src/Subsystems.cpp`
    - إنشاء `DependencyGraph/GraphSnapshotStore.hpp` و`GraphDiff.hpp`.
  - **ما يجب تعديله:** إنشاء لقطات immutable ذات ID وschema version وسياسة ومصدر، وحفظ تاريخ التغييرات ومقارنة لقطتين وإعادة تحليل لقطة سابقة واستعادة آمنة.
  - **المشكلة التي تواجهني:** لا أستطيع مقارنة حالة الاعتماديات قبل التعديل وبعده أو إعادة إنتاج قرار سابق أو الرجوع إلى لقطة سليمة.

- **المشكلة: لا يوجد Event Contract بعد اعتماد Graph — P1**
  - **الملفات الواجب إنشاؤها/تعديلها:**
    - `Subsystems/include/GPlatform/Subsystems/Subsystems.hpp`
    - `Subsystems/src/Subsystems.cpp`
    - إنشاء `DependencyGraph/GraphEvents.hpp` و`GraphEventDispatcher.cpp`.
  - **ما يجب تعديله:** نشر أحداث typed بعد اعتماد Snapshot فقط، مع event ID وrevision والسياق والمصدر، ودعم deduplication وإعادة المحاولة وعزل المستهلك الفاشل.
  - **المشكلة التي تواجهني:** بقية الأنظمة لا تملك وسيلة موحدة وموثوقة لمعرفة أن الاعتماديات تغيرت أو أن نتائجها أصبحت قديمة.

- **المشكلة: Adapters المجالات لا تتصل بالخدمات المالكة — P1**
  - **الملفات الواجب تعديلها:**
    - `Subsystems/integrations/MemoryResources/ResourceSubsystemAdapter.hpp/.cpp`
    - `Subsystems/integrations/PlatformSubsystemAdapter.hpp/.cpp`
    - `Subsystems/integrations/RendererSubsystemAdapter.hpp/.cpp`
    - `Subsystems/integrations/SceneSubsystemAdapter.hpp/.cpp`
    - `Levels/Level_7_Audio_Engine_and_Audio_Workstation/Integrations/Foundation/AudioSubsystemAdapter.hpp/.cpp`
    - `Levels/Level_6_Game_Runtime_and_Execution/RuntimePluginArchitecture/GPlatform/integrations/DependencyGraph/PluginSubsystemAdapter.hpp/.cpp`
  - **ما يجب تعديله:** هذه الملفات حالياً تمرر `SubsystemDescriptor` عاماً إلى Registry فقط. يجب أن يستقبل كل Adapter واجهة الخدمة الحقيقية، ويستخرج الاعتماديات من حالة المجال الفعلية، ويربط callbacks بالتهيئة والتشغيل والإيقاف والتنظيف الحقيقي.
  - **المشكلة التي تواجهني:** أسماء Resource/Renderer/Scene/Platform/Audio/Plugin توحي بتكامل حقيقي، لكن تسجيل Descriptor وحده لا يربط النظام بالخدمة ولا يضمن أن Lifecycle يؤثر عليها فعلياً.

- **المشكلة: تكامل بقية مستويات GPlatform غير مكتمل — P1**
  - **الملفات الواجب إنشاؤها ضمن مجلدات التكامل المالكة:**
    - `Levels/Level_2_Project_Asset_and_Content_Management/.../DependencyGraphAdapter.hpp/.cpp`
    - `Levels/Level_4_Rendering_and_Graphics/.../DependencyGraphAdapter.hpp/.cpp`
    - `Levels/Level_5_Audio/.../DependencyGraphAdapter.hpp/.cpp`
    - `Levels/Level_6_Video_and_Media_Production/.../DependencyGraphAdapter.hpp/.cpp`
    - `Levels/Level_7_Capture_and_Recording/.../DependencyGraphAdapter.hpp/.cpp`
    - `Levels/Level_8_Build_Packaging_and_Export/.../DependencyGraphAdapter.hpp/.cpp`
    - `Levels/Level_9_Extensibility_and_Integrations/.../DependencyGraphAdapter.hpp/.cpp`
    - `Levels/Level_10_Studio_Interface_and_User_Experience/.../DependencyGraphAdapter.hpp/.cpp`
    - `Levels/Level_11_Control_Commands_and_Automation/.../DependencyGraphAdapter.hpp/.cpp`
  - **ما يجب إضافته:** عقود ومستهلكون حقيقيون لكل مستوى حسب جدول التكامل في README، مع اختبار دورة حياة أو استعلام حقيقي لكل مستهلك. يجب تحديد المسارات النهائية داخل كل مستوى عند إنشاء التكامل وعدم الاكتفاء بملفات placeholder.
  - **المشكلة التي تواجهني:** لا يوجد حتى الآن مصدر اعتماديات موحد يغطي أصول ومحتوى وميديا وبناء وتصدير وواجهة وأوامر المنصة، وتبقى المجالات خارج Runtime/Player/Cooker بلا تكامل مثبت.

- **المشكلة: Factory وConfiguration غير آمنين للتزامن — P1**
  - **الملفات الواجب تعديلها:**
    - `Subsystems/include/GPlatform/Subsystems/Subsystems.hpp`
    - `Subsystems/src/Subsystems.cpp`
    - `Subsystems/tests/SubsystemsTests.cpp`
  - **ما يجب تعديله:** إضافة mutex أو فرض thread-confinement بعقد قابل للتحقق على `SubsystemFactory` و`SubsystemConfiguration`. يجب عدم إرجاع reference إلى map قابلة للتغيير دون ضمان عمر وقفل واضحين.
  - **المشكلة التي تواجهني:** الاستدعاء المتزامن لـRegister/Create أو Set/Get/Values قد يؤدي إلى data race وسلوك غير معرّف.

- **المشكلة: اختبارات Release قد لا تنفذ عمليات الاختبار — P1**
  - **الملفات الواجب تعديلها:**
    - `Subsystems/CMakeLists.txt`
    - `Subsystems/tests/SubsystemsTests.cpp`
  - **ما يجب تعديله:** الاختبارات تضع استدعاءات لها آثار جانبية داخل `assert(...)`، بينما هدف `gplatform_subsystems_tests` لا يفرض إبقاء assertions فعالة في Release. يجب نقل العمليات إلى متغيرات/خطوات مستقلة واستخدام CHECK لا يختفي مع `NDEBUG`، أو ضبط target بشكل صريح.
  - **المشكلة التي تواجهني:** قد يظهر اختبار Release ناجحاً بينما تكون عمليات Register/Resolve/Initialize وغيرها قد أزيلت مع assert، فلا يثبت سلامة النسخة الإنتاجية.

- **المشكلة: اختبارات Recovery والفشل لا تغطي المسارات الحرجة — P1**
  - **الملفات الواجب تعديلها:**
    - `Subsystems/tests/SubsystemsTests.cpp`
    - `Subsystems/integrations/tests/SubsystemAdaptersTests.cpp`
  - **ما يجب إضافته:** اختبارات Recover بعد فشل Start وStop، وتكرار Initialize بعد Recover، وتدمير Orchestrator دون Shutdown، وفشل Start بعد تخصيص جزئي، وفشل cleanup، وقياس Registry lease، وتزامن Factory/Configuration.
  - **المشكلة التي تواجهني:** الاختبارات الحالية تغطي حالات أساسية وبعض فشل Initialize وStop، لكنها لا تكشف الانحدارات المحددة في Recover والـlease والتنظيف الجزئي.

## P2 — نواقص المنتج والحوكمة والأداء وقابلية الاستخدام

- **المشكلة: التشخيص لا يفسر قرار الاعتماد أو الحل — P2**
  - **الملفات الواجب تعديلها/إنشاؤها:**
    - `Subsystems/include/GPlatform/Subsystems/Subsystems.hpp`
    - `Subsystems/src/Subsystems.cpp`
    - إنشاء `DependencyGraph/GraphDiagnostic.hpp`.
  - **ما يجب إضافته:** تشخيص structured يميز Error/Warning/Info ويربط السبب بالعقدة والعلاقة والمصدر والسياق واللقطة، ويشرح سبب القبول أو الرفض أو اختيار مزود.
  - **المشكلة التي تواجهني:** رسائل مثل `Dependency cycle` أو فشل الإصدار لا تقدم سلسلة الأسباب والأدلة اللازمة لتحديد موضع الخلل بسرعة.

- **المشكلة: القياسات لا تغطي أداء Graph وحجمه — P2**
  - **الملفات الواجب تعديلها:**
    - `Subsystems/include/GPlatform/Subsystems/Subsystems.hpp`
    - `Subsystems/src/Subsystems.cpp`
  - **ما يجب إضافته:** قياس عدد العقد والعلاقات، زمن Build/Resolve/Queries، استهلاك الذاكرة، cache hit/miss، وعدد الدورات والمراجع غير المحلولة، مع حدود وretention.
  - **المشكلة التي تواجهني:** لا أستطيع معرفة أداء محرك الاعتماديات أو سبب بطئه أو استهلاكه للذاكرة عند نمو المشروع.

- **المشكلة: لا توجد خطة تنفيذ متعددة المراحل أو فرص توازٍ — P2**
  - **الملفات الواجب تعديلها:**
    - `Subsystems/include/GPlatform/Subsystems/Subsystems.hpp`
    - `Subsystems/src/Subsystems.cpp`
    - إنشاء `DependencyGraph/ExecutionPlan.hpp`.
  - **ما يجب إضافته:** تقسيم الخطة إلى مراحل ومجموعات يمكن تنفيذها بالتوازي عندما تسمح العلاقات، مع سبب ترتيب كل عنصر وrevision صلاحية الخطة.
  - **المشكلة التي تواجهني:** أحصل على ترتيب خطي فقط، ولا أستطيع استغلال التوازي أو معرفة سبب فرض ترتيب معين في عمليات البناء والتهيئة.

- **المشكلة: لا توجد واجهة مرئية لاستكشاف الرسم البياني — P2**
  - **الملفات الواجب إنشاؤها/تعديلها:**
    - إنشاء واجهة ضمن `Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI` أو وحدة DependencyGraph UI المملوكة لذلك المستوى.
    - إضافة عقد API للقراءة والاستعلام ضمن `Subsystems/include/GPlatform/DependencyGraph/GraphQueries.hpp`.
  - **ما يجب إضافته:** عرض تفاعلي للعقد والعلاقات، البحث والتصفية حسب النوع والسياق والمصدر، استكشاف المسارات والأثر، تمييز الدورات والتعارضات، ومقارنة اللقطات.
  - **المشكلة التي تواجهني:** لا أملك وسيلة مرئية لفهم شبكة اعتماديات كبيرة؛ ويظل التشخيص معتمداً على قراءة النصوص أو بناء أدوات منفصلة.

- **المشكلة: غياب اختبارات الأداء والضغط وFuzzing — P2**
  - **الملفات الواجب إنشاؤها:**
    - `Subsystems/benchmarks/DependencyGraphBenchmarks.cpp`
    - `Subsystems/tests/fuzz/DependencyGraphFuzz.cpp`
    - `Subsystems/tests/DependencyGraphStressTests.cpp`
  - **ما يجب إضافته:** مجموعات بيانات كبيرة معلنة، benchmarks للإنشاء والحل والاستعلام، اختبارات ضغط وتزامن، وfuzzing للمعرفات والعلاقات والقيود والتحديثات.
  - **المشكلة التي تواجهني:** لا توجد أدلة كمية على أن النظام يتحمل مشروعات كبيرة أو بيانات غير متوقعة أو تغييرات متزامنة.

- **المشكلة: الواجهة العامة مجمعة في Header واحد — P2**
  - **الملفات الواجب تعديلها:**
    - `Subsystems/include/GPlatform/Subsystems/Subsystems.hpp`
    - ملفات forwarding headers مثل `SubsystemRegistry.hpp` و`DependencyResolver.hpp` و`TopologicalSorter.hpp` و`LifecycleOrchestrator.hpp`.
    - `Subsystems/src/Subsystems.cpp`
  - **ما يجب تعديله:** نقل كل عقد إلى Header مستقل يحتوي تعريفه الفعلي، وتقسيم التنفيذ إلى ملفات Registry وGraph وResolver وLifecycle وDiagnostics وMetrics. إبقاء التوافق عبر umbrella header عند الحاجة.
  - **المشكلة التي تواجهني:** الملفات العامة المنفصلة حالياً تعيد تضمين Header جامع صغير الحجم المعنوي لكنه واسع التبعيات؛ ما يزيد الاقتران ويصعب الصيانة والمراجعة.

- **المشكلة: غياب اختبار مستهلك خارجي للحزمة المثبتة — P2**
  - **الملفات الواجب تعديلها/إنشاؤها:**
    - `Subsystems/CMakeLists.txt`
    - `Subsystems/cmake/GPlatformSubsystemsConfig.cmake.in`
    - إنشاء `Subsystems/tests/ExternalConsumer/` بمشروع CMake مستقل.
  - **ما يجب إضافته:** تثبيت الحزمة في prefix نظيف، ثم بناء مستهلك خارجي باستخدام `find_package(GPlatformSubsystems CONFIG REQUIRED)` والواجهات العامة فقط.
  - **المشكلة التي تواجهني:** نجاح بناء المكتبة داخل المستودع لا يثبت أن الحزمة قابلة للاستهلاك من مشروع مستقل أو أن install/export contract صحيح.

---

## ملخص ترتيب المعالجة

1. **ابدأ بـP0:** إصلاح مصادر CMake، ثم تأسيس Graph Domain العام وفصل نموذج العلاقات عن Lifecycle، ثم ضمان تحديث/نشر Graph ذري.
2. **بعدها P1:** إصلاح Recover وLease والتنظيف الجزئي، ثم بناء الخوارزميات العامة والتكاملات الحقيقية واختبارات الفشل والتزامن.
3. **ثم P2:** استكمال التشخيص والقياس والتوازي والواجهة المرئية وقياسات الأداء والحزمة الخارجية.

## شروط إغلاق النتائج

- لا تُغلق المشكلة بمجرد تعديل ملف أو إضافة اختبار لم يُشغّل.
- عيب CMake لا يُغلق إلا بعد Configure وBuild فعليين لهدف Adapters.
- عيوب Lifecycle لا تُغلق إلا باختبارات تشغيل فعلية تثبت تحرير Lease وعدم تكرار التهيئة وتنظيف الموارد بعد الفشل.
- خوارزميات Graph لا تُغلق إلا باختبارات مسارات وSCC وحل قيود وتكافؤ incremental/full.
- التكامل لا يُغلق إلا باختبار مستهلك حقيقي لكل مجال يثبت اتصاله بالخدمة المالكة.
- Release tests لا تُغلق إلا بإثبات أن عمليات الاختبار تنفذ فعلياً في Release.
- الأداء لا يُغلق إلا بنتائج benchmark/stress قابلة لإعادة الإنتاج.
- هذه الجولة لم تشغّل Build أو CTest؛ لذلك تظل جميع شروط الإغلاق التشغيلية مفتوحة.

## الحكم النهائي

التنفيذ الموجود يقدم نواة فعلية لإدارة اعتماديات Subsystems وترتيب دورة حياتها، مع تكاملات مفيدة ومختبرة في المصدر لـRuntime وPlayer وCooker. لكنه لا يحقق بعد عقد README بوصفه محرك الاعتماديات الموحد للمنصة. أهم المشكلات التي تواجه المستخدم هي خطر فشل بناء Adapters، محدودية النموذج إلى Required/Optional وSubsystem IDs، ضعف Recovery والـLease، غياب التحليل العام والتاريخ والتحديث التزايدي، ووجود Adapters مجالّية لا تتصل بالخدمات التي تحمل أسماءها.

هذا تقرير فجوات وعيوب موثق من المصدر، وليس إعلاناً عن اكتمال الإصلاح أو نجاح اختبارات تشغيلية.
