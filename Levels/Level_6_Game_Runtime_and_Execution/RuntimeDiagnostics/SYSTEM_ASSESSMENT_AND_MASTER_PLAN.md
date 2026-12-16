# تقييم رسمي وخطة التطوير الرئيسية — RuntimeDiagnostics

> **نوع الوثيقة:** Architecture Assessment & Master Engineering Plan  
> **النظام:** GPlatform / Level 6 / RuntimeDiagnostics  
> **المسار المرجعي:** `Levels/Level_6_Game_Runtime_and_Execution/RuntimeDiagnostics/`  
> **الفرع المرجعي:** `main`  
> **تاريخ التقييم:** 2026-12-16  
> **الغرض:** وصف الحالة الفعلية التي أمكن التحقق منها في المصدر، وتحديد الفجوات، ووضع تصميم مرحلي للوصول إلى منظومة تشخيص ومراقبة احترافية قابلة للاستخدام في الإنتاج.

---

## 1. الملخص التنفيذي

RuntimeDiagnostics ليس مجرد Logger. المقصود الصحيح بهذا النظام هو أن يكون **طبقة الرصد والتشخيص والقياس والاستجابة للأعطال** المشتركة بين محرك GPlatform، مع واجهة موحدة تستقبل السجلات والمقاييس والتتبعات والأحداث وبيانات صحة الأنظمة، وتربطها بسياق التشغيل والإطار والأنظمة الفرعية، ثم تعرضها أو تحفظها أو تصدرها بطريقة آمنة ومحدودة التكلفة.

المستودع يحتوي بالفعل على أساس واسع: C++20 library، Logging غير متزامن، sinks، metrics، tracing وCPU scope profiling، telemetry داخل الذاكرة، sampling، aggregation، alerts، health checks، تقارير أعطال، تخزين/احتفاظ محلي، exporters، adapters، واختبارات متعددة.

لكن **وجود أسماء الملفات والواجهات لا يعني اكتمال التكامل أو جاهزية الإنتاج**. الفحص أظهر فجوات مهمة في فصل الواجهات، اتساق البناء، ربط دورة حياة الخدمة، سلامة بعض مسارات الخيوط، حدود cardinality، تكامل runtime الفعلي، وقدرات GPU/platform/remote telemetry. لذلك لا ينبغي وصف النظام حالياً بأنه منصة Observability موزعة أو نظام Crash Analytics متكامل.

**القرار الهندسي:** الحفاظ على RuntimeDiagnostics كمكتبة مستقلة ذات اعتماد باتجاه واحد، وتطويرها إلى طبقات واضحة: Instrumentation API → Runtime Context → Bounded Collectors → Processing/Aggregation → Local & Remote Export → Diagnostics UI/CLI. لا ينبغي خلط واجهة المحرك أو المحرر أو renderer داخل نواة التشخيص.

## 2. الهدف النهائي ومعايير النجاح

يجب أن يحقق النظام النهائي ما يلي:

1. اكتشاف الأخطاء والاستثناءات وفشل الأنظمة مبكراً، مع الاحتفاظ بسياق قابل للتحليل.
2. قياس أداء الإطار والأنظمة الفرعية بدقة، مع فصل CPU عن GPU وقياس زمن الانتظار والتزامن.
3. بناء Trace مترابط من بداية العملية إلى نهايتها، بما في ذلك الخيوط والمهام غير المتزامنة والعمليات عند توفر النقل.
4. جمع Metrics ذات أسماء وأبعاد مضبوطة، مع منع انفجار عدد السلاسل.
5. تخزين محلي متين ومحدود، مع تدوير واحتفاظ وسياسات حماية من امتلاء القرص.
6. تصدير معياري قابل للتوصيل، مع إمكانية إضافة OpenTelemetry/OTLP أو backend آخر دون ربط النواة به.
7. توفير تقارير أعطال موثوقة ومعلومات build/platform/device وbreadcrumbs، مع احترام قيود كل منصة.
8. تشغيل آمن في Release: overhead منخفض، تعطيل/تقليل التفاصيل عبر configuration، وعدم تسريب أسرار.
9. اختبارات deterministic واختبارات ضغط وتكامل تقيس السلوك الفعلي لا مجرد وجود API.
10. عدم ادعاء دعم ميزة أو منصة أو exporter إلا إذا كان التنفيذ موجوداً ومختبراً ومربوطاً بمسار التشغيل الحقيقي.

### مؤشرات قبول مقترحة

- لا توجد allocations غير محدودة أو نمو غير محدود للطوابير والمخازن.
- لا يحدث blocking غير مقصود في مسار frame-critical عند امتلاء queue.
- كل queue/buffer يملك سياسة overflow موثقة وعداد dropped.
- لا يمكن لخطأ sink أو exporter إسقاط runtime أو تعطيل بقية sinks.
- كل metric له schema وأبعاد bounded وunit واضحة.
- كل trace له trace/span/parent IDs صحيحة عبر حدود التنفيذ المدعومة.
- كل تقرير crash يذكر بوضوح ما تم جمعه وما تعذر جمعه.
- لا تُكتب أسرار معروفة في السجلات أو ملفات telemetry.
- تقاس كلفة Diagnostics نفسها في Release، وتوجد ميزانية overhead لكل فئة.

---

## 3. ما يحتويه النظام حالياً بحسب المصدر

### 3.1 بنية المشروع الموجودة

المجلد الحالي يحتوي على:

- `include/GPlatform/Diagnostics/`: الواجهة العامة، العقود، logging، metrics، crash، health، storage، exporters، platform، sampling، aggregation وalerts.
- `src/`: تنفيذ الخدمة، logging، sinks، storage، metrics، crash، health، export، platform، sampling، aggregation وalerts.
- `Engine/include/Engine/Diagnostics/` و`Engine/src/Diagnostics/`: واجهات وتنفيذ تشخيص إضافي داخل مساحة أسماء Engine.
- `integrations/`: adapters للـ Runtime وScene وRenderer وEvents وMemory، إضافة إلى تكاملات Editor وProject وPlugins.
- `tests/`: اختبارات Unit وConcurrency وStress وSecurity وFailureRecovery وIntegration وPackaging وPlatform وRuntime.
- `docs/`: أدلة الاستخدام، API، logging، الأمن، الاحتفاظ، الأداء، التعافي، threading، الاختبار والتكامل.
- `examples/`: أمثلة logging وasync logging وcustom sink وmetrics.
- ملفات CMake والتصدير والتثبيت.

هذه بنية غنية كبداية، لكن يوجد تداخل بين `Engine/Diagnostics` و`GPlatform/Diagnostics` و`Engine::RuntimeObservability`. يجب تحديد مالك واحد لكل عقدة وبيان هل المسارات القديمة facade/adapter أم نظام مستقل.

### 3.2 القدرات الموجودة وحدودها

| المجال | الموجود في المصدر | الحكم الحالي |
|---|---|---|
| Core API | DiagnosticResult/Error/Severity/Context/Record/Config وDiagnosticsService/Runtime | أساس موجود؛ بعض الأنواع معرفة في ملف API مركزي ضخم |
| Logging | Logger بطابور محدود وعامل خلفي، مستويات، filter، statistics | منفذ أساسياً؛ يحتاج اختبار lifecycle/backpressure ووضوح سياسة الإيقاف |
| Sinks | Console/File/RotatingFile/Debugger/Memory | موجودة؛ يلزم إثبات عزل فشل sink واكتمال rotation/flush |
| Redaction | تنقيح أنماط شائعة وحقول حساسة | دفاع أولي فقط؛ لا يضمن كشف كل الأسرار |
| Metrics | Counter/Gauge/Histogram/Registry/Snapshot | موجودة؛ histogram يحتفظ بعينات، وcardinality غير محكومة بشكل كافٍ |
| Tracing | TraceId/TraceContext/Span/Tracer/SpanScope/Chrome Trace exporter | أساس داخل العملية؛ propagation عبر async/thread/process غير مكتمل |
| CPU Profiling | ProfileScope وProfiler بتوقيت steady_clock | CPU scope timing فقط؛ ليس GPU أو allocation profiler |
| Telemetry | أحداث منظمة bounded مع sequence/timestamp/snapshot/drain/drop accounting | داخل الذاكرة؛ لا يعني تخزيناً دائماً أو نقلاً شبكياً |
| Sampling | AlwaysOn/AlwaysOff/Probability/ParentBased | موجود؛ std::hash ليس بروتوكول sampling ثابتاً بين المنصات |
| Aggregation | RollingAggregator وإحصاءات وquantiles لنافذة عينات | موجود؛ quantiles تصف النافذة المحتفظ بها فقط |
| Alerts | Threshold/resolve threshold/consecutive breaches/cooldown | موجود؛ يتطلب evaluator دوري وتغذية metrics فعلية |
| Health | callbacks وفحوص صحة وsnapshot | موجود؛ يحتاج timeout/isolation وتصنيف dependency health |
| Crash | تقرير نصي وterminate handler وWindows minidump | Windows dump مدعوم حسب التنفيذ؛ بقية المنصات Unsupported |
| Storage/Retention | local paths وarchive/retention helpers | أساس محلي؛ ليس مخزن telemetry دائم عالي الاعتمادية |
| Export | JSON/CSV/Prometheus text/Chrome Trace | تصدير محلي؛ لا يوجد remote OTLP pipeline مثبت هنا |
| Runtime adapter | قياس frame histogram/counter | adapter صغير؛ يجب إثبات استدعائه في كل frame path مطلوب |
| Engine runtime observability | tick/subsystem/events snapshots | نظام موازٍ يحتاج توحيداً أو عقد تكامل صريحاً |
| Platform resources | Windows CPU/process memory عبر PSAPI في runtime header | لا يوجد GPU provider؛ CPU sampling الحالي يحتاج مراجعة دقة/توقيت |
| UI/CLI | LogViewerWindow integration موجودة كملفات | لا يكفي وجود الملفات لإثبات واجهة متكاملة أو تشخيص تفاعلي كامل |

---

## 4. نتائج تدقيق المصدر والمشكلات ذات الأولوية

> هذه ملاحظات قراءة ساكنة للمسارات التي تم فحصها. لم يتم تشغيل build أو tests في هذا التقييم، لذلك لا تُعامل الملاحظات التالية كنتائج تشغيل.

### P0 — يجب حسمها قبل توسيع النظام

#### 4.1 مسارات البناء وتكوين الوحدة

- `README.md` يعرض أمراً يبني من `GPlatform/Diagnostics`، بينما المسار الفعلي لهذه الوحدة هو `Levels/Level_6_Game_Runtime_and_Execution/RuntimeDiagnostics`. يجب توحيد أوامر البناء مع المسار الحقيقي.
- `CMakeLists.txt` داخل الوحدة يضيف مصادر تكامل عبر مسارات تبدأ بـ `${PROJECT_SOURCE_DIR}/Levels/...`. بما أن `PROJECT_SOURCE_DIR` هو مجلد RuntimeDiagnostics عند البناء المستقل، يجب التحقق من هذه المسارات؛ لا تظهر هذه المجلدات كأبناء داخل شجرة الوحدة الحالية، ولذلك تبدو مراجع غير صحيحة في البناء المستقل.
- `Diagnostics.hpp` يتضمن `Telemetry/Telemetry.hpp`، لكن ملف الشجرة الذي تم فحصه لا يعرض هذا المسار. يجب التأكد هل الملف مفقود فعلاً أم أن الشجرة/التضمين قديم، ثم إصلاح العقد أو include list.
- هدف CMake يضم ملفات `Engine/src/Diagnostics` وملفات `src/` معاً. يجب منع duplicate implementations أو ODR conflicts وتحديد المصدر الرسمي لكل وظيفة.
- يجب أن يكون هناك اختبار configure/build مستقل للوحدة واختبار consumer خارجي يستهلك target المثبت فقط.

#### 4.2 واجهة API مركزية ضخمة

`include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp` يحتوي عدداً كبيراً من الأنواع والواجهات والتبعيات القياسية في ملف واحد، بينما عدة headers فرعية مثل `DiagnosticContext.hpp` و`DiagnosticError.hpp` و`DiagnosticRecord.hpp` و`DiagnosticResult.hpp` مجرد wrappers تستدعي الملف المركزي.

هذا يسهل البداية لكنه يرفع زمن إعادة البناء، ويخلق coupling واسعاً، ويصعب الحفاظ على حدود المكونات. المطلوب تقسيم حقيقي إلى headers مستقلة ذات اعتماد أدنى، ثم جعل `Diagnostics.hpp` umbrella header فقط.

#### 4.3 دورة حياة DiagnosticsService

في التنفيذ المقروء، `Initialize` ينشئ Logger ويضيف ConsoleSink ويشغله، بينما `Shutdown` ينقل logger خارج القفل ثم يوقفه. يجب مراجعة جميع المستهلكين الذين يحتفظون بمرجع من `Logs()`: قد يصبح المرجع غير صالح بعد Shutdown أو أثناء تزامن shutdown مع logging.

المطلوب عقد lifetime صريح: shared service handle أو scoped lease أو منع shutdown حتى تنتهي عمليات الاستخدام، مع state machine واضحة (Uninitialized/Starting/Running/Stopping/Stopped/Failed).

#### 4.4 سلامة Logger تحت الضغط

التنفيذ يملك queue bounded، لكنه يحتاج عقداً صارماً حول:
- سلوك المنتج عند الامتلاء: drop أو bounded wait أو severity-aware policy.
- إيقاظ المنتجين عند Stop حتى لا يبقوا منتظرين.
- منع Flush من الانتظار إلى الأبد إذا توقف worker أو حدث sink failure.
- حماية استدعاء Flush المتداخل من sink callback.
- التقاط exceptions لكل sink والاستمرار إلى بقية sinks.
- منع إعادة التهيئة المتزامنة مع shutdown.
- إحصاء كل record بوضوح: accepted/written/failed/dropped/filtered.

يجب أن تكون عمليات logging من thread الإطار غير حاجبة افتراضياً، وأن تكون backpressure policy قابلة للضبط دون فقدان غير مرئي.

### P1 — ضرورية لجودة الإنتاج

#### 4.5 حدود Metrics وCardinality

`MetricRegistry` ينشئ counters/gauges/histograms بالاسم، ولا يظهر في العقد الحالي حد أقصى واضح لعدد الأسماء أو سياسة رفض/eviction. يجب إضافة:
- MetricDescriptor يحتوي name/type/unit/description/temporality.
- labels ذات schema ثابت وحدود للقيم وعدد التركيبات.
- رفض labels عالية cardinality مثل entity IDs وuser IDs وasset GUIDs.
- حد عالمي وحد لكل subsystem مع عدادات رفض.
- تعريف واضح للـ histogram buckets أو sketch مناسب للـ quantiles.
- تجنب تحويل counter uint64 إلى double في مسارات قد تتطلب دقة عددية كاملة.

#### 4.6 Tracing وContext Propagation

يجب أن ينتقل TraceContext صراحة عبر:
- thread pool/job scheduler؛
- async continuations/futures؛
- event dispatch؛
- asset loading؛
- render submission؛
- plugin boundary؛
- IPC/network boundaries عند دعمها.

أضف ScopedContext وContextCarrier وW3C Trace Context (traceparent/tracestate) عند الحاجة، مع tests تثبت parent/child links وعدم اختلاط traces بين المهام المتزامنة. يجب أن يكون توليد IDs آمناً ومناسباً، وألا يعتمد الاستقرار عبر الأجهزة على std::hash.

#### 4.7 Crash handling

- لا تنفذ عمليات معقدة أو غير async-signal-safe داخل signal handler.
- افصل terminate handler عن OS fatal signal/exception handlers.
- اجعل crash path preallocated قدر الإمكان، واكتب الحد الأدنى من breadcrumbs.
- أضف metadata: build version، commit، platform/architecture، runtime config، loaded modules، thread name/id، last known frame، recent bounded events.
- حدد سياسات حماية ملفات dump لأنها قد تحتوي أسراراً وبيانات ذاكرة.
- أضف providers مستقلة لـ Windows/Linux/Android مع حالة Unsupported صريحة عند غياب الدعم.
- اختبر الأعطال في child process منفصل حتى لا ينهار test runner.

#### 4.8 Health وAlerts

HealthCheck الحالي callback-based. المطلوب إضافة timeout، حالة Unknown/Degraded/Unhealthy، dependencies، readiness/liveness، failure streak، last success/failure، ومصدر الخطأ. لا تنفذ callbacks بداخل registry lock ولا تسمح لفحص عالق بتجميد التقييم كله.

Alerts يجب أن تدعم severity، labels محدودة، deduplication، suppression، escalation، acknowledgement، resolve، cooldown، وAlertSink مستقل. يجب أن يكون alert state machine قابلاً للاختبار deterministic.

#### 4.9 Storage وExport

إضافة:
- كتابة ذرية للملفات والفهارس، والتعامل مع disk-full/permission/partial-write.
- quota إجمالية لكل مجلد مع تنظيف آمن لا يحذف الملف النشط.
- تنسيق ملف versioned schema مع checksum وrotation.
- exporter worker منفصل لا يعيق frame loop.
- retry مع backoff وjitter وحد أقصى للذاكرة.
- سياسة عند فشل الشبكة: bounded queue + drop policy + counters.
- OTLP exporter اختياري كـ adapter، وليس dependency إلزامياً في Core.
- health metrics خاصة بعملية التصدير نفسها.

### P2 — قدرات متقدمة

- GPU timestamps عبر backend renderer-specific؛ لا تستخدم CPU wall clock لتسمية GPU duration.
- Memory allocation tracking وhigh-water marks وallocation tags وleak snapshots.
- Lock contention وthread scheduling وjob queue latency.
- Frame pacing وstutter detection و1%/0.1% low وjank attribution.
- Resource lifecycle tracking: textures/buffers/audio handles/assets.
- Automated diagnostic bundles تجمع logs/metrics/traces/crash metadata ضمن حجم محدود.
- مقارنة الأداء بين builds مع baseline محفوظ ومصدر موثوق.
- Live diagnostics endpoint محلي آمن ومقيد الصلاحيات.
- UI/CLI لعرض timeline وfilters وcorrelation وexport.
- Android-specific providers: app memory/thermal/battery/ANR breadcrumbs/crash integration مع مراعاة قيود النظام.
- Linux/macOS providers عند اعتماد المنصات رسمياً.

---

## 5. التخطيط المعماري الأفضل

### 5.1 مبدأ الاعتماد

يجب أن تبقى Diagnostics مكتبة leaf dependency:

```text
Runtime / Scene / Renderer / Audio / Jobs / Assets / Plugins
                         |
                         v
               Diagnostics Public API
                         |
                         v
       Context + Instrumentation + Bounded Collectors
                         |
                         v
          Processing / Sampling / Aggregation
                         |
              +----------+----------+
              |                     |
              v                     v
       Local Storage          Export Pipeline
              |                     |
              v                     v
      Reports / CLI / UI     OTLP / Custom Backend
```

- لا تستورد Core أي headers من Runtime أو Renderer أو Editor.
- integrations فقط هي التي تعرف الأنظمة المستهلكة.
- لا يعتمد Runtime على UI أو exporter أو network transport.
- كل adapter يترجم بيانات subsystem إلى public Diagnostics contracts.
- لا تنشأ نسخة ثانية من Logger/Profiler/Telemetry داخل Engine دون مبرر وعقد تحويل واضح.

### 5.2 الطبقات والمسؤوليات

1. **Core Contracts:** Result/Error، IDs، timestamps، severity، attribute types، config، lifecycle، schema version.
2. **Context:** trace/span context، thread/task identity، frame/tick identity، correlation IDs.
3. **Instrumentation:** log events، counters/gauges/histograms، spans، CPU scopes، GPU scopes، breadcrumbs.
4. **Collectors:** bounded MPSC log queue، metric registry، trace buffer، telemetry ring buffer، crash breadcrumb ring.
5. **Processors:** filtering، redaction، sampling، aggregation، alert evaluation، normalization.
6. **Storage:** file segments، manifests، retention، quotas، checksums، crash bundles.
7. **Exporters:** console/file/JSON/CSV/Prometheus/Chrome Trace، ثم OTLP/remote adapters اختيارياً.
8. **Platform Providers:** process/system memory، CPU، GPU، crash/minidump، device/thermal، thread naming.
9. **Integrations:** Runtime/Frame pipeline، Scene، Renderer، Audio، Jobs، Assets، Plugins، Editor.
10. **Presentation:** Log Viewer، Runtime Diagnostics panel، Performance timeline، crash report viewer، CLI.

### 5.3 نموذج البيانات الموحد

كل DiagnosticEvent يجب أن يحمل، حسب النوع:
- schemaVersion؛
- eventId/sequence؛
- monotonicTimestamp وwallClockTimestamp؛
- severity وcategory؛
- subsystem وoperation؛
- processId/threadId/threadName؛
- frameIndex/tickIndex إن كان داخل runtime؛
- traceId/spanId/parentSpanId؛
- name + typed attributes؛
- source location اختيارياً في Development؛
- privacy classification؛
- payload size bound.

لا تضع كل الحقول في كل event إذا لم تكن مطلوبة؛ استخدم typed records لتجنب تكلفة نسخ ضخمة.

### 5.4 دورة الحياة

اعتمد state machine صريحة:

```text
Uninitialized -> Starting -> Running -> Stopping -> Stopped
                      |          |
                      v          v
                    Failed <-----+
```

- تهيئة الإعدادات والـ providers والـ sinks قبل قبول الأحداث.
- قبول الأحداث بعد انتقال Running فقط.
- Stop يوقف producers أو يرفض الجديد، ثم drains حسب timeout، ثم flush، ثم joins.
- عند timeout، يسجل عدد الأحداث غير المفرغة ويعيد نتيجة واضحة.
- إعادة التشغيل مسموحة فقط إذا كانت كل الموارد السابقة قد أغلقت بأمان.
- لا يحتفظ أي subsystem بمؤشر raw إلى خدمة قابلة للتدمير دون lease/lifetime contract.

---

## 6. الهيكل المستهدف للملفات

الهيكل التالي **خطة ملفات** وليس ادعاء بأن هذه الملفات موجودة حالياً. أعد استخدام الموجود، وأنشئ فقط ما يثبت أنه ناقص:

```text
RuntimeDiagnostics/
├── CMakeLists.txt
├── README.md
├── ARCHITECTURE.md
├── API_CONTRACTS.md
├── SYSTEM_ASSESSMENT_AND_MASTER_PLAN.md
├── include/GPlatform/Diagnostics/
│   ├── Diagnostics.hpp
│   ├── Core/
│   │   ├── Result.hpp
│   │   ├── Error.hpp
│   │   ├── Severity.hpp
│   │   ├── Timestamp.hpp
│   │   ├── DiagnosticEvent.hpp
│   │   ├── DiagnosticContext.hpp
│   │   ├── DiagnosticConfig.hpp
│   │   ├── DiagnosticsService.hpp
│   │   └── Lifecycle.hpp
│   ├── Logging/
│   ├── Metrics/
│   ├── Tracing/
│   ├── Profiling/
│   │   ├── CpuProfiler.hpp
│   │   ├── GpuProfiler.hpp
│   │   └── MemoryProfiler.hpp
│   ├── Telemetry/
│   ├── Crash/
│   ├── Health/
│   ├── Alerts/
│   ├── Sampling/
│   ├── Aggregation/
│   ├── Storage/
│   ├── Export/
│   └── Platform/
├── src/
│   ├── Core/
│   ├── Logging/
│   ├── Metrics/
│   ├── Tracing/
│   ├── Profiling/
│   ├── Telemetry/
│   ├── Crash/
│   ├── Health/
│   ├── Alerts/
│   ├── Sampling/
│   ├── Aggregation/
│   ├── Storage/
│   ├── Export/
│   └── Platform/
├── integrations/
│   ├── runtime/
│   ├── scene/
│   ├── renderer/
│   ├── audio/
│   ├── jobs/
│   ├── assets/
│   ├── plugins/
│   ├── project/
│   └── editor/
├── tests/
│   ├── Unit/
│   ├── Contract/
│   ├── Integration/
│   ├── Concurrency/
│   ├── Stress/
│   ├── Security/
│   ├── FailureRecovery/
│   ├── Platform/
│   ├── Runtime/
│   └── Packaging/
├── examples/
├── cmake/
└── docs/
```

### الملفات/العقود التي يجب التحقق منها أو إضافتها

| الملف/المكون | لماذا نحتاجه؟ | الأولوية |
|---|---|---|
| `Tracing/TraceContext.hpp` + `src/Tracing/TraceContext.cpp` | سياق تتبع مستقل وpropagation | P0 |
| `Telemetry/Telemetry.hpp` أو إزالة include إن كان قديماً | حل التناقض بين umbrella header وشجرة الملفات | P0 |
| `Core/Lifecycle.hpp` | state machine وتزامن start/stop | P0 |
| `Core/DiagnosticEvent.hpp` | عقد حدث موحد versioned | P1 |
| `Metrics/MetricDescriptor.hpp` | units/description/type/labels/cardinality | P1 |
| `Tracing/ContextCarrier.hpp` | تمرير context عبر jobs/events | P1 |
| `Profiling/GpuProfiler.hpp` | GPU timing حقيقي عبر renderer provider | P2 |
| `Profiling/MemoryProfiler.hpp` | allocation/high-water/leak diagnostics | P2 |
| `Storage/SegmentWriter.hpp` | ملفات segmented/checksum/atomic finalize | P1 |
| `Export/Exporter.hpp` + `Export/ExportWorker.hpp` | exporter contract وasync transport | P1 |
| `Platform/*CrashProvider.hpp` | فصل Windows/Linux/Android | P1 |
| `tests/Contract/*` | التحقق من التوافق بين consumers | P1 |
| `tests/Crash/CrashChildProcessTests.cpp` | اختبار crash خارج test runner | P1 |
| `tests/Performance/DiagnosticsOverheadTests.cpp` | قياس overhead الفعلي | P1 |
| `docs/THREAT_MODEL.md` | حدود البيانات الحساسة وملفات dump والنقل | P1 |

لا تنشئ ملفات فارغة أو stubs لإظهار أن الميزة موجودة. أنشئ الملف عندما توجد واجهة وتصميم وتنفيذ واختبارات متفق عليها.

---

## 7. خطة التكامل داخل GPlatform

### 7.1 Runtime / Frame pipeline

لكل frame:
- frame index وdelta time وwall time.
- CPU durations لمراحل input/update/physics/scene/render submission/audio/present.
- عدد الأنظمة التي فشلت أو تخطت budget.
- jank event عند تجاوز budget مع attribution للمرحلة.
- snapshots منخفضة التردد، لا نسخ كامل للبيانات كل frame.

لا تجمع كل شيء عبر قفل global في كل frame. استخدم thread-local buffers أو per-thread shards ثم merge خارج المسار الحرج.

### 7.2 Renderer

- CPU timings لكل render pass.
- GPU timings فقط عبر timestamp queries/backend provider.
- draw calls/dispatches/resource binds/texture memory/shader compile failures.
- device lost وout-of-memory وframebuffer errors.
- correlation بين frame span وGPU submission/fence completion.
- لا تخلط زمن إرسال أوامر GPU مع زمن تنفيذ GPU.

### 7.3 Scene / Jobs / Assets

- Scene update duration، entity/component counts، mutation counts.
- Job queue depth، wait time، execution time، cancellation/failure.
- Asset load/decode/upload stages، cache hit/miss، bytes، retry/failure reason.
- أسماء metrics ثابتة؛ ضع asset identifier في event attribute bounded وليس metric name.

### 7.4 Audio / Plugins

- Audio callback duration/underruns/active voices.
- Plugin load/initialize/update/shutdown duration.
- plugin crash/fault isolation events عند دعمها.
- لا تسمح plugin بتسجيل labels غير محدودة أو payload غير محدود.

### 7.5 Editor

واجهة Editor تقرأ من Diagnostics API أو local read model، ولا تصبح dependency للنواة. يجب أن تعرض:
- Logs مع filters/search/category/severity.
- Frame timeline وphase breakdown.
- Metrics graphs مع units.
- Trace waterfall وparent-child navigation.
- Alerts/health state.
- Crash reports وbundle export.
- مؤشرات dropped events/queue saturation/export failures.
- خيار privacy-safe bundle قبل مشاركة التقارير.

---

## 8. الأمن والخصوصية

1. اجعل redaction دائماً عند ingress قبل queue وقبل أي sink/exporter.
2. استخدم allowlist للحقول المسموح بها في الإنتاج، لا تعتمد على pattern redaction وحده.
3. امنع تسجيل كلمات المرور، مفاتيح API، authorization headers، cookies، session IDs، request bodies والبيانات الشخصية.
4. ضع تصنيف privacy لكل attribute: Public/Internal/Sensitive/Secret.
5. احذف أو hash identifiers التي لا يلزم كشفها، مع salt مناسب عند الحاجة.
6. ضع ACL/permissions ضيقة لمجلد logs/dumps.
7. حدّد retention وdisk quota منفصلين للسجلات والتقارير وminidumps.
8. لا تفتح remote diagnostics endpoint افتراضياً؛ يتطلب opt-in، authentication، authorization، loopback binding أو TLS، rate limits.
9. لا تسمح لـ diagnostic payload أن يحمّل ملفات أو ينفذ أوامر أو يغير runtime.
10. اختبر أن الأسرار لا تظهر في sink أو archive أو exported bundle أو crash metadata.

---

## 9. استراتيجية الأداء والموثوقية

- استخدم bounded MPSC queue مع policy واضحة لكل severity.
- لا تعمل format/JSON serialization أو file I/O أو network I/O داخل frame loop.
- وفر fast path خالياً من allocations قدر الإمكان للأحداث المتكررة.
- استخدم thread-local buffers للمقاييس والأحداث عالية التردد.
- ضع maximum event bytes وmaximum attributes وmaximum string length.
- أضف circuit breaker للـ sinks/exporters المتعطلة.
- افصل exporter worker عن logger worker حتى لا يعطل backend بطيء الكتابة.
- استخدم monotonic clock للمدد وwall clock للتوقيت القابل للقراءة.
- قس overhead على Development وRelease وAndroid منخفض الموارد.
- أضف degradation modes: Minimal / Standard / Verbose / Capture.
- عند نفاد الذاكرة أو امتلاء القرص، حافظ على runtime واستعمل drop counters وfallback محدوداً.

---

## 10. خطة الاختبار والتحقق

### Unit / Contract
- نتيجة العمليات وerror codes وحالات lifecycle.
- metric schema/units/labels/cardinality.
- trace parent-child وcontext propagation.
- redaction للرسائل والحقول والـ metadata.
- storage manifest/checksum/atomic finalize.
- exporter serialization وschema version.

### Concurrency
- آلاف producers على Logger وTelemetry.
- Start/Stop/Flush بالتزامن مع producers.
- slow/throwing/reentrant sinks.
- concurrent snapshot/reset/registry access.
- context isolation بين jobs متزامنة.

### Stress / Performance
- queue saturation وdrop/backpressure.
- آلاف metrics وأسماء labels غير صالحة.
- آلاف spans/second مع sampling.
- long-running soak test.
- memory plateau بعد ساعات من التشغيل.
- overhead budget على frame-critical path.

### Failure Recovery
- disk full، permission denied، path unavailable.
- sink failure، exporter timeout، network offline.
- malformed event/oversized payload.
- crash أثناء الكتابة، corrupted segment، partial file.
- worker thread unexpected exit.

### Platform / Runtime
- Windows/Linux/Android لكل provider معلن.
- GPU timestamps لكل backend مدعوم.
- child-process crash tests.
- تشغيل Runtime حقيقي وتأكيد أن adapters تُستدعى من مسارات frame/update/render الفعلية.
- لا تعتبر compile-only اختباراً للتكامل runtime.

### Packaging
- install ثم build consumer مستقل.
- shared/static builds.
- Debug/Release.
- MSVC وClang/GCC حسب المنصات المستهدفة.
- لا تضع ملفات داخلية ضمن public include/install إلا إذا كانت جزءاً من العقد.

---

## 11. خارطة التنفيذ المرحلية

### المرحلة 0 — تثبيت الحقيقة والبناء (P0)
- إصلاح README build path.
- تدقيق كل source/include path في CMake.
- حل include المفقود/القديم الخاص بـ Telemetry.
- تحديد implementation ownership بين Engine وGPlatform.
- تقسيم API headers من دون تغيير السلوك.
- إضافة configure/build/package smoke tests محلية.
- توثيق ما هو implemented/partial/not supported.

**بوابة الخروج:** بناء مستقل وconsumer compile يعملان، ولا توجد includes أو sources مفقودة.

### المرحلة 1 — Core/Lifecycle/Logging hardening (P0)
- state machine موحدة للخدمة.
- safe service handles/lifetime.
- queue policy موثقة وnon-blocking frame path.
- bounded Flush/Stop مع timeout.
- sink isolation وexception handling.
- اختبارات concurrency وfailure recovery.

**بوابة الخروج:** لا deadlocks أو use-after-free في اختبارات lifecycle والضغط، وفشل sink لا يوقف باقي sinks.

### المرحلة 2 — Metrics/Tracing/Context (P1)
- metric descriptors وunits وbounded labels.
- histogram strategy واضحة.
- trace IDs موثوقة وcontext carrier.
- propagation عبر job/event systems.
- frame/tick correlation.
- schema/version compatibility.

**بوابة الخروج:** trace واحدة مترابطة عبر runtime/job/event path، مع metrics محدودة cardinality.

### المرحلة 3 — Storage/Export/Crash/Health (P1)
- durable segmented storage مع checksums.
- quota/retention وdisk failure handling.
- async exporters وretry/backoff.
- crash providers حسب المنصة.
- health state machine وalert sinks.

**بوابة الخروج:** استعادة/تجاهل ملفات تالفة بشكل آمن، تقارير crash حقيقية على المنصات المعلنة، وعدم تعطيل runtime بسبب exporter.

### المرحلة 4 — Deep Runtime Profiling (P2)
- GPU timing providers.
- memory allocation tracking.
- lock/job queue profiling.
- jank/frame pacing analysis.
- resource lifecycle diagnostics.

**بوابة الخروج:** attribution موثوق يميز CPU/GPU/wait time ويقيس overhead.

### المرحلة 5 — Editor Diagnostics Experience (P2)
- Log Viewer كامل.
- Metrics dashboards.
- Trace waterfall.
- Runtime health/alerts.
- Crash bundle inspection/export.
- filters/search وprivacy controls.

**بوابة الخروج:** كل شاشة تعرض بيانات حقيقية من API وتتعامل مع no-data/unsupported/error states؛ لا عناصر UI شكلية.

### المرحلة 6 — Production Readiness
- soak tests وplatform matrix.
- security/privacy review.
- performance budgets.
- compatibility policy وversioned API.
- operator/developer documentation.
- release checklist وknown limitations.

**بوابة الخروج:** تقارير الاختبارات والأداء والأمن موثقة بنتائج حقيقية لكل منصة مدعومة.

---

## 12. قواعد هندسية لا يجوز تجاوزها

- لا تضع اعتماداً من Diagnostics إلى Runtime/Renderer/Editor.
- لا تنشئ implementation ثانية لميزة موجودة؛ اختر المالك الرسمي ثم اجعل الباقي adapters أو facades.
- لا تضف remote transport إلى Core؛ استخدم exporter plugin اختياري.
- لا تستخدم metric labels عالية cardinality.
- لا تسمح لـ diagnostics بفشل runtime أو حجزه إلى أجل غير محدود.
- لا تدّع GPU profiling من قياسات CPU.
- لا تدّع distributed tracing دون context propagation ونقل فعلي.
- لا تدّع durable telemetry إذا كانت البيانات في RAM فقط.
- لا تدّع crash dump على منصة ترجع Unsupported.
- لا تدّع تكامل subsystem قبل وجود callsites واختبار تكامل.
- لا تضف stubs أو placeholders باعتبارها ميزات منجزة.
- كل تغيير في public API يجب أن يتضمن migration/compatibility notes واختبارات consumer.
- حافظ على مكان الوحدة الحالي بوصفه canonical owner، ولا تنشئ نسخة موازية في مستوى آخر.

## 13. تقرير الحالة بعد هذا التقييم

| البند | الحالة |
|---|---|
| قراءة شجرة RuntimeDiagnostics وملفاتها الأساسية | تمت |
| قراءة README/Architecture/API/CMake | تمت |
| قراءة دليل Diagnostics الرئيسي وأدلة الأمن والتخزين والاختبار | تمت |
| فحص API header وservice/logger/crash/metrics/runtime adapter | تمت جزئياً وفق الملفات المذكورة |
| تشغيل CMake configure/build | لم يتم |
| تشغيل CTest | لم يتم |
| اختبار Runtime حي | لم يتم |
| اختبار GPU/Android/Linux crash providers | لم يتم |
| تأكيد أن كل adapters مربوطة بمسارات التنفيذ | لم يتم |
| اعتماد النظام كـ production-ready | غير معتمد بهذا التقييم |

**الخلاصة:** النظام يملك أساساً وظيفياً واسعاً، لكنه يحتاج أولاً إلى تصحيح وتثبيت البناء والعقود ودورة الحياة، ثم إكمال propagation وcardinality والتخزين/التصدير وتكامل المنصات. أفضل طريق ليس إضافة عشرات الملفات دفعة واحدة، بل تنفيذ المراحل بالترتيب مع بوابة قبول قابلة للقياس لكل مرحلة.

---

## 14. مراجع الوحدة الداخلية

- `README.md`
- `ARCHITECTURE.md`
- `API_CONTRACTS.md`
- `ARCHITECTURE_FILE_MAP.md`
- `CMakeLists.txt`
- `docs/DIAGNOSTICS_GUIDE.md`
- `docs/ASYNC_LOGGING.md`
- `docs/SECURITY_MODEL.md`
- `docs/STORAGE_AND_RETENTION.md`
- `docs/TESTING_STRATEGY.md`
- `include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp`
- `src/Core/DiagnosticsService.cpp`
- `src/Logging/Logger.cpp`
- `src/Crash/CrashReporter.cpp`
- `src/Metrics/Metrics.cpp`
- `integrations/RuntimeDiagnosticsAdapter.cpp`
- `integrations/engine/RuntimeObservability.cpp`
- `integrations/include/GPlatform/Runtime/RuntimeDiagnostics.hpp`
- `tests/Runtime/RuntimeDiagnosticsTests.cpp`

هذه الوثيقة هي خطة تقييم وتطوير وليست شهادة اكتمال أو نجاح بناء. يجب تحديث جدول الحالة والبوابات بعد كل مرحلة بناءً على التنفيذ والاختبارات الفعلية.
