# AndroidShaderCompilerWindow — المواصفة الإنتاجية وعقد الواجهة

> **نوع الوثيقة:** عقد معماري وسلوكي مستهدف. تصف هذه الوثيقة ما يجب أن تكون عليه نافذة Android Shader Compiler وما يجب أن تضمنه، ولا تعتبر وصفاً للحالة المنفذة حالياً أو دليلاً على اجتياز الاختبارات. لا يُستنتج اكتمال أي وظيفة من وجود تصريح C++ أو نافذة مرئية أو عملية انتهت برمز خروج صفري.

## 1. الغاية والنتيجة المطلوبة

يجب أن تكون \`AndroidShaderCompilerWindow\` نافذة أدوات احترافية داخل EditorUI تتيح للمستخدم إعداد وتشغيل ومراقبة مسارات تجهيز Shader الخاصة بمنصة Android، وفهم نتائجها بدقة، مع الحفاظ على الفصل بين:

1. تجهيز وترجمة الأصول على جهاز البناء (Host-side cooking).
2. التحقق من ملفات Shader والـ metadata والـ interfaces.
3. تعبئة artifacts ضمن حزمة Android.
4. إنشاء Shader Modules وPrograms وPipelines والتحقق منها على جهاز Android الفعلي (Runtime/device-side).

النافذة واجهة تنسيق ومراقبة، وليست Shader Compiler ولا Renderer ولا Android Exporter. يجب أن تطلب العمليات من خدمات Level 2 المعلنة، وأن تعرض نتائجها كما صدرت من تلك الخدمات بعد التحقق منها. لا يجوز أن تنفذ قواعد الترجمة أو التحقق الدلالي أو إنشاء pipeline داخل عناصر Win32.

النتيجة المستهدفة هي أن يتمكن المستخدم من اختيار backend وملف manifest وسياسة toolchain ومجلدات المخرجات، ثم تشغيل عملية قابلة للتتبع والإلغاء، ورؤية سجل موثوق ونتيجة مفصلة تميز بين ما ثبت على Host وما لم يثبت إلا على جهاز Android.

## 2. موضع النافذة ضمن معمارية GPlatform

### 2.1 ملكية المستويات

| المستوى / المكوّن | المسؤولية |
|---|---|
| Level 10 — EditorUI | عرض الإعدادات والحالة والتقدم والتشخيص، استقبال تفاعل المستخدم، إرسال أوامر موثقة، وإدارة دورة حياة النافذة |
| Level 2 — AssetCooking / Android Shader Pipelines | اكتشاف المصادر والاعتماديات، اختيار variants، تشغيل الأدوات، compilation، validation، reflection، optimization، cache، manifest، وتقارير النتائج |
| Level 2 — Toolchain Resolver / Lock | حل الأدوات المطلوبة والتحقق من الإصدار والهوية والسلامة والتوافق مع Host |
| Level 2 — Build/Process Orchestration | تشغيل العملية، تمرير arguments بأمان، الإلغاء، التقاط stdout/stderr، حالة العملية، ونتيجة التنفيذ |
| Level 2 — Android Exporter | استهلاك artifacts المعتمدة وتعبئتها والتحقق من الحزمة |
| Level 5 — Shader System / Graphics Backends | ملكية Shader ABI وresource contracts وvariant compatibility وShader Modules وGLES Programs وGraphics/Compute Pipelines |
| Level 6 — Android Runtime | دورة حياة التطبيق والسياق الرسومي والسطح وإشعارات فقد/استعادة السياق |
| Android device / GPU driver | إثبات compile/link أو module/pipeline creation الفعلي وفق الـ API والبرنامج التشغيلي على الجهاز |

لا تنقل النافذة ملكية أي من هذه المكونات إلى Level 10. لا تستدعِ أدوات compiler منطقياً من واجهة المستخدم إلا عبر خدمة/عملية Level 2 موثقة. ولا تعتبر وجود NDK أو Vulkan SDK أو Android Studio دليلاً على توافق جهاز التشغيل.

### 2.2 الفصل بين Host وDevice

يجب أن تعرض الواجهة دائماً نوع الدليل:

- **Host preparation:** أدوات البناء الموجودة على جهاز المطور أنتجت artifacts وفق عقد backend.
- **Static validation:** اجتازت الملفات فحوص البنية والنسخة والـ target والـ hash والسياسات المحددة.
- **Reflection / ABI validation:** تطابقت واجهات الموارد مع schema المعتمد من Level 5.
- **Package validation:** ثبت وجود artifacts الصحيحة في حزمة Android المستهدفة.
- **Device runtime validation:** نفذ Renderer على جهاز فعلي عمليات API المطلوبة، مثل إنشاء Vulkan shader module/pipeline أو GLES compile/link، وأعاد نتائج موثقة.
- **Performance evidence:** قياسات warm-up وpipeline creation وcache hit ووقت الإطار على جهاز محدد.

لا يجوز ترقية حالة Host إلى Device، أو اعتبار نجاح ترجمة SPIR-V دليلاً على نجاح pipeline على GPU، أو اعتبار تجهيز GLSL ES دليلاً على compile/link بواسطة GLES driver.

## 3. عقد واجهة C++ العامة

يجب أن تبقى الواجهة العامة صغيرة ومستقرة، وأن تعلن فقط نقطة فتح النافذة دون كشف تفاصيل Win32 الداخلية أو حالة العملية أو عناصر التحكم.

التوقيع العام المستهدف:

\`\`\`cpp
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <Windows.h>
#include <filesystem>

namespace GPlatform::Editor
{
    // Opens or activates the modeless Android Shader Compiler tool window.
    // The window coordinates Level 2 host-side shader cooking and reports
    // host evidence separately from Android device/runtime evidence.
    void ShowAndroidShaderCompilerWindow(
        HWND owner,
        const std::filesystem::path& gplatformRoot,
        const std::filesystem::path& pythonExecutable);
}
\`\`\`

### 3.1 دلالات الدالة

- يجب أن يكون الاستدعاء آمناً من خيط واجهة المستخدم المعتمد فقط، أو أن يوجّه الطلب إلى ذلك الخيط بطريقة موثقة.
- يجب ألا يبدأ الاستدعاء عملية ترجمة تلقائياً؛ فتح النافذة لا يعني تنفيذ Build.
- يجب أن تكون النافذة Modeless حتى يستطيع المستخدم متابعة بقية EditorUI، مع احترام مالكها ونافذة التطبيق الأم.
- إذا كانت نافذة الأداة موجودة بالفعل، يجب تنشيطها أو إظهارها وفق سياسة واضحة بدلاً من إنشاء نوافذ متعارضة على الحالة نفسها.
- يجب التحقق من صلاحية owner ومن المسارات الأساسية قبل بدء أي عملية، مع عرض سبب الرفض.
- يجب ألا يتسرب أي استثناء C++ عبر حد واجهة المستخدم العام.
- يجب أن تكون مسؤولية تدمير الحالة والاشتراكات والعمليات والموارد محددة بوضوح عند إغلاق النافذة.

### 3.2 ما لا يجب أن يظهر في Header

لا يعرّف الملف العام:
- \`WindowState\` أو \`HWND\` لعناصر التحكم الداخلية.
- أسماء controls أو IDs أو Timer IDs.
- أنواع العمليات أو تفاصيل JSON أو parser.
- حقول cache أو report أو log.
- كائنات process أو threads أو callbacks.
- تفاصيل compiler flags أو command-line الخاصة بـ Vulkan/GLES.
- قواعد reflection أو Shader ABI أو pipeline creation.

تبقى هذه التفاصيل في التنفيذ أو في عقود خدمات مستقلة ومعلنة من مالكيها.

## 4. حالات الاستخدام الأساسية

يجب أن تغطي النافذة دورة العمل التالية:

1. فتح نافذة Shader Compiler من Android Tools دون تعطيل بقية الاستوديو.
2. اختيار backend المطلوب: Vulkan/SPIR-V أو OpenGL ES/GLSL ES، مع عرض وصف دقيق لحدود كل مسار.
3. اختيار Shader build manifest صالح ومعلن schema version.
4. اختيار output directory وcache directory وسياسة الاحتفاظ بالمخرجات.
5. اختيار Toolchain Lock أو profile معتمد، والتحقق من توافقه مع backend.
6. تحديد NDK/Vulkan toolchain فقط عندما تتطلبه pipeline المختارة، دون عرض مدخلات غير ذات صلة على أنها مطلوبة.
7. مراجعة ملخص الإعدادات قبل التشغيل.
8. بدء العملية وإظهار حالة Queued/Starting/Running/Finalizing.
9. متابعة تقدم حقيقي صادر من العملية أو orchestrator، وعدم اختلاق نسبة تقدم إذا لم يوفرها المصدر.
10. عرض stdout/stderr والرسائل المنظمة مع timestamps ومستوى الخطورة ومرجع shader/variant عند توفره.
11. إلغاء العملية وبيان هل توقف التنفيذ فعلياً، وهل بقيت مخرجات جزئية، وما الذي تم تنظيفه.
12. التحقق من report وartifacts بعد انتهاء العملية.
13. عرض ملخص النتيجة مع backend وtarget وcompiler identity وvalidation level وعدد artifacts وcache hits وduration والتحذيرات.
14. فتح مجلد النتائج أو سجل العملية بعد التحقق من وجوده.
15. إعادة تشغيل نفس الإعدادات أو حفظها كـ profile دون تخزين مسارات أو أسرار غير مناسبة.
16. الانتقال إلى أدوات Android Runtime/Device validation عند الحاجة، مع تمرير artifact/build identity لا مجرد نص حالة.

## 5. نموذج البيانات الذي تعرضه النافذة

يجب أن تكون النماذج المعروضة انعكاساً لنتائج الخدمات المالكة، لا نسخاً مستقلة من بيانات المجال.

### 5.1 إعدادات العملية

تتضمن، حسب backend:
- Backend ID وإصداره/نسخته المدعومة.
- Manifest path وschema version.
- Output directory.
- Cache directory وسياسة cache.
- Toolchain lock/profile ID.
- NDK root أو Vulkan SDK/tool resolver profile عند الحاجة.
- Build configuration: Debug/Development/Release.
- Target API / target environment.
- Shader ABI schema version.
- Variant selection أو build scope.
- خيارات validation وreflection وoptimization.
- سياسة debug metadata.
- سياسة الإلغاء والتنظيف.
- معرف العملية الفريد وBuild ID.

كل قيمة يجب أن تُعرض مع مصدرها: قيمة أدخلها المستخدم، قيمة مشتقة من المشروع، قيمة قُرئت من lock، أو قيمة أعادتها الخدمة.

### 5.2 نتيجة كل Artifact

ينبغي أن تكون نتيجة artifact قابلة للفحص وتشمل، عند توافرها:
- Shader ID وVariant ID وStage وEntry Point.
- Backend وtarget environment وsource language/profile.
- Source hash وtransitive dependency hashes.
- Compiler ID/version/revision/hash.
- Compiler arguments المسموح بعرضها بعد تنقية المسارات الحساسة.
- Validation tools وإصداراتها ونتائجها.
- Reflection summary وShader ABI compatibility.
- Artifact path وsize وcontent hash.
- Cache hit/miss وسبب إعادة البناء.
- Warnings/errors المرتبطة بالـ source أو variant.
- Build ID وreport schema version.

لا تعرض قيمة غير موجودة في التقرير كقيمة صفرية مضللة؛ استخدم Unknown/Not reported/Not applicable وفق المعنى.

### 5.3 نتيجة العملية

يجب أن تميز النتيجة بين:
- Succeeded — جميع شروط نجاح backend المحدد تحققت وتم التحقق من التقرير والمخرجات.
- SucceededWithWarnings — نجحت الشروط المطلوبة مع تحذيرات معلنة.
- Failed — فشل شرط مطلوب أو تعذر إثبات النتيجة.
- Cancelled — تأكد توقف العملية وفق عقد الإلغاء.
- TimedOut — انتهت المهلة ولم يثبت اكتمال العملية.
- Interrupted — انقطعت العملية أو التطبيق دون نتيجة نهائية موثوقة.
- InvalidReport — التقرير مفقود أو تالف أو غير متوافق أو لا يطابق العملية.
- StaleResult — التقرير أو artifact لا يخص Build ID الحالي.
- RuntimePending — تجهيز Host اكتمل لكن إثبات الجهاز لم يحدث بعد.
- RuntimeFailed — فشل اختبار الجهاز المعلن.

لا يجوز اختزال هذه الحالات إلى Success/Failed فقط إذا كان ذلك يخفي دليلاً مهماً.

## 6. عقد backend: Vulkan / SPIR-V

يجب أن تشرح الواجهة أن مسار Vulkan هو مسار تجهيز Host-side AOT ينتج SPIR-V صالحاً للـ target المعلن وفق أدوات وسياسات مثبتة.

المراحل التي ينبغي إظهارها عندما تدعمها pipeline:
1. قراءة manifest والتحقق من schema.
2. حل shader sources وincludes والاعتماديات.
3. بناء variant plan.
4. حل compiler والـ validator والـ optimizer من Toolchain Lock.
5. التحقق من compiler identity/version/integrity.
6. تشغيل compiler مثل glslc أو DXC وفق إعداد المشروع.
7. التحقق من SPIR-V structure/header/target.
8. تنفيذ spirv-val أو validator المعتمد.
9. استخراج reflection.
10. مقارنة reflection مع Shader ABI schema المملوك من Level 5.
11. تطبيق optimization profile مثبت.
12. إعادة validation بعد optimization.
13. حساب hashes والتحقق من سلامة artifact.
14. إنشاء manifest نهائي يربط كل artifact بمدخلاته وإصدارات أدواته.

### 6.1 شروط قبول Vulkan على Host

لا تعرض حالة Host-validated إلا عند تحقق جميع الشروط المطلوبة من policy:
- report schema معروف ومدعوم.
- status يطابق النجاح الموثق للـ Vulkan pipeline.
- target environment مطابق للإعدادات.
- compiler identity/version موثقان.
- validation level يثبت أن SPIR-V validator نفذ بنجاح.
- artifacts غير فارغة، موجودة، قابلة للقراءة، وأحجامها ضمن الحدود.
- hashes المحسوبة تطابق القيم في التقرير.
- artifact list متطابقة بين التقرير ومخرجات العملية.
- reflection/ABI validation مكتمل إذا كان إلزامياً في policy.
- Build ID وmanifest input identity يطابقان العملية الحالية.
- لا توجد أخطاء حاسمة أو mismatch مخفي.

نجاح هذه الشروط لا يعني إنشاء \`VkShaderModule\` أو Graphics/Compute Pipeline على جهاز Android، ولا يثبت توافق كل GPU/driver. يجب أن تعرض الواجهة هذه الحدود صراحة.

## 7. عقد backend: OpenGL ES 3.0 / GLSL ES

مسار GLES يجب أن يميز بين تجهيز المصدر على Host وبين compilation/link الذي ينفذه GLES driver ضمن Runtime.

مراحل Host الممكنة:
1. قراءة manifest والتحقق من schema.
2. حل GLSL ES sources والـ includes المسموحة.
3. تحديد version/profile وrequired extensions.
4. فحص source policy والقيود الساكنة.
5. التحقق من source encoding والحجم والـ line endings.
6. التحقق من عدم وجود include/path traversal.
7. إنشاء source artifacts وmetadata وhashes.
8. إنشاء report يصرح بوضوح أن driver compilation/link مطلوب في Runtime.

### 7.1 شروط قبول GLES على Host

يمكن للنافذة عرض **Source Prepared** فقط عندما:
- التقرير صحيح ومطابق لـ Build ID الحالي.
- backend وtarget يطابقان OpenGL ES 3.0 / GLSL ES أو target محدداً بوضوح.
- validation level يصف الفحوص المنفذة فعلاً مثل source-policy-only.
- التقرير يعلن صراحة أن runtime compilation required.
- artifacts المصدرية موجودة ومطابقة للـ hashes.
- source schema/manifest صالح.
- لم يحدث ادعاء compile/link لم ينفذه Host.

لا يجوز تسمية هذه النتيجة Compiled أو Linked أو Runtime Ready. يجب أن تعرض النافذة عبارة واضحة تفيد بأن \`glCompileShader\` و\`glLinkProgram\` وقراءة driver info logs يجب أن تتم في GLES context صالح على جهاز Android أو بيئة Runtime معتمدة.

## 8. تقرير النتائج: عقد موثوق وقابل للتطور

يجب أن يعتمد التنفيذ على JSON parser حقيقي ومكتبة موثوقة أو parser معتمد في المشروع، لا على التقاط حقول JSON بتعبيرات Regex أو البحث النصي غير البنيوي.

يجب أن يحتوي التقرير على الأقل على:
- \`schemaVersion\`.
- \`buildId\` و\`operationId\`.
- \`backend\` و\`targetEnvironment\`.
- \`status\` و\`validationLevel\`.
- \`runtimeCompilationRequired\` أو ما يعادلها بدلالة صريحة.
- \`compiler\` و\`toolchain\` identity.
- \`artifacts[]\` مع path/size/hash/metadata.
- \`diagnostics[]\` مع code/severity/message/source location.
- \`cache\` metrics.
- \`timing\` ومرحلة التنفيذ.
- \`inputManifestHash\` وShader ABI version عند انطباقهما.
- provenance ومعلومات reproducibility المناسبة.

### 8.1 قواعد قبول التقرير

- رفض schema غير المدعوم أو الحقول الإلزامية المفقودة.
- رفض status غير المعروف أو غير المتوافق مع backend.
- رفض report أكبر من حد معلن، ورفض الملفات غير القابلة للقراءة.
- التحقق من أن report path داخل output root المعتمد.
- رفض المسارات المطلقة غير المسموح بها أو المسارات التي تخرج من مجلد المخرجات عند قراءة artifacts.
- منع path traversal وsymlink escape وفق سياسة filesystem واضحة.
- التحقق من أن التقرير جديد وينتمي إلى operation/build الحاليين.
- عدم قبول report قديم متبقٍ من عملية سابقة.
- التحقق من hashes من محتوى الملفات، لا من الحقول النصية وحدها.
- عدم تفسير غياب التحذيرات على أنه عدم وجودها ما لم يؤكد التقرير اكتمال جمع diagnostics.
- الحفاظ على report الخام للتشخيص مع تنقية ما لا يجوز عرضه أو تسجيله.
- تسجيل سبب الرفض ورمز تشخيص ثابت.

يجب كتابة report وartifact manifest بصورة ذرية قدر الإمكان: ملف مؤقت فريد للعملية، flush/close، ثم atomic replace ضمن حدود filesystem. لا تشارك عمليتان report path نفسه.

## 9. تشغيل العمليات وإدارة الخيوط

### 9.1 عدم حجب UI thread

يجب ألا تنفذ النافذة compiler أو validator أو filesystem scan ثقيل أو انتظار process exit على UI thread. يبدأ العمل عبر Process/Build Orchestrator مع callbacks أو events آمنة تعود إلى UI thread.

يجب أن تقتصر أعمال UI thread على:
- قراءة عناصر التحكم والتحقق السريع من اكتمال المدخلات.
- إرسال أمر بدء/إلغاء.
- تحديث نموذج العرض من رسائل منظمة.
- تحديث عناصر التحكم ورسم الحالة.
- إدارة التركيز ودورة حياة النافذة.

### 9.2 عقد العملية

لكل عملية:
- Operation ID فريد.
- Build ID فريد أو ثابت بحسب عقد إعادة الإنتاج.
- Snapshot غير قابل للتغير من إعدادات التشغيل.
- working directory معروف ومتحقق منه.
- executable وarguments منفصلة؛ لا يتم تركيب shell command من نصوص المستخدم.
- stdout/stderr capture مع حدود للذاكرة وحفظ مستمر للسجل.
- exit code وtermination reason.
- cancellation token/handle.
- وقت بدء وانتهاء ومدة.
- report path فريد.
- حالة نهائية لا تتغير بعد اعتمادها.
- نتيجة موثقة يمكن عرضها حتى بعد إغلاق النافذة إن كانت الخدمة تدعم استمرار العملية.

لا يجوز تعديل إعدادات العملية الجارية بأثر رجعي. أي تغيير في controls أثناء التنفيذ إما يعطلها أو يطبق على العملية التالية فقط.

### 9.3 الإلغاء والمهلات

يجب أن يكون الإلغاء تعاونياً أولاً إذا كانت pipeline تدعم ذلك، ثم تصعيداً مضبوطاً إلى إنهاء process tree عند تجاوز مهلة الإلغاء. يجب التحقق من توقف العملية وأبنائها قبل إعلان Cancelled.

عند الإلغاء:
- لا تعرض Success حتى لو وُجد report جزئي.
- تميز بين الملفات المكتملة والجزئية.
- تنظف الملفات المؤقتة التي تملكها العملية فقط.
- لا تحذف cache صالحاً أو ملفات مستخدم خارج output root.
- تحتفظ بالسجل والتقرير الجزئي لأغراض التشخيص وفق سياسة واضحة.
- تعرض إن كان cleanup قد فشل أو كانت هناك عملية فرعية ما زالت نشطة.

### 9.4 إغلاق النافذة

يجب تحديد سياسة صريحة: إما أن يستمر العمل في خدمة مملوكة للتطبيق ويظل قابلاً للمراقبة، أو يطلب الإغلاق إلغاء العملية ويعرض الحالة. لا يجوز تحرير WindowState أو process handle أو callbacks بينما ما زالت عملية أو رسالة متأخرة تشير إليها.

يجب تنظيف:
- timers/subscriptions/event handlers.
- process handles وpipes.
- callbacks/weak references.
- عناصر التحكم والـ HWND.
- الملفات المؤقتة المملوكة للعملية.
- أي موارد COM أو shell dialog تم تخصيصها.

يجب أن تكون معالجة WM_DESTROY/WM_NCDESTROY آمنة، وأن تمنع use-after-free والرسائل المتأخرة إلى HWND انتهى عمره.

## 10. إدارة النوافذ وتعدد النسخ

يجب أن تحدد سياسة واحدة واضحة لتعدد النوافذ:
- نافذة واحدة لكل Editor application instance مع إعادة تنشيطها عند تكرار الطلب؛ أو
- نافذة لكل مشروع/Build context مع مفاتيح هوية مستقرة.

لا يجوز استخدام حالة عامة غير محمية تجعل نافذة مشروع تتصرف وفق root أو Python executable لنافذة أخرى. إذا دعمت عدة نوافذ، يجب عزل WindowState وoperation IDs وlogs وreport paths والـ subscriptions لكل نافذة.

يجب أن تتحقق النافذة من أن owner لا يزال صالحاً، وأن تحترم ترتيب Z-order والتركيز، وألا تنشئ نافذة يتيمة بعد إغلاق التطبيق.

## 11. تجربة المستخدم وسلوك عناصر التحكم

يجب أن تكون الواجهة قابلة للاستخدام على أحجام النوافذ المدعومة، مع ترتيب واضح:
- اختيار Backend ووصفه وحدود الإثبات.
- مدخل Manifest مع Browse والتحقق من schema.
- Output وCache paths مع تحقق صلاحيات القراءة/الكتابة والمساحة عند الإمكان.
- Toolchain profile/lock مع عرض الإصدار وحالة المطابقة.
- مدخل NDK أو SDK عند الحاجة فقط.
- خيارات Validation/Reflection/Optimization مع شرح أثرها.
- ملخص preflight قبل التشغيل.
- زر Build/Prepare واضح الدلالة وفق backend.
- زر Cancel لا يتاح إلا عندما تكون العملية قابلة للإلغاء.
- Status panel للحالة والمرحلة الحالية.
- Diagnostics/log view مع البحث والتصفية والنسخ.
- Artifact summary مع فتح موقع الملف بعد التحقق.
- رابط/إجراء للانتقال إلى Runtime validation عند توفر integration فعلي.

### 11.1 حالات الواجهة

كل عنصر ذي صلة يجب أن يغطي:
- Empty / Not configured.
- Loading / Discovering.
- Ready / Valid.
- Invalid input.
- Toolchain missing.
- Version mismatch.
- Permission denied.
- Starting.
- Running.
- Cancelling.
- Finalizing.
- Succeeded.
- Succeeded with warnings.
- Failed.
- Cancelled.
- Timed out.
- Interrupted.
- Invalid/stale report.
- Runtime pending.
- Runtime passed/failed عندما يأتي الدليل من خدمة Runtime موثوقة.

لا تعتمد على اللون وحده. استخدم نصاً وأيقونة وحالة دلالية، مع رسائل تشرح الخطوة التالية.

### 11.2 الوصول والتوطين

- دعم التنقل بلوحة المفاتيح وترتيب Tab منطقي.
- تسميات واضحة لكل control وسبب تعطيل الأوامر.
- تباين مناسب وعدم الاعتماد على اللون وحده.
- دعم DPI scaling وأحجام الخطوط.
- نصوص قابلة للتوطين وعدم تثبيت الرسائل في منطق العملية.
- دعم العربية واتجاه RTL واللغات LTR دون كسر المسارات والمعرفات التقنية.
- عدم فقد قيمة المستخدم أو التركيز عند وصول log event أو تحديث status.
- دعم نسخ diagnostics دون نسخ أسرار أو بيانات اعتماد.

## 12. الأمن وسلامة الملفات

تتعامل النافذة مع مسارات وأدوات تنفيذية وملفات مشروع قد تكون غير موثوقة؛ لذلك يجب:
- استخدام process API بتمرير executable وargument vector، لا shell interpolation.
- التحقق من المسارات بعد canonicalization وفق سياسة المشروع.
- منع path traversal في manifest وincludes وartifact paths.
- منع الكتابة خارج output/cache roots المصرح بها.
- عدم تشغيل compiler من مجلد غير موثوق دون تحقق toolchain.
- عدم قبول symlink يخرج عن الجذر المسموح.
- وضع حدود لحجم manifest/report/log/source/artifact.
- حماية الواجهة من log flooding أو أسطر طويلة أو UTF-8 غير صالح.
- تنقية terminal/control sequences قبل العرض.
- عدم تسجيل tokens أو environment secrets أو مفاتيح التوقيع.
- عدم حذف ملفات المستخدم عند cleanup.
- استخدام أسماء ملفات مؤقتة فريدة وتجنب race/symlink attacks.
- التحقق من أن executable الذي تم حله هو ذاته الذي تم فحصه قبل التشغيل، قدر الإمكان.
- عدم تحميل أي artifact إلى Runtime دون تحقق من manifest/hash/ABI.

## 13. السجلات والتشخيص

يجب أن توفر النافذة سجل عملية منظمًا وقابلاً للتصدير بعد التنقية، لا مجرد نص متراكم غير محدود.

كل diagnostic ينبغي أن يحمل، إذا توفر:
- timestamp وseverity.
- stable diagnostic code.
- operation/build ID.
- shader/variant/stage.
- source file/line/column.
- pipeline phase.
- tool identity.
- backend/target.
- رسالة مفهومة وإجراء مقترح.
- correlation ID لربطه بسجل Level 2 أو Runtime.

يجب وضع حدود لحجم السجل في الذاكرة، مع كتابة streaming إلى ملف، وإتاحة البحث والتصفية والانتقال إلى أول/آخر خطأ. يجب ألا يؤدي تدفق سجلات كثيف إلى تجميد UI أو فقد رسائل خطيرة.

## 14. الأداء والاستجابة

الأهداف يجب أن تكون قابلة للقياس على أجهزة مرجعية موثقة. على الأقل:
- لا تنتظر الواجهة انتهاء compiler.
- لا تعيد قراءة report أو log كامل في كل timer tick.
- لا تعيد بناء عناصر الواجهة لكل سطر log.
- تحدّث الحالة على دفعات محدودة المعدل مع عدم إسقاط diagnostics الحرجة.
- استخدم virtualized log view عند الحاجة.
- ضع حدوداً لعدد وحجم السجلات المعروضة.
- قس زمن فتح النافذة، وزمن بدء العملية، وزمن ظهور أول diagnostic، وتأخر إلغاء العملية.
- اختبر مشروعاً صغيراً ومتوسطاً وكبيراً وكثيف variants.
- قس استهلاك الذاكرة أثناء عمليات طويلة وتأكد من عدم وجود نمو غير محدود.

لا تعرض نسبة تقدم تقديرية. إذا كانت pipeline لا توفر progress events، اعرض المرحلة الحالية ومدة التشغيل فقط.

## 15. التكامل مع Android Runtime وLevel 5

يجب أن تتيح النافذة مساراً واضحاً لربط Host artifacts بالاختبار الفعلي:
- تسليم Build ID وmanifest/artifact identity إلى Android deployment أو runtime validation service.
- تحديد الجهاز وAPI level وGPU vendor/renderer/driver وGLES/Vulkan capabilities من مصدر Runtime.
- التحقق من توافق target والـ required features قبل محاولة التشغيل.
- تنفيذ Vulkan module/pipeline creation أو GLES compile/link داخل السياق الرسومي الصحيح وبخيط/جدولة يملكها Renderer.
- إعادة diagnostics الأصلية من driver مع Shader ID وvariant.
- قياس pipeline creation/warm-up عند دعم ذلك.
- حفظ نتيجة الجهاز منفصلة عن Host report.
- عدم تعديل Host report لإضافة نجاح Runtime غير صادر من المصدر المالك.
- إظهار تاريخ الجهاز والـ driver/build identity حتى لا تختلط نتائج جهازين أو إصدارين.

إذا لم تكن خدمة Runtime validation متصلة، يجب أن تعرض النافذة Runtime Pending أو Not Connected، لا Ready أو Passed.

## 16. التكامل مع AssetCooking وAndroid Exporter

- تعتمد النافذة على manifests والعقود التي تصدرها Level 2.
- لا تنشئ shader metadata موازية أو cache خاصاً بالواجهة.
- لا تعيد تشغيل نفس compilation logic داخل EditorUI.
- تمرر artifacts المعتمدة إلى Android Exporter عبر API معلن.
- يتحقق Exporter من build identity وhashes وABI compatibility قبل packaging.
- تُعرض نتيجة packaging منفصلة عن نتيجة shader preparation.
- يجب أن تكون العملية قابلة للتكرار دون الاعتماد على ترتيب ملفات عرضي أو مسارات مطور محلية.
- يجب أن تكون تغييرات schema versioned مع migration/compatibility policy.

## 17. الاختبارات المطلوبة ومعايير الإثبات

وجود test file أو test name لا يثبت نجاح الاختبار. يجب تشغيل الاختبارات وتسجيل البيئة والنتائج الفعلية. ينبغي فصل الاختبارات التالية:

### 17.1 Unit Tests

- التحقق من mapping بين backend وحالة UI ونص النتيجة.
- report schema validation لكل backend.
- رفض الحقول الإلزامية المفقودة والقيم غير المعروفة.
- رفض stale Build ID وOperation ID.
- artifact path canonicalization وpath traversal.
- hash/size verification.
- mapping للـ validation levels.
- تنقية diagnostics وUTF-8 وcontrol characters.
- حدود report/log sizes.
- قواعد تمكين وتعطيل controls وفق state machine.
- عدم ترقية Host evidence إلى Runtime evidence.

### 17.2 Process / Integration Tests

- تشغيل pipeline Vulkan حقيقية على corpus shaders معلن.
- تشغيل GLES source preparation الحقيقية على corpus GLSL ES.
- تمرير paths بمسافات وأحرف Unicode.
- executable مفقود أو غير قابل للتنفيذ.
- compiler version mismatch وlock mismatch.
- فشل compiler أو validator أو reflection أو optimizer.
- exit code صفر مع report مفقود.
- exit code غير صفري مع report قديم موجود.
- report تالف أو schema غير مدعوم.
- artifacts مفقودة أو معدلة بعد التقرير.
- output/cache permissions failure.
- تشغيل عمليتين مستقلتين بمجلدي output مختلفين.
- إعادة التشغيل مع cache hit وcache corruption وcache invalidation.
- التحقق من أن نتيجة كل backend تطابق عقده.

### 17.3 Cancellation / Failure Recovery Tests

- إلغاء قبل بدء العملية.
- إلغاء أثناء compiler.
- إلغاء أثناء validator/optimizer.
- عملية فرعية تتأخر في الإغلاق.
- انتهاء المهلة وتصعيد الإنهاء.
- إغلاق النافذة أثناء التشغيل وفق سياسة الاستمرار/الإلغاء.
- إغلاق التطبيق أثناء العملية.
- crash ثم إعادة فتح التطبيق واكتشاف العملية المنقطعة.
- منع اعتماد report جزئي على أنه نجاح.
- cleanup failure مع الإبلاغ الدقيق عن الملفات المتبقية.

### 17.4 Concurrency / Lifecycle Tests

- فتح النافذة أكثر من مرة.
- تشغيل عدة عمليات على contexts مستقلة.
- إغلاق نافذة مع وصول callback متأخر.
- تبديل المشروع أو root أثناء عملية قائمة.
- إعادة فتح النافذة بعد انتهاء العملية.
- إغلاق owner قبل النافذة.
- وصول diagnostics بالتزامن مع الإلغاء.
- عدم وجود data race أو use-after-free أو double close.
- عدم مشاركة report/log paths بين عمليات متزامنة.

### 17.5 Runtime / Device Tests

- Vulkan SPIR-V module creation على أجهزة/Drivers معلنة.
- Graphics/Compute pipeline creation حيث ينطبق.
- GLES shader compile وprogram link على GLES context صالح.
- جمع info logs من driver عند النجاح والفشل.
- التحقق من variants على حدود capabilities.
- فقد/استعادة surface أو context.
- قياس warm-up وpipeline creation.
- التحقق من أن Host success لا يمرر Runtime acceptance تلقائياً.

### 17.6 Security / UX / Accessibility Tests

- manifest paths خبيثة وinclude traversal.
- symlink escape وملفات ضخمة وlogs خبيثة.
- عدم تنفيذ shell injection من paths أو arguments.
- عدم تسريب الأسرار إلى logs أو report أو UI.
- keyboard-only workflow.
- DPI scaling وأحجام نافذة مختلفة.
- حالات empty/loading/error/cancelled.
- قراءة النصوص بواسطة accessibility APIs المتاحة.
- اختبار RTL/LTR والتوطين.

### 17.7 معايير القبول

لا تقبل النافذة إنتاجياً حتى:
1. تتصل بخدمة Level 2 الحقيقية بعقد معلن.
2. لا تحجب UI thread أثناء أي عمل ثقيل.
3. تميز Vulkan host validation عن runtime pipeline acceptance.
4. تميز GLES source preparation عن driver compile/link.
5. تتحقق من report schema وBuild ID وhashes ومخرجات الملفات.
6. لا تقبل تقريراً قديماً أو جزئياً أو غير متوافق.
7. تدير cancellation وwindow lifecycle دون تسرب أو وصول إلى كائنات مدمرة.
8. تدعم تعدد العمليات وفق عزل واضح.
9. تعرض diagnostics قابلة للتتبع دون تجميد.
10. تحترم صلاحيات الملفات وحدود الأمان.
11. تنجح الاختبارات ذات الصلة بنتائج فعلية موثقة.
12. يكون البناء والتغليف والتكامل موثقاً وقابلاً لإعادة الإنتاج.

## 18. متطلبات البناء والتغليف

يجب أن:
- يدرج CMake ملف التنفيذ ضمن هدف EditorUI الصحيح.
- يصدّر public include path الذي يحتوي هذا header وفق سياسة تثبيت GPlatform.
- يربط Win32 system libraries المطلوبة صراحة، مثل Common Dialogs وShell/COM APIs إذا استعملها التنفيذ، دون الاعتماد على ربط عرضي.
- يحدد C++ standard والـ Windows SDK minimum بوضوح.
- لا يجعل Android NDK runtime libraries أو أدوات Host compiler اعتماداً غير مناسب لواجهة Windows.
- يفصل الاختبارات عن target الإنتاج.
- يدعم build configuration المعلن ويكشف dependencies المفقودة برسائل مفهومة.
- لا يضيف workflow تلقائياً أو يغير سياسة تشغيل GitHub Actions.

## 19. التوافق وتطور العقود

- يجب versioning لتقرير Shader Compiler وmanifest وShader ABI.
- يجب رفض schema غير المدعوم برسالة صريحة، أو تنفيذ migration موثقة ومختبرة.
- لا تكسر public function signature دون مراجعة جميع callers وعقد التوافق.
- يجب أن تكون backend IDs مستقرة وغير مرتبطة بترتيب عناصر ComboBox.
- لا تستخدم نصوص UI كمعرفات backend أو status.
- يجب أن تتعامل النافذة مع حقول مستقبلية غير معروفة وفق سياسة schema، دون تجاهل الحقول الحرجة.
- أي تغيير في report fields أو semantics يجب أن يرافقه تحديث للاختبارات والوثائق والتكامل.

## 20. حدود المسؤولية المحظورة

لا يجوز للنافذة:
- تنفيذ compiler أو validator أو optimizer داخل UI thread.
- اعتبار exit code وحده نجاحاً.
- قبول report قديم أو artifact غير مطابق.
- استنتاج صحة Shader من عدد الملفات فقط.
- اعتبار SPIR-V validation نجاحاً على GPU.
- اعتبار GLSL ES source preparation compile/link.
- إنشاء shader modules أو pipelines بنفسها خارج Renderer/Level 5.
- تعديل Shader ABI أو توليد reflection contract بديل.
- إدارة cache مستقلة عن Level 2.
- تعبئة artifacts أو تغيير Android package مباشرة خارج Exporter.
- حفظ أسرار أو مفاتيح توقيع أو tokens.
- عرض نجاح قبل التحقق من المخرجات.
- مشاركة حالة نافذة أو report بين مشاريع/عمليات مختلفة دون هوية صريحة.

## 21. قائمة مراجعة تنفيذية

قبل اعتماد أي تغيير متعلق بهذه النافذة، يجب مراجعة:
- [ ] public header signature والـ namespace والـ includes.
- [ ] callers وفتح النافذة من Android Tools.
- [ ] ملكية Level 2 لكل عملية ومصدر البيانات.
- [ ] backend contracts وhost/runtime evidence.
- [ ] report schema/version/operation identity.
- [ ] process arguments وworking directory وenvironment.
- [ ] output/cache isolation وatomic report handling.
- [ ] cancellation وprocess-tree termination.
- [ ] callbacks/timers/window destruction safety.
- [ ] diagnostics bounds and redaction.
- [ ] keyboard/DPI/RTL/accessibility.
- [ ] CMake compile/link/install/package integration.
- [ ] Unit/Integration/Concurrency/Stress/FailureRecovery/Security tests.
- [ ] سجل النتائج الفعلية وما لم يتم اختباره.

## 22. مراجع التكامل داخل المشروع

تُقرأ هذه الوثيقة مع العقود الفعلية التالية عند تنفيذ العمل:
- \`Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/README.md\` — عقد EditorUI وحدود الملكية وتجربة المستخدم والاختبارات.
- \`Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/include/GPlatform/Editor/AndroidShaderCompilerWindow.hpp\` — نقطة الدخول العامة للنافذة.
- \`Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/AndroidShaderCompilerWindow.cpp\` — تنفيذ النافذة ودورة حياة controls/process.
- \`Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/src/AndroidPerformanceWindow.cpp\` — نقطة الوصول من Android Tools.
- \`Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/CMakeLists.txt\` — إدراج المصدر والاعتماديات العامة.
- \`Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/\` — ملكية pipelines وmanifests وتقارير تجهيز Shader.
- \`Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/python/\` — أدوات Host-side ذات الصلة بمسارات Android.
- \`Levels/Level_5_Rendering/ \` — Shader System وRenderer وواجهات Vulkan/GLES؛ يجب تأكيد المسارات الفعلية في شجرة المستودع قبل ربطها.
- \`Levels/Level_6_Runtime/ \` — دورة حياة Android Runtime والسياق الرسومي؛ يجب تأكيد المسارات الفعلية في شجرة المستودع قبل ربطها.

هذه القائمة خريطة مسؤوليات وليست ادعاءً بأن كل مسار فرعي أعلاه قد تمت مراجعته في هذا التغيير. يجب على المطور التحقق من المسارات الفعلية وأسماء الخدمات والعقود قبل تنفيذ أي تكامل.

---

**معيار النجاح النهائي:** نافذة موثوقة لا تترجم Shader بنفسها، بل تنسق pipeline الحقيقية وتعرض ما ثبت فعلاً، وتحافظ على الفصل الصارم بين إعدادات Host ونتائج Runtime، وتدير العملية والملفات والنافذة بأمان، وتقدم تشخيصاً قابلاً للتصرف دون نجاح وهمي.
