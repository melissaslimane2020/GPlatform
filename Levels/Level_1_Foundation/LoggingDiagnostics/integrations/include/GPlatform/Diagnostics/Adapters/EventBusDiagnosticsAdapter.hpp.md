# EventBus Diagnostics Adapter — عقد التكامل التشخيصي لناقل الأحداث

## 1. الغاية من هذه الوثيقة

تحدد هذه الوثيقة العقد المعماري والسلوكي المستهدف للملف:

\`integrations/include/GPlatform/Diagnostics/Adapters/EventBusDiagnosticsAdapter.hpp\`

داخل منظومة **GPlatform LoggingDiagnostics** في المستوى الأول Foundation.

هذه وثيقة مواصفات تصميمية معيارية (Normative Design Contract). وهي تصف ما يجب أن يقدمه هذا الملف، وكيف ينبغي أن يتكامل مع EventBus، وما الضمانات التي يجب أن يحافظ عليها. لا تمثل هذه الوثيقة تقريراً عن اكتمال التنفيذ الحالي، ولا تعتبر وجود تصريح C++ أو مصنع Middleware دليلاً كافياً على تحقق جميع المتطلبات الواردة فيها.

المبدأ الحاكم هو:

> يجب أن يجعل تكامل EventBus مع Diagnostics سلوك ناقل الأحداث قابلاً للقياس والتحليل، من دون أن يصبح نظام التشخيص سبباً في تغيير نتيجة النشر أو تعطيل التسليم أو كشف بيانات الحدث أو فرض ملكية موازية على دورة حياة الناقل.

## 2. الهوية والموقع المعماري

- **المستوى:** Level 1 — Foundation.
- **النظام المالك:** LoggingDiagnostics.
- **النطاق الوظيفي:** تكامل تشخيصي اختياري مع EventBus.
- **نوع الواجهة:** Public integration header.
- **المساحة الاسمية:** \`GPlatform::Diagnostics::Integrations\`.
- **نوع التكامل:** Event middleware factory.
- **الاعتماد الأساسي:** \`GPlatform::Events::EventMiddleware\`.
- **خدمة التشخيص المستهلكة:** \`GPlatform::Diagnostics::DiagnosticsService\` ومخزن المقاييس التابع لها.

المسار الكامل:

\`Levels/Level_1_Foundation/LoggingDiagnostics/integrations/include/GPlatform/Diagnostics/Adapters/EventBusDiagnosticsAdapter.hpp\`

يجب أن يبقى هذا الملف ضمن مجلد integrations؛ فهو ليس جزءاً من العقد الأساسي لناقل الأحداث ولا ينبغي نقله إلى مجلد EventBus أو جعله اعتماداً إلزامياً على كل مستهلك للناقل.

### 2.1 توزيع الملكية

| المكوّن | الملكية والمسؤولية |
|---|---|
| EventBus | نشر الأحداث، التحقق من مخططاتها، الاشتراكات، التوجيه، الطوابير، التسليم، التخزين الدائم، وإدارة دورة الحياة. |
| EventMiddlewarePipeline | ترتيب وتنفيذ مراحل الوسائط، والتحقق من الصلاحيات والمهل والنتائج. |
| EventBusDiagnosticsAdapter | قياس نتائج ومدة مسار الوساطة، وتقديم إشارات تشخيصية موحدة. |
| DiagnosticsService | استقبال المقاييس التشخيصية وإدارتها وتوفيرها للتصدير والتحليل. |
| EventBusTraceAdapter في TracingProfiling | نقل سياق التتبع بين EventContext وسياق Diagnostics؛ لا يكرر هذا المحوّل وظيفته. |

لا يملك هذا المحوّل EventBus، ولا ينشئه، ولا يبدأه أو يوقفه، ولا يدير اشتراكاته، ولا يملك مخزن Outbox أو Journal أو Checkpoint أو Dead Letter.

## 3. الواجهة العامة والعقد البرمجي

الواجهة العامة المقصودة هي مصنع يعيد Middleware متوافقاً مع عقد EventBus:

~~~cpp
#pragma once

#include "GPlatform/Events/EventMiddleware.hpp"

namespace GPlatform::Diagnostics::Integrations
{
    [[nodiscard]]
    GPlatform::Events::EventMiddleware
    MakeEventBusDiagnosticsMiddleware();
}
~~~

يجب المحافظة على الخصائص التالية:

1. إعادة نوع Middleware الذي يحدده EventBus، لا تعريف نوع موازٍ له.
2. عدم فرض تضمين تفاصيل التنفيذ الداخلية في المستهلك.
3. إبقاء المصنع قابلاً للاستخدام مع EventMiddlewarePipeline مباشرة.
4. عدم نقل ملكية EventBus أو DiagnosticsService إلى كائن Middleware.
5. عدم كشف تفاصيل تنفيذ داخلية أو أنواع غير لازمة في الواجهة العامة.
6. أن تكون الواجهة self-contained وقابلة للتضمين من مستهلك خارجي بعد ربط أهداف البناء المالكة لاعتمادياتها.
7. استخدام \`[[nodiscard]]\` لمنع تجاهل قيمة المصنع دون قصد.

المصنع ينشئ سياسة رصد قابلة للتركيب؛ ولا يعني استدعاؤه وحده أن Middleware أصبح مثبتاً على ناقل أحداث معين.

## 4. الدور الوظيفي وحدود المسؤولية

يجب أن يعمل المحوّل كطبقة مراقبة عابرة لمسار التنفيذ:

1. يستقبل EventContext الذي يمرره EventMiddlewarePipeline.
2. يبدأ قياساً زمنياً رتيباً باستخدام \`std::chrono::steady_clock\`.
3. يسجل محاولة المرور في مسار الأحداث وفق تعريف ثابت للمقياس.
4. يستدعي \`EventNext\` لاستكمال سلسلة التنفيذ.
5. يراقب EventResult الناتج عن المسار اللاحق.
6. يسجل النتيجة والمدة والإشارات ذات الصلة.
7. يعيد نتيجة المسار اللاحق دون تعديل دلالتها.

يجب ألا يتحول المحوّل إلى:

- Event Subscriber أو Consumer.
- Event Publisher أو Router.
- Event Schema Registry.
- Event Validator بديل.
- Event Retry Scheduler.
- Event Persistence أو Outbox Manager.
- Distributed Transport أو ACK Handler.
- Event History أو Audit Store.
- بديل عن EventMetrics الأصلي.
- نظام تتبع مستقل عن TracingProfiling.

يجب أن تظل هذه الوظائف في الأنظمة المالكة لها.

## 5. موضع التكامل في EventMiddlewarePipeline

يوفر EventBus واجهة الوصول إلى سلسلة الوسائط عبر:

\`EventBus::Middleware()\`

وتقبل السلسلة Middleware وفق عقد:

\`EventMiddleware = std::function<EventResult(const EventContext&, const EventNext&)>\`

### 5.1 مراحل التنفيذ

يعرف EventMiddlewarePipeline المراحل التالية:

| المرحلة | الغرض |
|---|---|
| BeforeStorage | تنفيذ سياسات ما قبل التخزين الدائم. |
| AfterStorage | تنفيذ سياسات ما بعد نجاح التخزين. |
| BeforeDelivery | تنفيذ سياسات ما قبل التسليم أو الاستمرار في مسار النشر. |

ينبغي أن يثبت تكامل قياس النشر العام في المرحلة التي تطابق الهدف التشغيلي المطلوب، وأن تكون مرحلة التسجيل معلنة في EventMiddlewareDescriptor. لا يجوز افتراض أن المرور في مرحلة واحدة يمثل تلقائياً جميع مراحل التخزين والتسليم والنقل البعيد.

عند الحاجة إلى قياس مستقل لزمن التخزين أو النقل أو ACK، يجب استعمال الإشارات والواجهات المالكة لتلك العمليات، لا إعادة تسمية زمن Middleware على أنه زمن شامل لها.

### 5.2 ترتيب التسجيل

يجب تسجيل Middleware أثناء تهيئة التطبيق وقبل إتاحة EventBus للمنتجين المتزامنين وغير المتزامنين.

ينبغي تسجيله مرة واحدة لكل EventBus instance، باستخدام هوية ثابتة وإصدار واضح. ويجب عدم إعادة إضافته عند كل عملية نشر أو عند كل اشتراك.

يجب احترام ترتيب المراحل الذي يفرضه EventMiddlewarePipeline، وعدم محاولة إعادة ترتيب Middleware موجودة بطريقة تتجاوز العقد.

### 5.3 وصف Middleware والصلاحيات

عند استخدام overload الذي يقبل EventMiddlewareDescriptor، يجب تحديد:

- هوية ثابتة لا تتغير بين التشغيلات.
- إصدار دلالي موجب.
- مرحلة تنفيذ مناسبة.
- Capability معلنة وفق عقد EventMiddleware.
- أعلى تصنيف بيانات مسموح به.
- مهلة تنفيذ محددة ومناسبة.

مثال تسجيل توضيحي لمراقبة أحداث ذات تصنيف Internal:

~~~cpp
#include "GPlatform/Diagnostics/Adapters/EventBusDiagnosticsAdapter.hpp"
#include "GPlatform/Events/EventBus.hpp"
#include "GPlatform/Events/EventMiddlewarePipeline.hpp"

#include <utility>

GPlatform::Events::EventMiddlewareDescriptor descriptor;
descriptor.identity = "gplatform.diagnostics.event-bus";
descriptor.versionMajor = 1;
descriptor.versionMinor = 0;
descriptor.versionPatch = 0;
descriptor.phase = GPlatform::Events::EventMiddlewarePhase::BeforeDelivery;
descriptor.capabilities =
    GPlatform::Events::EventMiddlewareCapability::ReadContext;
descriptor.maximumClassification =
    GPlatform::Events::DataClassification::Internal;

eventBus.Middleware().Add(
    std::move(descriptor),
    GPlatform::Diagnostics::Integrations::
        MakeEventBusDiagnosticsMiddleware());
~~~

هذا المثال يوضح طريقة التركيب، وليس تصريحاً عاماً بقراءة جميع تصنيفات البيانات. يجب أن تخضع أي صلاحية أعلى من Internal لمراجعة سياسة التصنيف والخصوصية والملكية.

يجب الانتباه إلى أن overload القديم \`Add(EventMiddleware)\` ينشئ وصفاً توافقياً بمرحلة BeforeDelivery وتصنيف Internal، ولا يمنح تلقائياً صلاحيات قراءة البيانات Confidential أو Restricted.

## 6. ضمانات تمرير التنفيذ والنتيجة

هذه أهم قاعدة سلوكية في المحوّل.

### 6.1 استدعاء Next

في حالة المراقبة الاعتيادية، يجب استدعاء \`next()\` مرة واحدة بالضبط.

- لا يجوز استدعاؤه صفراً من المرات بغرض إسقاط الحدث.
- لا يجوز استدعاؤه أكثر من مرة.
- لا يجوز إنشاء مسار نشر موازٍ.
- لا يجوز تخزين EventNext للاستخدام بعد انتهاء استدعاء Middleware.
- لا يجوز استدعاء Next بصورة متزامنة من خيط آخر.

EventMiddlewarePipeline يفرض قيوداً على الاستدعاء المتكرر والقطع المبكر وفق Capability المعلنة. لذلك يجب أن يبقى هذا المحوّل مراقباً شفافاً لا يستخدم ShortCircuit أو OverrideResult.

### 6.2 المحافظة على EventResult

يجب إعادة EventResult الصادر عن \`next()\` كما هو، مع المحافظة على:

- status.
- delivered.
- message.
- sequence.

لا يجوز تحويل الفشل إلى نجاح، أو تحويل القبول إلى تسليم، أو إعادة كتابة الرسالة، أو إسقاط رقم التسلسل، أو تعديل عدد المستلمين.

المقاييس التشخيصية تصف النتيجة؛ ولا تعيد تعريفها.

### 6.3 الاستثناءات

إذا رمى المسار اللاحق استثناءً، يجب ألا يبتلعه المحوّل أو يعيد نتيجة نجاح مصطنعة.

يجوز تسجيل إشارة فشل محلية ثم إعادة رمي الاستثناء حتى يتعامل EventMiddlewarePipeline مع الخطأ وفق عقده. ويجب عدم تسجيل الخطأ نفسه عدة مرات نتيجة تداخل طبقات المعالجة.

أما فشل عملية تسجيل المقياس نفسها، فيجب ألا يوقف النشر أو التسليم أو يحول العملية الناجحة إلى فشل تشغيلي. ينبغي احتواء أخطاء الرصد، مع توفير وسيلة داخلية آمنة لمعرفة تعطل القياس دون الدخول في حلقة تسجيل متكررة.

## 7. نموذج المقاييس ودلالاتها

يجب أن تكون أسماء المقاييس مستقرة، ومعانيها محددة، ووحداتها واضحة. ويجب أن تسمح بمقارنة التشغيلات وفهم مواضع الاختناق دون الاعتماد على تحليل رسائل نصية.

الأسماء التالية تمثل العقد المنطقي المقترح، ويمكن الحفاظ على الأسماء التاريخية الموجودة في التنفيذ عند تطبيق ترحيل متوافق:

| المقياس | النوع المنطقي | المعنى |
|---|---|---|
| \`events.published\` | Counter | عدد محاولات المرور التي وصلت إلى Middleware. |
| \`events.accepted\` | Counter | عدد النتائج المقبولة وفق EventResult::Accepted. |
| \`events.delivered\` | Counter | عدد عمليات التسليم التي أكدتها النتيجة الفورية. |
| \`events.failed\` | Counter | عدد النتائج الفاشلة أو الاستثناءات التي شوهدت في هذا المسار. |
| \`events.rejected\` | Counter | عدد النتائج المرفوضة وفق سياسة مستقلة واضحة. |
| \`events.queued\` | Counter | عدد العمليات المقبولة في الطابور غير المتزامن. |
| \`events.stored\` | Counter | عدد العمليات التي أكدت نتيجة المسار أنها خُزنت بصورة دائمة. |
| \`events.no_subscribers\` | Counter | عدد العمليات التي انتهت دون مشتركين مطابقين. |
| \`events.dispatch_latency_us\` | Histogram | توزيع زمن المرور في مسار Middleware بالميكروثانية. |

### 7.1 تعريف الزمن

يجب قياس المدة باستخدام ساعة رتيبة لا تتأثر بتغيير ساعة النظام أو المنطقة الزمنية.

الوحدة القياسية هي microseconds (µs)، ويجب ألا تختلط مع milliseconds أو nanoseconds دون تحويل صريح.

يجب أن يوضح اسم المقياس أن الزمن خاص بمسار القياس المحدد. ولا يجوز تسميته زمن استجابة المستهلك أو زمن الشبكة أو زمن التخزين ما لم يكن القياس يغطي هذه العملية فعلاً.

ينبغي أن يكون مقياس الزمن Histogram أو تمثيلاً توزيعياً مناسباً، وليس عداداً تراكمياً يُساء تفسير قيمته على أنها زمن عملية منفردة.

### 7.2 التمييز بين القبول والتسليم

يجب احترام دلالات EventStatus:

| EventStatus | الدلالة التشخيصية |
|---|---|
| Delivered | تم تأكيد تسليم فوري وفق نتيجة EventBus. |
| Accepted | قبل المسار العملية؛ لا يعني بالضرورة إقرار المستهلك البعيد. |
| AcceptedQueued | قبلت العملية في الطابور؛ لم يثبت اكتمال التسليم بعد. |
| Stored | تم حفظ الحدث بصورة دائمة؛ لا يعني أن المستهلك تسلمه. |
| NoSubscribers | لم يوجد مستهلك مطابق؛ لا يصنف تلقائياً كفشل تقني. |
| Rejected | رفض المسار العملية. |
| QueueFull / QueueTimeout | تعذر القبول بسبب حدود الطابور أو انتهاء مهلة الإدخال. |
| Stopped | الناقل في حالة توقف أو إغلاق. |
| ValidationFailed / SchemaIncompatible | فشل التحقق أو توافق المخطط. |
| MiddlewareRejected | رفضت سلسلة Middleware الاستمرار وفق عقدها. |
| ListenerFailed | فشل مستمع أثناء التسليم. |
| Unauthorized | رفضت سياسة الصلاحيات العملية. |
| StorageFailed | فشل التخزين. |
| Cancelled | ألغيت العملية وفق مسار الإلغاء. |
| TransportFailed | فشل النقل. |
| ConsumerOverloaded | تجاوز نطاق المستهلك حدود القبول أو العمل المسموح بها. |

يجب ألا تجمع هذه الحالات في قيمة نجاح/فشل واحدة تفقد معناها التشغيلي.

### 7.3 النشر غير المتزامن

عندما تكون النتيجة AcceptedQueued، يجب تسجيل قبول الإدراج في الطابور بوصفه قبولاً، لا بوصفه تسليماً نهائياً.

قد يحدث فشل في المستهلك بعد انتهاء Middleware وإرجاع النتيجة الأولية. لذلك لا يجوز لهذا المحوّل الادعاء بأنه يقيس جميع نتائج التنفيذ غير المتزامن اللاحقة ما لم توجد نقطة رصد مستقلة في مالك مسار إكمال المهمة أو callback الإكمال.

### 7.4 التخزين الدائم والنقل الموزع

- Stored تعني أن الحدث أصبح محفوظاً وفق عقد التخزين، ولا تثبت وحدها نجاح التسليم.
- Accepted في مسار النقل الموزع قد تعني قبول إطار النقل، ولا تثبت إقرار المعالجة من الطرف البعيد.
- إقرار ACK يجب قياسه عند مالك مسار ACK، لا استنتاجه من نتيجة Middleware.
- لا يجوز احتساب إعادة المحاولة كتسليم ناجح جديد دون تعريف واضح لمحاولة التسليم والحدث الأصلي.

يجب الفصل بين هوية الحدث، ومحاولة النشر، ومحاولة التسليم، وإقرار المستهلك.

## 8. الخصوصية وتصنيف بيانات الأحداث

يحتوي EventContext على بيانات سياقية قد تشمل:

- Event ID وSequence.
- Correlation وCausation IDs.
- Trace وSpan identifiers.
- Event type وSource وProducer.
- Channel.
- Tenant وWorkspace وProject identifiers.
- Partition وIdempotency keys.
- DataClassification.

لا ينبغي تحويل هذه القيم تلقائياً إلى أسماء مقاييس أو Labels.

### 8.1 قواعد إلزامية

1. لا تسجل Payload الحدث.
2. لا تنسخ محتوى Confidential أو Restricted إلى السجلات.
3. لا تستخدم Tenant ID أو Project ID أو Workspace ID كأبعاد غير محدودة التعدد.
4. لا تضع Event ID أو Idempotency Key في اسم المقياس.
5. لا تحول نصوص الأخطاء الخام إلى Labels.
6. لا تكشف أسراراً أو رموز وصول أو بيانات شخصية عبر رسائل التشخيص.
7. لا توسع صلاحيات Middleware لمجرد تسهيل جمع المقاييس.
8. لا تعتبر معرفات الارتباط وسيلة مصادقة أو تفويض.

يجب أن يعتمد القياس الافتراضي على أسماء مقاييس ثابتة وعدّادات مجمعة منخفضة التعدد.

### 8.2 احترام DataClassification

يجب أن يحترم المحوّل حدود EventMiddlewareDescriptor وEventMiddlewareCapability.

أي تعامل مع بيانات أعلى تصنيفاً من الحد المعلن يجب أن يرفض وفق سياسة EventMiddlewarePipeline، ما لم توجد صلاحية صريحة ومراجعة مناسبة.

المحوّل التشخيصي لا يحتاج إلى قراءة محتوى الحدث حتى يقيس مدة المرور وعدد النتائج. يجب أن يبقى metadata-blind قدر الإمكان.

## 9. التزامن والسلامة التشغيلية

قد يعمل EventBus من عدة خيوط، وقد تنفذ Middleware بالتوازي مع نشر أحداث متعددة. لذلك يجب أن يحقق المحوّل ما يلي:

- عدم الاعتماد على متغيرات مشتركة قابلة للتعديل دون حماية.
- استعمال متغيرات محلية لكل عملية قياس.
- الاعتماد على أدوات Metrics الآمنة للتزامن.
- عدم الاحتفاظ بمراجع EventContext أو EventNext بعد انتهاء الاستدعاء.
- عدم تنفيذ I/O أو انتظار شبكة أو كتابة ملفات في مسار النشر.
- عدم إنشاء خيط مستقل لكل حدث.
- عدم فرض قفل شامل حول استدعاء Next.
- عدم الاحتفاظ بقفل داخلي أثناء تنفيذ callbacks أو مستمعين خارجيين.
- تحمل التزامن بين تسجيل Middleware وتنفيذها وفق عقد Pipeline.
- عدم استخدام ذاكرة غير محدودة أو قوائم أحداث داخل المحوّل.

يجب أن يكون زمن التنفيذ الإضافي محدوداً وقابلاً للقياس، وألا يستهلك ميزانية Middleware دون ضرورة.

## 10. الأداء والضغط

يجب أن يكون أثر القياس صغيراً ومتناسباً مع قيمة الإشارة الناتجة.

المتطلبات:

1. لا توجد عمليات تخصيص كبيرة لكل حدث.
2. لا توجد عمليات تنسيق نصوص أو تحويل Payload في المسار الحرج.
3. لا توجد عمليات تخزين دائم أو إرسال شبكي.
4. لا توجد عمليات بحث غير محدودة عن أسماء ديناميكية.
5. لا توجد أبعاد Metrics ذات cardinality غير مضبوطة.
6. يجب أن يكون التعامل مع فشل Diagnostics محدود التكلفة.
7. يجب قياس overhead في سيناريوهات الحمل المرتفع.
8. يجب ألا يؤدي امتلاء مخزن المقاييس أو تعطل مصدر التصدير إلى تعطيل EventBus.

يجب اختبار المحوّل في حالات كثافة نشر عالية، وتعدد الخيوط، ووجود Middleware أخرى، وتأخر المستهلكين، وامتلاء الطوابير.

## 11. الفشل الآمن والعزل

يجب أن يتبع المحوّل مبدأ Fail-Open بالنسبة إلى وظائف التشخيص: إذا تعذر تسجيل مقياس، فإن وظيفة نشر الحدث يجب أن تستمر وفق نتيجة EventBus الأصلية.

هذا لا يعني تجاهل أخطاء EventBus. يجب التمييز بين:

- فشل EventBus أو المستهلك: يعكسه EventResult ويجب رصده.
- فشل Diagnostics أثناء تسجيل الإشارة: لا يجوز أن يحول نتيجة EventBus إلى فشل.
- تجاوز Middleware ميزانية التنفيذ: يعالج وفق سياسة EventMiddlewarePipeline المعلنة.
- رفض صلاحيات التصنيف: يعالج وفق سياسة الأمان، ولا يجوز تجاوزه بصمت.

يجب تجنب تسجيل فشل القياس نفسه باستخدام المسار التشخيصي المتعطل ذاته، لتفادي recursion أو حلقات أخطاء.

## 12. العلاقة مع EventBus Metrics وTracingProfiling

يوفر EventBus مقاييس تشغيلية خاصة به عبر EventMetrics وواجهة Metrics()/Snapshot(). ويقدم هذا المحوّل جسراً إلى DiagnosticsService، لا بديلاً عن تلك المقاييس.

يجب ألا يؤدي التكامل إلى مضاعفة العدادات أو جمع قيم مختلفة الدلالة في مقياس واحد.

كما يجب احترام الفصل بينه وبين:

\`Levels/Level_1_Foundation/TracingProfiling/include/GPlatform/Diagnostics/Adapters/EventBusTraceAdapter.hpp\`

ذلك المحوّل مسؤول عن AttachTraceContext وReadTraceContext وربط سياق التتبع بسياق EventContext. أما EventBusDiagnosticsAdapter فمسؤوليته قياس نتائج التنفيذ والمدة.

يمكن تركيب المحوّلين معاً ضمن MiddlewarePipeline، بشرط احترام ترتيب التسجيل والصلاحيات وعدم تكرار وظيفة نقل سياق التتبع.

## 13. البناء والتثبيت والاستهلاك

يجب أن يظل LoggingDiagnostics هدفاً مستقلاً يملك تكامله الاختياري.

الهدف الأساسي هو:

\`GPlatform::Diagnostics\`

والهدف الأساسي لناقل الأحداث هو:

\`GPlatform::Level1::EventBus\`

عند استخدام المحوّل فعلياً، يجب على المستهلك ربط الهدفين وفق اعتماديات البناء المعتمدة.

يجب أن تحقق قواعد CMake والتثبيت ما يلي:

- تضمين مجلد integrations/include ضمن واجهات البناء العامة لمنظومة Diagnostics.
- تثبيت الواجهة العامة في مسار include الصحيح.
- عدم نشر ملفات التنفيذ الداخلية كواجهات عامة دون حاجة.
- عدم جعل EventBus اعتماداً إلزامياً لكل مستخدم لـ LoggingDiagnostics.
- عدم إضافة include roots غير مملوكة أو نسخ بديلة من الواجهات.
- الحفاظ على اتجاه الاعتماد من خلال عقود المستوى الأول.
- ضمان أن المستهلك الذي يستعمل المصنع يربط مكتبة EventBus المالكة للتنفيذ الفعلي لـ EventMiddlewarePipeline.

يجب أن يكون التكامل اختيارياً: تطبيق لا يحتاج EventBusDiagnosticsAdapter يجب أن يستطيع استعمال LoggingDiagnostics دون إضافة EventBus لمجرد وجود هذا الملف.

## 14. الاختبارات المطلوبة

وجود مصنع Middleware لا يكفي لإثبات صحة التكامل. يجب أن تغطي الاختبارات العقد السلوكي والخصوصية والتزامن.

### 14.1 اختبارات العقد والنتائج

- يعيد المصنع Middleware صالحاً غير فارغ.
- يستدعي Middleware المسار اللاحق مرة واحدة بالضبط.
- يعيد EventResult دون تغيير status أو delivered أو message أو sequence.
- لا يعلن نجاحاً عندما تكون النتيجة فشلاً.
- يميز Delivered عن AcceptedQueued وStored وNoSubscribers.
- لا يصنف NoSubscribers تلقائياً كفشل.
- لا يدعي أن AcceptedQueued يعني اكتمال التسليم.
- لا يغير EventContext أو Payload.

### 14.2 اختبارات الأخطاء

- إذا رمى Next استثناءً، تسجل إشارة الفشل وفق السياسة ثم يظل سلوك الخطأ متوافقاً مع Pipeline.
- لا يبتلع المحوّل الاستثناءات ويعيد نجاحاً مصطنعاً.
- فشل تسجيل المقياس لا يعطل عملية EventBus.
- لا يحدث تكرار غير مبرر لاحتساب الخطأ.
- لا تحدث حلقة recursion عند فشل Diagnostics.

### 14.3 اختبارات القياس

- عداد محاولات النشر يزيد وفق التعريف.
- عداد التسليم لا يزيد إلا وفق نتيجة التسليم الفعلية.
- عدادات القبول والتخزين والطابور منفصلة.
- قياس الزمن يستخدم steady_clock.
- وحدة الزمن موحدة.
- Histogram يعكس التوزيع وليس مجرد مجموع زمني مضلل.
- لا تتغير أسماء المقاييس دون سياسة توافق واضحة.

### 14.4 اختبارات الخصوصية والتصنيف

- لا يظهر Payload في أي سجل.
- لا تظهر معرفات Tenant أو Project أو Workspace كأبعاد غير محدودة.
- لا تظهر مفاتيح Idempotency أو أسرار في أسماء المقاييس.
- يرفض Pipeline تصنيفاً لا تسمح به صلاحيات Middleware.
- لا تمنح صلاحيات Confidential أو Restricted افتراضياً.
- لا يحدث تسريب بين نطاقات المستأجرين.

### 14.5 اختبارات التزامن والأداء

- نشر متزامن من عدة خيوط.
- عدم فساد العدادات أو Histogram.
- عدم وجود حالة مشتركة تتسرب بين عمليتين.
- عدم الاحتفاظ بمراجع منتهية الصلاحية.
- قياس overhead عند معدلات نشر مرتفعة.
- سلوك مستقر مع Middleware أخرى.
- عدم تعطيل EventBus عند تعطل مصدر Metrics أو Exporter.

### 14.6 اختبارات التكامل والتغليف

- تسجيل Middleware على EventBus حقيقي.
- التحقق من الوصول إلى DiagnosticsService.
- التحقق من توافق include paths للمستهلك الخارجي.
- التحقق من ربط GPlatform::Diagnostics وGPlatform::Level1::EventBus.
- اختبار عدم تفعيل التكامل عندما لا يطلبه التطبيق.
- اختبار التوافق مع EventBus وDiagnostics في إعدادات البناء المدعومة.

يجب تسجيل الاختبارات في CMakeLists.txt المالك، وتشغيلها فعلياً قبل وصفها بأنها ناجحة. وجود ملفات اختبار أو أهداف CMake لا يثبت اجتيازها.

## 15. دورة الحياة والتسجيل

المحوّل لا يملك دورة حياة مستقلة. دورة حياته مرتبطة بعمر EventMiddleware الذي يحتفظ به EventMiddlewarePipeline وعمر EventBus الذي يملك تلك السلسلة.

يجب مراعاة ما يلي:

1. إنشاء EventBus وفق سياسة التطبيق.
2. تسجيل Middleware قبل بدء إتاحة النشر المتزامن.
3. إبقاء DiagnosticsService متاحة طوال الفترة التي يتوقع فيها تسجيل المقاييس.
4. عدم الاحتفاظ بمراجع إلى EventBus أو DiagnosticsService خارج ضمانات عمرهما.
5. عدم محاولة إيقاف EventBus من Destructor الخاص بالمحوّل.
6. إزالة أو استبدال Middleware فقط عبر واجهة Pipeline وسياسة إصدار واضحة.
7. إتمام إيقاف المنتجين والناقل وفق دورة حياة EventBus قبل إتلاف موارد التطبيق المرتبطة به.

لا يجوز أن ينفذ المحوّل عمليات Shutdown أو Flush شاملة للمنظومة من تلقاء نفسه.

## 16. التوافق وتطور الواجهة

يجب أن تحافظ الواجهة العامة على توافق المستهلكين قدر الإمكان.

أي تغيير في:

- اسم المصنع.
- مساحة الأسماء.
- نوع القيمة المعادة.
- عقد EventMiddleware.
- هوية Middleware أو إصدارها.
- دلالات المقاييس.
- أسماء المقاييس أو أنواعها.
- سياسة تصنيف البيانات.

يجب أن يخضع لمراجعة التوافق والاعتماديات والاختبارات.

يجب ألا يتغير معنى مقياس قائم بصمت. وإذا تغير نوعه أو دلالته، يجب توثيق الانتقال وتحديث المستهلكين ولوحات المراقبة وسياسة الاحتفاظ عند الحاجة.

## 17. أمثلة الاستخدام المقصودة

### 17.1 تركيب المراقبة

ينشئ التطبيق EventBus، ثم يسجل المصنع في MiddlewarePipeline مرة واحدة أثناء التهيئة. بعد ذلك تمر عمليات النشر عبر سلسلة الوسائط وفق مراحل EventBus.

### 17.2 تحليل نتيجة قبول غير متزامن

عند إرجاع AcceptedQueued، يجب أن يظهر في التشخيص أن الحدث قُبل في الطابور، مع عدم احتسابه تسليماً نهائياً. وتحتاج نتيجة تنفيذ المستهلك اللاحقة إلى إشارة من مالك callback أو مسار إكمال المهمة.

### 17.3 تحليل حدث محفوظ

عند إرجاع Stored، يجب أن تظهر حقيقة التخزين الدائم كإشارة مستقلة عن التسليم. لا يجوز اعتبار التخزين تأكيداً على وصول الحدث إلى مستهلك.

### 17.4 تحليل فشل مستهلك

عند إرجاع ListenerFailed أو فشل ظاهر في EventResult، يجب تسجيل فشل المسار مع المحافظة على تفاصيل النتيجة الأصلية وفق سياسات التنقيح. لا يجوز للمحوّل إعادة المحاولة أو إعادة تنفيذ المستمع.

## 18. معايير القبول النهائية

يعد العقد المستهدف لهذا الملف مستوفى عندما تتحقق الشروط التالية:

- واجهة عامة صغيرة وواضحة ومطابقة لعقد EventMiddleware.
- إمكانية تركيب المصنع مباشرة في EventMiddlewarePipeline.
- هوية Middleware ومرحلتها وصلاحياتها محددة عند التسجيل.
- استدعاء Next مرة واحدة دون قطع أو تكرار.
- إعادة EventResult دون تغيير.
- مقاييس صحيحة تفصل بين المحاولة والقبول والتخزين والتسليم والفشل.
- قياس زمني رتيب بوحدة موحدة وتوزيع قابل للتحليل.
- عدم الخلط بين القبول غير المتزامن والتسليم النهائي.
- عدم قراءة Payload أو كشف بيانات الحدث الحساسة.
- احترام DataClassification وCapabilities.
- سلامة التزامن وعدم الاحتفاظ بمراجع منتهية الصلاحية.
- عدم تنفيذ I/O أو عمل غير محدود في مسار النشر.
- فشل التشخيص لا يعطل EventBus.
- عدم تكرار مسؤوليات EventMetrics أو EventBusTraceAdapter.
- وجود اختبارات عقد وتكامل وأداء وأمان وتغليف مسجلة ومنفذة.
- صحة التثبيت والاستهلاك من مشروع خارجي.
- عدم إدخال اعتماد دائري بين الأنظمة المالكة.

## 19. الملفات والعقود المرجعية

يجب قراءة هذا الملف وفهمه مع العقود التالية، لأنها تحدد الواجهات والملكية التي يعتمد عليها:

### LoggingDiagnostics

- \`Levels/Level_1_Foundation/LoggingDiagnostics/README.md\`
- \`Levels/Level_1_Foundation/LoggingDiagnostics/CMakeLists.txt\`
- \`Levels/Level_1_Foundation/LoggingDiagnostics/include/GPlatform/Diagnostics/Core/DiagnosticsApi.hpp\`
- \`Levels/Level_1_Foundation/LoggingDiagnostics/include/GPlatform/Diagnostics/Integrations.hpp\`
- \`Levels/Level_1_Foundation/LoggingDiagnostics/integrations/EventsDiagnosticsAdapter.cpp\`

### EventBus

- \`Levels/Level_1_Foundation/EventBus/README.md\`
- \`Levels/Level_1_Foundation/EventBus/CMakeLists.txt\`
- \`Levels/Level_1_Foundation/EventBus/include/GPlatform/Events/EventBus.hpp\`
- \`Levels/Level_1_Foundation/EventBus/include/GPlatform/Events/EventMiddleware.hpp\`
- \`Levels/Level_1_Foundation/EventBus/include/GPlatform/Events/EventMiddlewarePipeline.hpp\`
- \`Levels/Level_1_Foundation/EventBus/include/GPlatform/Events/EventResult.hpp\`
- \`Levels/Level_1_Foundation/EventBus/include/GPlatform/Events/EventContext.hpp\`
- \`Levels/Level_1_Foundation/EventBus/include/GPlatform/Events/EventMetrics.hpp\`
- \`Levels/Level_1_Foundation/EventBus/src/EventMiddlewarePipeline.cpp\`
- \`Levels/Level_1_Foundation/EventBus/include/GPlatform/Events/detail/EventBusCore.hpp\`

### TracingProfiling والملكية

- \`Levels/Level_1_Foundation/TracingProfiling/include/GPlatform/Diagnostics/Adapters/EventBusTraceAdapter.hpp\`
- \`Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md\`
- \`Levels/TEST_OWNERSHIP.md\`
- \`.gplatform-agent/03_ARCHITECTURE_AND_ENGINEERING_STANDARDS.md\`

هذه المراجع ليست قائمة اعتماديات يجب تضمينها كلها في الواجهة العامة؛ إنها خريطة للعقود التي يجب احترامها عند تنفيذ التكامل أو تغييره.

---

**الخلاصة المعمارية:** EventBusDiagnosticsAdapter هو مراقب Middleware خفيف يترجم نتائج مرور الأحداث إلى إشارات تشخيصية موثوقة. قيمته ليست في التدخل في الناقل، بل في جعل أداءه ونتائجه قابلين للقياس دون تغيير معنى الحدث أو نتيجة تسليمه أو حدود ملكية الأنظمة أو ضمانات الخصوصية.
