# SubsystemCore.cpp — المواصفة الهندسية المرجعية

> **نوع الوثيقة:** مواصفة التصميم والسلوك المستهدف، وليست تقريراً يصف أن كل ما يلي منفذ حالياً.  
> **الملف:** `Levels/Level_1_Foundation/DependencyGraph/Subsystems/src/SubsystemCore.cpp`  
> **الهدف المالك:** `GPlatformSubsystems` / `GPlatform::Subsystems`  
> **اللغة:** C++20  
> **مرجع المراجعة:** `main` عند `32e068ad98986626792382cff083e5c88331153c` بتاريخ 2026-12-24.

هذه الوثيقة تحدد ما يجب أن يكون عليه الملف من حيث المسؤولية والعقود والثوابت والأخطاء والتزامن والاختبارات والتوزيع. لا تبرر النواقص الحالية ولا تعتبر وجود تنفيذ أو اختبار أو README آخر دليلاً على اكتماله. إذا اختلف التنفيذ عن هذه المواصفة، فالاختلاف فجوة يجب إثباتها وإغلاقها بتغيير واختبار فعليين.

---

## 1. الغاية والمسؤولية

يجب أن يكون `SubsystemCore.cpp` نواة التنفيذ المسؤولة عن **هوية الأنظمة الفرعية وإصداراتها وقيود منصاتها وتسجيلها والتحقق من اعتمادياتها وبناء رسمها البياني واستخراج خطة تشغيل حتمية قابلة للتفسير**.

يجب أن يجيب المحرك، انطلاقاً من مجموعة `SubsystemDescriptor` وسياق منصة وقدرات، عن الأسئلة التالية:

1. هل كل descriptor يحمل هوية صالحة وفريدة؟
2. هل الإصدار والقيود المعلنة قابلة للتحقق؟
3. هل كل اعتماد إلزامي موجود ومتاح ومتوافق؟
4. هل الرسم البياني المختار خالٍ من الدورات؟
5. ما ترتيب التهيئة والبدء الصحيح؟
6. ما ترتيب الإيقاف العكسي الآمن؟
7. ما الأنظمة التي يمكن وضعها في المرحلة نفسها؟
8. ما سبب ترتيب كل نظام وما الاعتماد الذي فرضه؟
9. ما الاعتماد الاختياري الغائب أو غير المتاح؟
10. ما revision السجل الذي بُنيت منه الخطة؟

يجب أن تكون النتائج حتمية، متماسكة، قابلة للتفسير، وألا تعتمد على ترتيب التسجيل أو توقيت threads.

## 2. حدود الملكية والفصل المعماري

### 2.1 ما يملكه الملف

يملك التنفيذ الأساسي للعقود التالية:

- `SubsystemVersion`: تحليل الإصدار الرقمي الثلاثي وتحويله إلى نص معياري.
- `SubsystemPlatformConstraints`: تقرير صلاحية النظام ضمن منصة ومجموعة قدرات.
- `SubsystemRegistry`: تسجيل descriptors وإزالتها والاستعلام عنها والتقاط snapshots وإدارة revision وlifecycle lease.
- `SubsystemDependencyGraph`: تمثيل عقد الأنظمة وروابط اعتماد المستهلك بالمزوّد.
- `TopologicalSorter`: استخراج ترتيب طوبولوجي حتمي أو اكتشاف دورة.
- `DependencyValidator`: التحقق البنيوي والدلالي من descriptors والاعتماديات.
- `DependencyGraphBuilder`: بناء graph من descriptors المختارة.
- `DependencyResolver`: تنسيق snapshot والتحقق والاختيار والبناء وإنتاج `DependencyPlan`.

### 2.2 ما لا يملكه

| المسؤولية | المالك |
|---|---|
| تنفيذ initialize/start/stop/shutdown وإدارة الحالات | `SubsystemLifecycle.cpp` و`LifecycleOrchestrator` |
| rollback وعمليات startup transaction | `RollbackManager` و`StartupTransaction` |
| diagnostics والمقاييس والمراقبون | `SubsystemSupport.cpp` والعقود المتخصصة |
| تحويل Runtime/Player/Renderer/Scene/Cooker إلى descriptors | محولات `integrations/` |
| الرسم البياني العام للأصول والحزم والعلاقات واللقطات والتحليل التزايدي | `GPlatform::DependencyGraph` / `GPlatformDependencyGraphCore` |
| تحميل الإضافات أو تنفيذ ملفات أو أوامر | أنظمة Plugin/Runtime المخولة |
| تنفيذ خطط البناء أو التثبيت أو المهام | الأنظمة المالكة لهذه العمليات |

يجب ألا يبدأ هذا الملف أو يوقف أي نظام بنفسه. يجب ألا ينفذ callbacks. يجب ألا يتحول إلى محرك graph عام. الفصل بين `GPlatformDependencyGraphCore` و`GPlatformSubsystems` مقصود ويجب الحفاظ عليه؛ لا اعتماد عكسي من graph العام إلى Lifecycle، ولا ربط غير ضروري بين المكتبتين.

### 2.3 تدفق المسؤولية

```text
SubsystemDescriptor + SubsystemRegistry
                 |
                 v
       DependencyValidator
                 |
                 v
       DependencyGraphBuilder
                 |
                 v
       SubsystemDependencyGraph
                 |
                 v
         TopologicalSorter
                 |
                 v
          DependencyPlan
                 |
                 v
       LifecycleOrchestrator
```

هذا تدفق بيانات ومسؤوليات، وليس دعوة لدمج كل المكونات في ملف واحد.

## 3. العقود العامة ذات الصلة

يجب أن يطابق التنفيذ الرؤوس العامة، وأهمها:

- `Subsystems/DependencyGraph.hpp`
- `SubsystemDependencyGraph.hpp`
- `Registry.hpp` و`SubsystemRegistry.hpp`
- `SubsystemDescriptor.hpp`
- `SubsystemDependency.hpp`
- `SubsystemVersion.hpp`
- `SubsystemPlatformConstraints.hpp`
- `DependencyValidator.hpp`
- `DependencyGraphBuilder.hpp`
- `DependencyResolver.hpp`
- `DependencyPlan.hpp`

أي تغيير في دلالة عامة يجب أن يحدث بصورة متزامنة في الرأس والتنفيذ والاختبارات والوثائق التابعة. لا يجوز توثيق واجهة غير موجودة على أنها واجهة حالية؛ الاقتراحات المستقبلية يجب تمييزها بوضوح.

## 4. الهوية والإصدار

### 4.1 SubsystemId

يجب أن تكون الهوية ثابتة لا تعتمد على عنوان ذاكرة أو ترتيب التسجيل أو اسم عرض قابل للتغيير. العقد الحالي يضع حداً أقصى لطول الهوية قدره 128 محرفاً.

المطلوب:

- رفض الهوية الفارغة أو المتجاوزة للحد.
- سياسة معلنة لحساسية حالة الأحرف والتطبيع.
- رفض محارف التحكم والمسافات غير المقصودة وفق صياغة محددة.
- اتساق المساواة والترتيب.
- عدم إعادة استخدام الهوية لكيان آخر بينما توجد خطط أو handles تشير إلى الكيان السابق.
- التمييز بين `InvalidArgument` لهوية غير صالحة و`AlreadyExists` لهوية مكررة.

لا يجوز إجراء تطبيع صامت يدمج هويتين مختلفتين.

### 4.2 SubsystemVersion

النوع الحالي يمثل ثلاثة مكونات رقمية: `major.minor.patch`، ولا يمثل SemVer كاملاً مع prerelease/build metadata.

يجب أن يضمن التحليل:

- وجود ثلاثة مكونات بالضبط.
- رفض المكونات الفارغة أو الزائدة.
- رفض suffix/prefix غير رقمي.
- كشف overflow دون التفاف.
- استهلاك كامل نص كل مكون.
- مقارنة رقمية حسب major ثم minor ثم patch.
- أن يكون `ToString()` معيارياً وقابلاً لإعادة التحليل.
- توثيق سياسة الأصفار البادئة والمسافات واختبارها.

لا يجوز الادعاء بدعم prerelease أو SemVer الكامل دون تغيير النوع والعقد والاختبارات.

### 4.3 حدود الإصدار

يجب تفسير `minimum` و`maximum` تفسيراً موحداً، وتحديد هل هما شاملان (الموصى بهما). يجب رفض النطاق المتناقض الذي يكون فيه minimum أكبر من maximum. لا ينبغي السماح بمرور descriptor ذي حدود مستحيلة بسبب غياب فحص في طبقة أخرى.

## 5. قيود المنصة والقدرات

يجب أن تكون `Allows(platform, capabilities)` دالة قرار نقية:

- مجموعة المنصات المسموحة الفارغة تعني عدم فرض قيد منصة.
- إذا كانت المجموعة غير فارغة، يجب أن تحتوي المنصة المطلوبة.
- يجب توفر كل capability مطلوبة.
- لا تعدل descriptor أو capabilities.
- لا تستدعي I/O أو كوداً خارجياً أو تحميل إضافة.
- تتبع سياسة موحدة لتطبيع أسماء المنصات والقدرات.
- تعطي diagnostics تميز بين منصة غير مدعومة وقدرة مفقودة.

نفس المدخلات يجب أن تعطي النتيجة نفسها.

## 6. SubsystemRegistry

السجل مصدر الحقيقة للـ descriptors. يجب أن يضمن اتساق الحالة وسلامة التزامن.

### 6.1 Register

قبل تعديل الحالة يجب التحقق من:

1. صلاحية الهوية.
2. وجود callbacks التهيئة والتنظيف الإلزامية وفق lifecycle contract.
3. عدم وجود هوية مسجلة مسبقاً.
4. عدم وجود lifecycle lease يمنع التعديل.
5. صلاحية كل بيانات الإدخال المطلوبة.

عند النجاح فقط يضاف descriptor كاملاً ويزداد revision مرة واحدة. عند الفشل لا تتغير الحالة ولا revision. لا ينفذ Register أي callback ولا يبدأ النظام.

### 6.2 Unregister

يرفض الإلغاء إذا كان descriptor غير موجود، أو كان السجل محجوزاً، أو كان هناك مستهلك يعتمد عليه اعتماداً إلزامياً. يجب فحص الاعتماديات قبل الحذف، وتنفيذ العملية كوحدة ذرية.

إزالة provider اختياري يجب ألا تحذف المستهلك؛ تصبح الخطة التالية قادرة على إصدار diagnostic بغياب الاعتماد الاختياري.

### 6.3 Find وSnapshot

يجب أن توفر عمليات القراءة رؤية متماسكة:

- لا يرى القارئ إدخالاً جزئياً.
- لا تعيد API مراجع إلى عناصر داخل خريطة محمية بعد تحرير القفل.
- تمثل كل snapshot حالة واحدة للسجل.
- يجب أن تكون `SnapshotWithRevision` متزامنة منطقياً: revision والبيانات من اللحظة نفسها.
- توثيق تكلفة نسخ descriptors وcallbacks وملكية النسخ.
- ترتيب المخرجات حتمي أو يتم فرزها صراحة قبل بناء plan.

### 6.4 Revision

revision عداد رتيب لكل تغيير ناجح يغير الحالة المرئية. لا يزيد عند رفض العملية أو عند no-op. يجب أن تكون الزيادة محمية بالتزامن، وألا يحدث wraparound بصمت.

يجب إرفاق revision المصدر بكل `DependencyPlan`. الخطة القديمة يجب أن تكون قابلة للاكتشاف وإعادة الحل قبل التنفيذ، لا أن تنفذ على افتراض أن السجل لم يتغير.

### 6.5 Lifecycle lease

يسمح السجل بمنسق lifecycle واحد فقط في الوقت نفسه، ويمنع Register/Unregister/Clear خلال الحجز. يجب أن يكون اكتساب الحجز وتحريره متوازنين في كل المسارات بما فيها الفشل والاستثناء والتدمير.

لا يجوز حدوث double release أو underflow أو ترك السجل مجمداً بعد فشل التهيئة. يجب اختبار التنافس بين منسقين وإثبات أن واحداً فقط يكتسب الحجز.

### 6.6 Clear وSize

- `Size` قراءة آمنة متزامنة.
- `Clear` يرفض أثناء lease.
- المسح الفعلي يرفع revision مرة واحدة.
- مسح سجل فارغ لا يغير revision.
- لا يستخدم Clear بديلاً عن إيقاف lifecycle للأنظمة.

## 7. SubsystemDependencyGraph

### 7.1 اتجاه الحافة

يجب تثبيت الاتجاه:

`consumer -> provider`

أي أن المستهلك يحتاج المزوّد. لذلك يجب أن يسبق provider المستهلك في startup order، وأن يتوقف المستهلك قبل provider في shutdown order. قلب الاتجاه خطأ معماري حتى لو بدا ترتيب رسم صغير مقبولاً.

### 7.2 AddNode

يرفض الهوية غير الصالحة أو العقدة المكررة دون تغيير الرسم. لا يترك إدخالاً جزئياً عند الفشل.

### 7.3 AddDependency

يتحقق من وجود الطرفين، وعدم self-dependency، وعدم تكرار الحافة، وعدم تكوين دورة. الإضافة ذرية: إما أن تعتمد الحافة كاملة أو لا تترك أي أثر.

إذا أعيد بناء plan بعد كل حافة لاكتشاف الدورة، يجب قياس التكلفة على أحجام حقيقية. يمكن تحسين الخوارزمية لاحقاً بشرط الحفاظ على الذرية والدلالة نفسها.

### 7.4 RemoveNode

يحذف العقدة وكل الحواف الداخلة والخارجة المرتبطة بها كوحدة واحدة. لا يترك endpoints تشير إلى عقدة محذوفة.

### 7.5 ثوابت graph

بعد كل عملية ناجحة:

- كل ID صالح وفريد.
- كل طرف حافة موجود.
- لا self-edges ولا duplicate edges.
- لا دورات في graph المستخدم لترتيب lifecycle.
- لا حالة جزئية مرئية لـ BuildPlan.
- النتائج لا تعتمد على ترتيب إدخال العقد والحواف.

## 8. TopologicalSorter

يجب أن يخرج ترتيباً يسبق فيه كل provider كل consumer يعتمد عليه.

### الحتمية

عند وجود عدة عقد جاهزة، الاختيار وفق ترتيب كلي ثابت للـ ID، وليس hash iteration أو توقيت threads أو ترتيب الإدخال.

### كشف الدورة

إذا لم تُخرج كل العقد، توجد دورة. يجب إرجاع `CycleDetected`، ويفضل أن يتضمن diagnostic مسار الدورة أو العقد المشاركة. لا يجوز تقديم ترتيب جزئي على أنه خطة صالحة.

### التعقيد

يجب توثيق التعقيد وفق هياكل البيانات الفعلية. عند استعمال خرائط ومجموعات مرتبة، لا يصح وصف التعقيد بأنه `O(V+E)` بإطلاق؛ إدارة مجموعة الجاهزين تضيف عوامل لوغاريتمية. المطلوب أداء مقاس وحتمية موثقة.

## 9. DependencyPlan

يجب أن تكون الخطة نتيجة تحليل وليست أمراً تنفيذياً، وأن تحتوي:

- `startup_order`: providers قبل consumers.
- `shutdown_order`: ترتيب الإيقاف العكسي.
- `stages`: مجموعات لا يفرض graph ترتيباً داخلياً بينها.
- `ordering_reasons`: الاعتماديات التي فرضت ترتيب كل نظام.
- `dependents`: المستهلكون لكل provider.
- `diagnostics`: ملاحظات الاختيار والاعتماديات الاختيارية.
- `registry_revision`: revision snapshot المصدر.

كل provider يجب أن يكون في مرحلة أسبق من consumer. يمكن أن يتساوى نظامان في المرحلة فقط إذا لم يفرض graph مسار اعتماد بينهما. تساوي المرحلة لا يعني وجوب تشغيلهما بالتوازي؛ ذلك قرار lifecycle وموارد مستقل.

يجب أن يكون shutdown order عكس startup order، وأن تفسر `ordering_reasons` الحواف الحقيقية دون إضافة أسباب غير موجودة.

## 10. DependencyValidator

يجب أن يكون التحقق مستقلاً عن البناء والتنفيذ، بلا تعديل للـ Registry أو descriptors وبلا callbacks.

### التحقق البنيوي

- IDs صالحة وفريدة.
- عدم وجود self-dependency أو اعتماديات مكررة.
- نطاقات إصدار منطقية.
- قيود منصة وقدرات قابلة للتفسير.
- أنواع الاعتماد صحيحة.

### التحقق الدلالي

- Required: يجب وجود provider صالح ومتاح ومتوافق في السياق.
- Optional: يجوز غيابه أو عدم توفره، مع diagnostic وعدم إضافة حافة إلى graph المختار.
- يجب تحديد سياسة provider الموجود لكن إصداره غير متوافق مع Optional. السياسة المستهدفة الموصى بها: اعتباره غير قابل للاستخدام اختيارياً وإصدار warning، إلا إذا أعلن العقد معنى أشد. يجب توحيد ذلك بين Validator وResolver وBuilder.
- لا تنشأ حافة إلى provider غير متاح على المنصة.
- لا يتم تجاهل Required بسبب عدم تقييم سياق المستهلك أو provider.

### الأخطاء

يجب أن تكون الرموز معيارية، ومنها `InvalidArgument` و`AlreadyExists` و`NotFound` و`MissingDependency` و`PlatformMismatch` و`VersionMismatch` و`CycleDetected` و`Busy` و`InvalidState`.

لا ينبغي أن يعتمد المستهلك على تحليل نص الرسالة لاستخراج نوع الخطأ. الرمز هو العقد، والرسالة سياق بشري.

## 11. DependencyGraphBuilder

يبني graph من descriptors تم التحقق منها:

1. ينشئ عقدة واحدة لكل descriptor مختار.
2. يضيف حواف الاعتماديات المختارة فقط.
3. لا ينشئ عقداً ضمنية لمزوّد غائب.
4. لا يحول Optional الغائب إلى حافة.
5. لا يخفي Required مفقوداً.
6. يحافظ على اتجاه consumer-to-provider.
7. لا يعدل Registry أو يشغل أنظمة أو يحفظ ملفات.
8. يعيد graph مستقلاً عن بيانات المصدر.

أي تناقض يجب أن ينتج فشلاً واضحاً، لا graph ناقصاً يبدو صالحاً.

## 12. DependencyResolver

يجب أن يتبع الحل تسلسلاً ذرياً مفاهيمياً:

1. التقاط `SnapshotWithRevision` واحدة.
2. تقييم المنصة والقدرات على snapshot نفسها.
3. التحقق من descriptors والاعتماديات.
4. اختيار الأنظمة المتاحة.
5. بناء graph المختار.
6. استخراج plan.
7. وضع revision اللقطة في plan.
8. إضافة diagnostics للاعتماديات الاختيارية غير المختارة.
9. إرجاع plan كاملة أو خطأ، دون نجاح جزئي.

يجب عدم الخلط بين «مسجل» و«قابل للاستخدام في هذا السياق». يجب ألا يقرأ Resolver أجزاء من registry في أوقات مختلفة. نفس snapshot والسياق يجب أن ينتجا plan وتشخيصات متطابقة.

## 13. التزامن وسلامة الذاكرة

المتطلبات:

- حماية كل الحالة المشتركة بقفل مناسب.
- عدم إرجاع مراجع داخلية بعد تحرير القفل.
- عدم تنفيذ callbacks أو كود مستهلك تحت قفل Registry.
- عدم مشاركة حاويات قابلة للتعديل بين snapshot والمصدر.
- بقاء snapshot وplan صالحتين بعد تعديلات لاحقة.
- تحديد قابلية مشاركة graph للقراءة والكتابة بين threads.
- منع lock-order inversion عند التكامل مع lifecycle.
- تحرير lease في جميع مسارات الخروج.
- استخدام RAII للأقفال والحجوزات والموارد.
- تحويل الاستثناءات عند حدود API إلى Result/diagnostic دون ترك حالة جزئية.

يجب تحديد ملكية كل descriptor وcallback وsnapshot وplan بوضوح؛ لا يكفي أن تكون الدوال محمية بmutex إذا ظلت أعمار الكائنات غير محددة.

## 14. الأمان والموثوقية وحدود الموارد

قد تأتي metadata من مشروع أو إضافة أو نظام آخر؛ لذلك تعامل معها كمدخل غير موثوق حتى التحقق.

- حدود واضحة لطول ID والوصف وعدد الاعتماديات وحجم graph.
- منع الإدخال المتكرر أو الكثيف الذي يسبب استهلاكاً غير محدود.
- لا تنفذ مسارات أو أوامر أو شيفرات واردة في metadata.
- لا تسرب أسراراً أو مسارات خاصة في diagnostics.
- لا تنتج دورة أو dependency injection ترتيباً جزئياً قابلاً للتنفيذ.
- ضع حدوداً للوقت والذاكرة أو إلغاء التحليل إذا استُخدم المحرك على graph غير موثوق كبير.
- اجعل التشخيصات قابلة للتصريف أو محدودة حتى لا تنمو بلا سقف.

## 15. الأداء وقابلية التوسع

يجب قياس:

- Register/Unregister/Find/Snapshot.
- تكلفة نسخ descriptors وcallbacks.
- Validate حسب عدد العقد والحواف.
- BuildGraph وTopological Sort.
- اكتشاف دورة عند إضافة حافة.
- الذاكرة لكل عقدة وحافة وplan.
- أثر الاعتماديات الاختيارية.
- Registry تحت قراءات متوازية وتنافس كتابة.
- زمن Resolve من snapshot إلى plan.

يجب أن تتضمن تقارير القياس حجم graph وتوزيع درجات العقد والبيئة وعدد التكرارات. لا تعلن أرقاماً دون قياس قابل لإعادة الإنتاج، ولا تضحي بالحتمية أو سلامة التحديث من أجل تحسين غير مثبت.

## 16. استراتيجية الاختبار المطلوبة

وجود test source أو CTest registration لا يعني أن الاختبار نُفذ أو نجح.

### 16.1 Unit

**الإصدار والهوية:** إصدار صالح، مكونات ناقصة/زائدة/فارغة، suffix غير رقمي، overflow، الأصفار البادئة والمسافات، round-trip، IDs فارغة وطويلة وغير صالحة ومكررة.

**المنصة والقدرات:** منصة غير مقيدة، مسموحة وغير مسموحة، كل القدرات، قدرة مفقودة، تطبيع الأسماء.

**Registry:** تسجيل صالح ومكرر وغير صالح، إلغاء موجود وغير موجود، منع حذف provider مطلوب، snapshots مستقرة، SnapshotWithRevision متسقة، revision يتغير عند mutation ناجح فقط، Clear فارغ وغير فارغ وأثناء lease، توازن lease.

**Graph/Sorter:** graph فارغ، عقدة واحدة، سلسلة، عدة عقد جاهزة، مراحل، self-edge، endpoint مفقود، duplicate edge، دورة مباشرة وغير مباشرة، إزالة عقدة، provider-before-consumer، عكس shutdown.

**Validator/Builder/Resolver:** Required موجود ومفقود، Optional موجود ومفقود وغير متاح، حدود الإصدار، نطاق متناقض، provider غير متوافق، platform mismatch، ترتيب إدخال مختلف، plan حتمية، revision صحيح، عدم وجود عقد غير مختارة، عدم نجاح جزئي.

### 16.2 Property-based

توليد DAG عشوائية وإثبات:

- كل عقدة تظهر مرة واحدة في startup order.
- كل provider يسبق كل consumer.
- shutdown عكس startup.
- ordering reasons تطابق الحواف.
- تبديل ترتيب الإدخال لا يغير النتيجة.
- حافة تسبب دورة ترفض دون تغيير graph.
- إزالة العقدة لا تترك endpoints يتيمة.

### 16.3 Concurrency

- عدة readers بالتزامن.
- تنافس Register/Unregister مع Find/Snapshot.
- تنافس lifecycle orchestrators على lease.
- محاولة تعديل السجل أثناء lease.
- snapshots خلال عمليات mutation.
- Resolve متزامن على snapshots مستقلة.
- ThreadSanitizer أو مكافئ عند توفره.

### 16.4 Failure recovery

- فشل validation.
- فشل AddDependency بسبب cycle مع إثبات rollback.
- فشل تخصيص إن أمكن حقن allocator.
- فشل Resolve بعد اكتساب lease.
- إعادة المحاولة بعد الفشل.
- إثبات أن Registry وGraph لم يتغيرا عند رفض العملية.
- عدم بقاء lease أو بيانات جزئية.

### 16.5 Security/resource limits

IDs وأوصاف ضخمة، عدد اعتماديات كبير، graph كثيف، دورة طويلة، overflow، علاقات مكررة، diagnostics لا تسرب معلومات حساسة، وحدود وقت وذاكرة لمدخلات غير موثوقة.

### 16.6 Integration/packaging

- plan من Resolver يستهلكها LifecycleOrchestrator.
- فشل Resolve يمنع lifecycle callbacks.
- lease يمنع Registry mutation أثناء lifecycle.
- header isolation.
- install/consume من prefix نظيف يضمّن الرؤوس ويربط `GPlatform::Subsystems`.
- لا يحتاج المستهلك مسارات source-tree.

### 16.7 Benchmarks

تكون benchmarks منفصلة عن Unit Tests. لا تجعل assertions حساسة لسرعة جهاز بعينه. قارن النتائج في بيئة ومنهج متطابقين.

## 17. التكامل مع محرك DependencyGraph العام

يجب الحفاظ على نموذجين منفصلين:

1. **Subsystem Lifecycle Graph:** عقده الأنظمة الفرعية المسجلة وحوافه تحدد ترتيب lifecycle؛ يملكه `GPlatform::Subsystems`.
2. **General Dependency Graph:** عقده وحوافه عامة للأصول والحزم والخدمات والقدرات والسياقات واللقطات والتغييرات؛ يملكه `GPlatform::DependencyGraph`.

يمكن لطبقة أعلى أن تحول بينهما عبر Adapter صريح يحفظ الهوية وprovenance والدلالة. لا تخلط `SubsystemId` مع Graph Node ID، ولا تعتبر `DependencyPlan` خطة عامة لحل الأصول.

## 18. التكامل مع محولات الأنظمة

محولات `integrations/` هي التي تترجم Runtime وPlayer وRenderer وScene وCooker وMemory Resources إلى descriptors. يجب أن:

- تعلن IDs ثابتة وفريدة.
- تعلن إصدار عقد النظام الفعلي.
- تصف dependencies الحقيقية فقط.
- تحدد platform/capabilities التي يحتاجها النظام فعلاً.
- تجعل callbacks رقيقة وتفوض العمل للنظام المالك.
- لا تستخدم dependency لتجاوز مشكلة include أو build order.
- لا تنتج نجاحاً زائفاً عند غياب النظام الحقيقي.
- تبقى خارج مكتبة النواة لتجنب الاعتماد العكسي.

اختبارات المحولات تكون Integration منفصلة، لا جزءاً من مسؤولية SubsystemCore.

## 19. CMake والتوزيع

وفق تنظيم البناء الحالي، يجب أن يبقى الملف ضمن هدف `GPlatformSubsystems` مع `SubsystemSupport.cpp` و`SubsystemLifecycle.cpp`، مستقلاً عن `GPlatformDependencyGraphCore`.

العقد:

- C++20.
- ربط `Threads::Threads` عند الحاجة الفعلية.
- `CXX_EXTENSIONS OFF`.
- `POSITION_INDEPENDENT_CODE ON`.
- مسارات BUILD_INTERFACE وINSTALL_INTERFACE صحيحة.
- تحذيرات مترجم مناسبة.
- عدم إدراج ملفات الاختبار أو benchmark في مكتبة الإنتاج.
- عدم ترجمة الملف في أكثر من هدف إنتاجي.
- تثبيت الرؤوس العامة المطلوبة.
- تصدير `GPlatform::Subsystems` بصورة متطابقة مع الاسم المستعار في build tree.
- اختبار install/consume مستقل خارج source tree.

لا تضف `GPlatformDependencyGraphCore` إلى تبعيات `GPlatformSubsystems` لمجرد تشابه الاسم أو اشتراكهما في المجلد.

## 20. سياسة التطوير والصيانة

أي capability جديدة يجب أن تمر بالخطوات التالية:

1. تحديد العقد العام المالك.
2. إثبات أن المسؤولية تقع ضمن هذا الملف.
3. تحديد success/failure semantics والحالات الحدية.
4. تحديد التزامن والملكية والعمر.
5. تحديد أثر التغيير على determinism وrevision وplan.
6. إضافة الاختبارات المناسبة.
7. تحديث CMake فقط إذا تغيرت ملكية المصدر أو التبعية.
8. تحديث الوثائق التابعة للعقد.
9. فحص التوافق مع المستهلكين.

إذا كبر الملف أو ظهرت حدود مسؤولية مستقلة، يمكن تقسيم التنفيذ إلى translation units مع بقاء API العام مستقراً، بشرط عدم وجود duplicate symbols أو ترجمة مكررة أو كسر لملكية CMake. لا تنقل إليه lifecycle أو diagnostics أو adapters أو persistence العامة لمجرد تجميع الشيفرة.

## 21. معايير القبول

- [ ] الهوية مستقرة وصحيحة وصياغتها موثقة.
- [ ] Parse/ToString صارمان وحتميان ومختبران.
- [ ] قيود المنصة والقدرات نقية ومتسقة.
- [ ] Registry يضمن uniqueness وatomic mutation وsnapshot/revision consistency.
- [ ] lifecycle lease يمنع mutation ويحرر في كل المسارات.
- [ ] Unregister لا يحذف provider مطلوباً.
- [ ] graph يفرض اتجاه consumer-to-provider.
- [ ] كل mutation فاشل يترك الحالة السابقة دون تغيير.
- [ ] TopologicalSorter حتمي ويرفض الدورات.
- [ ] startup يضع providers قبل consumers.
- [ ] shutdown يعكس startup.
- [ ] stages وordering reasons وdependents متسقة.
- [ ] Validator يميز Required وOptional والمنصة والإصدار.
- [ ] Builder لا ينشئ عقداً أو حواف غير مختارة.
- [ ] Resolver يستخدم snapshot واحدة ويربط الخطة بالـ revision الصحيح.
- [ ] النواة لا تنفذ lifecycle callbacks أو عمليات خارجية.
- [ ] لا يوجد اعتماد دائري مع محرك DependencyGraph العام.
- [ ] Unit وProperty وConcurrency وFailureRecovery وSecurity/ResourceLimit tests فعالة.
- [ ] install/consume وheader isolation فعالة.
- [ ] تقارير البناء والاختبارات تميز المخطط من المنفذ فعلياً.
- [ ] لا توجد ادعاءات أداء أو استقرار بلا قياسات قابلة لإعادة الإنتاج.

## 22. نطاق المراجعة وحدود الإثبات

أُعيد فحص شجرة `main` وجرد الملفات، وقراءة ملف `SubsystemCore.cpp` والعقود والملفات القريبة التي تؤثر مباشرة في معناه، ومنها:

- `Subsystems/CMakeLists.txt` و`DependencyGraph/CMakeLists.txt`.
- `Subsystems/README.md` و`Subsystems/src/README.md`.
- الرؤوس `DependencyGraph.hpp` و`Registry.hpp` و`SubsystemDependencyGraph.hpp` و`SubsystemDescriptor.hpp` و`SubsystemVersion.hpp` و`SubsystemPlatformConstraints.hpp`.
- الرؤوس `DependencyPlan.hpp` و`DependencyGraphBuilder.hpp` و`DependencyValidator.hpp` و`DependencyResolver.hpp` و`SubsystemDependency.hpp` و`SubsystemId.hpp`.
- `SubsystemLifecycle.cpp` و`SubsystemSupport.cpp).
- `SubsystemsTests.cpp` و`DependencyResolverTests.cpp`.
- جرد الشجرة الفرعية DependencyGraph وملفاتها.

**حدود المراجعة:** شجرة المستودع عند هذا المرجع تضم 3,029 مدخلاً، منها 2,021 ملفاً (blob). ويضم مجلد DependencyGraph نحو 255 مدخلاً، منها 235 ملفاً. لم تتم قراءة المحتوى الكامل لكل ملف من ملفات المستودع البالغ عددها 2,021 في هذه المهمة؛ لذلك لا أدعي مراجعة حرفية شاملة لكل ملف في المشروع. جرى جرد الشجرة ثم قراءة الملف المستهدف وعقوده والملفات ذات الصلة المباشرة. ولا تحل القراءات السابقة محل هذه الإعادة.

**حالة التحقق:** لم يتم تشغيل CMake أو تجميع C++ أو تشغيل CTest أو benchmark في بيئة Windows/MSVC. وجود test source أو CTest registration لا يثبت النجاح. ولم يتم تشغيل GitHub Actions؛ تشغيلها يظل يدوياً من طرف مالك المستودع.

**الخلاصة:** يجب أن تكون `SubsystemCore.cpp` نواة حتمية وآمنة للتزامن وذات تغييرات ذرية للتحقق من الأنظمة الفرعية وتسجيلها وحل اعتمادياتها وإنتاج خطة lifecycle قابلة للتفسير. نجاح الترجمة وحده لا يثبت صحة ترتيب الاعتماديات أو سلامة التزامن أو rollback؛ هذه خصائص لا تثبت إلا باختبارات سلوكية فعلية.
