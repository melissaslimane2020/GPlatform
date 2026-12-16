# الخطة المعمارية الرسمية — Tracing & Profiling
## Level 1 Foundation | GPlatform

> **نوع الوثيقة:** تدقيق معماري وتقني وخطة تطوير مرجعية.
> **النطاق:** `Levels/Level_1_Foundation/TracingProfiling/`
> **الفرع الذي تمت مراجعته:** `main`
> **Commit الأساس:** `93b224cfb0e7762b1d685faef4a245796dddf234`
> **حالة هذه الوثيقة:** توصيات وخطة مبنية على فحص المصدر المتاح؛ ليست إعلاناً عن اكتمال النظام أو نجاح اختبارات تشغيلية.

---

## 1. الملخص التنفيذي

نظام Tracing & Profiling هو جهاز الرصد الداخلي للمحرك. وظيفته أن يجيب بدقة وقابلية للتحقق عن أسئلة مثل:

- أين يذهب وقت CPU؟ وما الدوال أو المراحل التي تستهلكه؟
- لماذا تأخر إطار بعينه؟ وما تسلسل الأحداث الذي سبقه؟
- هل كان التأخير بسبب تنفيذ فعلي، أم انتظار Job، أم قفل، أم I/O، أم GPU؟
- ما توزيع زمن الإطارات والعمليات (P50/P90/P95/P99) وليس المتوسط فقط؟
- هل تدهور الأداء مقارنة بخط أساس مماثل على الجهاز والبناء والحمل نفسيهما؟
- ما مقدار كلفة القياس ذاته؟ وهل غيّر أداة القياس سلوك البرنامج؟
- كيف نربط عملية واحدة عبر Runtime وJobSystem وEventBus وMemory وRendering وAudio وVideo؟
- كيف نصدر بيانات قابلة للتحليل في أدوات خارجية دون فقدان المعنى أو تسريب معلومات حساسة؟

**الحكم المعماري:** يحتوي المستوى على نواة أولية مفيدة: تسجيل spans، وتجميع مدد CPU، وتسجيل telemetry، وتحليل انحدار الأداء، وقياس خاص بالمشهد. لكنه لا يمثل حتى الآن منصة Observability/Profiling متكاملة. توجد واجهات متكررة ومجزأة، وملفات headers تبدو كواجهات غير مكتملة، ومسارات بناء واختبار لا تغطي كل المصادر والاختبارات الموجودة، كما أن بعض المسارات تعتمد على أقفال وهياكل بيانات غير مناسبة لنقاط القياس شديدة التكرار.

الهدف ليس إضافة عدد كبير من الملفات، بل بناء **عقد موحد صغير ومستقر**، ثم توفير backends متعددة لجمع البيانات وتخزينها وتصديرها، مع فصل واضح بين Trace وProfile وMetrics وTelemetry وDiagnostics.

---

## 2. ما الذي يحتويه النظام حالياً؟

### 2.1 البنية الموجودة حسب شجرة المستودع

| المسار | المحتوى المرصود | التقييم |
|---|---|---|
| `CMakeLists.txt` | مكتبة `GPlatformLevel1TracingProfiling`، مصادر tracing/profiling/telemetry وبعض Engine diagnostics | هدف فعلي، لكن قائمة المصادر تحتاج مراجعة |
| `include/GPlatform/Diagnostics/Telemetry/Telemetry.hpp` | TelemetryRecorder وأحداث وخصائص وSnapshot/Drain | واجهة أولية فعلية |
| `include/GPlatform/Diagnostics/Tracing/EventTrace.hpp` | ChildContext فوق EventContext | تكامل محدود مع EventBus، وليس موزعاً كاملاً |
| `include/GPlatform/Diagnostics/Tracing/*` | TraceId/TraceContext/Tracer/Span/SpanScope/TraceExporter | عدة ملفات لا تتجاوز include لملف DiagnosticsApi غير موجود ضمن شجرة include التي فُحصت |
| `include/GPlatform/Diagnostics/Profiling/*` | Profiler/ProfileScope/ProfileSnapshot | الملفات المرصودة واجهات رقيقة تشير إلى DiagnosticsApi؛ يلزم حسم مكان تعريف العقد |
| `include/GPlatform/Scene/SceneProfiler.hpp` | قياس الإطار والمراحل وإحصاءات المشهد وتقدير CPU memory والتنبيهات | تنفيذ header-only قائم، لكنه يحتاج تحسين الأداء وحدود المسؤولية |
| `src/Tracing/Tracing.cpp` | توليد TraceId وإنشاء/إنهاء spans وSnapshot/Clear | تنفيذ أولي يستخدم shared_ptr وmutex وحاوية متغيرة |
| `src/Profiling/Profiler.cpp` | تجميع calls/total/min/max | CPU timing aggregation أولي |
| `src/Telemetry/Telemetry.cpp` | Recorder محدود السعة مع validation وdropped count | Recorder أولي يعتمد mutex وvector |
| `Engine/include/Engine/Diagnostics/Profiler.hpp` | Profiler وProfileScope مستقلان بوحدة ns | واجهة ثانية منفصلة عن GPlatform Diagnostics |
| `Engine/include/Engine/Diagnostics/Trace.hpp` | TraceRecorder وTraceScope مستقلان | واجهة ثانية لتسجيل spans |
| `Engine/include/Engine/Diagnostics/ContinuousPerformanceIntelligence.hpp` | baseline median/MAD، نوافذ ملاحظات، كشف regression، CSV | ميزة قوية كبداية |
| `Engine/src/Diagnostics/*` | تنفيذ Profiler وTraceRecorder وContinuousPerformanceIntelligence | توجد تطبيقات مستقلة ذات عقود مختلفة |
| `tests/SceneProfilerTests.cpp` | اختبار قياسات المشهد وربط Scheduler | اختبار موجود في الشجرة |
| `tests/Engine/ContinuousPerformanceIntelligenceTests.cpp` | unit/integration/concurrency/stress/recovery/security عبر وسيط تشغيل | اختبار غني موجود في الشجرة |
| `tests/TracingTests.cpp` | اختبار TraceContext وLogger باستخدام Windows وأنواع Core | اختبار موجود لكنه يستهدف واجهة Core مختلفة |
| `examples/DistributedTracing.cpp` | مثال request/database spans وChrome Trace | مثال مفيد لكنه لا يثبت distributed transport |
| `docs/LEVEL_1_TRACING_PROFILING_FOUNDATION.md` | مسؤوليات المستوى وحدوده وعلاقته بالمستويات | وثيقة تأسيسية جيدة |
| `docs/SCENE_PROFILING_DIAGNOSTICS.md` | توثيق SceneProfiler وحدود estimatedCpuBytes | توثيق مفيد يحتاج مطابقة مستمرة مع التنفيذ |

### 2.2 القدرات الموجودة فعلياً في المصدر

1. **Trace identity أولية:** إنشاء TraceId، وربط span بالـparent، وتسجيل start/end باستخدام `steady_clock`.
2. **Span recording:** تخزين spans ثم إتاحة Snapshot وClear.
3. **CPU aggregation:** عدد النداءات ومجموع/أقل/أعلى زمن في Profiler.
4. **Telemetry events:** أسماء وخصائص من أنواع string/integer/double/bool، مع حد للسعة وعدّاد dropped.
5. **Scene profiling:** زمن الإطار والمراحل، متوسط وP95 ضمن history، FPS لحظي، entity/component/resource counts، تقدير ذاكرة CPU، وتنبيهات تجاوز ميزانية الإطار.
6. **Continuous performance intelligence:** إنشاء baseline حسب metric/environment، median وMAD، نافذة ملاحظات، تصنيف Healthy/Regression، وتصدير CSV.
7. **Chrome Trace direction:** توجد واجهات ومثال/منفذ تصدير، لكن يجب توحيد exporter والتحقق من سلامة JSON والتوافق مع schema الفعلية.
8. **Concurrency starting point:** بعض الأصناف تحمي الحالة بـmutex، ويوجد اختبار تزامن لـContinuousPerformanceIntelligence.

### 2.3 ما لا يجوز اعتباره موجوداً بعد

- لا يوجد دليل في الملفات التي فُحصت على CPU sampling profiler حقيقي يجمع stacks من عينات نظام التشغيل.
- لا يوجد دليل على GPU timestamp queries أو GPU memory telemetry؛ قياس CPU لا يقيس GPU.
- لا يوجد دليل على hardware performance counters أو PMU backend.
- لا يوجد دليل على allocator-wide memory profiling المتكامل؛ تقدير المشهد ليس heap profiler.
- لا يوجد transport موزع أو collector/network exporter؛ المثال الذي ينشئ parent/child spans محلياً لا يثبت tracing عبر عمليات أو أجهزة.
- لا يوجد دليل على واجهة تحليل/عرض مدمجة في GPlatform أو واجهة timeline متكاملة.
- لا يوجد عقد موحد واضح لربط TraceContext عبر JobSystem/EventBus/async tasks/threads/processes.
- لا يوجد دليل على مقارنة baseline عبر build metadata وhardware fingerprint وworkload identity بشكل كافٍ.
- لا توجد أرقام overhead مثبتة أو SLA منشورة للقياس؛ لا يجوز وصف النظام بأنه zero-overhead.

---

## 3. نتائج التدقيق: الفجوات والمخاطر

التصنيف:
- **مؤكد من المصدر:** ظاهر مباشرة في الملفات التي فُحصت.
- **يحتاج تحقق بناء/تشغيل:** خطر قوي أو نقص تكامل لا يمكن الجزم بأثره النهائي دون build/runtime.
- **توصية:** قدرة مطلوبة للوصول إلى المستوى الاحترافي.

### 3.1 ازدواجية عقود Tracing وProfiling — أولوية P0

يوجد مساران متوازيان:
- `GPlatform::Diagnostics` تحت `include/GPlatform/Diagnostics`.
- `Engine::Profiler` و`Engine::TraceRecorder` تحت `Engine/include/Engine/Diagnostics`.

لكل مسار أنواع وواجهات وتخزين وتصدير مختلف. كما أن اختبار `TracingTests.cpp` يستخدم `GPlatform::Core::TraceContext` و`TraceSpan` من Logger/Core، وليس نفس API الظاهر في `GPlatform::Diagnostics`.

**المشكلة:** سيضطر المستهلك إلى اختيار API غير موحد، وقد ينشأ أكثر من TraceId أو clock domain أو exporter أو سياسة retention. كما يصعب ضمان propagation بين الأنظمة.

**المطلوب:** اعتماد `GPlatform::Diagnostics` كعقد عام وحيد للمستوى، ثم تحويل واجهات Engine القديمة إلى adapters انتقالية أو حذفها بعد ترحيل جميع المستهلكين والاختبارات. لا تنفذ حذفاً قبل جرد المراجع وإثبات عدم وجود مستهلكين.

### 3.2 ملفات واجهات رقيقة أو غير مكتملة — أولوية P0

عدة headers، منها `Profiler.hpp` و`ProfileScope.hpp` و`ProfileSnapshot.hpp` و`Span.hpp` و`SpanScope.hpp` و`TraceContext.hpp` و`TraceId.hpp` و`Tracer.hpp` و`TraceExporter.hpp`، محتواها المرصود مجرد include إلى:

`GPlatform/Diagnostics/Core/DiagnosticsApi.hpp`

لكن هذا الملف لم يظهر في شجرة include الخاصة بوحدة TracingProfiling التي فُحصت، ولم يُحلّ مساره عند طلبه من مسار الوحدة. كذلك `Export.hpp` يحيل إلى بنية Core لا تظهر كاملة في الشجرة المعروضة.

**النتيجة:** لا يمكن اعتبار تلك الملفات واجهات عامة مكتملة مستقلة. قد يأتي تعريفها عبر مسار include أو target آخر، لكن هذا coupling يجب إثباته وتوثيقه؛ وإلا فهناك include dependency مفقود أو ملكية API غير واضحة.

**المطلوب:** ملف عقد مركزي حقيقي أو مجموعة headers مكتملة داخل الوحدة، مع public include self-containment tests لكل header، وتحديد مالك Export macro وABI.

### 3.3 مصدر TraceRecorder لا يدخل قائمة بناء المكتبة — أولوية P0

قائمة مصادر `TracingProfiling/CMakeLists.txt` تضم:
- `src/Tracing/Tracing.cpp`
- `src/Profiling/Profiler.cpp`
- `src/Telemetry/Telemetry.cpp`
- `Engine/src/Diagnostics/Profiler.cpp`
- `Engine/src/Diagnostics/ContinuousPerformanceIntelligence.cpp`

لكن `Engine/src/Diagnostics/Trace.cpp` غير مدرج في القائمة المرصودة، رغم وجوده مع تعريفات `TraceRecorder` و`TraceScope`.

**الأثر:** عند استخدام هذه الواجهة من target لا يضيف المصدر يدوياً، قد تظهر unresolved symbols. هذا خلل ربط محتمل ومحدد في إعدادات الوحدة.

**المطلوب:** إدراج المصدر ضمن الهدف أو نقل التنفيذ إلى backend canonical، ثم اختبار link فعلي عبر consumer مستقل.

### 3.4 الاختبارات موجودة ولكن ربطها غير مثبت — أولوية P0

الاختبارات المرصودة تشمل SceneProfiler وContinuousPerformanceIntelligence وTracingTests، لكن CMake الخاص بالوحدة لا يعرض تسجيل test targets. كما لم يظهر في مقطع إعدادات الجذر الذي فُحص تسجيل واضح لهذه الاختبارات.

**الأثر:** وجود ملف اختبار لا يعني أنه يبنى أو ينفذ أو يحمي السلوك.

**المطلوب:** تنظيم اختبارات الوحدة تحت CMake خاص بها، وإضافتها إلى CTest خلف `GPLATFORM_BUILD_TESTS`، مع أسماء واضحة وlabels وtimeouts. يجب فصل اختبارات Windows-only عن اختبارات المكتبة portable. لا تُسجّل اختباراً لا يمكن بناؤه على المنصة المعلنة.

### 3.5 كلفة SceneProfiler في المسار الساخن — أولوية P0/P1

في `SceneProfiler::RecordFrame`:
- يتم المرور على جميع كيانات المشهد وقراءة مكونات متعددة في كل frame.
- يتم إنشاء vector للمدد وفرزه لحساب P95 بعد كل frame.
- يتم الاحتفاظ بـmutex حول تحديث history والـphases والـalerts.
- تقدير الذاكرة يحسب عناصر معروفة فقط، ولا يملك رؤية كاملة لكل allocations أو سعات الحاويات الداخلية.

**الأثر:** profiler قد يصبح جزءاً من سبب frame spikes، خاصة في المشاهد الكبيرة أو عند تفعيل profiling دائماً.

**المطلوب:** نقل الإحصاءات الثقيلة إلى aggregation cadence منفصل أو snapshot request، استخدام histogram/streaming quantile أو rolling estimator، وتحديث counters عبر تغييرات ECS بدلاً من إعادة مسح كل الكيانات. يجب أن يكون تقدير الذاكرة باسم `estimatedSceneOwnedCpuBytes` مع بيان نطاقه لا باعتباره process memory.

### 3.6 Tracer يحتاج إلى ضمانات lifetime وthread-safety أقوى — أولوية P0

في `Tracing.cpp`:
- `EndSpan` يفحص ويكتب `Span::ended` قبل قفل tracer mutex.
- span كائن مشترك `shared_ptr` ويمكن أن تتعدد الجهات التي تحتفظ به؛ لذلك قد يحدث سباق إذا أنهته خيوط متعددة.
- التخزين يحذف أول عنصر من vector عند الامتلاء، وهي عملية O(n).
- لا يظهر في العقد الحالي فصل واضح بين active spans وcompleted spans.
- لا تظهر آلية موثقة لإيقاف recorder أثناء shutdown ومنع spans متأخرة من استخدامه.

**المطلوب:** Span lifecycle state ذري أو ownership يمنع الإنهاء المزدوج، وper-thread bounded buffers، وmerge/export خارج hot path، وسياسة shutdown واضحة. لا تجعل lock عاماً مشتركاً على كل event.

### 3.7 TelemetryRecorder يحتاج إلى نموذج إنتاجي أكثر كفاءة — أولوية P1

التنفيذ:
- يستخدم mutex واحداً لكل Record/Snapshot/Drain/Clear.
- عند الامتلاء ينفذ `events_.erase(events_.begin())`، أي تحريك عناصر vector.
- يستخدم `system_clock` لكل event دون monotonic timestamp مصاحب.
- لا يوجد schema/version أو exporter أو privacy policy أو source identity.
- لا توجد limits على مجموع bytes للخصائص أو طول قيم string؛ حد عدد attributes وحد key لا يكفيان لضبط الذاكرة.

**المطلوب:** ring buffer حقيقي bounded، حدود bytes للحدث، monotonic timestamp مع wall-clock mapping اختياري، schema version، dropped reason counters، exporter مستقل، redaction/allowlist للخصائص.

### 3.8 ContinuousPerformanceIntelligence — ميزة واعدة لكنها ليست نظام regression كاملاً — أولوية P1

الإيجابيات:
- median وMAD أفضل من الاعتماد على mean فقط عند وجود outliers.
- يميز الاتجاه HigherIsWorse وLowerIsWorse.
- يفصل metric حسب environment.
- يحد history وwindow.

الفجوات:
- لا يظهر في المفتاح سوى metric/environment؛ لا يوجد workload/build/compiler/CPU/GPU/driver/config fingerprint.
- baseline يمكن استبداله دون سجل نسخ أو تاريخ مصدره.
- عند baseline median = 0 قد ينتج change_ratio لا نهائي؛ يجب ضمان serialization آمن لـCSV/JSON.
- history يحتفظ بكل observation/assessment، وليس ملخصات متعددة المستويات أو persistence.
- لا يوجد فصل صريح بين noisy environment وregression المؤكد أو insufficient data.
- الاختبار يستخدم stress timing، لكنه لا يقدم معيار overhead موثقاً أو reproducible benchmark.

**المطلوب:** PerformanceExperiment metadata، baseline versioning، confidence/noise policy، workload normalization، مقارنة matched environments، export schema version، وعدم تحويل فرق صغير إلى regression دون confidence كافٍ.

### 3.9 حدود CMake والتثبيت والاعتماد — أولوية P1

- الوحدة تربط `GPlatformDiagnostics` وتضيف include directory لوحدة LoggingDiagnostics؛ يجب أن تكون هذه العلاقة موثقة وموجهة باتجاه صحيح.
- يتم تثبيت `include/` لكن لا يظهر تثبيت `Engine/include/` في القاعدة المرصودة.
- يجب التحقق من أن public headers لا تعتمد على مسارات build-only غير موجودة في install tree.
- يجب أن يستطيع consumer خارجي استهلاك package دون الاعتماد على include_directories عامة من المشروع.
- يجب تحديد export macro وvisibility ونسخة ABI بوضوح.

### 3.10 TraceExporter وJSON correctness — أولوية P1

تنفيذ `Engine::TraceRecorder::to_chrome_trace_json` يكتب JSON يدوياً. توجد معالجة أساسية لبعض المحارف، لكنها ليست بديلاً عن serializer موثوق يغطي جميع control characters وUTF-8 validation، كما يجب التأكد من عدم underflow عند `end_ns < begin_ns`.

**المطلوب:** serializer مركزي، validation للمدد، tests للـescaping والـUnicode والحقول الاختيارية، واختبار parsing بمرجع JSON مستقل. اعتماد Chrome Trace Event Format أو Perfetto TrackEvent كصيغة موثقة مع versioning.

### 3.11 نقص Sampling وGPU وMemory Profiling — أولوية P1

هذه ليست إضافات تجميلية:
- Sampling CPU يتيح رؤية hot paths بتأثير أقل من instrumenting كل function.
- Instrumentation/Scoped profiling مفيد لتفسير stages محددة.
- GPU timing يتطلب backend-specific timestamp queries/fences وقراءة النتائج دون stall.
- Memory profiling يتطلب أحداث تخصيص/تحرير وربطها بمصدرها وdomain، ولا يمكن استنتاجها من SceneProfiler.
- I/O وlock contention وjob queue wait يجب أن تكون metrics مستقلة.

يجب أن تكون كل backend اختيارية ومعلنة حسب المنصة؛ لا تدّعِ قدرة غير متاحة على نظام التشغيل أو الجهاز.

---

## 4. الرؤية المستهدفة: منصة رصد موحدة

### 4.1 المكونات الخمسة التي يجب فصلها

| المكون | السؤال الذي يجيب عنه | البيانات |
|---|---|---|
| Tracing | ماذا حدث وبأي ترتيب وعبر أي سياق؟ | Trace/Span/Events/Links |
| Profiling | أين يستهلك التنفيذ وقته؟ | Samples/Scopes/Call stacks/Histograms |
| Metrics | كيف تتغير المؤشرات بمرور الوقت؟ | Counters/Gauges/Histograms |
| Telemetry | ما الأحداث والخصائص التشغيلية التي تستحق التسجيل؟ | Typed events + attributes |
| Diagnostics | هل تجاوز النظام حدوداً أو ظهرت حالة غير طبيعية؟ | Alerts/health/regression findings |

لا تخلط هذه النماذج في صنف واحد ضخم. يمكنها مشاركة clock وIDs وexport pipeline وresource budgets، لكنها تحتاج semantics منفصلة.

### 4.2 المعمارية المقترحة

```text
GPlatform Systems
  Runtime / JobSystem / EventBus / Memory / Rendering / Audio / Video
                         |
              Stable Instrumentation API
                         |
        +----------------+----------------+
        |                |                |
      Tracing          Profiling         Metrics
   Trace/Span         CPU scopes        Counters
   Context/Links      Sampling          Histograms
        |                |                |
        +----------------+----------------+
                         |
                 Telemetry Events
                         |
             Bounded Collection Layer
       Per-thread buffers / Ring buffers / Sampling
                         |
              Aggregation & Processing
       Merge / Quantiles / Regression / Redaction
                         |
                  Export Pipeline
       Chrome Trace / Perfetto / JSON / CSV / OTLP*
                         |
           Local tools / Editor / External viewers

* OTLP/network export مرحلة اختيارية لاحقة، وليست شرطاً لنجاح النواة الأولى.
```

### 4.3 قواعد تصميم لا تقبل التنازل

1. لا يعتمد TracingProfiling على Runtime أو Renderer أو Editor أو أي مستوى أعلى.
2. يسمح للمستويات الأعلى بإرسال القياسات إلى واجهات Level 1 فقط.
3. لا يقوم recorder باستدعاء Logger في كل event؛ يجب منع recursion بين Logging وTracing.
4. لا توجد global singleton مخفية؛ استخدم `DiagnosticsSession` أو `DiagnosticsService` بحقن dependency صريح.
5. لا يوجد تخصيص heap أو قفل عالمي غير محدود في hot path عندما تكون session مفعلة.
6. لكل buffer سعة وحدود bytes وسياسة overflow معلنة.
7. لا يغير فشل exporter أو recorder السلوك الوظيفي للبرنامج المقاس.
8. جميع timestamps الداخلية تعتمد monotonic clock؛ wall clock يستخدم للعرض/الربط فقط.
9. يجب تسجيل clock domain والوحدة والـprocess/thread identity.
10. القياس optional في Release ويمكن ضبطه runtime/configuration دون إعادة بناء النظام.
11. القياسات التي تعتمد backend غير متاح تعاد كـUnsupported/Unavailable، لا كقيمة صفرية مضللة.
12. يجب أن تقاس كلفة profiler نفسه بbenchmark مستقل.

---

## 5. التصميم البرمجي المقترح

### 5.1 Core contracts

الملفات المقترحة:

- `include/GPlatform/Diagnostics/Types/TraceId.hpp`
- `include/GPlatform/Diagnostics/Types/SpanId.hpp`
- `include/GPlatform/Diagnostics/Types/Clock.hpp`
- `include/GPlatform/Diagnostics/Types/DiagnosticStatus.hpp`
- `include/GPlatform/Diagnostics/Tracing/TraceContext.hpp`
- `include/GPlatform/Diagnostics/Tracing/Span.hpp`
- `include/GPlatform/Diagnostics/Tracing/Tracer.hpp`
- `include/GPlatform/Diagnostics/Tracing/SpanScope.hpp`
- `include/GPlatform/Diagnostics/Tracing/SpanLink.hpp`
- `include/GPlatform/Diagnostics/Profiling/Profiler.hpp`
- `include/GPlatform/Diagnostics/Profiling/ProfileScope.hpp`
- `include/GPlatform/Diagnostics/Profiling/ProfileSnapshot.hpp`
- `include/GPlatform/Diagnostics/Metrics/Counter.hpp`
- `include/GPlatform/Diagnostics/Metrics/Gauge.hpp`
- `include/GPlatform/Diagnostics/Metrics/Histogram.hpp`
- `include/GPlatform/Diagnostics/Telemetry/TelemetryEvent.hpp`
- `include/GPlatform/Diagnostics/Session/DiagnosticsSession.hpp`
- `include/GPlatform/Diagnostics/Configuration/DiagnosticsConfig.hpp`

**TraceId وSpanId:** أنواع ثابتة الحجم، لا تعتمد على string allocation عند إنشاء span. يمكن تحويلها إلى نص فقط عند التصدير. يجب أن تكون collision properties واضحة، مع سياسة إنشاء مناسبة للعملية/الجلسة.

**TraceContext:** يحمل traceId وspanId وparentSpanId وflags وbaggage محدود الحجم. يجب أن يدعم capture/restore وscope nesting، مع منع تسرب السياق بين المهام.

**Span:** يحوي name/ids/start/end/status/attributes/events/links/resource identity. يجب أن يكون له lifecycle محدد: Created → Active → Ended، مع ضمان إنهاء واحد فقط.

**SpanScope:** RAII يضمن إنهاء span عند الخروج من النطاق، ويستعيد السياق السابق حتى عند exceptions. لا يسمح بنسخ scope، ويحدد move semantics بدقة.

### 5.2 Context propagation

الملفات المقترحة:
- `Tracing/ContextStorage.hpp`
- `Tracing/ContextToken.hpp`
- `Tracing/ContextPropagation.hpp`
- `Tracing/ContextCarrier.hpp`

المطلوب:
- Thread-local current context للنطاق المتزامن.
- Capture token قبل جدولة Job.
- Restore token داخل worker ثم restore السابق عند نهاية المهمة.
- Propagation عبر EventBus envelope دون جعل EventBus تابعاً لـTracing.
- Async continuation propagation.
- Serialization محدود وآمن للـprocess boundary.
- Span links لربط عمليات متوازية لا تمثل parent-child حقيقياً.
- اختبارات nested scopes وexceptions وthread reuse وtask reuse وcross-thread.

لا تضع baggage مفتوحاً بلا حدود؛ ضع حد bytes وعدد العناصر، واسمح فقط بمفاتيح allowlisted.

### 5.3 Collector وBuffers

الملفات المقترحة:
- `Collection/TraceCollector.hpp`
- `Collection/ThreadLocalBuffer.hpp`
- `Collection/BoundedRingBuffer.hpp`
- `Collection/BufferRegistry.hpp`
- `Collection/OverflowPolicy.hpp`
- `Collection/CollectionStats.hpp`

المطلوب:
- buffer لكل thread أو shard لتقليل contention.
- writer سريع، وconsumer/merger منفصل.
- لا vector erase من البداية في كل overflow.
- سياسات overflow: DropNewest/DropOldest/StopSession بحسب نوع البيانات.
- counters مستقلة للـdropped events والـbytes والـhigh-water mark.
- تسجيل أحداث فقد البيانات نفسها في metadata snapshot، لا داخل نفس buffer المزدحم.
- معالجة thread exit وتنظيف buffer بأمان.
- دعم session start/stop دون use-after-free.

### 5.4 Profiling

الملفات المقترحة:
- `Profiling/ScopedTimer.hpp`
- `Profiling/FunctionProfile.hpp`
- `Profiling/CallStackSample.hpp`
- `Profiling/SamplingProfiler.hpp`
- `Profiling/StatisticalSummary.hpp`
- `Profiling/QuantileEstimator.hpp`
- `Profiling/FrameProfiler.hpp`
- `Profiling/LockContentionMetrics.hpp`

أنواع القياس:
1. **Scoped CPU timing:** مدد مناطق محددة.
2. **Statistical sampling:** أخذ عينات stacks/PC بمعدل قابل للضبط، عبر backend نظام التشغيل.
3. **Call-count profiling:** عدادات اختيارية، لا تفرض atomic increment في كل نقطة hot.
4. **Frame profiling:** frame time وCPU phase breakdown وframe pacing.
5. **Wait profiling:** queue wait وlock wait وI/O wait وsleep.
6. **GPU profiling:** API منفصلة بقراءة asynchronous للنتائج.
7. **Allocation profiling:** يستهلك أحداث MemoryResources عبر adapter لا يفرض اعتماداً عكسياً.

لا تبدأ بتسجيل كل دالة في كل build. ابدأ بالـsampling لتحديد المناطق الساخنة، ثم instrument النقاط ذات القيمة. sampling إحصائي، وinstrumentation دقيق لنقاط محددة لكنه قد يضيف overhead يتناسب مع معدل الأحداث؛ يجب قياس الاثنين بشكل مستقل.

### 5.5 Metrics

الملفات المقترحة:
- `Metrics/MetricDescriptor.hpp`
- `Metrics/MetricRegistry.hpp`
- `Metrics/Counter.hpp`
- `Metrics/Gauge.hpp`
- `Metrics/Histogram.hpp`
- `Metrics/HistogramBuckets.hpp`
- `Metrics/MetricSnapshot.hpp`

المطلوب:
- Counter monotonic، Gauge للقيم الحالية، Histogram للتوزيعات.
- وصف ووحدة واتجاه كل metric.
- cardinality limits تمنع إنشاء label لكل entity أو asset.
- تسمية موحدة: `gplatform.frame.duration` مثلاً، ووحدات صريحة مثل ns/us/ms/bytes.
- histogram buckets قابلة للتهيئة، مع quantiles محسوبة من البيانات الخام أو estimator موثق.
- لا تعتمد على mean وحده؛ وفر P50/P90/P95/P99 وmax وsample count حيث يناسب.

### 5.6 GPU profiling

الملفات المقترحة:
- `Backends/Gpu/GpuProfilerBackend.hpp`
- `Backends/Gpu/GpuTimestampQuery.hpp`
- `Backends/Gpu/GpuProfileResult.hpp`
- `Backends/Direct3D11/D3D11GpuProfiler.hpp`
- `Backends/OpenGL/OpenGlGpuProfiler.hpp`
- `Backends/Vulkan/VulkanGpuProfiler.hpp` (فقط إذا أضيف backend Vulkan فعلياً)

العقد:
- لا يستدعي Level 1 أي graphics API مباشرة.
- يحقن renderer backend adapter من مستوى أعلى.
- يقرأ النتائج بعد availability/fence دون blocking readback في render hot path.
- يفرق بين CPU submission time وGPU execution time وGPU wait.
- يعلن unsupported capability بوضوح.
- GPU memory telemetry تأتي من backend resource allocator وليس من تقدير SceneProfiler.

### 5.7 Exporters وStorage

الملفات المقترحة:
- `Export/TraceExporter.hpp`
- `Export/ChromeTraceExporter.hpp`
- `Export/PerfettoExporter.hpp`
- `Export/JsonMetricsExporter.hpp`
- `Export/CsvProfileExporter.hpp`
- `Export/OtlpExporter.hpp` (مرحلة لاحقة اختيارية)
- `Storage/TraceFileWriter.hpp`
- `Storage/SessionManifest.hpp`
- `Storage/AtomicFileSink.hpp`

المطلوب:
- exporter لا يعمل داخل instrumented scope.
- serialization صحيح وescaping كامل.
- session manifest يحتوي schema version وapp/build/platform/clock metadata.
- كتابة ذرية للملفات وإغلاق سليم عند shutdown.
- تقسيم الملفات الكبيرة وrotation وحدود disk quota.
- فشل الكتابة يظهر في export result ولا يسقط التطبيق.
- لا تصدّر secrets أو paths أو user identifiers دون سياسة واضحة.

### 5.8 Continuous Performance Intelligence

الملفات المقترحة:
- `Regression/PerformanceBaseline.hpp`
- `Regression/PerformanceExperiment.hpp`
- `Regression/EnvironmentFingerprint.hpp`
- `Regression/RegressionDetector.hpp`
- `Regression/ConfidencePolicy.hpp`
- `Regression/RegressionReport.hpp`
- `Regression/BaselineStore.hpp`

المطلوب:
- baseline keyed by metric + platform + architecture + build type + compiler + workload + configuration + hardware/driver identity عند الحاجة.
- baseline version/source/date/sample count.
- median/MAD أو estimator robust آخر.
- اتجاه القياس ووحدته.
- حد أدنى للعينات وفترة warmup.
- noise floor وconfidence policy.
- فصل insufficient data عن healthy.
- عدم مقارنة Debug بـRelease أو أحمال مختلفة وكأنها matched.
- تقارير machine-readable وCSV/JSON versioned.
- الاحتفاظ بتاريخ baseline والتغييرات بدلاً من الاستبدال الصامت.

---

## 6. التكامل مع أنظمة GPlatform

| النظام | نقاط القياس المطلوبة | بيانات أساسية |
|---|---|---|
| CoreEngineRuntime | startup/shutdown/frame lifecycle | startup duration, frame time, shutdown phases |
| JobSystem | enqueue/start/finish/steal/wait | queue latency, execution time, worker idle, steals |
| EventBus | publish/route/dispatch/retry/drop | delivery latency, fanout, retries, queue depth |
| MemoryResources | allocate/free/pool/arena/budget | allocated bytes, peak, allocation count, failures |
| DependencyGraph | resolve/initialize/dependency wait | node duration, critical path, failures |
| LoggingDiagnostics | log correlation | traceId/spanId مع منع recursion |
| Scene/ECS | systems/phases/entity counts | frame phases, system duration, structural changes |
| Rendering | CPU render preparation/GPU passes | CPU/GPU separated timings, frame pacing |
| Audio | decode/mix/submit/device wait | callback duration, underruns, queue latency |
| Video | demux/decode/encode/mux | per-stage latency, throughput, dropped frames |
| Asset pipeline | import/decode/build/cache | bytes, stage timings, cache hit/miss |
| Editor | command/preview/save | interactive latency, UI stalls |

### 6.1 قواعد التكامل

- لا يضيف أي نظام مكتبة Tracing مستقلة أو نسخة محلية.
- يعتمد المستهلك على واجهات Level 1 فقط.
- لا تفرض نقاط instrumentation تخصيصاً أو قفلاً على كل call دون مبرر.
- يجب أن يكون trace context قابلاً للانتقال عبر Job/Event async boundaries.
- كل metric له owner واحد ومصدر قياس موثق.
- لا تسجل نفس الزمن في عدة metrics بأسماء متضاربة.
- يجب أن يحدد كل adapter capability/version/platform.

---

## 7. التخطيط البنيوي المقترح للملفات

هذا **تصميم مستهدف** وليس وصفاً لملفات موجودة حالياً. لا تنشئ ملفات فارغة أو stubs لإكمال الشكل؛ أضف كل ملف عندما يحتوي عقداً وتنفيذاً واختباراً مفيداً.

```text
TracingProfiling/
├── CMakeLists.txt
├── README.md
├── include/GPlatform/Diagnostics/
│   ├── Diagnostics.hpp
│   ├── Types/
│   │   ├── TraceId.hpp
│   │   ├── SpanId.hpp
│   │   ├── Clock.hpp
│   │   └── DiagnosticStatus.hpp
│   ├── Session/
│   │   ├── DiagnosticsSession.hpp
│   │   └── DiagnosticsConfig.hpp
│   ├── Tracing/
│   │   ├── TraceContext.hpp
│   │   ├── Span.hpp
│   │   ├── SpanLink.hpp
│   │   ├── SpanScope.hpp
│   │   ├── Tracer.hpp
│   │   └── ContextPropagation.hpp
│   ├── Profiling/
│   │   ├── Profiler.hpp
│   │   ├── ProfileScope.hpp
│   │   ├── ProfileSnapshot.hpp
│   │   ├── SamplingProfiler.hpp
│   │   └── QuantileEstimator.hpp
│   ├── Metrics/
│   │   ├── Counter.hpp
│   │   ├── Gauge.hpp
│   │   ├── Histogram.hpp
│   │   └── MetricRegistry.hpp
│   ├── Telemetry/
│   │   ├── TelemetryEvent.hpp
│   │   └── TelemetryRecorder.hpp
│   ├── Collection/
│   │   ├── BoundedRingBuffer.hpp
│   │   ├── ThreadLocalBuffer.hpp
│   │   └── CollectionStats.hpp
│   ├── Export/
│   │   ├── TraceExporter.hpp
│   │   ├── ChromeTraceExporter.hpp
│   │   └── JsonMetricsExporter.hpp
│   ├── Regression/
│   │   ├── RegressionDetector.hpp
│   │   ├── PerformanceBaseline.hpp
│   │   └── RegressionReport.hpp
│   └── Adapters/
│       ├── JobSystemTraceAdapter.hpp
│       ├── EventBusTraceAdapter.hpp
│       └── MemoryMetricsAdapter.hpp
├── src/
│   ├── Tracing/
│   ├── Profiling/
│   ├── Metrics/
│   ├── Telemetry/
│   ├── Collection/
│   ├── Export/
│   ├── Regression/
│   └── Session/
├── Backends/
│   ├── CpuSampling/
│   ├── Gpu/
│   └── Platform/
├── tests/
│   ├── Unit/
│   ├── Contract/
│   ├── Concurrency/
│   ├── Integration/
│   ├── Performance/
│   ├── Export/
│   └── Security/
├── benchmarks/
├── examples/
└── docs/
    ├── ARCHITECTURE.md
    ├── PERFORMANCE_BUDGETS.md
    ├── TRACE_SCHEMA.md
    ├── INTEGRATION_GUIDE.md
    ├── SECURITY_AND_PRIVACY.md
    └── MASTER_PLAN_AR.md
```

**قرار ملكية مهم:** يجب أن يملك هذا المستوى كل تنفيذ Tracing/Profiling/Telemetry/Metrics العام. أما SceneProfiler فيمكن أن يبقى adapter متخصصاً للمشهد، لكن لا ينبغي أن يصبح المكان الوحيد لقياس frame timing أو أن يفرض على النواة اعتماداً على Scene/ECS.

---

## 8. خارطة التنفيذ المرحلية

### المرحلة 0 — تثبيت العقد وإزالة الالتباس (P0)

1. جرد جميع مراجع `Engine::Profiler` و`Engine::TraceRecorder` و`GPlatform::Diagnostics` و`GPlatform::Core::TraceContext`.
2. رسم dependency graph الحقيقي بين TracingProfiling وLoggingDiagnostics وRuntime.
3. تحديد API canonical واحد.
4. حسم مكان `DiagnosticsApi.hpp` و`Export.hpp` والـumbrella header.
5. إصلاح CMake source list، خصوصاً `Engine/src/Diagnostics/Trace.cpp` أو نقل ملكيته.
6. فصل tests حسب platform وربطها فعلياً بـCTest.
7. إضافة compile-only test لكل public header منفرداً.
8. توثيق ما هو implemented وما هو adapter قديم وما هو planned.

**بوابة القبول:** لا توجد واجهتان عامتان متنافستان، وكل public header self-contained، وكل source مملوك يدخل target الصحيح، وكل اختبار معلن يبنى ضمن إعداد معروف.

### المرحلة 1 — نواة Tracing موثوقة (P0)

1. TraceId/SpanId ثابتة الحجم.
2. TraceContext وSpan lifecycle آمن.
3. RAII SpanScope مع nesting/exceptions.
4. Context capture/restore.
5. Bounded per-thread event buffers.
6. Parent/child وspan links.
7. monotonic clock موحد.
8. dropped events/bytes counters.
9. Chrome Trace exporter صحيح.
10. tests للتزامن والـlifetime والـserialization.

**بوابة القبول:** لا double-end ولا context leakage ولا unbounded growth؛ التصدير صالح ويمكن فتحه بأداة متوافقة.

### المرحلة 2 — CPU Profiling وMetrics (P0/P1)

1. Scoped timers بعقد موحد.
2. Counter/Gauge/Histogram.
3. P50/P90/P95/P99 مع sample count.
4. frame budget وframe pacing.
5. wait/queue/lock measurements.
6. aggregation خارج hot path.
7. مقارنة overhead مع القياس معطلاً.
8. benchmark workloads ثابتة ومعلنة.

**بوابة القبول:** كل metric موثق بوحدة ومصدر، ولا يؤدي القياس إلى regression يتجاوز budget المتفق عليه.

### المرحلة 3 — Context propagation والتكامل (P1)

1. JobSystem adapter يلتقط السياق عند enqueue ويستعيده عند التنفيذ.
2. EventBus adapter يربط event context بالـtrace context.
3. Logging correlation عبر adapter غير دائري.
4. MemoryResources adapter للأرقام الفعلية.
5. Runtime/Scene frame instrumentation.
6. Audio/Video/Asset pipeline adapters.
7. اختبارات end-to-end لعملية تعبر أكثر من نظام.

**بوابة القبول:** trace واحد يربط عملية فعلية من البداية للنهاية، وتظهر parent/child/links الصحيحة دون تكرار IDs أو ضياع context.

### المرحلة 4 — Sampling وGPU وPlatform backends (P1/P2)

1. CPU sampling backend حسب المنصة.
2. stack symbolization منفصل عن hot path.
3. GPU timestamp query adapters.
4. GPU memory telemetry من renderer.
5. OS wait/I/O adapters حسب الإمكان.
6. capability detection واختبارات unsupported paths.

**بوابة القبول:** تقارير واضحة تميز CPU/GPU/Wait/IO ولا تستخدم قيماً تقديرية على أنها قياسات فعلية.

### المرحلة 5 — Performance Intelligence (P1/P2)

1. environment fingerprint.
2. workload/build metadata.
3. baseline store/versioning.
4. robust regression detection.
5. confidence/noise policy.
6. تقارير JSON/CSV مستقرة.
7. history retention وstorage quota.
8. مقارنة builds متكافئة فقط.

**بوابة القبول:** لا تصدر Regression إلا مع عينات كافية وبيئة مقارنة مناسبة، ويمكن إعادة تفسير التقرير لاحقاً.

### المرحلة 6 — أدوات التحليل والتشغيل (P2)

1. Session viewer أو تكامل مع viewer خارجي.
2. timeline filter حسب thread/process/trace/span.
3. مقارنة frame captures.
4. عرض flame graph/call tree عندما يتوفر sampling data.
5. capture trigger عند تجاوز frame/latency threshold.
6. export/import sessions.
7. documentation وأمثلة للمطورين.

**بوابة القبول:** يستطيع المطور بدء capture، تحديد الاختناق، تصدير session، وإعادة فتحها دون فقد metadata.

---

## 9. الاختبارات المطلوبة

### 9.1 Unit & contract

- TraceId/SpanId generation uniqueness smoke and format.
- parent-child hierarchy وspan links.
- nesting وscope restoration.
- exception unwinding.
- invalid/empty names وattribute limits.
- monotonic duration non-negative.
- Profile aggregation min/max/total/count.
- Histogram bucket boundaries وquantile behavior.
- Telemetry ring overflow policies.
- dropped event accounting.
- JSON escaping وUTF-8/control characters.
- CSV quoting وinfinite/NaN rejection.
- baseline median/MAD وdirection logic.
- zero baseline وnoise-floor edge cases.
- unsupported backend contract.
- public header self-containment.

### 9.2 Concurrency & lifecycle

- آلاف spans من خيوط متعددة.
- producer/consumer buffer race tests.
- EndSpan simultaneous calls.
- thread exit while buffers are registered.
- session shutdown while producers stop.
- snapshot while collection continues.
- clear/reset while active session.
- task context propagation عبر worker reuse.
- no deadlock عند exporter failure.
- no use-after-free عند destruction order.

### 9.3 Performance & stress

- disabled instrumentation baseline.
- enabled no-op scope overhead.
- enabled real scope overhead.
- 1/2/4/8/16+ producer scaling.
- high event-rate overflow.
- 10-minute/long-session memory boundedness.
- exporter throughput and peak memory.
- sampling rate vs overhead.
- SceneProfiler large-world benchmark.
- p95/p99 estimator accuracy against known datasets.
- compare profiler-on vs profiler-off frame distributions.

لا تضع أرقاماً مستهدفة عشوائية قبل قياس baseline على أجهزة مرجعية. ضع budgets موثقة لكل profile mode بعد جمع نتائج قابلة لإعادة الإنتاج.

### 9.4 Security & privacy

- max event bytes/attribute count/string length.
- redact sensitive keys and values.
- no raw passwords/tokens/credentials.
- file path and user identity policy.
- malformed trace import fuzzing.
- JSON/CSV injection tests.
- export path traversal prevention.
- bounded disk and memory quotas.
- disable network export by default unless configured.
- access control for captured sessions.

### 9.5 Integration & packaging

- JobSystem → Tracing context test.
- EventBus → Tracing propagation test.
- Logger correlation test.
- MemoryResources metrics test.
- Scene/Runtime frame trace test.
- Renderer CPU/GPU separation test.
- external CMake consumer test after install.
- Windows x64 build/test.
- ARM64/mobile capability tests when target is supported.
- symbol/debug-info availability tests.

---

## 10. معايير الجودة والقبول النهائي

لا يعتبر النظام جاهزاً للإنتاج حتى تتحقق جميع النقاط التالية:

1. API عامة واحدة موثقة ومتوافقة.
2. لا يوجد duplicate authoritative implementation.
3. لا توجد headers عامة تعتمد على include paths عابرة غير موثقة.
4. كل targets والمصادر والاختبارات مرتبطة في CMake.
5. كل buffers محدودة بالسعة والبايت.
6. كل clock domain ووحدة قياس موثقان.
7. context propagation يعمل عبر threads/tasks/events.
8. tracing لا يسبب recursion مع logging.
9. exporter صحيح وقابل لإعادة الفتح والتحليل.
10. CPU/GPU/Memory/I/O measurements منفصلة.
11. overhead measured لكل وضع تشغيل.
12. no data race أو memory safety issue في stress tests.
13. privacy/redaction وdisk quotas مفعلة.
14. baseline regression comparisons matched and reproducible.
15. graceful shutdown وsession recovery.
16. package installation يعمل مع consumer خارجي.
17. الوثائق والأمثلة تعكس API الفعلية، لا واجهات مستقبلية.

---

## 11. وثائق وملفات إضافية موصى بها

| الملف | الغرض |
|---|---|
| `docs/ARCHITECTURE.md` | الرسم المعماري والعلاقات والملكية |
| `docs/TRACE_SCHEMA.md` | Trace/Span/Attribute schema وversioning |
| `docs/PERFORMANCE_BUDGETS.md` | overhead limits وقياسات مرجعية |
| `docs/INTEGRATION_GUIDE.md` | إضافة instrumentation لنظام جديد |
| `docs/SECURITY_AND_PRIVACY.md` | redaction وretention/export security |
| `docs/PLATFORM_CAPABILITIES.md` | قدرات sampling/GPU لكل منصة |
| `docs/COMPATIBILITY_AND_MIGRATION.md` | ترحيل Engine/Core APIs إلى API الموحدة |
| `tests/Contract/PublicHeadersCompileTests.cpp` | كشف include/API gaps |
| `tests/Concurrency/TraceLifecycleTests.cpp` | السباقات ودورة الحياة |
| `tests/Export/TraceExportCompatibilityTests.cpp` | صحة ملفات التصدير |
| `tests/Performance/InstrumentationOverheadTests.cpp` | قياس كلفة القياس |
| `benchmarks/TracingBenchmarks.cpp` | throughput وlatency والذاكرة |
| `examples/RuntimeFrameTrace.cpp` | مثال عملي لدورة الإطار |
| `examples/JobContextPropagation.cpp` | مثال عبور السياق بين worker threads |

لا تنشئ هذه الملفات كقوالب فارغة. كل ملف يجب أن يضيف عقداً أو اختباراً أو وثيقة قابلة للاستخدام.

---

## 12. قرارات معمارية يجب تثبيتها قبل التنفيذ

1. **Canonical namespace:** اعتماد `GPlatform::Diagnostics`، مع adapters انتقالية لأي API قديم.
2. **Clock:** `steady_clock` داخلياً، وwall-clock mapping في session metadata.
3. **IDs:** fixed-size IDs مع serialization منفصل.
4. **Storage:** per-thread bounded buffers، وaggregation/export خارج hot path.
5. **Memory ownership:** recorder/session يملك buffers بوضوح، والـspans لا تحتفظ بمؤشر خام إلى recorder بعد انتهاء عمره.
6. **Error policy:** فشل الرصد لا يوقف العمل المرصود؛ يعاد status/counter داخلي.
7. **Sampling:** backend capability-based، لا fake portable implementation.
8. **GPU:** renderer adapter فقط، لا dependency من Level 1 إلى Level 5.
9. **Scene profiling:** adapter للمشهد مع counters event-driven قدر الإمكان.
10. **Regression:** matched environment + workload + build identity.
11. **Export:** schema versioning واختبارات parsing فعلية.
12. **Configuration:** إعدادات Level 1 عبر Configuration API دون اعتماد عكسي أو global mutable state.
13. **Logging:** correlation adapter باتجاه واحد، ومنع recursion.
14. **Install:** كل public API dependency موجود في install package.
15. **Compatibility:** API migration موثقة وإزالة تدريجية بعد إثبات عدم وجود مستهلكين.

---

## 13. مراجع تقنية ومعايير استرشادية

هذه المراجع تساعد على اتخاذ قرارات التصميم، ولا تعني أن GPlatform يطبقها حالياً:

- [OpenTelemetry — Traces API concepts](https://opentelemetry.io/docs/concepts/signals/traces/)
- [OpenTelemetry — Metrics concepts](https://opentelemetry.io/docs/concepts/signals/metrics/)
- [Perfetto — Trace format and SDK](https://perfetto.dev/docs/)
- [Chrome Trace Event Format](https://chromium.googlesource.com/catapult/+/HEAD/tracing/README.md)
- [LLVM Clang — Profile Guided Optimization](https://clang.llvm.org/docs/UsersManual.html#profile-guided-optimization)
- [Intel VTune — Sampling and tracing](https://www.intel.com/content/www/us/en/docs/vtune-profiler/user-guide/2025-1/user-mode-sampling-and-tracing-collection.html)

مبدأ أساسي من أدبيات profiling: sampling وinstrumentation يجيبان عن سؤالين مختلفين؛ sampling يساعد في تحديد hot paths بتكلفة مرتبطة بمعدل العينات، بينما instrumentation يسجل نقاطاً محددة بدقة أعلى لكن كلفته ترتبط بعدد مرات تنفيذها. يجب استخدامهما معاً وفق الحاجة وقياس observer overhead. راجع [Measurement: Profiling](https://d3s.mff.cuni.cz/files/teaching/nswi131/lectures/30-60-measurement-profiling-article.pdf) و[LLVM PGO documentation](https://clang.llvm.org/docs/UsersManual.html#profile-guided-optimization).

---

## 14. خلاصة القرار

TracingProfiling يجب أن يصبح **منصة قياس موحدة منخفضة الكلفة ومحدودة الموارد وقابلة للتوسع**، وليس تجميعاً لعدة Profiler classes مستقلة.

أعلى عائد هندسي يأتي بالترتيب التالي:

1. توحيد الملكية والعقود وإصلاح include/CMake/test integration.
2. جعل Trace lifecycle وcontext propagation آمنين ومتزامنين.
3. بناء bounded low-contention collector.
4. إكمال CPU profiling وmetrics وquantiles مع قياس overhead.
5. ربط JobSystem/EventBus/Memory/Runtime/Rendering عبر adapters.
6. إضافة sampling وGPU profiling حسب backend الحقيقي.
7. ترقية ContinuousPerformanceIntelligence إلى regression system قابل لإعادة الإنتاج.
8. إضافة exporters وsession tooling وsecurity/privacy.

**النجاح ليس بعدد الملفات أو الميزات المسماة؛ النجاح هو أن يستطيع المطور تفسير أي تراجع أداء من بيانات صحيحة، قابلة لإعادة الإنتاج، مع معرفة مقدار تأثير القياس نفسه، ودون أن يتحول نظام التشخيص إلى مصدر جديد للاختناق.**

---

## 15. سجل حالة المراجعة

- تمت مراجعة شجرة الوحدة والملفات العامة ومصادرها واختباراتها وCMake والوثائق المتاحة على `main`.
- تم تسجيل النتائج المؤكدة من المصدر منفصلة عن مخاطر تحتاج build/runtime validation.
- هذه الوثيقة خطة وتدقيق معماري فقط.
- لم يتم في هذه المهمة تعديل ملفات المصدر أو إنشاء تنفيذات شكلية.
- لم يتم الادعاء بتشغيل build أو CTest أو sanitizer أو benchmark.
- لا تعتبر أي ميزة مقترحة في هذه الوثيقة منفذة حتى تدمج فعلياً ويثبت تشغيلها باختبارات مناسبة.
