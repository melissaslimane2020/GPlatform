# Audio Automation — الوثيقة الرسمية للتقييم والعقد المعماري وخارطة الطريق الاحترافية

> **المشروع:** GPlatform  
> **المستوى:** Level 7 — Audio Engine and Audio Workstation  
> **النظام:** System 62 — Audio Automation  
> **المسار المالك:** `Levels/Level_7_Audio_Engine_and_Audio_Workstation/AudioAutomation/`  
> **الفرع المرجعي:** `main`  
> **نوع الوثيقة:** تقييم مصدر حالي + مواصفة هندسية مستهدفة + فجوات + خطة تنفيذ واختبارات  
> **الحالة:** وثيقة تخطيط ومواصفات. لا تعني أن الميزات المستقبلية منفذة أو مدمجة.

هذه الوثيقة تميّز بين **ما تمت مراجعته في المصدر الحالي**، و**ما هو غير موجود في الوحدة بحسب الملفات التي تمت مراجعتها**، و**ما ينبغي تنفيذه**. لا يُعلن اكتمال أي بند قبل وجود تنفيذ حقيقي، وربطه بمستهلك فعلي، وإثباته باختبارات مناسبة.

---

## 1. الملخص التنفيذي

Audio Automation هو النظام الذي يجعل قيم معلمات الصوت تتغير مع الزمن أو مع موضع التشغيل، بدلاً من بقائها ثابتة. يمكنه التحكم في مستوى المسار، Pan، Pitch، معلمات المؤثرات، الإرسال إلى Bus، خصائص الصوت المكاني، وغيرها من المعلمات القابلة للأتمتة.

في GPlatform، الوحدة الحالية تقدم **نواة بيانات قابلة للاستخدام**: مسار Automation يحفظ نقاطاً مرتبة بحسب رقم الإطار الصوتي، ويقيّم قيمة بين النقاط بالاستيفاء الخطي، مع Binding يصف نوع الهدف ومعلمته، وTrack يجمع الاثنين. توجد اختبارات مركزة لهذه السلوكيات.

لكن الوحدة بصورتها التي تمت مراجعتها **ليست بعد نظام Automation متكاملاً لمحطة عمل صوتية**. لا يظهر في حدود الملفات التي تمت مراجعتها محرك تشغيل يستهلك المسارات ويطبق القيم على وجهات Audio Engine، ولا Transport/Tempo integration، ولا تسجيل Touch/Latch/Write، ولا منحنيات متعددة، ولا Undo/Redo، ولا حفظ جلسات بإصدار، ولا محرر Timeline/Lanes. كما أن CMake يعرّف الهدف كـ INTERFACE header-only؛ لذلك وجود API لا يثبت وجود مسار تنفيذ حي.

**القرار الهندسي الموصى به:** الاحتفاظ بالنواة الحالية وتطويرها تدريجياً إلى منظومة Automation ذات أربعة أجزاء واضحة:

1. **Automation Model:** بيانات المسارات والنقاط والمنحنيات والهوية والوحدات.
2. **Automation Runtime:** تحويل زمن النقل إلى عينات، وتقييم القيم، وإنتاج تغييرات آمنة للمعلمات.
3. **Automation Recording & Editing:** تسجيل الحركات وتحريرها مع Undo/Redo.
4. **Workstation Integration:** عرض المسارات والتحرير وربطها بالـ Transport والـ Mixer والـ DSP والـ Plugin/Parameter Registry.

يجب ألا يقوم Audio callback بقراءة هياكل بيانات قابلة للتعديل من واجهة المستخدم، أو بتخصيص ذاكرة، أو بانتظار قفل غير محدود. يجب تجهيز بيانات التشغيل مسبقاً ونشر Snapshot/Command آمن ومحدود الكلفة إلى مسار الصوت.

## 2. ما وظيفة النظام وما حدوده؟

### 2.1 المسؤوليات الأساسية

- حفظ Automation Lanes مرتبطة بهدف ومعلمة محددين.
- تمثيل النقاط الزمنية بدقة صوتية أو موسيقية حسب Time Domain معلن.
- تقييم القيمة عند زمن محدد.
- دعم أشكال المقاطع بين النقاط، لا الاقتصار على Linear.
- تشغيل الأتمتة مع Transport، بما في ذلك البدء من منتصف المشروع والإيقاف والإيقاف المؤقت والبحث Loop/Seek.
- تسجيل تحركات المستخدم أو MIDI/Controller وفق أوضاع كتابة معلنة.
- تطبيق القيم على Parameter Targets عبر عقد موحد وآمن.
- الحفاظ على سلامة البيانات عند التعديل والحفظ والاسترجاع.
- توفير Undo/Redo وعمليات تحرير غير مدمرة.
- تشخيص الهدف المفقود أو المعلمة التي تغيرت أو المسار غير الصالح.
- توفير بيانات قابلة للعرض في Workstation دون جعل واجهة المستخدم مالكة لمحرك التشغيل.

### 2.2 ما لا ينبغي أن يملكه

- لا يمتلك Audio Device أو Audio Callback.
- لا ينشئ Thread Pool خاصاً به.
- لا يملك DSP processors أو Mixer buses؛ بل يرسل قيم التحكم إلى واجهاتهم.
- لا يملك ملفات الصوت الأصلية أو قاعدة أصول بديلة عن Level 2.
- لا يعتمد على Workstation UI لتشغيل Automation.
- لا يقرأ عناصر واجهة المستخدم من خيط الصوت.
- لا يفرض على أنظمة Level 1–6 الاعتماد عليه؛ اتجاه الاعتماد من المستويات الأدنى إلى الأعلى ممنوع.

## 3. التدقيق الحالي — ما هو موجود فعلاً؟

### 3.1 الملفات التي تمت مراجعتها

| الملف | ما يظهر في المصدر |
|---|---|
| `AudioAutomation.hpp` | تعريف Key وLane وTargetKind وParameter وBinding وTrack |
| `CMakeLists.txt` | هدف CMake من نوع INTERFACE باسم `GPlatformAudioAutomation` وAlias باسم `GPlatform::AudioAutomation` |
| `tests/AudioAutomationTests.cpp` | اختبارات إدراج وترتيب واستبدال وحذف وتقييم واستيراد دفعي وBinding وTrack |
| `README.md` | وصف موجز للنواة وحدودها الحالية وطريقة تضمينها وبنائها |

### 3.2 القدرات الموجودة

- `AudioAutomationKey` يحفظ `frame` من نوع `uint64_t` و`value` من نوع `float`.
- `AudioAutomationLane` يخزن النقاط مرتبة باستخدام `lower_bound`.
- إدراج نقطة في Frame موجود يستبدل قيمتها بدلاً من إنشاء نقطة مكررة.
- حذف نقطة بواسطة Frame، ومسح المسار، وفحص العدد/الفراغ، وقراءة النقاط كـ span ثابت.
- `Evaluate` ينفذ استيفاءً خطياً بين نقطتين متجاورتين، ويثبت قيمة أول/آخر نقطة خارج المجال، ويعيد fallback عندما يكون المسار فارغاً.
- `Assign` يتحقق من ترتيب النقاط وصلاحية القيم في Lane مؤقت قبل استبدال البيانات الحالية؛ وهذا يوفر سلوكاً معاملاتيّاً عند فشل الإدخال.
- التحقق من finite values وحدود القيمة الدنيا/العليا أثناء الإدراج.
- `AudioAutomationBinding` يحدد نوع الهدف: Bus أو DspEffect أو AudioSource أو AudioVoice، ومعرف الهدف وفهرس المؤثر والمعلمة.
- `IsValid` يطبق قواعد أولية لاختيار المعلمات المسموح بها لكل نوع هدف.
- `AudioAutomationTrack` يجمع Binding وLane ويتحقق من صلاحية كليهما.
- يوجد هدف CMake مستقل واختبار مسجل عند تفعيل `GPLATFORM_AUDIO_BUILD_TESTS`.

### 3.3 حدود دقيقة لما تثبته الملفات الحالية

- الاختبار يثبت سلوك النواة المختبر فقط؛ لا يثبت تطبيق القيمة على Mixer أو DSP أثناء التشغيل.
- وجود تعليق يقول إن القيم المقيمة تطبق على وجهة حية لا يعوض غياب كود الربط الفعلي في الوحدة.
- وجود Binding لا يثبت أن كل targetId يتم حله إلى كائن حي أو أن parameter موجود فعلاً.
- `std::vector` مناسب لنموذج تحرير على Control Thread، لكنه لا ينبغي أن يتعرض لتعديل متزامن مع Audio Thread.
- `frame` وحده لا يحدد إن كان الزمن Audio Frames أو Timeline Frames أو أي Timebase آخر ما لم يوثق العقد ذلك في كل نقطة تكامل.
- المجال الافتراضي 0.0–4.0 غير مناسب لكل المعلمات؛ Pan وdB وFrequency وBoolean وDiscrete parameters لها وحدات ونطاقات مختلفة.
- الاستيفاء الخطي وحده لا يكفي للأتمتة الاحترافية؛ خصوصاً المفاتيح المتقطعة، والتحكم في الكسب بالديسيبل، والمنحنيات الموسيقية.
- `effectIndex` وحده قد يصبح غير مستقر عند إعادة ترتيب سلسلة المؤثرات؛ يلزم هوية مستقرة للمؤثر.
- قواعد `IsValid` الحالية أولية، ولا تستبدل Parameter Registry الذي يعرف المدى والوحدة والدقة ونوع المعلمة ووجودها الفعلي.
- الاختبارات الحالية تعتمد على `assert` في ملف اختبار واحد، ولا تغطي التشغيل اللحظي أو التسجيل أو التزامن أو الاستمرارية أو الأداء.

## 4. الفجوات الرئيسية التي يجب سدها

### P0 — صحة الزمن والتشغيل الآمن

1. تعريف Time Domain صريح: AudioFrame، Beat/PPQ، أو ProjectTime، مع تحويلات واضحة.
2. ربط Automation بالـ Transport الحقيقي: Play، Stop، Pause، Seek، Loop، تغيير Tempo، وبدء التشغيل من موضع غير الصفر.
3. محرك Runtime يقيّم المسارات عند موضع التشغيل ويطبق القيم على الأهداف الحقيقية.
4. ضمان أن Audio Thread لا يقرأ `std::vector` يتم تعديله من Control Thread.
5. نشر بيانات جاهزة للصوت عبر immutable snapshots أو buffers مزدوجة/رسائل محدودة ومسبقة التخصيص، مع بروتوكول عمر واضح.
6. منع تخصيص الذاكرة، وعمليات I/O، والـ mutex غير المحدود، والبحث عن أسماء/سلاسل في Audio Callback.
7. تعريف سلوك القفز الزمني وLoop boundaries وعدم فقدان الأحداث عند عبور حدود Buffer.

### P1 — نموذج احترافي للمنحنيات والمعلمات

- أشكال Segment: Step، Linear، Smooth، Ease In، Ease Out، Bezier/Cubic عند الحاجة.
- دعم Continuous وBoolean وInteger/Enum parameters؛ القيم المتقطعة يجب ألا تمر باستيفاء مستمر غير صحيح.
- وحدات واضحة: normalized، Linear Gain، dB، Hz، seconds، semitones، radians/degrees، percentage، enum.
- Range وDefault وStep Size وLogarithmic/Linear scaling وRead-only metadata لكل Parameter.
- قيمة آمنة عند فقدان Binding، وسلوك واضح عند حذف Plugin أو تغيير Preset أو إعادة ترتيب DSP chain.
- معالجة Parameter smoothing مع فصلها عن شكل Automation؛ لا تستخدم smoothing لإخفاء أخطاء توقيت الأتمتة.
- دعم منحنيات Gain التي تراعي المجال السمعي عند الحاجة، مع توثيق هل يتم interpolation في linear amplitude أو dB.

### P2 — التسجيل والتحرير

- Automation Modes: Read، Touch، Latch، Write، مع تحديد سلوك كل وضع بدقة.
- Record Arm مستقل للمسار أو الهدف، ومنع الكتابة غير المقصودة.
- تسجيل الحركات من Mixer faders وPan وDSP controls وPlugin parameters وMIDI/Controller mapping.
- تقليل النقاط المسجلة دون تغيير الشكل السمعي بشكل ملحوظ (adaptive thinning/tolerance).
- تحرير النقاط: إضافة، تحريك، حذف، تحديد متعدد، نسخ/لصق، قص/نقل نطاق، quantize/snap.
- Undo/Redo لكل Gesture/Transaction وليس لكل Mouse move.
- Draw/Freehand mode، تحديد شكل المقاطع، وتحرير نطاق كامل.
- حالات Touch override: عند لمس المستخدم للمعلمة أثناء Read، يجب تعريف هل تتوقف القراءة مؤقتاً وكيف تعود إليها.

### P3 — Workstation وبيانات المشروع

- Automation Lanes تظهر تحت Track أو Device/Plugin parameter.
- Parameter chooser يعرض المعلمات المتاحة فعلياً فقط.
- أدوات تحرير مرئية: نقاط قابلة للسحب، منحنى، شبكة زمنية، قيم دقيقة، تكبير وتصغير، Scroll، Snap.
- إظهار وضع Read/Touch/Latch/Write وحالة Record Arm.
- حفظ واسترجاع Automation داخل Project/Session بصيغة versioned.
- معرفات مستقرة للـ Track/Device/Parameter؛ لا تعتمد على أسماء العرض وحدها.
- Migration للنسخ القديمة وUnknown fields دون إتلاف البيانات.
- Missing-target diagnostics: الاحتفاظ بالمسار غير المرتبط، تعطيله بأمان، وإعادة تفعيله عند عودة الهدف.
- Autosave/Recovery إذا كانت بنية Workstation تدعم ذلك، مع حفظ متسق للـ automation edits.

### P4 — احتراف الأداء والاعتمادية

- اختبار Real-Time Safety وتحليل allocations والـ locks في Audio callback.
- Benchmarks لعدد كبير من المسارات والنقاط، ولعدد كبير من المعلمات.
- Telemetry: عدد المسارات الفعالة، عدد الأحداث لكل Buffer، وقت التقييم، missed/late events، وعدد bindings المفقودة.
- اختبار طويل المدى مع Seek/Loop/Tempo changes وتغيير الأجهزة.
- Fuzzing لملفات الجلسات والمدخلات الزمنية والقيم غير الصالحة.
- Sanitizers واختبارات ThreadSanitizer حيث تدعم بيئة البناء ذلك.
- توافق إصدارات Schema وAPI موثق.
- قياس أثر Automation على ميزانية الصوت عند أحجام Buffer ومعدلات Sample Rate مختلفة.

## 5. المعمارية المستهدفة

### 5.1 طبقات النظام

```text
Workstation UI / Controller Surfaces
              |
              v
Automation Editing & Recording
  - gestures / modes / undo-redo
              |
              v
Automation Project Model
  - tracks / lanes / points / curves
  - stable target and parameter IDs
              |
              v
Automation Compiler / Snapshot Builder
  - validate / resolve / sort / compile
  - precompute segment coefficients
              |
              v
Automation Runtime Scheduler
  - transport time -> audio frame
  - block events / sample-accurate evaluation
              |
              v
Real-Time Safe Parameter Bridge
  - bounded commands / immutable buffers
              |
       +------+------+------+
       |             |      |
       v             v      v
     Mixer          DSP   Sources/Voices
       |             |      |
       +-------------+------+
                     |
                 Audio Output
```

هذه حدود معمارية مستهدفة، وليست وصفاً لما تم تنفيذه حالياً.

### 5.2 نموذج البيانات المقترح

تطوير المفاهيم الحالية دون هدم التوافق بلا داعٍ:

- `AutomationId`: هوية مستقرة للمسار.
- `AutomationTargetId`: هوية مستقرة للهدف.
- `ParameterId`: هوية ثابتة للمعلمة، لا تعتمد على اسم العرض.
- `AutomationTime`: قيمة زمنية مع TimeDomain معلن.
- `AutomationPoint`: زمن + قيمة + نوع interpolation/segment metadata.
- `AutomationCurve`: مجموعة نقاط مرتبة وعقد تقييم.
- `AutomationLane`: منحنى واحد لمعلمة واحدة.
- `AutomationTrack`: تجميع Lane وBinding وEnable/Arm/Mode metadata.
- `ParameterDescriptor`: النوع والوحدة والمدى والدقة والقيمة الافتراضية وطريقة التحويل.
- `AutomationSessionData`: بيانات الإصدار والحفظ والمراجع.
- `CompiledAutomationSnapshot`: نسخة جاهزة للتشغيل لا تتغير أثناء قراءتها من Audio Thread.

يجب أن تكون هوية الهدف منفصلة عن اسم العرض، وأن يكون هناك migration عند تغيير الهوية أو بنية المشروع.

### 5.3 الزمن ودقة العينات

يجب دعم مجالين أساسيين على الأقل:

1. **Audio-frame domain:** عند الحاجة إلى تشغيل دقيق بالعينة، مع sample rate معلوم وتحويل موحد من Transport position إلى absolute frame.
2. **Musical domain:** Beat/PPQ مرتبط بخريطة Tempo، كي تبقى الأتمتة الموسيقية في مكانها عند تغيير BPM.

لا تخلط بين Project ticks وAudio frames وSeconds في حقل رقمي واحد دون TimeDomain. يجب أن تكون قواعد rounding وoverflow وtempo-map conversion محددة ومختبرة.

عند معالجة Buffer حجمه N، ينبغي أن يعرف Runtime كل نقاط/حدود المقاطع التي تقع داخل النطاق، وأن ينتج إما أحداثاً عند Offset العينة أو مقاطع معالجة ذات حدود واضحة. لا يجوز أن يؤدي حجم Buffer إلى تأخير غير مقصود أو فقدان نقاط.

### 5.4 منحنيات Interpolation

المجموعة المقترحة:

| النوع | الاستخدام |
|---|---|
| Step/Hold | Boolean وEnum وقرارات فورية |
| Linear | تحكم خطي عام |
| Smooth | انتقال ناعم |
| Ease In / Ease Out | تحكم في سرعة التغيير |
| Cubic/Bezier | تشكيل دقيق للمقاطع عند الحاجة |

يجب أن تكون قواعد tangent/handle وovershoot والحدود الدنيا/العليا صريحة. لا تسمح منحنيات Bezier بتجاوز مدى المعلمة إلا إذا كان ذلك مسموحاً في ParameterDescriptor.

### 5.5 Parameter Registry وBinding Resolution

ينبغي إنشاء عقد Parameter Registry (أو استهلاك Registry قائم إن وجد) يوفر:

- Stable Parameter ID وStable Owner ID.
- Descriptor للوحدة والمدى ونوع البيانات.
- واجهة قراءة/كتابة آمنة حسب مالك المعلمة.
- حالة Available/Missing/ReadOnly.
- generation/version لمقاومة stale handles بعد إعادة بناء DSP chain.
- طريقة تحويل normalized values إلى المجال الحقيقي والعكس.

لا تستخدم index متغيراً كهوية وحيدة للمؤثر. يمكن الاحتفاظ بـ effectIndex كـ hint أو ترتيب عرض، لكن الربط الفعلي ينبغي أن يعتمد على ID ثابت أو handle موثق العمر.

### 5.6 سلامة Real-Time

قواعد غير قابلة للتفاوض:

- لا تخصيص heap في Audio callback.
- لا حذف كائنات أو تحرير ذاكرة قد تكون مستخدمة من Audio Thread.
- لا file/network I/O ولا logging حاجب.
- لا قفل غير محدود ولا انتظار UI.
- لا قراءة من vector/string قابلة للتعديل بالتزامن.
- بناء/تحقق/حل الـ bindings والـ snapshots على Control Thread.
- استخدام immutable snapshot أو double-buffer/RCU-like publication مع lifetime reclamation مثبت.
- أي command queue يجب أن تكون bounded، مع سياسة overflow معلنة وعدّاد تشخيصي.
- عند تعذر تطبيق تحديث في الوقت المحدد، لا يحدث crash أو data race؛ يطبق fallback موثق وتظهر diagnostics.
- لا تفترض أن atomic shared_ptr وحده يضمن real-time safety؛ يجب مراجعة تكلفة ref-count/reclamation على المنصة.

يجب توثيق مالك كل معلمة: Audio Thread أو Control Thread أو كليهما عبر bridge. لا تكتب مباشرة إلى Plugin API من UI thread إذا كان Plugin يفرض thread affinity.

## 6. أوضاع التسجيل والتشغيل

| الوضع | السلوك المطلوب |
|---|---|
| Read | تشغيل المنحنى؛ تدخلات المستخدم لا تغير البيانات |
| Touch | أثناء لمس المعلمة تسجل الحركة؛ بعد الإفلات تعود القراءة وفق قاعدة رجوع محددة |
| Latch | يبدأ التسجيل عند اللمس ويستمر تثبيت آخر قيمة حتى Stop أو تغيير الوضع |
| Write | يكتب قيمة التحكم خلال فترة التسجيل المسموح بها، مع تحذير/تأكيد مناسب إذا كان سيستبدل بيانات موجودة |

متطلبات مشتركة:

- Record Arm واضح لكل Track/Parameter.
- عدم الكتابة إلى مسار غير مسلح.
- تحديد ما إذا كان المرور الأول ينشئ Lane تلقائياً.
- تحديد سلوك Stop/Pause/Seek أثناء التسجيل.
- كل Gesture ينتج معاملة Undo واحدة أو مجموعة معاملة منطقية.
- عند عودة Read بعد Touch/Latch، يجب ألا تحدث قفزة غير متوقعة في القيمة؛ يجب تعريف takeover/catch behavior.
- يجب أن يعمل التسجيل من مصادر التحكم المدعومة نفسها، لا من عناصر UI محددة فقط.

## 7. التكامل مع GPlatform

### 7.1 Audio Engine

- Runtime Scheduler يستهلك Transport clock أو frame position من Engine.
- يجهز الأحداث قبل أو أثناء معالجة الـ Buffer وفق عقد real-time.
- يطبق القيم عبر Parameter Bridge موحد.
- لا يضيف حلقة تشغيل ثانية ولا يمتلك Device lifecycle.

### 7.2 AudioDSP

- ربط المعلمات عبر IDs ثابتة وDescriptors.
- دعم المعلمات continuous/discrete.
- مراعاة latency وparameter smoothing ومتطلبات thread affinity للمؤثر.
- عند حذف مؤثر أو تبديل إعداداته، تصبح المسارات المرتبطة به Missing/Inactive مع تشخيص، ولا تنهار الجلسة.

### 7.3 Mixer / Buses / Sources / Voices

- Volume وPan وSend levels وMute/solo-like discrete controls وفق العقود الفعلية.
- دعم AudioSource/Voice controls المسموح بها.
- تعريف أولوية مصادر التحكم عند تداخل automation مع user input أو game runtime commands.

### 7.4 Transport / Tempo / Timeline

- مصدر واحد موثوق للزمن.
- تحويل Seek وLoop وTempo map إلى Runtime events صحيحة.
- تشغيل صحيح من منتصف المشروع.
- دعم tempo changes دون تغيير موضع الأتمتة الموسيقية.
- لا تكرر ملكية Transport داخل Automation.

### 7.5 Workstation UI

- UI تعرض Model وتصدر Commands؛ لا تكون هي محرك التشغيل.
- فصل View model عن Audio runtime.
- تحديث الشاشة بمعدل مناسب دون فرض تحديث كل نقطة على Audio Thread.
- Undo/Redo مركزي أو عقد مشترك مع محرر Workstation.

### 7.6 تكامل المستويات

- Level 7 يملك Audio Automation لأنه نظام صوتي.
- Level 1 يمده بالـ primitives العامة عند الحاجة، ولا يعتمد Level 1 عليه.
- Level 2 يملك Asset identity/storage؛ Automation تحفظ references فقط عند الحاجة.
- Level 6 يرسل أوامر/أحداثاً صوتية عبر عقود مستقرة، ولا يعتمد على تفاصيل تنفيذ Level 7.
- Workstation UI يمكن أن تكون في مستوى واجهة المستخدم المناسب، لكنها تستهلك API ولا تنقل ملكية محرك Automation إلى UI.

## 8. ملفات مقترحة للوصول إلى البنية المستهدفة

هذه **خريطة ملفات مقترحة** وليست قائمة ملفات موجودة. لا تنشئ ملفات فارغة أو stubs. أنشئ كل ملف عند تنفيذ وظيفته وربطه في CMake واختباره.

```text
AudioAutomation/
├── CMakeLists.txt
├── README.md
├── AUDIO_AUTOMATION_PROFESSIONAL_ROADMAP_AR.md
├── include/GPlatform/Audio/
│   ├── AudioAutomation.hpp                 # Facade / compatibility
│   ├── AutomationTypes.hpp                 # IDs, time domains, enums
│   ├── AutomationPoint.hpp                 # point + segment metadata
│   ├── AutomationCurve.hpp                 # curve evaluation contract
│   ├── AutomationLane.hpp                 # one parameter lane
│   ├── AutomationBinding.hpp               # stable target/parameter binding
│   ├── AutomationParameterDescriptor.hpp  # unit/range/precision/type
│   ├── AutomationParameterRegistry.hpp    # parameter resolution contract
│   ├── AutomationTransport.hpp             # transport/tempo time contract
│   ├── AutomationRuntime.hpp                # runtime evaluation API
│   ├── AutomationSnapshot.hpp               # immutable compiled data
│   ├── AutomationCommandBridge.hpp          # bounded RT-safe bridge
│   ├── AutomationRecording.hpp              # Read/Touch/Latch/Write
│   ├── AutomationEditCommands.hpp           # edit/undo command contracts
│   ├── AutomationSerialization.hpp          # versioned session data
│   └── AutomationDiagnostics.hpp            # missing targets/runtime metrics
├── src/
│   ├── AutomationCurve.cpp
│   ├── AutomationRuntime.cpp
│   ├── AutomationSnapshotBuilder.cpp
│   ├── AutomationBindingResolver.cpp
│   ├── AutomationRecording.cpp
│   ├── AutomationSerialization.cpp
│   └── AutomationDiagnostics.cpp
├── tests/
│   ├── AudioAutomationModelTests.cpp
│   ├── AutomationInterpolationTests.cpp
│   ├── AutomationTimeDomainTests.cpp
│   ├── AutomationTransportTests.cpp
│   ├── AutomationRuntimeTests.cpp
│   ├── AutomationRecordingModeTests.cpp
│   ├── AutomationBindingTests.cpp
│   ├── AutomationSerializationTests.cpp
│   ├── AutomationUndoRedoTests.cpp
│   ├── AutomationRealtimeSafetyTests.cpp
│   ├── AutomationConcurrencyTests.cpp
│   └── AutomationStressTests.cpp
├── benchmarks/
│   ├── CMakeLists.txt
│   └── AutomationBenchmarks.cpp
└── docs/
    ├── TIME_DOMAIN_AND_TEMPO.md
    ├── REALTIME_THREADING_CONTRACT.md
    ├── PARAMETER_BINDING_CONTRACT.md
    ├── RECORDING_MODES.md
    ├── SESSION_SCHEMA_AND_MIGRATION.md
    └── PERFORMANCE_BUDGETS.md
```

### 8.1 قواعد إنشاء الملفات

- لا تقسّم الملفات لمجرد زيادة عددها؛ كل ملف يجب أن يملك مسؤولية مستقلة.
- يمكن دمج الملفات الصغيرة إذا كان ذلك يقلل التعقيد دون خلط مسؤوليات Model وRuntime وUI.
- حافظ على `AudioAutomation.hpp` كواجهة توافق أثناء الانتقال، أو قدم facade موثقاً.
- أضف كل source إلى target المالك في CMake، وكل test إلى CTest.
- لا تنشئ نسخة موازية من النظام خارج هذا المسار.
- لا تنقل ملكية Transport أو Mixer أو DSP إلى هذا النظام.
- لا تضف تبعية على Workstation UI إلى مكتبة النواة.

## 9. خطة التنفيذ المرحلية وبوابات القبول

### المرحلة 0 — تثبيت عقد النواة الحالية

- تثبيت معنى Frame والـ fallback والحدود.
- تحديد أن التعديلات على Lane تتم على Control Thread فقط.
- إضافة توثيق صريح للـ thread ownership.
- تدقيق enum validation ومنع القيم غير المعروفة.
- تحديد حدود كل Parameter بدلاً من المجال العام الثابت.
- توسيع الاختبارات للقيم الحدية والترتيب والـ empty/single-point cases.

**بوابة القبول:** عقد البيانات والزمن والملكية واضح، والاختبارات تثبت جميع ضمانات النواة.

### المرحلة 1 — Parameter Descriptors وStable Bindings

- تعريف IDs ثابتة.
- تعريف Descriptor لكل معلمة.
- Resolver يتحقق من وجود الهدف والمعلمة.
- إزالة الاعتماد على effect index كهوية وحيدة.
- Missing-target diagnostics.

**بوابة القبول:** كل Lane إما محلولة إلى هدف صحيح أو مصنفة Missing بوضوح؛ لا توجد كتابة إلى handle منتهي الصلاحية.

### المرحلة 2 — Curve Model وTime Domains

- Step/Linear/Smooth/Ease.
- Continuous/Discrete parameter semantics.
- Audio-frame وBeat/PPQ domains.
- Tempo map conversion.
- overflow/rounding rules.

**بوابة القبول:** نتائج التقييم ثابتة ودقيقة عبر تغيير BPM وSeek وLoop وحدود الزمن.

### المرحلة 3 — Runtime وTransport Integration

- ربط Transport الموجود.
- بدء التشغيل من أي موضع.
- Buffer boundary handling.
- تجهيز snapshot مسبقاً.
- تطبيق قيم حقيقية على Bus/DSP/Source/Voice targets.

**بوابة القبول:** اختبار تكامل يثبت تغير المعلمة الفعلية أثناء playback، وليس مجرد Evaluate لقيمة في اختبار منفصل.

### المرحلة 4 — Real-Time Safe Bridge

- تصميم publication/lifetime strategy.
- bounded queues عند الحاجة.
- منع allocation/locks/I/O في callback.
- تعريف overflow وlate-update behavior.
- اختبار race conditions.

**بوابة القبول:** لا توجد data races أو unbounded waits أو allocations غير مسموحة في المسار الصوتي، مع دليل قياس/اختبار مناسب.

### المرحلة 5 — Recording Modes وEditing

- Read/Touch/Latch/Write.
- Record arm.
- Capture من مصادر التحكم.
- adaptive thinning.
- Undo/Redo transactions.
- copy/paste/range editing.

**بوابة القبول:** كل وضع له اختبارات سلوك كاملة، وكل Gesture يمكن التراجع عنه كوحدة منطقية.

### المرحلة 6 — Persistence وWorkstation UI

- Schema versioning.
- save/load/migration/recovery.
- Automation lane editor.
- parameter chooser.
- diagnostics panel.
- UI command model منفصل عن runtime.

**بوابة القبول:** جلسة محفوظة تستعيد المسارات والروابط والأنماط بدقة، والواجهة تعدل النموذج دون الوصول المباشر إلى Audio Thread.

### المرحلة 7 — Performance وProduction Hardening

- Benchmarks.
- stress/fuzz tests.
- sanitizer coverage.
- long-session tests.
- platform-specific verification.
- API compatibility review.

**بوابة القبول:** الميزانيات مقاسة على أجهزة ومنصات مستهدفة، ولا توجد ادعاءات أداء غير مدعومة.

## 10. مصفوفة الاختبارات المطلوبة

| المجال | حالات الاختبار |
|---|---|
| Model | فارغ، نقطة واحدة، نقطتان، إدراج مرتب/عكسي، تكرار Frame، حذف، Assign معاملاتي |
| Numeric | NaN، Infinity، overflow، حدود دنيا/عليا، قيم سالبة عند السماح |
| Curves | Step، Linear، Smooth، Ease، tangent limits، discrete values |
| Time | AudioFrame، PPQ، Tempo changes، rounding، overflow |
| Transport | Play، Stop، Pause، Seek، Loop، start mid-session |
| Buffer | key at buffer start/end، multiple keys in one block، block-size changes |
| Binding | target missing، parameter missing، owner destroyed، device/plugin reload |
| Recording | Read، Touch، Latch، Write، Record Arm، Stop أثناء التسجيل |
| Editing | drag، multi-select، range operations، undo/redo، copy/paste |
| Persistence | save/load، old schema migration، unknown fields، corrupt input |
| Threading | publication، lifetime، queue overflow، concurrent edits، shutdown |
| Real-Time | no allocation، no blocking lock، no I/O، bounded work |
| Performance | 1/16/64/256/1024 lanes وأحجام نقاط مختلفة؛ قياس P50/P95/P99 |
| Integration | Mixer volume/pan، DSP parameter، source/voice target، workstation transport |
| Reliability | جلسة طويلة، Seek متكرر، Loop متكرر، حذف وإعادة إنشاء target |

يجب استخدام إطار الاختبار المعتمد في المستودع. لا تعتمد على `assert` وحده إذا لم يكن إطار الاختبار يعرض حالات وفشلاً قابلاً للتشخيص في إعدادات البناء المستهدفة.

## 11. الأداء والميزانيات

الأرقام التالية **أهداف أولية للقياس وليست نتائج حالية أو ضمانات**:

- يجب أن تكون كلفة التقييم متناسبة مع عدد المقاطع/الأحداث داخل الـ Buffer، لا مع عدد نقاط المشروع كلها في كل عينة.
- يجب تجهيز البيانات/coefficients مسبقاً عندما يكون ذلك مفيداً.
- لا تعِد بناء snapshot في كل Audio callback.
- لا تنفذ عمليات string lookup أو Binding resolution في مسار الصوت.
- راقب عدد الأحداث لكل Buffer، وعدد Lanes النشطة، وعدد المعلمات التي تغيرت فعلياً.
- قس زمن التقييم لكل Buffer وP95/P99 وworst-case، وليس المتوسط فقط.
- قس allocations وqueue overflows وlate events وmissed events.
- قارن أحجام Buffer ومعدلات Sample Rate المختلفة.
- يجب أن تظل Automation غير النشطة قليلة الكلفة.
- يجب أن يكون تعطيل Diagnostics قليل الأثر على المسار الحرج.

لا تضع رقماً نهائياً لميزانية Automation قبل قياس Engine وDSP وبقية حمل الصوت على المنصات المستهدفة.

## 12. الأمان، الاسترداد، والبيانات

- كل عمليات تحميل البيانات غير موثوقة ويجب التحقق من عدد النقاط والقيم والنطاقات والأحجام.
- ضع حدوداً لحجم المسار وعدد النقاط وعدد المسارات لمنع استهلاك ذاكرة غير محدود.
- لا تقبل IDs فارغة أو غير صالحة أو متضاربة.
- عند فشل تحميل جزء من Automation، لا تستبدل بيانات الجلسة السليمة بنصف بيانات.
- احفظ البيانات بمعاملة أو staging ثم commit.
- حافظ على Unknown fields أو تجاهلها وفق Schema policy موثقة.
- عند فقدان target، احتفظ بالبيانات وأوقف التطبيق بأمان بدلاً من حذف المسار تلقائياً.
- سجّل سبب Missing/Invalid في Diagnostics.
- يجب أن تكون Undo/Redo متسقة مع autosave/recovery إن كانت هذه الخدمات موجودة في Workstation.

## 13. المخاطر الهندسية التي يجب تجنبها

1. **قراءة vector أثناء تعديله:** قد تسبب data race أو use-after-reallocation؛ استخدم snapshot publication بعمر واضح.
2. **الاعتماد على frame دون TimeDomain:** يسبب انزياحاً عند تغيير tempo أو sample rate.
3. **استخدام مدى واحد لكل المعلمات:** يؤدي إلى قيم غير صحيحة لـ dB وPan وHz وBoolean.
4. **استخدام effectIndex كهوية:** قد يربط Lane بمؤثر آخر بعد إعادة ترتيب السلسلة.
5. **إرسال كل نقطة كرسالة UI/Audio غير محدودة:** قد يملأ الطابور ويؤثر في الاستقرار.
6. **تطبيق كل شيء داخل Audio callback:** قد يضيف بحثاً وتخصيصاً وأقفالاً غير آمنة.
7. **تنفيذ UI قبل Runtime:** ينتج محرراً جميلاً لا يؤثر فعلياً في الصوت.
8. **إضافة أوضاع تسجيل دون عقد takeover:** يسبب قفزات غير متوقعة عند الإفلات أو العودة إلى Read.
9. **حفظ أسماء عرض بدلاً من IDs:** يكسر الجلسات عند إعادة التسمية.
10. **اعتبار اختبار Evaluate دليلاً على DAW automation كاملة:** هذا استنتاج غير صحيح.

## 14. معايير الجودة النهائية

لا يُعلن Audio Automation جاهزاً للإنتاج الاحترافي إلا عند تحقق جميع ما يلي:

- [ ] نموذج بيانات مستقر وموثق.
- [ ] TimeDomain صريح وتحويلات صحيحة.
- [ ] منحنيات Continuous وDiscrete صحيحة.
- [ ] Parameter descriptors وstable IDs.
- [ ] Binding resolution مع تشخيص Missing targets.
- [ ] Transport/Tempo/Seek/Loop integration حقيقي.
- [ ] Runtime يطبق القيم على أهداف صوتية حقيقية.
- [ ] Sample-accurate أو block-accurate behavior موثق ومختبر.
- [ ] Real-Time safe publication وlifetime management.
- [ ] Read/Touch/Latch/Write مع Record Arm.
- [ ] Undo/Redo وعمليات تحرير غير مدمرة.
- [ ] حفظ واسترجاع وSchema migration.
- [ ] Workstation lanes وparameter chooser متصلان بالنموذج الفعلي.
- [ ] اختبارات وحدة وتكامل وتزامن وضغط.
- [ ] Benchmarks وميزانيات مقاسة.
- [ ] لا توجد stubs أو placeholders أو targets وهمية.
- [ ] CMake يربط كل التنفيذ والاختبارات فعلياً.
- [ ] لا توجد نسخة موازية من النظام في المستودع.
- [ ] توثيق التوافق مع المستهلكين في Level 7 والمستويات الأعلى.

## 15. ترتيب الأولويات النهائي

| الأولوية | العمل | لماذا |
|---|---|---|
| P0 | تحديد TimeDomain وThread contract | يمنع أخطاء التوقيت والتزامن الأساسية |
| P0 | Parameter Registry/Binding resolution | يضمن أن القيمة تصل إلى المعلمة الصحيحة |
| P0 | Runtime + Transport integration | يحول النواة إلى نظام يعمل فعلياً |
| P0 | Real-Time safe bridge | يحمي استقرار الصوت |
| P1 | منحنيات وأنواع المعلمات | يوفر تحكماً صوتياً صحيحاً |
| P1 | Read/Touch/Latch/Write | يحقق سير عمل DAW حقيقياً |
| P1 | Undo/Redo وPersistence | يحمي عمل المستخدم |
| P2 | Workstation UI | يجعل التحرير مرئياً وعملياً |
| P2 | Diagnostics وProfiler | يجعل المشاكل قابلة للتشخيص |
| P2 | Benchmarks/Stress/Platform validation | يثبت الجاهزية الإنتاجية |

## 16. القرار الهندسي النهائي

لا ينبغي توسيع النظام بإضافة عشرات الملفات أو عناصر واجهة قبل تثبيت الزمن، والـ Parameter Binding، ومسار تطبيق القيمة الفعلي. أفضل استراتيجية هي أن تبقى النواة الحالية صغيرة ومستقلة، ثم يضاف Runtime وBridge آمنان، ثم التسجيل والتحرير والحفظ، ثم Workstation UI.

الاحتراف لا يعني كثرة أنواع المنحنيات أو عدد أزرار المحرر؛ بل يعني أن Automation تعمل بدقة مع Transport، وتصل إلى المعلمة الصحيحة، ولا تتسبب في تقطيع الصوت أو سباقات بيانات، وتبقى بيانات المستخدم سليمة بعد الحفظ وإعادة الفتح وتغيير الإضافات أو الأجهزة.

**الهدف النهائي:** نظام Automation موحد يخدم Game Audio وAudio Workstation معاً، بدقة زمنية قابلة للتوقع، وربط معلمات ثابت، وتشغيل real-time آمن، وتحرير غير مدمر، وتوافق طويل الأمد.

## 17. مصادر المراجعة داخل GPlatform

- [AudioAutomation.hpp](https://github.com/melissaslimane2020/GPlatform/blob/main/Levels/Level_7_Audio_Engine_and_Audio_Workstation/AudioAutomation/include/GPlatform/Audio/AudioAutomation.hpp)
- [AudioAutomationTests.cpp](https://github.com/melissaslimane2020/GPlatform/blob/main/Levels/Level_7_Audio_Engine_and_Audio_Workstation/AudioAutomation/tests/AudioAutomationTests.cpp)
- [AudioAutomation CMakeLists.txt](https://github.com/melissaslimane2020/GPlatform/blob/main/Levels/Level_7_Audio_Engine_and_Audio_Workstation/AudioAutomation/CMakeLists.txt)
- [AudioAutomation README](https://github.com/melissaslimane2020/GPlatform/blob/main/Levels/Level_7_Audio_Engine_and_Audio_Workstation/AudioAutomation/README.md)
- [Level 7 README](https://github.com/melissaslimane2020/GPlatform/blob/main/Levels/Level_7_Audio_Engine_and_Audio_Workstation/README.md)
- [Level 7 CMakeLists.txt](https://github.com/melissaslimane2020/GPlatform/blob/main/Levels/Level_7_Audio_Engine_and_Audio_Workstation/CMakeLists.txt)

**حدود المراجعة:** تمت مراجعة الملفات المذكورة أعلاه وقوائم الوحدات ذات الصلة التي تم فتحها في الفرع `main`. هذه مراجعة معمارية مركزة وليست تدقيقاً شاملاً لكل ملف في Level 7 أو إثباتاً لسلوك وقت التشغيل. أي حكم نهائي على تنفيذ التكامل مع Engine/DSP/Workstation يتطلب تتبع مسار الاستدعاء الفعلي واختبارات التكامل.
