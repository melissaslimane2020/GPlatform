# دليل نظام GPlatform Diagnostics

هذا الدليل يشرح التنفيذ الموجود فعلياً في وحدة GPlatform/Diagnostics، وكيفية استعمال واجهاته من كود C++، وما الذي لا يزال خارج نطاق التنفيذ الحالي. الهدف أن يكون مرجعاً للمطوّر الذي يريد إضافة القياس والتتبع والتنبيهات إلى أنظمة GPlatform، وليس مجرد قائمة بأسماء المجلدات.

## 1. ما هو النظام؟

GPlatform::Diagnostics مكتبة مراقبة وتشخيص داخل العملية (in-process observability). تستقبل بيانات تشخيصية من الأنظمة الأخرى، وتنظمها في سجلات ومقاييس وSpans وأحداث، وتتيح أخذ لقطات منها أو تصدير بعض أنواعها.

المبدأ المعماري هو أن تعتمد الأنظمة مثل Runtime وScene وRenderer وAudio على واجهات Diagnostics، بينما لا تعتمد نواة Diagnostics على هذه الأنظمة. بهذه الطريقة يمكن إعادة استخدام المكتبة دون ربطها بمحرك فرعي محدد.

المكتبة ليست بحد ذاتها خادماً موزعاً ولا منصة SaaS لجمع البيانات. التخزين في الذاكرة أو الملفات المحلية لا يعني وجود نقل شبكي أو تخزين مركزي.

## 2. نقطة الدخول والبناء

الواجهة الجامعة:

~~~cpp
#include <GPlatform/Diagnostics/Diagnostics.hpp>
~~~

الهدف العام في CMake هو GPlatform::Diagnostics. يتطلب المشروع معيار C++20 ومكتبة Threads.

للبناء المستقل من جذر المستودع:

~~~sh
cmake -S GPlatform/Diagnostics -B build/diagnostics -DGPLATFORM_DIAGNOSTICS_BUILD_TESTS=ON
cmake --build build/diagnostics
ctest --test-dir build/diagnostics --output-on-failure
~~~

هذه أوامر التحقق المقترحة؛ لا يعني وجودها في الدليل أن البناء أو الاختبارات قد شُغّلت بالفعل.

## 3. دورة حياة Diagnostics

تدير DiagnosticsRuntime تهيئة الخدمة وإيقافها. يجب تهيئة الخدمة قبل استعمال Logger المدار بواسطة الخدمة، ثم إيقافها عند إنهاء التطبيق بطريقة منظمة.

~~~cpp
#include <GPlatform/Diagnostics/Diagnostics.hpp>

int main() {
    GPlatform::Diagnostics::DiagnosticsRuntime diagnostics;
    const auto start = diagnostics.Start();
    if (!start) {
        // سجّل start.Message() أو تعامل مع start.Error().
        return 1;
    }

    // شغّل التطبيق والأنظمة التي تستخدم Diagnostics هنا.

    const auto stop = diagnostics.Stop();
    if (!stop) {
        // تعامل مع خطأ الإيقاف.
        return 2;
    }
    return 0;
}
~~~

تحتوي واجهة الخدمة أيضاً على الوصول إلى Logger وMetricRegistry وTracer وProfiler وHealthMonitor. يجب احترام عمر الخدمة وعدم الاحتفاظ بمراجع إلى موارد بعد إيقافها.

## 4. Logging وSinks

يوفر Core API سجلات تحتوي على مستوى الخطورة والتصنيف والرسالة ومعلومات المصدر والحقول المنظمة وسياق trace/span عند توفره.

المستويات هي Trace وDebug وInfo وWarning وError وCritical وOff.

يستقبل Logger السجلات في طابور محدود ويعالجها عامل خلفي (worker thread). يمكن ضبط السعة، والحد الأدنى للمستوى، وسلوك امتلاء الطابور، ومرشح التصنيفات. تعرض Statistics أعداد السجلات المقبولة والمكتوبة والمتروكة والمصفّاة وأخطاء الكتابة.

الواجهات المتاحة للـ sinks تشمل:
- ConsoleSink: الكتابة إلى وحدة التحكم.
- FileSink: الكتابة إلى ملف.
- RotatingFileSink: تدوير الملفات وفق سياسة الحجم وعدد الملفات.
- DebuggerSink: الإخراج إلى مصحح الأخطاء عندما تدعمه المنصة.
- MemorySink: الاحتفاظ بعدد محدود من السجلات في الذاكرة وإتاحة Snapshot وClear.

تدعم LogRedactor تنقيح بعض الأسرار من النصوص أو السجلات. لا تعتبر ذلك بديلاً عن سياسة أمنية تمنع إدخال كلمات المرور أو المفاتيح إلى السجلات من الأصل.

ملاحظة تكامل مهمة: يجب إضافة الـ sinks إلى Logger قبل تشغيله وفق دورة حياته. عند استخدام Logger الخاص بالخدمة، راجع تنفيذ DiagnosticsService::Initialize لمعرفة sinks التي يهيئها تلقائياً في الإصدار الحالي.

## 5. Metrics

المقاييس تجيب عن سؤال: «كم حدث؟» أو «ما القيمة الحالية؟» أو «كيف توزعت القياسات؟».

- Counter: عدّاد تزايدي ذري، مثل عدد الأصول المحمّلة.
- Gauge: قيمة قابلة للتعيين أو الزيادة والنقصان، مثل عدد الكيانات النشطة.
- Histogram: يجمع عدد المشاهدات ومجموعها وحدودها وعينات محدودة.
- MetricRegistry: ينشئ المقاييس بالاسم ويقدم MetricSnapshot لاستهلاكها.

مثال:

~~~cpp
using namespace GPlatform::Diagnostics;
MetricRegistry registry;
auto frames = registry.GetCounter("render.frames");
auto activeEntities = registry.GetGauge("scene.entities");
auto frameTime = registry.GetHistogram("render.frame_ms");

frames->Increment();
activeEntities->Set(125.0);
frameTime->Observe(16.7);
MetricSnapshot snapshot = registry.Snapshot();
~~~

الـ Histogram الحالي يحتفظ بعينات محدودة؛ لا ينبغي تفسيره على أنه Histogram bucket-based متوافق تلقائياً مع كل أنظمة Prometheus أو على أنه مصدر دقيق لكل quantiles تاريخية.

## 6. Tracing

Tracing يجيب عن سؤال: «ما الخطوات التي تكوّن العملية الواحدة، وكم استغرقت كل خطوة؟».

يمثل TraceContext هوية التتبع ومعرّف Span الحالي والأب. يستطيع Tracer إنشاء Span جديد مرتبط بسياق أب، وإنهاءه، ثم استخراج Snapshot. يوفر SpanScope إنهاء Span تلقائياً عند الخروج من النطاق (RAII).

~~~cpp
using namespace GPlatform::Diagnostics;
Tracer tracer;
{
    SpanScope frame(tracer, "render.frame");
    const TraceContext* frameContext = &frame.Get()->context;
    {
        SpanScope shadows(tracer, "render.shadows", frameContext);
        // تنفيذ مرحلة الظلال.
    }
    {
        SpanScope geometry(tracer, "render.geometry", frameContext);
        // تنفيذ مرحلة الهندسة.
    }
}
const auto spans = tracer.Snapshot();
const auto chromeTrace = TraceExporter::ToChromeTrace(spans);
~~~

هذا يوفر تتبعاً هرمياً داخل العملية. لا يعني ذلك أن سياق التتبع ينتقل تلقائياً عبر كل الخيوط أو المهام غير المتزامنة أو العمليات المختلفة. يجب تمرير السياق وربطه صراحة في نقاط التكامل إلى أن تتوفر طبقة context propagation كاملة.

## 7. Profiling

Profiling الحالي يقيس زمن CPU باستخدام ساعة رتيبة (steady clock)، ويجمع لكل اسم عدد الاستدعاءات والزمن الإجمالي والأدنى والأعلى. يوفر ProfileScope قياساً تلقائياً لعمر النطاق.

~~~cpp
using namespace GPlatform::Diagnostics;
Profiler profiler;
{
    ProfileScope scope(profiler, "scene.update");
    // تحديث المشهد.
}
const ProfileSnapshot profile = profiler.Snapshot();
~~~

هذه بيانات توقيت CPU على مستوى النطاقات. لا توفر هذه الواجهة وحدها GPU timestamp queries أو تحليل تخصيص الذاكرة أو lock contention أو hardware counters أو flame graph.

## 8. TelemetryRecorder — الأحداث المنظمة

Telemetry مخصص للأحداث ذات المعنى في التطبيق، وليس فقط رسائل نصية. كل حدث يحتوي على:
- sequence: رقم تسلسلي متزايد داخل الـ recorder.
- timestamp: وقت تسجيل الحدث.
- name: اسم الحدث.
- attributes: خصائص ذات قيم من نوع string أو int64 أو double أو bool.

يستخدم TelemetryRecorder مخزناً محدود السعة. عند الامتلاء، يحذف أقدم حدث حتى يفسح المجال للحدث الجديد ويزيد عداد dropped. هذا سلوك احتفاظ دائري بسيط يمنع نمو الذاكرة بلا حدود.

~~~cpp
using namespace GPlatform::Diagnostics;
TelemetryRecorder telemetry(2048);

const bool recorded = telemetry.Record(
    "asset.loaded",
    {
        {"asset.path", std::string("characters/soldier.glb")},
        {"asset.bytes", std::int64_t{524288}},
        {"load.ms", 12.4},
        {"from.cache", false}
    });

if (!recorded) {
    // الاسم أو عدد/مفاتيح الخصائص غير مقبولة.
}

TelemetrySnapshot snapshot = telemetry.Snapshot();
// snapshot.events: نسخة من الأحداث الموجودة حالياً.
// snapshot.dropped: عدد الأحداث التي استبدلت بسبب امتلاء السعة.

auto batch = telemetry.Drain();
// يعيد الأحداث الحالية ويفرغ المخزن، ولا يعيد عداد التسلسل إلى الصفر.
telemetry.Clear();
// يفرغ المخزن ويعيد dropped إلى الصفر.
~~~

التحقق الحالي يرفض الاسم الفارغ أو الطويل جداً، وأكثر من 64 خاصية، والمفتاح الفارغ أو الطويل جداً، وقيم double غير المنتهية (NaN/Infinity). لا توجد حالياً كتابة دائمة أو إرسال شبكي تلقائي لهذه الأحداث.

## 9. Sampling — اختيار ما يجب تسجيله

يحدد Sampling ما إذا كان ينبغي الاحتفاظ بتتبع معين. يصبح ذلك مهماً عندما ينتج التطبيق عدداً كبيراً من traces وتكون كلفة تسجيلها كلها مرتفعة.

الاستراتيجيات المنفذة:
- AlwaysOnSampler: يقبل كل trace.
- AlwaysOffSampler: يرفض كل trace.
- ProbabilitySampler(p): يقرر بناءً على hash لمعرّف trace واحتمال مضبوط بين 0 و1.
- ParentBasedSampler(root): إذا كان للـ span أب، يرث قرار الأب؛ وإذا لم يكن له أب، يستخدم sampler الجذر.

~~~cpp
using namespace GPlatform::Diagnostics;
ProbabilitySampler rootSampler(0.10); // نحو 10% من trace IDs
ParentBasedSampler sampler(rootSampler);

const bool keepRoot = sampler.ShouldSample("trace-id-001");
const bool keepChild = sampler.ShouldSample("trace-id-001", keepRoot, true);
~~~

يجب أن يمرر التطبيق قرار الأب إلى spans الأبناء حتى لا تتجزأ trace الواحدة إلى قرارات متضاربة. تعتمد ProbabilitySampler على std::hash<std::string_view>؛ لذلك لا تستخدمه كمعرف sampling ثابت عبر إصدارات مكتبات C++ أو منصات مختلفة، ولا كآلية أمنية أو عشوائية تشفيرية.

## 10. Aggregation — تلخيص القياسات

يجمع RollingAggregator قيماً رقمية حسب اسم سلسلة (series). لكل سلسلة:
- count وsum وminimum وmaximum وmean تغطي كل المشاهدات منذ آخر Reset.
- يحتفظ بآخر عدد محدد من العينات.
- p50 وp95 وp99 تحسب من نافذة العينات المحتفظ بها فقط، لا من كامل التاريخ إذا تجاوز عدد المشاهدات سعة النافذة.

~~~cpp
using namespace GPlatform::Diagnostics;
RollingAggregator timings(4096);
timings.Observe("renderer.frame_ms", 16.2);
timings.Observe("renderer.frame_ms", 18.1);
timings.Observe("renderer.frame_ms", 14.9);

AggregateSnapshot stats;
if (timings.Snapshot("renderer.frame_ms", stats)) {
    // stats.count, stats.mean, stats.p95, stats.p99 ...
}
auto all = timings.SnapshotAll();
timings.Reset("renderer.frame_ms");
timings.ResetAll();
~~~

يرفض aggregator أسماء السلاسل الفارغة أو الطويلة والقيم غير المحدودة. عمليات القراءة والكتابة محمية بقفل داخلي. انتبه إلى أن عدد أسماء السلاسل غير محدود حالياً؛ على المنتج النهائي إضافة سياسة cardinality/eviction إذا كانت أسماء السلاسل تأتي من مدخلات ديناميكية كثيرة.

## 11. Alerts — قواعد التنبيه

يقيّم AlertEngine لقطة MetricSnapshot مقابل قواعد معرفة مسبقاً. القاعدة تحدد:
- معرفاً فريداً واسم المقياس.
- نوع المقارنة: أكبر أو أكبر/يساوي أو أصغر أو أصغر/يساوي.
- حد التفعيل threshold.
- حد الحل resolveThreshold لتقليل التذبذب (hysteresis).
- عدد التجاوزات المتتالية المطلوبة قبل التفعيل.
- مدة cooldown بين دورات التنبيه.
- مستوى خطورة التنبيه.

~~~cpp
using namespace GPlatform::Diagnostics;
using namespace std::chrono_literals;

AlertEngine alerts;
AlertRule frameBudget{
    "frame-time-high",
    "renderer.frame_ms",
    AlertComparison::Greater,
    20.0,                 // فعّل عندما يتجاوز زمن الإطار 20ms
    16.0,                 // لا تحل التنبيه حتى يعود إلى 16ms أو أقل
    3,                    // ثلاث قراءات متتالية
    5s,
    DiagnosticSeverity::Warning
};

if (!alerts.AddRule(frameBudget)) {
    // معرف مكرر أو بيانات قاعدة غير صالحة.
}

MetricSnapshot metrics;
metrics.values["renderer.frame_ms"] = 24.0;
const auto transitions = alerts.Evaluate(metrics);
for (const auto& event : transitions) {
    // event.active == true: بدأ التنبيه.
    // event.active == false: تم حل التنبيه.
    // افحص event.ruleId وevent.metric وevent.observed وevent.severity.
}
~~~

لا يصدر Evaluate حدثاً في كل مرة تبقى فيها القيمة فوق الحد؛ يصدر حدث انتقال عند التفعيل، ثم حدثاً آخر عند الحل. إذا غاب المقياس عن Snapshot أو كانت قيمته غير منتهية، تتجاهل القاعدة في تلك الجولة. يجب على التطبيق استدعاء Evaluate دورياً وتمرير اللقطات الحديثة؛ المحرك لا ينشئ thread مراقبة ولا يقرأ MetricRegistry بنفسه.

## 12. Health وCrash وExport وStorage

- HealthMonitor: يسجل callbacks لفحوص صحة مسماة ويشغّلها عند طلب Evaluate، ثم يعيد عدد الفحوص الناجحة والتنبيهات. يجب أن تكون callbacks آمنة من الاستثناءات والآثار الجانبية غير المرغوبة.
- CrashReporter: يستطيع كتابة تقرير نصي مع معلومات التطبيق والسبب والمنصة وbreadcrumbs، ويمكن تثبيت terminate handler اختيارياً. لا تثبّت handler إلا بعد تحديد سياسة التطبيق لاستعادة الحالة والكتابة أثناء الإنهاء.
- MinidumpWriter: لا يفترض أن كل نظام تشغيل يدعم minidump. يجب فحص دعم المنصة والتعامل مع DiagnosticError::Unsupported بدلاً من اعتبار الملف الوهمي نجاحاً.
- Exporters: توفر صيغ JSON وCSV للسجلات والمقاييس، Prometheus text للمقاييس، وChrome Trace JSON للـ spans.
- Storage / Retention: توفر أدوات لتهيئة مجلد التخزين والعثور على أرشيفات السجلات وتطبيق سياسات الاحتفاظ. هذا ليس مخزن telemetry موزعاً أو قاعدة بيانات أحداث.

## 13. ربط Diagnostics بأنظمة GPlatform

ينبغي أن يتم الربط عند حدود واضحة في دورة حياة النظام. أمثلة للأحداث والمقاييس المفيدة:

| النظام | أمثلة بيانات مناسبة |
|---|---|
| Runtime | زمن الإطار، وقت بدء/إيقاف الأنظمة، عدد الإطارات، أخطاء دورة التشغيل. |
| Scene | زمن تحديث المشهد، عدد الكيانات، عدد المكونات، أحداث تحميل المشهد. |
| Renderer | زمن CPU لكل pass، عدد draw calls، تبديل المواد، فشل الموارد. |
| Memory | الذاكرة المحجوزة والمستخدمة، عدد التخصيصات، فشل التخصيص. |
| Audio | زمن المزج، underruns، عدد الأصوات النشطة. |
| Events | عدد الأحداث المنشورة، زمن المعالجة، الأحداث المرفوضة. |
| Jobs | طول طابور المهام، زمن الانتظار والتنفيذ، حالات الفشل. |
| Assets | زمن التحميل، حجم المورد، cache hit/miss، أخطاء فك الترميز. |
| Projects / Plugins / Editor | عمليات الفتح والإغلاق والتحميل، أخطاء الامتدادات، أزمنة عمليات التحرير. |

وجود adapter لا يعني أن النظام أصبح مراقباً تلقائياً. يجب استدعاء adapter أو Diagnostics API من مسار التنفيذ الحقيقي، مع تحديد ما إذا كان القياس لكل إطار أو لكل مهمة أو عند حدوث حدث فقط. تجنب إنشاء أسماء metric ديناميكية عالية cardinality مثل اسم ملف عشوائي أو ID كيان لكل كيان.

## 14. سلامة الخيوط والأداء

- TelemetryRecorder وRollingAggregator وAlertEngine تستخدم أقفالاً لحماية حالتها المشتركة.
- Counter وGauge يستخدمان عمليات ذرية؛ أما Logger فيستخدم طابوراً محدوداً وعاملاً خلفياً.
- Snapshot ينسخ البيانات، لذلك له كلفة تتناسب مع حجم البيانات المحتفظ بها.
- لا تسجل نصوصاً ضخمة أو أسراراً أو بيانات شخصية في كل إطار.
- استخدم أسماء ثابتة للمقاييس والسلاسل، وضع المعرفات المتغيرة في attributes أو سجلات الأحداث.
- لا تنفذ عمليات I/O بطيئة من callbacks الخاصة بالأنظمة الحساسة للزمن.
- لا تعتبر توقيت CPU بديلاً عن GPU timestamp queries.

## 15. حدود التنفيذ الحالي وخارطة الاستكمال

| القدرة | الحالة الحالية |
|---|---|
| Telemetry داخل الذاكرة مع سعة محدودة وSnapshot/Drain | منفذة |
| Always-On/Off وProbability وParent-Based sampling | منفذة |
| تجميع إحصاءات وquantiles على نافذة عينات محدودة | منفذ |
| قواعد Alerts مع التفعيل والحل وcooldown | منفذة |
| Logger غير متزامن وSinks محلية | موجودة في الوحدة؛ راجع تهيئة الخدمة والـ sinks المستخدمة فعلياً |
| Metrics وTracing وCPU scope profiling | أساسيات منفذة؛ ليست منظومة profiling متقدمة |
| نقل trace context تلقائياً عبر threads/tasks/processes | غير مكتمل |
| Telemetry durable storage وremote exporter | غير منفذ في هذه الإضافة |
| GPU profiling وmemory allocation profiling وlock contention | غير منفذ |
| Native crash dump على Android/Linux | غير مدعوم حالياً ما لم تضف مزودات منصة حقيقية |
| ربط جميع أنظمة GPlatform تلقائياً | غير مكتمل؛ يحتاج callsites فعلية واختبارات تكامل |
| Cardinality limits وسياسات retention للـ metrics | تحتاج استكمالاً |
| Distributed collector وquery UI ولوحة مراقبة | غير منفذة |

## 16. الاختبارات

يوجد اختبار سلوكي مخصص للإضافات الأربع الجديدة في tests/Unit/ObservabilityTests.cpp. يغطي:
- احتفاظ Telemetry بالسعة المحددة واحتساب العناصر المستبدلة وDrain.
- قرارات sampling الأساسية ووراثة قرار الأب.
- count/mean/min/max والـ quantiles على نافذة محدودة.
- تفعيل التنبيه بعد التجاوزات المتتالية وحله عند بلوغ resolve threshold.

وجود ملفات الاختبار لا يثبت نجاحها. شغّل أوامر CMake وCTest في قسم البناء على بيئة التطوير المستهدفة، وسجّل نتائج البناء والاختبارات الفعلية قبل إعلانها ناجحة.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 6 may depend on systems in Level 6 and all lower levels (Levels 1 through 5). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
