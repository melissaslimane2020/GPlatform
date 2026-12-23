# AndroidShaderCompilerWindow.cpp — المواصفة التنفيذية والمعمارية المستهدفة

> **نوع الوثيقة:** مواصفة معيارية لما يجب أن يحققه تنفيذ `AndroidShaderCompilerWindow.cpp`، وليست جرداً لما ينجزه الملف الحالي ولا شهادة باكتمال أي ميزة. المتطلبات الواردة أدناه هي شروط التصميم والقبول المستهدفة. وجود كود أو واجهة أو تقرير أو اختبار مصدر لا يثبت وحده أن السلوك يعمل فعلياً.

## 1. الغرض وحدود المسؤولية

يجب أن يكون هذا الملف نقطة تنفيذ واجهة Win32 متخصصة داخل Level 10 لتهيئة وتشغيل ومراقبة عمليات تجهيز Shader الخاصة بمنصة Android، وعرض الأدلة التي تصدرها خدمات البناء المالكة لها. يجب أن يمكّن المستخدم من:

- اختيار مسار المعالجة المطلوب: Vulkan/SPIR-V أو OpenGL ES/GLSL ES، مع بيان اختلاف معنى النجاح بينهما.
- اختيار build manifest وملف toolchain lock/profile ومجلدات المخرجات والـ cache وفق backend.
- مراجعة الإعدادات قبل التنفيذ، والتحقق من صلاحيتها، ثم إطلاق عملية معزولة وقابلة للتتبع.
- متابعة حالة العملية وسجلها ورسائلها ومخرجاتها دون تجميد واجهة الاستوديو.
- إلغاء العملية مع إثبات توقفها أو توضيح أن الإلغاء لم يكتمل.
- التحقق من التقرير والـ artifacts الناتجة قبل عرض أي نتيجة نجاح.
- فتح السجل أو مجلد المخرجات الآمن، وإتاحة الانتقال إلى خطوات تحقق الجهاز عند توفر تكامل رسمي.

هذا الملف **ليس** compiler ولا shader parser ولا optimizer ولا validator ولا reflection engine ولا Android packager ولا Renderer. لا يجوز نقل منطق هذه المجالات إلى Win32 controls أو إلى هذا الملف. دوره تنسيق التفاعل وعرض الحالة؛ أما الحقيقة التقنية فيجب أن تصدر من خدمات المجال المالكة في المستويات الأدنى.

## 2. موضعه في معمارية GPlatform

| المكوّن | الملكية التي يجب احترامها |
|---|---|
| Level 10 — EditorUI | تجربة المستخدم، الإعدادات المعروضة، التحقق الأولي، إرسال الطلب، إظهار التقدم والنتائج، دورة حياة النافذة |
| Level 2 — Android AssetCooking / Shader Pipelines | قراءة build manifest، حل المصادر والاعتماديات والـ variants، تنفيذ التحضير والترجمة والتحقق والـ reflection والـ optimization والـ cache، إنتاج report وartifact manifest |
| Level 2 — Toolchain Lock / Resolver | اختيار الأدوات والإصدارات، التحقق من الهوية والـ hashes والتوافق والترخيص ومصدر الأدوات |
| Level 2 — Process Orchestration | تشغيل الأدوات، argv، بيئة العملية، stdout/stderr، timeout، cancellation، process tree، exit status |
| Level 2 — Android Exporter | استهلاك artifacts المقبولة وإدراجها في حزمة Android والتحقق من الحزمة |
| Level 5 — Shader System / Renderer | Shader ABI، interface contracts، variant compatibility، device capabilities، إنشاء Vulkan modules/pipelines وGLES programs |
| Level 6 — Android Runtime | سياق التطبيق والجهاز والسطح ودورة الحياة، تمرير طلبات التحقق إلى Renderer وإرجاع الأدلة |
| Android device / driver | إثبات سلوك API والـ driver الفعلي على الجهاز المستهدف |

يجب أن تتجه التبعيات من الواجهة إلى العقود والخدمات المالكة، لا العكس. لا يجوز أن يعتمد Level 2 أو Level 5 أو Level 6 على هذا الملف أو على عناصر Win32. ولا يجوز للنافذة أن تعيد تنفيذ قواعد قبول artifacts التي يملكها runtime أو renderer.

### 2.1 الفصل الحاسم بين Host وDevice

يجب أن تعرض الواجهة مستوى الدليل صراحةً، وألا تخلط الحالات التالية:

1. **Host preparation:** إعداد المصدر أو توليد artifacts على جهاز البناء.
2. **Host compilation:** تشغيل compiler على Host وإنتاج ملف وسيط/نهائي وفق backend.
3. **Static validation:** التحقق البنيوي من artifact وtarget والـ schema والـ hash.
4. **Reflection / ABI validation:** التحقق من واجهات الموارد والتوافق مع عقد Level 5.
5. **Package validation:** التحقق من أن artifacts الصحيحة دخلت حزمة Android.
6. **Device runtime validation:** تنفيذ Renderer على جهاز Android فعلي والتحقق من إنشاء shader module أو program أو pipeline بحسب API.
7. **Device performance evidence:** قياسات أداء فعلية مرتبطة بجهاز وdriver وإصدار التطبيق والسيناريو.

نجاح خطوة في مستوى لا يثبت الخطوات اللاحقة. وبالأخص:
- SPIR-V صالح على Host لا يثبت إنشاء Vulkan shader module أو pipeline على GPU.
- تجهيز GLSL ES لا يثبت نجاح `glCompileShader` أو `glLinkProgram` على GLES driver.
- نجاح package validation لا يثبت قابلية التشغيل على كل جهاز.
- عدم توفر دليل جهاز يجب أن يظهر كـ `RuntimePending` أو `NotRun`، لا كنجاح شامل.

## 3. العقد العام ونقطة الدخول

يجب أن تبقى الواجهة العامة المعلنة في `AndroidShaderCompilerWindow.hpp` صغيرة ومستقرة، وأن تقتصر على نقطة فتح النافذة. لا ينبغي كشف `WindowState` أو IDs أو timers أو process internals أو report parser أو تفاصيل backend في header العام.

الدلالة المطلوبة من `ShowAndroidShaderCompilerWindow(owner, gplatformRoot, pythonExecutable)`:

- تفتح أو تنشّط نافذة modeless واحدة للسياق المدعوم.
- لا تبدأ Build تلقائياً بمجرد فتح النافذة.
- تتحقق من صلاحية owner وسياق التطبيق والجذر التنفيذي قبل تمكين التنفيذ.
- تنفذ على UI thread المعتمد؛ وأي طلب من خيط آخر يجب أن يمر عبر آلية dispatch موثقة.
- لا تسمح لأي استثناء C++ بالخروج عبر حد الواجهة العامة أو WndProc.
- تعيد استخدام النافذة القائمة أو تنشئ جلسة مستقلة فقط إذا كان تعدد الجلسات مدعوماً بعقد واضح.
- لا تتخلص من حالة العملية أو مواردها لمجرد أن المستخدم أغلق العرض إذا كانت العملية ما زالت تحت الإدارة.

يجب توثيق سياسة تعدد النوافذ: هل يسمح بنافذة واحدة على مستوى التطبيق، أم نافذة لكل مشروع/جلسة؟ لا يجوز أن ينتج عن global singleton تداخل صامت بين مشروعين أو عملية قديمة وجديدة.

## 4. نموذج الحالة ودورة حياة العملية

يجب أن تعتمد الواجهة نموذج حالة صريحاً، لا مجموعة booleans متفرقة تسمح بحالات متناقضة. الحد الأدنى المقترح:

`Idle → Validating → Ready → Starting → Running → Finalizing → Succeeded | SucceededWithWarnings | Failed | Cancelled | TimedOut | Interrupted | InvalidReport`

وتضاف حالات مستقلة عند الحاجة مثل `RuntimePending` و`RuntimeValidated` و`RuntimeFailed`. يجب تعريف الانتقالات المسموحة ومصدر كل انتقال.

### 4.1 قواعد الانتقال

- لا ينتقل الطلب إلى `Starting` قبل اكتمال validation للمدخلات.
- لا يبدأ طلب ثانٍ لنفس session إذا كان الطلب الأول في حالة نشطة، إلا إذا كانت سياسة parallel builds مصممة ومختبرة.
- لا تعتبر `CancelRequested` مساوية لـ `Cancelled`. لا تعرض Cancelled إلا بعد إثبات انتهاء العملية/شجرة العمليات وفق عقد الـ bridge.
- لا تعتبر exit code صفراً كافياً للنجاح؛ يلزم report صالح وartifacts مطابقة.
- لا يجوز لنتيجة قديمة أن تعدّل واجهة جلسة أحدث.
- يجب أن يكون لكل عملية `operationId` و`buildId` ثابتان، ويرتبط بهما كل log/report/artifact/diagnostic.
- يجب أن تبقى النتيجة النهائية immutable بعد اعتمادها؛ أي إعادة تشغيل تنشئ عملية وهوية جديدتين.

### 4.2 ملكية الحالة

يجب أن تكون ملكية النافذة والـ HWND والـ timer والـ process والـ log reader والـ cancellation token والـ callbacks محددة. يجب أن يبقى كائن إدارة العملية حياً إلى أن تصبح العملية في حالة نهائية مؤكدة. لا يجوز أن يؤدي تدمير النافذة إلى تحرير ذاكرة ما زالت callback أو polling أو child process تستخدمها.

يجب أن تكون callbacks مرتبطة بهوية session/operation وبـ lifetime token أو آلية equivalent تمنع use-after-free. لا يجوز تخزين مؤشر إلى `WindowState` في مكان يمكن أن يستدعيه بعد إغلاق النافذة.

## 5. مدخلات البناء والتحقق المسبق

ينبغي أن تعرض الواجهة مدخلات واضحة مع بيان سبب الحاجة إليها:

- **Backend:** Vulkan/SPIR-V أو OpenGL ES/GLSL ES.
- **Build manifest:** ملف مطابق لمخطط backend المحدد، وليس أي JSON عشوائي.
- **Output root:** مجلد مخرجات خاص بالعملية أو build ID.
- **Cache root:** اختياري، مع بيان سياسة cache ومتى يمكن إعادة استخدامه.
- **Toolchain lock/profile:** مصدر مثبت لهوية الأدوات وإصداراتها وhashes؛ يجب أن تكون دلالته متوافقة مع backend.
- **NDK / SDK paths:** تظهر فقط عندما يتطلبها عقد الـ pipeline المحدد.
- **Target environment / API level:** يجب أن يكون واضحاً ومتوافقاً مع manifest وtoolchain.
- **Shader ABI / interface contract version:** مصدرها Level 5 أو artifact manifest، ولا يسمح للواجهة باختراع قيمة بديلة.
- **Build configuration / optimization policy / debug metadata:** خيارات موثقة ومحددة الدلالة.
- **Validation policy:** ما الفحوص الإلزامية وما الفحوص الاختيارية وما الذي لا يمكن إثباته على Host.

لكل قيمة يجب توضيح مصدرها: أدخلها المستخدم، اكتشفتها الأداة، قرأتها الواجهة من lock، أو أعادتها خدمة Level 2. يجب عدم إظهار قيمة افتراضية على أنها قيمة مكتشفة.

### 5.1 التحقق من المسارات

- تحويل المسارات إلى absolute/canonical paths وفق سياسة النظام، وليس الاكتفاء بـ `lexically_normal`.
- التحقق من نوع الملف أو المجلد وصلاحيات القراءة/الكتابة.
- منع الخروج من جذور المشروع أو workspace أو output root عبر `..` أو symlink أو Windows reparse point.
- تحديد سياسة صريحة للمسارات الخارجية المسموح بها مثل NDK أو SDK؛ لا تطبق project-root restriction بصورة تمنع الأدوات الشرعية.
- رفض الملفات غير المتوقعة أو الامتدادات غير الصحيحة عندما يفرضها العقد.
- التحقق من عدم تعارض manifest أو source أو lock مع مجلد المخرجات أو cache.
- عدم حذف محتوى output directory كاملاً؛ يجب أن تكون الكتابة محصورة في مجلد build/session مملوك للعملية.
- التحقق من المساحة الحرة والكتابة قبل بدء عمليات كبيرة متى أمكن.
- عدم اتباع أي path مأخوذ من report دون إعادة التحقق من containment.

### 5.2 صلاحية الإعدادات حسب backend

يجب ألا تمرر الواجهة NDK أو Vulkan lock أو flags خاصة بـ Vulkan إلى مسار GLES لمجرد وجودها في الحقول. كل backend يملك request schema وvalidation policy خاصين به. أي خيار غير مدعوم يجب أن يكون معطلاً مع تفسير السبب، لا أن يتم تجاهله بصمت.

## 6. اختيار backend وعقد Vulkan

### 6.1 Vulkan / SPIR-V

يجب أن يكون المسار موجهاً إلى pipeline المملوكة في Level 2. والواجهة مسؤولة عن إرسال manifest والـ output/cache والـ toolchain profile والسياسات المعتمدة، ثم عرض المراحل التي تؤكدها الخدمة فعلاً، مثل:

1. قراءة manifest والتحقق من schema.
2. حل shader sources وincludes والاعتماديات.
3. تخطيط variants وstages وentry points.
4. حل compiler والـ validator والـ optimizer من toolchain lock.
5. التحقق من هوية الأدوات وإصداراتها وhashes.
6. تنفيذ compilation وفق target environment.
7. التحقق من SPIR-V structure/version/target.
8. تشغيل validator المعتمد.
9. استخراج reflection.
10. مقارنة الواجهات مع Shader ABI / interface contract من Level 5.
11. تنفيذ optimization policy المعلنة.
12. إعادة validation بعد التحسين عند اشتراط ذلك.
13. إنشاء hashes وartifact manifest نهائي.
14. إصدار diagnostics وtimings وcache statistics وprovenance.

لا يجوز للواجهة أن تستنتج نجاح مرحلة من وجود رقم timing أو حقل غير فارغ فقط. يجب أن تقرأ نتيجة المرحلة الصريحة التي يصدرها report المعتمد.

### 6.2 شروط عرض Vulkan Host-Validated

لا تعرض هذه الحالة إلا إذا تحققت سياسة القبول المحددة للـ build، وتشمل على الأقل:

- report schema معروف ومدعوم، وإصداره متوافق مع الواجهة.
- `operationId` و`buildId` وinput manifest identity يطابقون العملية الحالية.
- backend وtarget environment يطابقان الإعدادات.
- compiler/toolchain identity موثقان.
- validator المطلوب نفذ فعلاً وأعاد نجاحاً موثقاً.
- reflection/ABI validation اجتازا عند اشتراطهما.
- artifact list كاملة ولا تحتوي عناصر ناقصة أو مكررة.
- كل artifact موجود داخل output root المعتمد، غير فارغ، حجمه ضمن الحدود، وhash المحسوب يطابق report.
- لا توجد diagnostics من مستوى error أو failure مخفي.
- report نفسه مكتمل وغير مبتور وتمت قراءته وفق parser بنيوي.

حتى بعد ذلك يجب أن تكتب الواجهة بوضوح أن قبول Vulkan على Host لا يثبت إنشاء shader module أو graphics/compute pipeline على جهاز Android.

## 7. عقد OpenGL ES / GLSL ES

يجب أن تعرض الواجهة مسار GLES باعتباره إعداد/تحضير source artifacts والتحقق من سياسة المصدر على Host، ما لم يعلن عقد آخر وجود compiler driver فعلي في بيئة GLES context معتمدة.

قد تشمل مراحل Host:
- التحقق من build manifest وschema.
- حل المصدر والـ includes وفق allowlist وجذر آمن.
- التحقق من encoding وGLSL ES version/profile وrequired extensions.
- فحوص البنية والسياسات الساكنة.
- إعداد source artifacts وmetadata وhashes.
- إنتاج report يحدد صراحةً أن runtime compilation/link مطلوب.

### 7.1 دلالات النجاح

عندما يكون validation level هو source-policy-only أو ما يعادله، يجب أن تكون النتيجة **Source Prepared**، لا Compiled ولا Linked ولا Runtime Ready. يجب أن تشرح الواجهة أن إثبات النجاح الفعلي يتطلب GLES context صالحاً على جهاز/بيئة Runtime معتمدة، وتشغيل compile/link بواسطة driver، والتحقق من status وinfo logs لكل shader/program.

إذا أضيف مستقبلاً مسار device validation، فيجب أن يكون عملية منفصلة مرتبطة بـ device identity وruntime session وdriver version وartifact hashes، لا تغييراً لفظياً لحالة Host.

## 8. تشغيل العملية عبر AndroidExportProcessBridge

يجب استخدام `AndroidExportProcess` أو واجهة orchestration رسمية مكافئة، وعدم بناء process launcher خاص داخل النافذة.

متطلبات عقد التشغيل:

- executable محدد ومتحقق منه؛ لا تقبل الواجهة arbitrary executable أو script path من حقل نصي.
- تمرير argv كعناصر منفصلة وفق quoting موثوق لـ Windows، وعدم بناء أمر عبر shell أو concatenation غير آمن.
- working directory معلوم ومتحقق منه.
- بيئة تشغيل محددة وقابلة لإعادة الإنتاج، مع عدم تسريب secrets.
- allowlist للسكريبتات المعتمدة بحسب backend.
- process ID وoperation ID محفوظان مع سجل العملية.
- التقاط stdout وstderr مع المحافظة على الترتيب أو توضيح حدود دمجهما.
- polling غير حاجب على UI thread؛ لا تستخدم انتظاراً متزامناً طويلاً داخل WndProc.
- timeout محدد وقابل للعرض.
- cancellation يوقف شجرة العمليات التابعة، لا Python parent فقط، إذا كانت pipeline تطلق أدوات compiler أو عمليات أخرى.
- لا تعتبر نجاح Terminate/Cancel دليلاً على توقف كل descendants دون تحقق.
- إغلاق handles والموارد في كل مسارات النجاح والفشل.
- لا تترك process orphaned عند إغلاق النافذة أو التطبيق.
- عدم بدء عمليات متعارضة على نفس output/cache أو نفس session دون locking واضح.

يجب ألا تعيد النافذة تعريف حالات bridge على أنها أدق مما يوفره bridge فعلياً. إذا كان bridge لا يوفر process-tree cancellation أو timeout أو progress callbacks، فيجب تطوير العقد المالِك واختباره قبل عرض هذه القدرات على أنها مضمونة.

## 9. التقارير وJSON وartifact verification

يجب استخدام JSON parser بنيوي معتمد في المشروع. لا يجوز الاعتماد على Regex أو البحث النصي عن أسماء المفاتيح لقراءة JSON؛ لأن المفاتيح قد تتكرر في كائنات متداخلة، وقد تظهر داخل strings أو diagnostics، كما أن escaping وUnicode وnull والأرقام والـ arrays تحتاج معالجة صحيحة.

### 9.1 عقد التقرير

يجب أن يكون عقد التقرير versioned ومتفقاً عليه مع Level 2. لا تفرض الواجهة أسماء حقول افتراضية تخالف schema الصادر عن pipeline. يجب أن يحدد العقد بوضوح:

- schema identifier/version.
- operation/build identity.
- backend وtarget environment.
- status وvalidation level.
- compiler/toolchain identity.
- input manifest hash وdependency identity.
- shader ABI/interface contract version.
- artifacts[] مع id/stage/variant/path/size/hash/metadata.
- diagnostics[] مع code/severity/message/source location.
- cache metrics.
- timing لكل مرحلة ووحداته.
- provenance ومعلومات reproducibility.
- متطلبات runtime اللاحقة، مثل `runtimeCompilationRequired`.
- حدود ما تم إثباته وما لم يتم تشغيله.

### 9.2 قواعد القراءة والتحقق

- حد أقصى لحجم report، وعدد artifacts، وحجم كل artifact، وعمق/عدد عناصر JSON.
- رفض JSON المبتور أو malformed أو غير المدعوم أو الذي يحتوي حقولاً إلزامية مفقودة.
- رفض duplicate keys إذا كان parser/contract يضمن كشفها.
- التحقق من الأنواع والوحدات والنطاقات الرقمية؛ لا تحول الحقول المفقودة إلى صفر.
- التمييز بين `0` الحقيقي و`Unknown` و`NotReported` و`NotApplicable`.
- رفض status غير معروف أو غير متوافق مع backend.
- التحقق من أن التقرير يخص العملية الحالية وليس تقريراً قديماً أو من build آخر.
- التحقق من artifact paths وcontainment وfile type وsize وhash من القرص.
- التحقق من أن جميع artifacts المعلنة موجودة، وأنه لا توجد artifacts غير متوقعة إذا كانت السياسة تمنع ذلك.
- لا تعتمد على عدد artifacts وحده كدليل نجاح.
- لا تفتح ملفات أو روابط أو مسارات مأخوذة من report قبل التحقق منها.
- يجب أن يكون التقرير النهائي مكتوباً ذرياً من pipeline المالكة؛ والواجهة لا تصلح تقريراً ناقصاً ولا تعيد كتابته لتبدو النتيجة ناجحة.

### 9.3 عرض الأرقام

يجب أن تعرض كل مدة بوحدتها ومصدرها، وأن تميز بين total duration ومجموع durations الفرعية؛ فقد تتداخل المراحل أو لا يغطي مجموعها الوقت الكلي. لا تجمع الحقول المتكررة دون فهم schema الذي يحدد نطاقها. cache hit rate يحسب من denominator معلوم فقط، وإلا يعرض عدد hits دون نسبة. لا تعرض performance claim من timing host compiler على أنه أداء GPU.

## 10. السجل والتشخيص

يجب أن تكون السجلات مرتبطة بـ operation/build ID، وتحتوي عند توفرها على timestamp وseverity وstage وshader/variant reference ومصدر الرسالة. يجب:

- فصل السجل الخام عن الملخص الذي تعرضه الواجهة.
- تحديد حد أقصى للذاكرة المعروضة وقراءة tail بطريقة لا تحمل ملفاً غير محدود.
- دعم UTF-8 بشكل صحيح؛ فشل decoding يجب أن ينتج تشخيصاً ظاهراً لا إسقاطاً صامتاً.
- تحديث العرض دون polling مكلف أو إعادة قراءة الملف كاملاً في كل tick.
- إبقاء السجل الكامل على القرص مع سياسة retention واضحة، وعدم حذف الأدلة عند إغلاق النافذة.
- منع الكتابة فوق log لعملية أخرى؛ استخدم session/build-specific path.
- عدم تسجيل tokens أو مفاتيح توقيع أو secrets أو environment values حساسة.
- عدم اعتبار stdout/stderr JSON إلا إذا كان protocol يعلن ذلك.
- إظهار فشل كتابة السجل جنباً إلى جنب مع الخطأ الأصلي وعدم السماح له بإخفائه.
- تمكين فتح السجل فقط بعد التحقق من المسار والوجود، ومعالجة فشل ShellExecute.

يجب أن تشرح الرسائل للمستخدم ما حدث، وما الدليل الذي توفر، وما الخطوة التالية الممكنة، دون تضخيم النجاح أو إخفاء سبب الفشل.

## 11. واجهة المستخدم وتجربة الاستخدام

يجب أن تكون النافذة modeless، قابلة لتغيير الحجم، متوافقة مع DPI، وتعمل مع لوحة المفاتيح وقارئات الشاشة قدر الإمكان.

### 11.1 مناطق الواجهة

- اختيار backend مع شرح حدوده.
- إعدادات manifest/toolchain/output/cache ذات labels واضحة.
- ملخص مراجعة قبل Build.
- منطقة مراحل وتقدم لا تعرض نسبة مصطنعة.
- سجل diagnostics قابل للنسخ والبحث أو التصفية عند توفرها.
- ملخص النتيجة مع دليل Host/Device منفصل.
- أزرار Build/Cancel/Open Log/Open Output، مع تفعيلها حسب الحالة.
- عرض التحذيرات وأسباب تعطيل الخيارات بجوار الحقول ذات الصلة.

### 11.2 سلوك controls

- تعطيل تعديل الإعدادات المؤثرة أثناء العملية، أو أخذ snapshot immutable منها عند Start.
- منع double-click أو double-submit.
- لا تعرض زر Cancel كأنه متاح بعد وصول العملية إلى حالة نهائية.
- بعد الإلغاء اعرض هل تم تأكيد الإيقاف وهل توجد artifacts جزئية.
- لا تفتح output folder قبل التأكد من وجوده وأنه المسار الخاص بالعملية.
- يجب أن تتكيف النافذة مع أحجام الشاشات وDPI، وألا تعتمد على إحداثيات ثابتة تؤدي إلى قص controls.
- يجب أن تكون كل controls قابلة للوصول بلوحة المفاتيح وبترتيب tab منطقي.
- حالات Empty/Validating/Running/CancelRequested/Failed/Cancelled/Success/RuntimePending يجب أن تكون مرئية ومميزة نصياً.

## 12. دورة حياة النافذة وإدارة الموارد

يجب معالجة جميع رسائل Win32 ذات الصلة بصورة صريحة وآمنة، بما فيها إنشاء النافذة، إنشاء controls، تغيير الحجم، DPI changes، timer، close، destroy، وفشل إنشاء أي مورد.

- تحقق من نجاح إنشاء كل control قبل تخزين HWND أو استعماله.
- إذا فشل جزء من إنشاء النافذة، نفذ rollback للموارد المنشأة.
- تحقق من نجاح تسجيل window class وتعامل مع حالة class الموجودة مسبقاً بطريقة صحيحة.
- لا تعتمد على global mutable state إلا إذا كانت سياسة single-instance موثقة ومحمية.
- يجب أن تكون إدارة COM وShell dialogs وفق thread/apartment contract واضح.
- حرر PIDLs وCOM allocations وhandles وtimers في كل المسارات.
- أوقف timer عند انتهاء العملية أو تدمير النافذة.
- لا تسمح لـ timer أو posted message باستعمال state بعد تحريره.
- عند WM_CLOSE أثناء التشغيل، اطلب تأكيداً ثم نفذ cancellation موثوقاً؛ إذا تعذر التأكد من الإيقاف فلا تتخلص من مالك العملية.
- يجب ألا يؤدي تدمير HWND إلى فقدان log/report أو حذف partial artifacts.
- إعادة فتح النافذة يجب أن تكون آمنة، وألا تعيد استخدام حالة قديمة دون التحقق من operation identity.

## 13. الأمان وسلامة الملفات

كل manifest وlock وreport وartifact وlog ومدخل مسار هو بيانات غير موثوقة حتى يتم التحقق منه. يجب اعتماد دفاع متعدد الطبقات:

- allowlist للـ scripts والـ executables والـ backends.
- canonical path validation ورفض traversal وreparse-point escapes.
- عدم استخدام shell لتفسير مدخلات المستخدم.
- منع كتابة خارج output root/session root.
- limits للأحجام والعدد والعمق والوقت.
- التحقق من toolchain lock وhashes قبل التنفيذ.
- عدم تحميل compiler أو DLL من مسار غير موثوق.
- عدم تنزيل أدوات أو إرسال ملفات أو traces إلى الخارج دون موافقة صريحة وسياسة معلنة.
- حماية بيانات الاعتماد ومفاتيح التوقيع وعدم إدراجها في report أو log.
- احترام licenses وnotices الخاصة بالأدوات والـ SDKs.
- عدم استخراج archives في هذه النافذة؛ أي extraction يجب أن يبقى في خدمة مالكة ذات حماية traversal/zip-bomb.
- عدم اعتماد baseline أو استبدال artifacts معتمدة دون عملية صريحة.
- استخدام كتابة ذرية للنتائج في pipeline، والتحقق من hashes بعد الكتابة.
- إظهار مساحة القرص وأخطاء الوصول والكتابة.

## 14. الأخطاء والاسترداد

يجب أن تكون الأخطاء structured داخلياً حتى لو عرضت الواجهة رسالة مختصرة. كل خطأ ينبغي أن يرتبط بـ operation ID والمرحلة ورمز Win32/exit/tool إن توفر، ويبين هل يمكن إعادة المحاولة وهل بقيت آثار جزئية.

يجب التمييز على الأقل بين:
- مدخل ناقص أو manifest غير صالح.
- schema غير مدعوم.
- toolchain lock مفقود أو غير متوافق.
- executable/script مفقود أو غير موثوق.
- فشل إنشاء output/cache/log.
- فشل بدء العملية.
- compiler/validator/optimizer failure.
- timeout أو cancellation أو interruption.
- child process بقي بعد انتهاء parent.
- report مفقود أو malformed أو stale.
- artifact مفقود أو hash/size mismatch.
- ABI/reflection mismatch.
- disk full أو permission denied.
- فشل فتح السجل أو مجلد النتائج.
- Host preparation succeeded مع runtime validation pending.
- فشل device validation أو تعذر الاتصال بالجهاز.

لا تحول الاستثناءات إلى قيم رقمية صفرية توحي بنجاح القياس. ولا تخفِ الأخطاء الثانوية التي تمنع جمع الأدلة. يجب أن تبقى الحالة النهائية محافظة: عند نقص الدليل تكون النتيجة Failed/InvalidReport/Unknown حسب العقد، لا Success.

## 15. التكامل مع Level 5 وLevel 6

### 15.1 Level 5

تستهلك الواجهة نتائج ABI/reflection التي تصدرها pipeline المالكة، وتعرض إصدار ABI وinterface hash وسبب mismatch. لا تنفذ `CheckShaderVariant` أو قواعد اختيار الجهاز محلياً كنسخة ثانية. يجب أن تظل حقول target/stage/entry point/capabilities متسقة مع `AndroidShaderVariantSelector` وعقد Shader System.

### 15.2 Level 6

يجب أن يكون أي طلب تحقق على الجهاز عملية منفصلة منسقة مع Android Runtime، مرتبطة بـ:
- buildId وartifact manifest hash.
- device identity/serial بعد التحقق من استمرار تطابقه.
- Android API level وGPU/driver identity عند توفرها.
- runtime session ID ووقت التنفيذ.
- backend وcontext type.
- نتيجة shader module/program/pipeline creation.
- diagnostics من driver/renderer.
- حالة cleanup وإغلاق الموارد.

لا يجوز أن تعرض نافذة Host shader compiler نتيجة Runtime لمجرد أن artifact صالح أو أن الجهاز متصل. يجب أن تأتي هذه النتيجة من Level 5/6 أو أداة device validation ذات عقد مثبت.

## 16. قابلية الاختبار وفصل المنطق عن Win32

يجب أن يكون من الممكن اختبار منطق الإعدادات والتحقق وreport parsing والحالة دون إنشاء نافذة فعلية. لذلك ينبغي فصل الوظائف التالية إلى وحدات/واجهات صغيرة قابلة للاختبار، سواء داخل ملفات مستقلة أو طبقات داخلية واضحة:

- request builder وbackend-specific validation.
- canonical path policy.
- process/session coordinator.
- operation state machine.
- report parser/schema validator.
- artifact verifier/hash checker.
- diagnostic model/log reader.
- UI adapter الذي يربط هذه الخدمات بعناصر Win32.

يجب حقن process runner وfilesystem/report reader وclock/timeout source حيث يلزم، حتى يمكن اختبار حالات الفشل والتزامن دون تشغيل compiler إنتاجي. لا ينبغي أن يصبح هذا الملف monolith يملك كل parsing وprocess orchestration وfilesystem policy.

## 17. الاختبارات المطلوبة

وجود اختبارات لـ `AndroidExportProcessBridge` لا يثبت صحة نافذة Shader Compiler أو parser أو backend acceptance. يجب إضافة اختبارات مخصصة لهذه الوحدة.

### 17.1 Unit Tests

- transitions لكل حالة ومنع الانتقالات غير القانونية.
- validation لكل backend ومدخلاته.
- request construction ومطابقة argv/working directory/lock.
- path traversal وreparse points وpath containment.
- report schema/version/type/required fields.
- duplicate JSON keys وmalformed/truncated/oversized JSON.
- escaped strings وUnicode وnull وnumeric bounds.
- unknown fields وفق سياسة forward compatibility.
- artifact path/size/hash verification.
- stale operation/build IDs.
- Vulkan Host success مقابل GLES Source Prepared.
- منع ترقية Host evidence إلى Device evidence.
- cache metrics وtiming aggregation وفق schema.
- رسائل UTF-8 الطويلة وقراءة log tail.

### 17.2 Integration Tests

- تشغيل pipeline Vulkan الحقيقية على fixture صغير مع toolchain مثبت، عند توافر البيئة.
- تشغيل GLES source preparation والتحقق من أن النتيجة لا تدعي driver compile/link.
- report صالح ثم التحقق من جميع artifacts فعلياً.
- report ناجح ظاهرياً مع artifact مفقود أو hash خاطئ.
- report يخص build سابق.
- toolchain مفقود أو version/hash mismatch.
- فشل compiler أو validator أو reflection.
- cache hit/miss وإعادة البناء بعد تغيير dependency.
- التأكد من عدم تعديل ملفات المصدر.
- فتح النافذة من EditorUI وإغلاقها وإعادة فتحها.

### 17.3 Concurrency Tests

- ضغط Build مرات متعددة بسرعة.
- محاولة تغيير backend/manifest أثناء التنفيذ.
- إغلاق النافذة أثناء polling أو وصول نتيجة.
- بدء build جديد بعد إلغاء السابق مباشرة.
- وصول نتيجة قديمة بعد بدء operation أحدث.
- عمليتان تستخدمان output/cache مشتركين.
- إغلاق التطبيق بينما child process نشط.
- timer failure أثناء تشغيل العملية.
- تزامن Cancel مع اكتمال العملية طبيعياً.

### 17.4 Failure-Recovery Tests

- فشل CreateProcess بعد إنشاء log/handles.
- فشل timer creation بعد بدء العملية.
- process timeout أو child process orphan.
- فشل Cancel أو Terminate.
- disk full أثناء كتابة log أو artifact.
- report غير مكتمل بعد crash.
- تلف artifact أو اختلاف hash.
- انقطاع الكهرباء/التطبيق أثناء final report write.
- فشل قراءة log أو report.
- إغلاق النافذة مع عملية لا يمكن إيقافها بأمان.

### 17.5 Security Tests

- script path traversal وexecutable substitution.
- symlink/reparse point escape.
- arguments تحوي spaces/quotes/backslashes/Unicode/metacharacters.
- manifest/report ضخم أو عميق أو malformed.
- JSON duplicate keys.
- artifact path خارج output root.
- report يطلب فتح ملف خارجي.
- toolchain lock hash mismatch.
- log يحتوي token/secret ويجب تنقيحه.
- output directory يشير إلى مجلد حساس أو مجلد المشروع الجذر.
- تبديل device identity قبل device validation.
- منع shell injection.

### 17.6 UI / Accessibility Tests

- DPI scaling وتغيير الحجم وتعدد الشاشات.
- keyboard-only navigation وfocus order.
- أسماء controls وscreen-reader labels.
- الحالات الفارغة والتحقق والتشغيل والإلغاء والفشل والنجاح والتحذير.
- عدم تجمد UI أثناء compilation.
- عدم اختلاق progress.
- منع double-submit وتحديث الأزرار حسب state.

## 18. CMake والبناء والتبعيات

يجب أن يظل `AndroidShaderCompilerWindow.cpp` ضمن هدف `GPlatformEditorUI`، وأن يستخدم C++20 والـ include directory الرسمي. يجب أن تكون Win32 libraries المطلوبة معلنة في target الصحيح فقط، وألا تضاف تبعية غير مستخدمة.

يجب أن تكون تبعية `AndroidExportProcessBridge` معلنة بوضوح، وأن لا تتكرر عملية تشغيل أو quoting في هذا الملف. إذا أضيف JSON parser أو خدمة جديدة فيجب ربطها من خلال dependency معلنة ومحددة، لا تضمين implementation غير موثق داخل النافذة.

اختبارات الوحدة والتكامل الخاصة بالنافذة يجب أن تضاف إلى CMake/CTest عند تفعيل `GPLATFORM_BUILD_TESTS`، مع labels مناسبة. يجب اختبار MSVC/C++20 وDebug/Release والربط النهائي. نجاح compile وحده لا يثبت وجود Python أو toolchain أو عمل pipeline على جهاز Android.

## 19. السلوك الذي لا يجوز اعتباره إنجازاً

لا يعد أي مما يلي دليلاً كافياً على اكتمال الوحدة:

- ظهور نافذة Win32 أو عناصر تحكم.
- اختيار backend دون التحقق من توافق manifest.
- نجاح تشغيل Python أو خروج العملية برمز صفر.
- وجود report دون parser/schema validation.
- البحث عن مفاتيح JSON بواسطة Regex أو النص.
- عدّ artifacts دون التحقق من كل ملف وhash.
- إظهار صفر لبيانات مفقودة.
- اعتبار SPIR-V validation إثباتاً لإنشاء pipeline على GPU.
- تسمية GLES source preparation عملية compile/link.
- إظهار نسبة تقدم غير صادرة عن pipeline.
- الضغط على Cancel دون إثبات توقف process tree.
- إغلاق النافذة بينما process state أو callback ما زالت تستخدم مواردها.
- وجود ملفات اختبارات دون تشغيلها وتسجيل نتائجها.
- نجاح build على Host وادعاء التوافق مع جميع أجهزة Android.

## 20. معايير القبول النهائية

يعتبر التنفيذ مستوفياً للمواصفة عندما:

1. تكون النافذة طبقة UI رقيقة فوق خدمات Level 2/5/6 ولا تكرر ملكية المجال.
2. يكون لكل عملية request وoperationId وbuildId وهوية inputs ثابتة.
3. تكون كل المدخلات والمسارات والـ toolchain validated قبل التنفيذ.
4. لا يحجب أي عمل طويل UI thread.
5. يعمل الإلغاء والـ timeout على العملية وشجرة العمليات وفق دليل قابل للتحقق.
6. تكون حالات Vulkan وGLES منفصلة وصادقة في وصف مستوى التحقق.
7. يتم تحليل report بنيوياً والتحقق من schema والهوية والـ artifacts والـ hashes.
8. لا تظهر أي نتيجة نجاح دون أدلة كافية ومطابقة للعملية الحالية.
9. لا يمكن لنتيجة قديمة أو عملية أخرى تغيير حالة النافذة الحالية.
10. تكون دورة حياة HWND والـ process والـ timer والـ logs والـ callbacks آمنة.
11. تكون سجلات الأخطاء قابلة للتشخيص دون تسريب أسرار.
12. تجتاز الاختبارات المطلوبة، وتوثق النتائج التي شغلت فعلياً والبيئات التي لم تتوفر.
13. تبقى CMake dependencies والـ public API نظيفة ومستقرة.
14. تظل الحدود بين Host preparation وDevice runtime وGPU performance واضحة في كل النصوص والتقارير.

## 21. الوثائق والعقود المرتبطة

يجب الحفاظ على الاتساق مع الوثائق التالية عند تغيير أي CLI أو schema أو lifecycle:

- `EditorUI/README.md` — حدود المستوى العاشر وتجربة الاستوديو.
- `include/GPlatform/Editor/AndroidShaderCompilerWindow.hpp` — نقطة الدخول العامة للنافذة.
- `include/GPlatform/Editor/AndroidShaderCompilerWindow.README.md` — المواصفة العامة للنافذة وعقدها.
- `include/GPlatform/Editor/AndroidExportProcessBridge.hpp` وملف توثيقه — عقد تشغيل العمليات.
- `src/AndroidExportProcessBridge.cpp` وملف توثيقه — تنفيذ إدارة العملية.
- Level 2 `gplatform_android_shader_pipeline.py` و`gplatform_android_gles_shader_pipeline.py` — عقود pipeline الفعلية.
- Level 2 build/artifact/toolchain schemas والاختبارات — صيغ المدخلات والمخرجات.
- Level 5 `AndroidShaderVariantSelector.hpp` — توافق backend وtarget وABI وcapabilities.
- Level 6 `AndroidShaderArtifactLoader.hpp` و`AndroidRuntimeShaderManifest.hpp` — استهلاك artifacts وإثبات runtime.

عند التعارض، تتقدم schema وخدمات المجال المالكة على افتراضات UI. يجب تحديث الوثائق المتأثرة معاً عند أي تغيير متوافق أو كاسر، مع توضيح migration/versioning.

---

**المبدأ الحاكم:** نافذة Android Shader Compiler لا تصنع نجاح الترجمة ولا تمنح اعتماداً من عندها؛ إنها تطلب العمل من النظام المالك، وتتحقق من الأدلة وفق عقده، ثم تعرض للمستخدم بدقة ما تم إثباته على Host وما لا يزال يحتاج إلى جهاز Android وRenderer فعلي.
