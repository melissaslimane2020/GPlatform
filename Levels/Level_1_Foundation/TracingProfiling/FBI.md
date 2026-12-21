# FBI.md
# التقرير الجنائي لمنظومة TracingProfiling

**المستودع:** `melissaslimane2020/GPlatform`  
**الفرع محل الفحص:** `main`  
**مرجع المواصفات:** `Levels/Level_1_Foundation/TracingProfiling/README.md`  
**نطاق الفحص:** جميع الملفات المدرجة تحت مجلد TracingProfiling، بما فيها CMake والواجهات العامة والتنفيذ والأمثلة والاختبارات.  
**طبيعة التقرير:** مقارنة جنائية بين مواصفات المنتج المستهدف وبين الشيفرة الموجودة فعلياً. وجود ملف أو class أو اسم ميزة لا يعني أن الميزة مكتملة أو متكاملة.

---

## 1. الخلاصة التنفيذية

README يحدد منظومة من عشر طبقات: Instrumentation API، Context and Identity، Collection Runtime، Buffers and Aggregation، Profiling Engine، Correlation Engine، Continuous Performance Intelligence، Export Pipeline، Query and Presentation API، وGovernance and Diagnostics.

التنفيذ الحالي يحتوي على أجزاء أولية مفيدة، أهمها Tracer وSpanScope وProfiler وTelemetryRecorder وMetricRegistry وChromeTraceExporter وبعض adapters. لكنه لا يحقق بعد نموذجاً موحداً أو دورة حياة جلسة كاملة. توجد واجهتان متوازيتان للتتبّع والقياس، ونقص واضح في إدارة الجلسات والسياسات والعينات والاستعلام والتصدير الشامل والحوكمة. كما توجد أمثلة وملفات رؤوس لا تتوافق مع الواجهات الفعلية، واختبارات لا تدخل ضمن أهداف CMake.

**أعلى المخاطر التي يجب معالجتها أولاً:**
1. ازدواجية API بين `GPlatform::Diagnostics` و`Engine::Diagnostics` ووجود سياق تتبع ثالث في LoggingDiagnostics.
2. عدم وجود Trace Session موحدة تدير Start/Stop/Flush/Snapshot وإغلاق الامتدادات المفتوحة.
3. قبول Tracer لإنهاء Span لا يملكه، مع عدم وجود حد لعدد الامتدادات المفتوحة أو حد لحجم الاسم.
4. اعتماد مسار التسجيل على mutex عام وتخصيصات heap، خلافاً لمتطلبات المسار الساخن منخفض الأثر.
5. عدم اكتمال التصدير القياسي والربط بين traces وmetrics وtelemetry، وغياب Query API.
6. اعتماد SceneProfiler الموجود في Level 1 مباشرة على Scene من Level 3، مع عدم تصدير اعتمادياته عبر CMake.
7. عدم بناء مجموعة مهمة من الاختبارات والأمثلة الموجودة فعلياً.

---

## 2. الهوية المعمارية وتوحيد العقود

- **الملف:** `Engine/include/Engine/Diagnostics/Trace.hpp`، `Engine/src/Diagnostics/Trace.cpp`، `Engine/include/Engine/Diagnostics/Profiler.hpp`، `Engine/src/Diagnostics/Profiler.cpp`  
  **اسم المشكلة:** Duplicate Legacy Tracing and Profiling Runtime.  
  **ما يجب إضافته أو تعديله:** يوجد تنفيذ مستقل في مساحة الأسماء `Engine` إلى جانب التنفيذ الأحدث في `GPlatform::Diagnostics`. الأول يستخدم `TraceRecorder` و`TraceSpan` وواجهة `add(begin,end,thread)`، والثاني يستخدم `Tracer` و`Span` و`TraceContext`. كما أن Profiler القديم لا يقدم percentiles بينما يقدمها Profiler الجديد. يجب اختيار عقد عام واحد، ونقل المستهلكين إليه، أو تحويل القديم إلى compatibility adapter رقيق موثق لا يحتفظ بمحرك تسجيل ثانٍ. يجب تحديد مالك كل API وسياسة إهمال وإزالة واضحة.

- **الملف:** `Engine/include/Engine/Diagnostics/ContinuousPerformanceIntelligence.hpp`، `Engine/src/Diagnostics/ContinuousPerformanceIntelligence.cpp`، `include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp`  
  **اسم المشكلة:** Split Diagnostics Domain and Inconsistent Public Surface.  
  **ما يجب إضافته أو تعديله:** محرك تحليل الأداء موجود في مساحة `Engine`، بينما التتبّع والمقاييس والتليمترية موجودة في `GPlatform::Diagnostics`. لا توجد واجهة façade واحدة تجمع هذه الخدمات ولا عقد موحد لإدارة الجلسات أو الاستعلام عنها. يجب تحديد API عام موحد، مع إبقاء تنفيذ التحليل في طبقة داخلية مستقلة إذا اقتضت المسؤولية ذلك.

- **الملف:** `tests/TracingTests.cpp`، `include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp`، `Levels/Level_1_Foundation/LoggingDiagnostics/include/GPlatform/Core/TraceContext.hpp`  
  **اسم المشكلة:** Multiple Independent Trace Context Models.  
  **ما يجب إضافته أو تعديله:** الاختبار القديم يستخدم `GPlatform::Core::TraceContext` و`TraceSpan`، بينما النظام الحالي يستخدم `GPlatform::Diagnostics::TraceContext` و`SpanScope`. يجب توحيد نموذج الهوية والسياق أو بناء adapter صريح بين LoggingDiagnostics وTracingProfiling، مع منع وجود TLS contexts متنافسة أو فقد الربط بين السجل والـspan.

- **الملف:** `include/GPlatform/Diagnostics/Diagnostics.hpp`  
  **اسم المشكلة:** Incomplete Diagnostics Umbrella API.  
  **ما يجب إضافته أو تعديله:** الملف يجمع DiagnosticsApi وChromeTraceExporter وMetrics وTelemetry فقط، ولا يقدم واجهة متكاملة لـContinuousPerformanceIntelligence أو Session/Query أو سياسة sampling أو adapters أو إدارة التهيئة والإغلاق. يجب تحديد واجهة عامة واحدة موثقة تشمل الخدمات المدعومة فعلياً، وعدم إظهار وحدات غير مكتملة كما لو كانت جزءاً من منتج متكامل.

- **الملف:** `include/GPlatform/Diagnostics/Tracing/EventTrace.hpp`  
  **اسم المشكلة:** Broken EventContext Header Resolution and Unintegrated Event Helper.  
  **ما يجب إضافته أو تعديله:** الملف يستخدم `#include "EventContext.hpp"` بينما الملف الفعلي موجود في `GPlatform/Events/EventContext.hpp`. هذا المسار لا يطابق include path العام المعلن للهدف. يجب استخدام المسار العام الصحيح، وإضافة اختبار ترجمة مستقل لهذا الرأس. كما يجب تحديد ما إذا كانت `ChildContext` جزءاً من adapter الرسمي أو إزالة هذا المسار القديم لصالح EventBusTraceAdapter.

- **الملف:** `examples/DistributedTracing.cpp`  
  **اسم المشكلة:** Example Uses Nonexistent Public API.  
  **ما يجب إضافته أو تعديله:** المثال يستدعي `request.Get()` ويمرر مؤشراً إلى `SpanScope` في constructor غير موجود، كما يستدعي `TraceExporter::ToChromeTrace` وهي دالة غير موجودة في العقد الحالي. يجب إعادة كتابة المثال باستخدام `SpanScope::Context()` و`ChromeTraceExporter::Export()`، ثم إدراجه كهدف build اختياري واختباره ضمن CI أو اختبار محلي موثق.

---

## 3. الهوية والسياق ودورة حياة الـSpan

- **الملف:** `include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp`  
  **اسم المشكلة:** Weak TraceContext Validation.  
  **ما يجب إضافته أو تعديله:** `TraceContext::Valid()` يتحقق من طول TraceId وSpanId فقط، ولا يتحقق من كون القيم hexadecimal، ولا من صحة ParentSpanId أو اتساقه، ولا من دلالات flags. يجب تطبيق تحقق كامل متوافق مع EventContext::Validate، وتحديد قواعد واضحة للسياق الجذري والسياق الابن والسياق القادم من مصدر خارجي.

- **الملف:** `src/Tracing/Tracing.cpp`  
  **اسم المشكلة:** Trace and Span Identifier Collision/Overflow Policy.  
  **ما يجب إضافته أو تعديله:** `TraceId::Generate()` يبني الهوية من process salt ووقت monotonic وthread hash وعداد ذري، ثم يستخدم الجزء الأخير من TraceId كـSpanId. لا توجد سياسة معلنة لفشل مصدر العشوائية أو التفاف العداد عند أقصى قيمة، ولا اختبار لاحتمالات التصادم عبر عمليات متعددة. يجب استخدام مولد معرفات ذي ضمانات معلنة، ومعالجة overflow صراحة، وإضافة اختبارات uniqueness متعددة الخيوط والعمليات. لا ينبغي اعتبار random_device مع fallback زمني ضماناً أمنياً أو ضمان uniqueness مطلقاً.

- **الملف:** `include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp`، `src/Tracing/Tracing.cpp`  
  **اسم المشكلة:** Invalid Parent Context Can Partially Propagate.  
  **ما يجب إضافته أو تعديله:** `StartSpan` قد يرث TraceId من parent لمجرد أن traceId غير فارغ، حتى إذا كان parent غير صالح، بينما لا يرث ParentSpanId أو flags إلا إذا كان Valid. يجب إما رفض parent غير صالح أو تجاهله بالكامل، بحيث لا ينتج سياقاً نصف موروث.

- **الملف:** `include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp`، `src/Tracing/Tracing.cpp`  
  **اسم المشكلة:** Tracer Accepts Spans Owned by Another Tracer.  
  **ما يجب إضافته أو تعديله:** `EndSpan` لا يتحقق من أن Span أُنشئ بواسطة Tracer نفسه. الاختبار الحالي `cross-recorder` يسمح لمثيل Tracer آخر بإنهاء Span وتسجيله؛ العداد الذري يمنع الإنهاء المزدوج لكنه لا يثبت الملكية. يجب إضافة recorder/session identity إلى Span والتحقق منها قبل الإنهاء، مع اختبار يثبت رفض إنهاء Span بواسطة Tracer أجنبي.

- **الملف:** `include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp`، `src/Tracing/Tracing.cpp`  
  **اسم المشكلة:** Unbounded In-Flight Span Allocation.  
  **ما يجب إضافته أو تعديله:** سعة Tracer تحد عدد الامتدادات المكتملة المحتفظ بها فقط. `StartSpan` ينشئ shared_ptr واسم Span دون عداد أو سقف للامتدادات المفتوحة؛ لذلك يستطيع producer فتح عدد غير محدود من spans وعدم إغلاقها، فتتجاوز الذاكرة السعة المعلنة. يجب وضع حد مستقل للـactive spans، وحد لحجم الاسم والحقول، وسياسة overflow/drop واضحة، ومؤشرات للامتدادات المفتوحة والمتروكة.

- **الملف:** `include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp`  
  **اسم المشكلة:** Span Data Model Missing Required Semantics.  
  **ما يجب إضافته أو تعديله:** Span الحالي يحتوي Context وname وstart/end وthreadId فقط. ينقصه نوع span، الحالة والنتيجة، attributes المقيدة، events داخل span، links، status/error details ومصدر القياس. يجب توسيع النموذج بما يحقق تعريف README مع إبقاء الحقول الحساسة خاضعة لقائمة السماح.

- **الملف:** `include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp`، `src/Tracing/Tracing.cpp`  
  **اسم المشكلة:** SpanScope Holds Unmanaged Tracer Lifetime.  
  **ما يجب إضافته أو تعديله:** `SpanScope` يحتفظ بمؤشر خام إلى Tracer ويستدعيه في destructor. إذا انتهى عمر Tracer قبل SpanScope يصبح الإنهاء استخداماً لمؤشر معلّق. يجب فرض علاقة عمر واضحة عبر Session/lease أو منع التدمير حتى انتهاء scopes، مع اختبار teardown متداخل. توثيق الترتيب وحده لا يكفي إذا كانت API تسمح بهذا الترتيب الخطأ.

- **الملف:** `src/Tracing/Tracing.cpp`  
  **اسم المشكلة:** Span Completion Is Not Transactional Under Allocation Failure.  
  **ما يجب إضافته أو تعديله:** `EndSpan` يضبط ended إلى true ثم ينسخ Span إلى vector. نسخ الاسم أو تخصيص الذاكرة قد يرمي استثناء بعد إغلاق الـSpan، فلا يتم تسجيله ولا يمكن إعادة إنهائه. يجب تصميم commit لا يفقد span عند فشل التخزين، وإظهار نتيجة فشل واضحة، واختبار فشل التخصيص.

- **الملف:** `include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp`  
  **اسم المشكلة:** ContextScope Accepts Unvalidated Context.  
  **ما يجب إضافته أو تعديله:** `ContextScope` يثبت أي token كما هو دون التحقق من صحته أو من سياسة عبور الحدود. يجب توفير API صريح لمسح السياق أو تثبيت سياق validated، مع منع السياقات غير الصالحة من التسرب إلى worker أو listener.

- **الملف:** `include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp`، `src/Tracing/Tracing.cpp`  
  **اسم المشكلة:** No Trace Session Lifecycle Contract.  
  **ما يجب إضافته أو تعديله:** Tracer يقدم StartSpan وEndSpan وSnapshot وClear فقط. لا توجد Session موحدة ذات Start/Stop/Flush/Close، ولا إعدادات session، ولا سلوك موثق للـStop المتكرر أو الإيقاف أثناء وجود spans مفتوحة. يجب إضافة Session controller يملك التسجيل والموارد والسياسات، ويحدد مصير الامتدادات المفتوحة عند الإغلاق.

---

## 4. الأداء والتزامن والمخازن

- **الملف:** `src/Tracing/Tracing.cpp`، `src/Profiling/Profiler.cpp`، `src/Telemetry/Telemetry.cpp`، `include/GPlatform/Diagnostics/Metrics/Metrics.hpp`  
  **اسم المشكلة:** Global Lock on Hot Recording Paths.  
  **ما يجب إضافته أو تعديله:** Tracer وProfiler وTelemetryRecorder وHistogram تعتمد mutex مشتركاً لكل instance في مسار التسجيل. هذا قد يسبب contention عندما تسجل خيوط المحرك بالتوازي، ولا يطابق هدف per-thread buffers أو مسارات الكتابة منخفضة التنافس. يجب قياس contention أولاً ثم اعتماد per-thread/sharded buffers أو تصميم SPSC/MPSC مناسب، مع تجميع خارج الخيوط الحساسة.

- **الملف:** `src/Tracing/Tracing.cpp`، `src/Profiling/Profiler.cpp`، `src/Telemetry/Telemetry.cpp`  
  **اسم المشكلة:** Recording Path Performs Heap Allocations.  
  **ما يجب إضافته أو تعديله:** إنشاء Span يستخدم make_shared ونسخ أسماء وبيانات؛ Profiler قد ينشئ map keys وdeque entries؛ Telemetry يحتفظ بأسماء وattributes ديناميكية. يجب توفير pre-registration وfixed-capacity storage وواجهات قياس منخفضة التخصيص، مع مسار disabled شبه معدوم التكلفة.

- **الملف:** `include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp`، `src/Tracing/Tracing.cpp`  
  **اسم المشكلة:** Snapshot and EndSpan Hold Locks During Copying.  
  **ما يجب إضافته أو تعديله:** Snapshot ينسخ vector والـstrings تحت mutex، وEndSpan ينسخ Span تحت mutex. يجب تقليل زمن القفل عبر snapshot generation أو swapping/sharding أو immutable batches، وعدم تنفيذ تخصيصات كبيرة داخل critical section.

- **الملف:** `include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp`، `include/GPlatform/Diagnostics/Telemetry/Telemetry.hpp`  
  **اسم المشكلة:** No Unified Backpressure and Overflow Policy.  
  **ما يجب إضافته أو تعديله:** Tracer يحتفظ بآخر spans وفق overwrite، وTelemetryRecorder يستبدل الأقدم عند الامتلاء، بينما Profiler يرفض أسماء جديدة ويزيح عينات قديمة. هذه سياسات مختلفة وغير قابلة للضبط مركزياً، ولا توجد سياسة priority أو backpressure أو flush bounded. يجب تعريف سياسة حسب نوع البيانات، وتسجيل accepted/dropped/rejected لكل فئة، وإظهار loss metadata في كل snapshot/export.

- **الملف:** `include/GPlatform/Diagnostics/Telemetry/Telemetry.hpp`، `src/Telemetry/Telemetry.cpp`  
  **اسم المشكلة:** Fixed Event Count Is Not a Global Memory Budget.  
  **ما يجب إضافته أو تعديله:** الحد الأقصى 8192 حدثاً والحد التقريبي 16 KiB لكل حدث يسمحان نظرياً بذاكرة كبيرة تقارب 128 MiB للحمولة وحدها، ولا توجد ميزانية bytes قابلة للضبط أو quota مشتركة مع بقية buffers. يجب وضع byte budget فعلي، وقياس metadata/allocator overhead، وسياسة admission عند استهلاك الميزانية.

- **الملف:** `src/Telemetry/Telemetry.cpp`، `include/GPlatform/Diagnostics/Telemetry/Telemetry.hpp`  
  **اسم المشكلة:** Telemetry Sequence Overflow and Attribute Validation Gaps.  
  **ما يجب إضافته أو تعديله:** `nextSequence_++` لا يعالج الالتفاف، كما لا يمنع تكرار مفاتيح attributes ولا يفرض schema ثابتاً للحدث. يجب حماية sequence overflow، والتحقق من duplicate keys ونوع الحقول وحدودها، وربط كل event بإصدار schema معلوم.

- **الملف:** `src/Profiling/Profiler.cpp`، `include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp`  
  **اسم المشكلة:** Profiler Snapshot Blocks Producers and Sorts Under Lock.  
  **ما يجب إضافته أو تعديله:** Snapshot ينسخ عينات كل metric ويرتبها بينما mutex ممسوك، ما قد يوقف التسجيل في جلسات كثيرة المقاييس أو ذات sample windows كبيرة. يجب أخذ snapshot ثابت بسرعة ثم حساب quantiles خارج القفل، مع توثيق أن percentiles تخص نافذة العينات الأخيرة لا كامل عدد calls التاريخي.

- **الملف:** `include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp`، `src/Profiling/Profiler.cpp`  
  **اسم المشكلة:** Profiler Capacity Is Count-Bounded but Not Byte-Bounded.  
  **ما يجب إضافته أو تعديله:** الحد الأقصى النظري هو آلاف entries وآلاف العينات لكل entry، لكن لا توجد ميزانية bytes أو حد لطول أسماء القياسات. يجب تحديد حد لحجم الاسم وإجمالي الذاكرة، وتقديم capacity metrics ورفض واضح عند بلوغها.

- **الملف:** `include/GPlatform/Diagnostics/Metrics/Metrics.hpp`  
  **اسم المشكلة:** Histogram Counter Overflow and Approximate Quantile Contract.  
  **ما يجب إضافته أو تعديله:** count وbucketCounts يزدادان دون حماية من uint64 overflow. كما أن Quantile يعيد upper bound للخانة، ويعيد nullopt إذا وقع الرتبة في overflow bucket. يجب حماية العدادات، وتوضيح دقة quantile في API، وإظهار overflow count، وتوفير استراتيجية مناسبة للقيم خارج الحدود.

- **الملف:** `include/GPlatform/Diagnostics/Metrics/Metrics.hpp`  
  **اسم المشكلة:** Metric Descriptor Identity Is Not Enforced.  
  **ما يجب إضافته أو تعديله:** إذا استُخدم الاسم نفسه مع unit أو description مختلفين، يعيد registry المقياس السابق بصمت. يجب مقارنة descriptor كاملاً ورفض التعارض برسالة تشخيصية، والتحقق من قواعد الاسم والوحدة، وإضافة تعريف واضح لسياسة التسجيل والتغيير.

- **الملف:** `include/GPlatform/Diagnostics/Metrics/Metrics.hpp`  
  **اسم المشكلة:** Metrics Model Lacks Dimensions and Export Contract.  
  **ما يجب إضافته أو تعديله:** MetricDescriptor لا يحتوي labels أو resource attributes أو temporality، ولا توجد واجهة تصدير للمقاييس. يجب إضافة dimensions ذات cardinality budget صارم، وtemporality واضحة للعدادات، وexporter مستقل للمقاييس دون خلطها بصيغة Chrome trace.

---

## 5. Profiling والتحليل المستمر

- **الملف:** `Engine/include/Engine/Diagnostics/Profiler.hpp`، `Engine/src/Diagnostics/Profiler.cpp`  
  **اسم المشكلة:** Legacy Profiler Has Unbounded Cardinality and Counter Overflow.  
  **ما يجب إضافته أو تعديله:** `samples_` map تنمو مع كل اسم جديد دون سقف، كما أن calls وtotal_ns يزدادان دون حماية من overflow. يجب إزالة هذا التنفيذ المكرر أو فرض entry/sample/byte quotas، وإضافة قياسات فقد واضحة وسياسة أسماء metrics.

- **الملف:** `Engine/include/Engine/Diagnostics/Trace.hpp`، `Engine/src/Diagnostics/Trace.cpp`  
  **اسم المشكلة:** Legacy TraceRecorder Has Unbounded Capacity and Invalid Interval Handling.  
  **ما يجب إضافته أو تعديله:** constructor يقبل capacity كبيرة دون سقف، ويحجزها مباشرة. كما أن add يقبل end أصغر من begin، ثم يحول exporter المدة إلى صفر بدلاً من رفض العينة وإظهار خطأ. يجب تحديد حد أعلى، والتحقق من interval، وإضافة identity/context أو إزالة هذا المسار لصالح Tracer الموحد.

- **الملف:** `include/GPlatform/Diagnostics/Scene/SceneProfiler.hpp`  
  **اسم المشكلة:** Scene Profiling Is an Expensive Full-World Scan.  
  **ما يجب إضافته أو تعديله:** RecordFrame يجتاز entities ويقرأ مكونات متعددة في كل إطار، ويكرر استدعاء GetEntities. هذا يضيف عملاً قد يكون مكلفاً في مسار الإطار نفسه. يجب اعتماد counters/instrumentation incremental أو snapshot منخفض الأثر، وقياس تكلفة profiler ذاته، وتجنب نسخ قوائم entities إن كانت API تعيد نسخة.

- **الملف:** `include/GPlatform/Diagnostics/Scene/SceneProfiler.hpp`  
  **اسم المشكلة:** Scene Memory Usage Is Only a Partial Estimate.  
  **ما يجب إضافته أو تعديله:** estimatedCpuBytes يحصي Entity وبعض strings ومكونات محددة، لكنه لا يقيس فعلياً سعة archetype/chunk storage أو allocator metadata أو shared resources أو بقية مكونات ECS. يجب تسمية القياس بوضوح كـestimate، أو ربطه بمصدر MemoryResources الحقيقي، وتقديم breakdown مع مصدر ودقة كل قيمة. لا يجوز تقديمه كإجمالي ذاكرة المشهد الفعلي.

- **الملف:** `include/GPlatform/Diagnostics/Scene/SceneProfiler.hpp`  
  **اسم المشكلة:** Scene and Phase Cardinality Can Grow Without Bound.  
  **ما يجب إضافته أو تعديله:** m_history وm_phases يحتفظان بكل sceneId وphase name حتى استدعاء ForgetScene يدوياً. يجب ربط ForgetScene بدورة حياة SceneManager، ووضع حدود للعدد والأسماء، وإضافة counters للمحذوفات أو البيانات التي تم إخلاؤها.

- **الملف:** `include/GPlatform/Diagnostics/Scene/SceneProfiler.hpp`  
  **اسم المشكلة:** Scene Phase Metrics Lack Distribution and Trace Correlation.  
  **ما يجب إضافته أو تعديله:** phases توفر last وaverage فقط، ولا تسجل percentile أو عدد العينات في snapshot، ولا تنشئ spans أو تربط المرحلة بـframeId وthreadId. يجب استخدام RAII phase scopes مرتبطة بسياق trace/frame، وتوفير distributions ووقت الانتظار والتداخل.

- **الملف:** `include/GPlatform/Diagnostics/Scene/SceneProfiler.hpp`، `tests/SceneProfilerTests.cpp`  
  **اسم المشكلة:** Scene Profiler Thread-Safety Contract Is Undefined.  
  **ما يجب إضافته أو تعديله:** القفل يحمي حاويات SceneProfiler فقط، لكنه لا يحمي قراءة Scene وWorld أثناء RecordFrame. يجب تحديد thread affinity أو استقبال snapshot آمن من مالك العالم، وإضافة اختبارات تزامن مع تحديث/حذف scene وعدم السماح بقراءة world بالتوازي مع mutation غير آمن.

- **الملف:** `Engine/include/Engine/Diagnostics/ContinuousPerformanceIntelligence.hpp`، `Engine/src/Diagnostics/ContinuousPerformanceIntelligence.cpp`  
  **اسم المشكلة:** Performance Intelligence Is a Threshold Detector, Not a Full Intelligence Pipeline.  
  **ما يجب إضافته أو تعديله:** التنفيذ يقارن median نافذة حالية مع median baseline ويستخدم MAD وعتبة ثابتة. لا توجد trend analysis أو seasonality أو workload segmentation أعمق أو confidence interval أو تفسير سببي أو ربط Finding بالأدلة الخام. يجب توسيع التحليل تدريجياً مع إظهار sample count وbaseline provenance وconfidence والقيود، وعدم وصف الارتباط بأنه سبب.

- **الملف:** `Engine/include/Engine/Diagnostics/ContinuousPerformanceIntelligence.hpp`، `Engine/src/Diagnostics/ContinuousPerformanceIntelligence.cpp`  
  **اسم المشكلة:** Baselines and Findings Are Not Persistent or Reproducible Across Runs.  
  **ما يجب إضافته أو تعديله:** baseline محفوظ في الذاكرة فقط، وexport_csv يصدر history ولا يصدر baseline samples أو سياسة threshold أو fingerprint metadata كاملة أو إصدار الخوارزمية. يجب إضافة import/export بإصدار schema، وتخزين baseline provenance وتاريخ إنشائه وإصدار المحرك وإعدادات workload، حتى يمكن إعادة المقارنة بعد إعادة التشغيل.

- **الملف:** `Engine/src/Diagnostics/ContinuousPerformanceIntelligence.cpp`  
  **اسم المشكلة:** O(n) Sliding Window and History Eviction.  
  **ما يجب إضافته أو تعديله:** حذف أول عنصر من vector في كل observation عند امتلاء النافذة، وحذف أول عنصر من history عند الامتلاء، عمليتان O(n) داخل mutex. يجب استخدام ring buffer/deque أو بنية ذات إخلاء O(1)، مع benchmark لأقصى capacities.

- **الملف:** `Engine/include/Engine/Diagnostics/ContinuousPerformanceIntelligence.hpp`، `Engine/src/Diagnostics/ContinuousPerformanceIntelligence.cpp`  
  **اسم المشكلة:** Assessment Omits Baseline Provenance and Statistical Confidence.  
  **ما يجب إضافته أو تعديله:** PerformanceAssessment لا يعرض direction ولا عدد عينات baseline ولا threshold الذي أدى إلى الحكم ولا confidence ولا نسخة policy. يجب إضافة هذه البيانات إلى النتيجة والتصدير حتى يمكن تفسير Regression وإعادة إنتاجه.

---

## 6. التكامل مع أنظمة GPlatform

- **الملف:** `include/GPlatform/Diagnostics/Adapters/JobSystemTraceAdapter.hpp`  
  **اسم المشكلة:** JobSystem Adapter Propagates Context but Does Not Profile Job Lifecycle.  
  **ما يجب إضافته أو تعديله:** SubmitWithTraceContext يمرر TLS context فقط. لا يقيس queue latency أو وقت التنفيذ أو وقت الانتظار أو التبعيات أو الإلغاء أو الاستثناءات أو حالة اكتمال المهمة، ولا ينشئ child span لكل job. يجب إضافة hooks رسمية حول enqueue/dequeue/start/finish/cancel مع child spans وقياسات لا تغيّر قرارات scheduler أو ترتيبه.

- **الملف:** `include/GPlatform/Diagnostics/Adapters/EventBusTraceAdapter.hpp`  
  **اسم المشكلة:** EventBus Adapter Restores Context Without Measuring Event Flow.  
  **ما يجب إضافته أو تعديله:** middleware يثبت TraceContext أثناء التنفيذ، لكنه لا يسجل publish/queue/dispatch/listener durations ولا يربط span بهوية الحدث وcausation أو حالة التسليم. يجب إضافة spans وأحداث تشخيصية اختيارية تحافظ على ترتيب middleware وضمانات EventBus، ولا تستدعي EventBus من مسار التسجيل نفسه.

- **الملف:** `include/GPlatform/Diagnostics/Adapters/MemoryMetricsAdapter.hpp`  
  **اسم المشكلة:** Memory Adapter Exposes Only Global Snapshot Metrics.  
  **ما يجب إضافته أو تعديله:** adapter يصدّر global used/limit/peak وعدّادات reservations/rejections فقط. ينقصه per-category usage/peak/limits، allocator/pool/arena metrics، allocation size distributions، live allocation counts، failure reasons، وcorrelation مع frame/job/scene. يجب توسيعه عبر resource_snapshot API موثوق دون تكرار تقديرات SceneProfiler.

- **الملف:** `include/GPlatform/Diagnostics/Adapters/MemoryMetricsAdapter.hpp`  
  **اسم المشكلة:** Memory Metrics Delta State Has No Manager Generation.  
  **ما يجب إضافته أو تعديله:** adapter يحسب فرق total_reservations وtotal_rejections من آخر Refresh. إذا استُخدم مع MemoryManager جديد أو أعيدت counters إلى قيمة أقل، لا توجد هوية manager/generation تميز إعادة التهيئة. يجب ربط delta state بهوية المورد ومصدر snapshot، وإعادة ضبط baseline صراحة عند تغيره.

- **الملف:** `include/GPlatform/Diagnostics/Scene/SceneProfiler.hpp`  
  **اسم المشكلة:** FrameTiming and Scene Instrumentation Are Not Unified.  
  **ما يجب إضافته أو تعديله:** SceneProfiler يقيس frame milliseconds يدوياً، لكن لا يوجد adapter رسمي يربط FrameTiming بمقاييس TracingProfiling ولا يمنع ازدواجية ملكية زمن الإطار. يجب تعريف مصدر authoritative واحد لقياس frame time، وإضافة adapter ينقل النتائج مع frame identity والـbudget دون إعادة قياس متضاربة.

- **الملف:** `Levels/Level_1_Foundation/TracingProfiling/include/GPlatform/Diagnostics/Adapters/`  
  **اسم المشكلة:** Missing DependencyGraph, FrameTiming, Rendering, Audio, Input and Runtime Adapters.  
  **ما يجب إضافته أو تعديله:** الموجود حالياً adapters لـEventBus وJobSystem وMemory فقط. README يطلب تكاملاً مع DependencyGraph وFrameTiming وRuntime وInput وAudio وRendering وPhysics. يجب إضافة عقود adapters مستقلة لكل مجال، مع قياس GPU عبر timestamps/queries موثوقة فقط، وعدم استنتاج GPU time من CPU duration.

- **الملف:** `CMakeLists.txt` داخل TracingProfiling، `include/GPlatform/Diagnostics/Scene/SceneProfiler.hpp`  
  **اسم المشكلة:** Level 1 Depends Directly on Level 3 Scene Types.  
  **ما يجب إضافته أو تعديله:** SceneProfiler داخل Level 1 يتضمن `GPlatform/Scene/Scene.hpp` الموجود تحت Level 3 SceneManager. هذا يعكس اتجاه الاعتماديات ويجعل طبقة Foundation تعرف تفاصيل مشهد أعلى منها. يجب نقل SceneProfiler integration إلى Level 3، أو تعريف interface منخفض المستوى في Level 1 يستهلكه adapter في Level 3. يجب ألا تعتمد مكتبة Level 1 على Scene/World concrete types.

---

## 7. التصدير والاستعلام والخصوصية والحوكمة

- **الملف:** `src/Export/ChromeTraceExporter.cpp`، `include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp`  
  **اسم المشكلة:** Chrome Exporter Hardcodes Process Identity and Uses Hashed Thread Identity.  
  **ما يجب إضافته أو تعديله:** exporter يضع pid=1 لكل العمليات، ويستخدم hash(thread::id) كـtid دون ضمان uniqueness أو أسماء threads. يجب استخدام process identity حقيقية ضمن session، وthread identity مستقرة داخل العملية، وإضافة process/thread metadata.

- **الملف:** `src/Export/ChromeTraceExporter.cpp`  
  **اسم المشكلة:** Trace Clock Origin and Cross-Process Clock Semantics Are Unspecified.  
  **ما يجب إضافته أو تعديله:** exporter يحول steady_clock::time_since_epoch إلى ts، لكنه لا يصدر clock origin أو session origin أو clock metadata أو معلومات مزامنة بين العمليات. يجب تعريف timestamp domain وإصدارها، واستخدام session-relative timestamps أو metadata معيارية، وعدم مقارنة ساعات عمليات مختلفة دون معايرة.

- **الملف:** `src/Export/ChromeTraceExporter.cpp`، `include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp`  
  **اسم المشكلة:** Chrome Export Omits Trace Links, Events, Metrics and Loss Metadata.  
  **ما يجب إضافته أو تعديله:** التصدير يكتب spans فقط ويضع trace/span/parent IDs داخل args. لا يصدر flow links أو instant events أو counters أو session/platform/schema metadata أو dropped/sampled counts. يجب توسيع exporter أو إضافة exporters متخصصة تحافظ على دلالات البيانات وتوضح النقص والفقد.

- **الملف:** `include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp`، `src/Export/ChromeTraceExporter.cpp`  
  **اسم المشكلة:** Export API Is String-Only and Not a Resilient Pipeline.  
  **ما يجب إضافته أو تعديله:** TraceExporter يعيد string في الذاكرة، ولا توجد streaming/file sink أو atomic file replacement أو rotation أو size limits أو retry policy أو exporter isolation. يجب إضافة pipeline غير متزامن محدود الموارد، مع sinks قابلة للاستبدال، وكتابة ذرية عند دعم الوجهة، وعدم تعطيل التسجيل إذا فشل التصدير.

- **الملف:** `include/GPlatform/Diagnostics/Export/`، `src/Export/`  
  **اسم المشكلة:** No OpenTelemetry or Metrics Exporter.  
  **ما يجب إضافته أو تعديله:** ChromeTraceExporter هو exporter الوحيد، ولا توجد OTLP/OpenTelemetry-compatible export ولا metrics exporter ولا schema/version negotiation. يجب توفير adapters/exporters مستقلة بمعايير موثقة، مع اختبارات قارئات مستقلة للملفات الناتجة.

- **الملف:** `include/GPlatform/Diagnostics/Telemetry/Telemetry.hpp`، `src/Telemetry/Telemetry.cpp`، `include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp`  
  **اسم المشكلة:** Telemetry Events Are Not Correlated With Trace Context.  
  **ما يجب إضافته أو تعديله:** TelemetryEvent لا يحتوي TraceContext أو SpanId أو resource identity. لذلك لا يمكن الانتقال من event إلى span الذي سببه أو العكس. يجب تضمين trace/span context اختياري ومتحقق، مع دعم event links دون نسخ سياق غير صالح.

- **الملف:** `include/GPlatform/Diagnostics/Telemetry/Telemetry.hpp`، `include/GPlatform/Diagnostics/Metrics/Metrics.hpp`، `src/Export/ChromeTraceExporter.cpp`  
  **اسم المشكلة:** Missing Privacy Allowlist and Redaction Pipeline.  
  **ما يجب إضافته أو تعديله:** يمكن تمرير strings وattributes وأسماء spans دون سياسة تصنيف أو redaction أو allowlist أو secret filtering. يجب إدخال DataClassification وschema allowlists وسياسة تنقيح قبل التخزين والتصدير، مع اختبارات تمنع تسرب tokens والمسارات الحساسة والبيانات الشخصية.

- **الملف:** `include/GPlatform/Diagnostics/Telemetry/Telemetry.hpp`، `include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp`  
  **اسم المشكلة:** Missing Retention, Session Ownership and Data Access Governance.  
  **ما يجب إضافته أو تعديله:** لا توجد إدارة جلسات محفوظة أو مدة احتفاظ أو حذف آمن أو صلاحيات قراءة/تصدير أو حدود ملفات. يجب تعريف مالك البيانات ومكان حفظها ومدة بقائها وسياسة حذفها، وأن يكون أي إرسال خارجي opt-in صريحاً.

- **الملف:** `Levels/Level_1_Foundation/TracingProfiling/`  
  **اسم المشكلة:** Query and Presentation API Not Implemented.  
  **ما يجب إضافته أو تعديله:** لا توجد طبقة query engine أو index أو filtering/grouping أو comparison API للملفات الكبيرة، رغم أن README يحدد جلسات وtimeline متعدد المسارات وشجرة spans ومقارنة جلسات وFindings. يجب بناء query contract مستقل عن واجهة Level 10 Studio، مع paging وstreaming وفهارس وحدود استهلاك.

- **الملف:** `Engine/src/Diagnostics/ContinuousPerformanceIntelligence.cpp`، `include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp`  
  **اسم المشكلة:** Diagnostic Findings Are Not Evidence-Linked.  
  **ما يجب إضافته أو تعديله:** PerformanceAssessment مجرد نتيجة median/status/change ratio ولا يحمل links إلى spans أو samples الأصلية أو trace IDs أو workload evidence. يجب أن يصبح Finding كياناً يحمل أدلته ومصدره وحجم عينته وقيوده ودرجة الثقة، مع الفصل بين correlation والسببية.

---

## 8. CMake والاختبارات والأمثلة

- **الملف:** `CMakeLists.txt` داخل TracingProfiling  
  **اسم المشكلة:** Existing Tests Are Not All Built or Registered.  
  **ما يجب إضافته أو تعديله:** CMake يبني `TracingProfilingContractTests` و`TracingProfilingLoadBenchmark` فقط. الملفات `tests/Engine/ContinuousPerformanceIntelligenceTests.cpp` و`tests/SceneProfilerTests.cpp` و`tests/TracingTests.cpp` غير مضافة إلى أي target في هذا الملف. يجب إنشاء targets مستقلة لها، وتشغيل أوضاع ContinuousPerformanceIntelligence الستة كاختبارات منفصلة، وربط SceneProfilerTests بمتطلباته الصحيحة، ونقل TracingTests إلى مالك TraceContext المناسب أو جعله portable مع شروط منصة صريحة.

- **الملف:** `CMakeLists.txt` داخل TracingProfiling، `tests/TracingProfilingLoadBenchmark.cpp`  
  **اسم المشكلة:** Benchmark Is Registered as a Default Correctness Test.  
  **ما يجب إضافته أو تعديله:** LoadBenchmark يضاف دائماً إلى CTest عند تفعيل GPLATFORM_BUILD_TESTS، وبالتالي يدخل في الاختبارات الاعتيادية رغم أنه قياس أداء حساس للبيئة. يجب فصل GPLATFORM_BUILD_BENCHMARKS عن اختبارات الصحة، وجعل تشغيل benchmark اختيارياً، وإبقاء CTest العادي حتمياً وسريعاً.

- **الملف:** `tests/TracingProfilingLoadBenchmark.cpp`  
  **اسم المشكلة:** Benchmark Methodology Is Not Reproducible Enough.  
  **ما يجب إضافته أو تعديله:** القياس يجري baseline ثم traced مرة واحدة لكل عدد خيوط، ولا يسجل compiler/build/CPU/OS/configuration أو عدد التكرارات بين الجولات أو confidence interval. يجب تنفيذ عدة جولات مستقلة، وترتيب/تبديل baseline وtraced لتقليل أثر الحرارة والترتيب، وتسجيل fingerprint والـwarmup والـsample count، وإنتاج raw results قابلة للتحليل. كما يجب إضافة workloads مستقلة لـProfiler وTelemetry وMetrics وExporter وContext propagation، وليس Tracer وحده.

- **الملف:** `tests/TracingProfilingContractTests.cpp`  
  **اسم المشكلة:** Contract Tests Do Not Cover Full Session, Export and Failure Semantics.  
  **ما يجب إضافته أو تعديله:** الاختبارات الحالية تغطي أجزاء من Tracer وProfiler وTelemetry وMetrics وadapters، لكنها لا تختبر session shutdown أو flush failures أو allocation failures أو export round-trip عبر قارئ مستقل أو privacy redaction أو sampling أو file rotation أو concurrent reconfiguration. يجب إضافة اختبارات لكل عقد lifecycle والفشل والحدود والبيانات المفقودة.

- **الملف:** `tests/TracingProfilingContractTests.cpp`، `tests/TracingProfilingLoadBenchmark.cpp`  
  **اسم المشكلة:** Missing Fuzzing and Sanitizer Matrix.  
  **ما يجب إضافته أو تعديله:** لا توجد fuzz targets لقراءة/تصدير traces أو parsing schemas أو attributes أو context propagation، ولا إعداد sanitizer matrix خاص بالوحدة في CMake. يجب إضافة fuzz harnesses للـIDs والـcontext والـtelemetry attributes والـexporter والـsession configuration، ثم تشغيل ASan/UBSan/TSan وLeakSanitizer حيث تدعمه المنصة.

- **الملف:** `tests/SceneProfilerTests.cpp`، `tests/Engine/ContinuousPerformanceIntelligenceTests.cpp`  
  **اسم المشكلة:** Important Tests Exist Only as Unwired Source Files.  
  **ما يجب إضافته أو تعديله:** وجود source test لا يثبت أنه يُبنى أو يُشغّل. يجب إضافتها إلى CMake وربطها بالاعتماديات الصحيحة وتسجيل نتائجها في CTest، ومنع بقاء ملفات الاختبار خارج test graph دون توثيق.

- **الملف:** `tests/TracingTests.cpp`  
  **اسم المشكلة:** Windows-Only Test Is Not Integrated or Platform-Gated.  
  **ما يجب إضافته أو تعديله:** الملف يتضمن `Windows.h` مباشرة ويستخدم OutputDebugStringA، ولا يوجد target له في CMake الحالي. يجب نقله إلى LoggingDiagnostics إذا كان يختبر سياق السجل، أو جعله portable مع platform abstraction، ثم تسجيله صراحة في المنصة المناسبة.

- **الملف:** `include/GPlatform/Diagnostics/Scene/SceneProfiler.hpp`، `CMakeLists.txt` داخل TracingProfiling  
  **اسم المشكلة:** Installed Public Header Has an Unexported Level 3 Dependency.  
  **ما يجب إضافته أو تعديله:** CMake يثبت مجلد include الخاص بـTracingProfiling، لكن SceneProfiler يتضمن Scene.hpp من Level 3 SceneManager، ولا يعلن target include dependency عليه ضمن target usage requirements. يجب نقل الرأس إلى مالكه الصحيح أو تعريف target dependency/export/install requirements صريحة حتى لا يفشل مستهلك المكتبة بعد التثبيت.

- **الملف:** `CMakeLists.txt` داخل TracingProfiling  
  **اسم المشكلة:** No Explicit Build-Time Disable/Degraded Instrumentation Contract.  
  **ما يجب إضافته أو تعديله:** الهدف يبنى ويربط دائماً، ولا يوجد خيار واضح لتعطيل instrumentation أو تقليلها في production builds مع الحفاظ على API مستقرة وno-op implementation. يجب إضافة build/config options موثقة، واختبار build مع diagnostics enabled/disabled وقياس كلفة المسار المعطل.

- **الملف:** `CMakeLists.txt` داخل TracingProfiling، `include/GPlatform/Diagnostics/Export.hpp`  
  **اسم المشكلة:** Shared Library Export Configuration Is Not Explicit.  
  **ما يجب إضافته أو تعديله:** Export.hpp يعتمد على `GPLATFORM_DIAGNOSTICS_SHARED` و`GPLATFORM_DIAGNOSTICS_BUILD` لإنتاج dllexport/dllimport، لكن CMake المحلي لا يعرّف هذين المتغيرين على target. يجب ربط التعريفات بنوع library وإعدادات البناء، واختبار static/shared على MSVC وClang/GCC.

- **الملف:** `examples/DistributedTracing.cpp`، `CMakeLists.txt` داخل TracingProfiling  
  **اسم المشكلة:** Public Example Is Not a Build-Tested Contract.  
  **ما يجب إضافته أو تعديله:** المثال غير مضاف إلى CMake، ويستعمل API غير موجودة. يجب جعل كل مثال executable قابل للبناء في خيار أمثلة مستقل، وإدراج compile smoke tests حتى لا تتقادم أمثلة المطورين بصمت.

---

## 9. فجوات المنتج التي لا يمثلها ملف واحد

- **المكوّن المطلوب:** Trace Session / Collection Runtime.  
  **اسم المشكلة:** Missing Session Orchestration.  
  **ما يجب إضافته أو تعديله:** إنشاء مدير جلسات يملك إعدادات القياس، مصادر الساعة، حدود الذاكرة، sampling، lifecycle، flush، metadata، الإغلاق، والتعامل مع spans المفتوحة.

- **المكوّن المطلوب:** Sampling and Collection Policy.  
  **اسم المشكلة:** No Head/Tail/Rule-Based Sampling.  
  **ما يجب إضافته أو تعديله:** لا توجد آلية sampling أو tail-based retention للآثار البطيئة والفاشلة. يجب بناء سياسة versioned قابلة للتغيير عند نقاط آمنة، وتسجيل probability وسبب الاحتفاظ أو الإسقاط حتى لا تكون النتائج مضللة.

- **المكوّن المطلوب:** Correlation Engine.  
  **اسم المشكلة:** No Unified Cross-System Correlation.  
  **ما يجب إضافته أو تعديله:** لا توجد طبقة تربط spans بالأحداث والمهام والذاكرة والإطار والمشهد والموارد عبر identifiers ثابتة وروابط links. يجب اعتماد resource identity وframe/job/event correlation contracts وتجنب الاعتماد على الأسماء النصية وحدها.

- **المكوّن المطلوب:** Export/Storage Runtime.  
  **اسم المشكلة:** No Bounded Asynchronous Export Worker.  
  **ما يجب إضافته أو تعديله:** لا يوجد worker مستقل للتصدير أو queue محدود أو retry/backoff أو file rotation أو recovery بعد فشل الوجهة. يجب عزل التصدير عن الخيوط الحساسة، مع حدود زمنية وحجمية وعدادات فشل وفقد.

- **المكوّن المطلوب:** Query and Presentation Contract.  
  **اسم المشكلة:** No Searchable Trace Store or Query Model.  
  **ما يجب إضافته أو تعديله:** لا توجد جلسات قابلة للفهرسة أو استعلامات أو pagination أو timeline model أو واجهة انتقال من Finding إلى الأدلة الخام. يجب تقديم API للـStudio دون نقل مسؤولية الواجهة الرسومية إلى Level 1.

- **المكوّن المطلوب:** Self-Diagnostics and Governance.  
  **اسم المشكلة:** Incomplete Observability of the Observability System.  
  **ما يجب إضافته أو تعديله:** توجد بعض dropped counters، لكنها لا تكفي لقياس CPU overhead وbuffer occupancy وflush/export/query latency وactive spans وallocation cost وpolicy changes. يجب توفير health snapshot محدود التكلفة يعمل حتى عند إيقاف tracing التفصيلي.

---

## 10. ترتيب المعالجة المقترح

1. **P0 - صحة العقود والبناء:** إصلاح EventTrace include، تصحيح المثال، توحيد واجهات Engine/GPlatform، تثبيت ملكية Span، وإصلاح اتجاه اعتماد SceneProfiler.
2. **P1 - سلامة دورة الحياة:** بناء Session lifecycle، حد active spans، إدارة scopes وعمر Tracer، والتحقق من context/IDs.
3. **P1 - الأداء والاعتمادية:** تقليل global locks والتخصيصات، إضافة per-thread/sharded buffers، وتوحيد backpressure والـbyte quotas.
4. **P1 - التكامل:** تحويل adapters الحالية إلى instrumentation فعلي، وإضافة FrameTiming/DependencyGraph/Runtime/Rendering/Audio/Input integrations.
5. **P1 - التصدير والحوكمة:** توسيع export، إضافة OpenTelemetry/metrics exporters، privacy redaction، retention، وfailure isolation.
6. **P2 - التحليل والاستعلام:** baseline persistence وstatistical confidence وquery engine وevidence-linked findings.
7. **P2 - ضمان الجودة:** توصيل كل الاختبارات إلى CMake، وإضافة fuzzing/sanitizers وbenchmark methodology قابلة للتكرار.

---

## 11. حدود هذا الفحص

- هذا التقرير مبني على قراءة README ومراجعة ملفات CMake والواجهات والتنفيذ والأمثلة والاختبارات الموجودة على `main`.
- لم يتم تشغيل CMake أو CTest أو sanitizers أو fuzzers أو benchmarks في سياق إعداد هذا التقرير؛ لذلك لا يتضمن ادعاء نجاح بناء أو اختبار.
- البنود التي تصف غياب ميزة تعني أنها غير موجودة ضمن ملفات وعقود TracingProfiling التي تمت مراجعتها، ولا تعني أن اسماً مشابهاً في نظام آخر يحقق العقد المطلوب تلقائياً.
- هذا التقرير يحدد الفجوات المطلوبة ولا يدعي أن الإصلاحات قد نُفذت. يجب تنفيذ كل بند فعلياً واختباره قبل تغيير حالته إلى مكتمل.
