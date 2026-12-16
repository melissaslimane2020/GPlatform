# System 60 — AudioDSP
## المراجعة الرسمية، فجوات التنفيذ، والهندسة المستهدفة للاحتراف

> **نوع الوثيقة:** مرجع معماري ومواصفات تطوير وخطة تحقق  
> **النظام:** GPlatform — Level 7 — System 60: Audio Digital Signal Processing  
> **المالك القانوني للكود:** هذا المجلد وحده  
> **الحالة:** مراجعة مبنية على ملفات المصدر التي تمت معاينتها؛ ليست شهادة بأن جميع السلوكيات قد اختُبرت أو قِيست على الأجهزة.

---

## 1. الملخص التنفيذي

AudioDSP هو طبقة معالجة الإشارة الرقمية المسؤولة عن تحويل تدفقات PCM إلى صوت مُعالج بجودة متوقعة وقابلة للقياس. يجب أن يكون مستقلاً عن واجهة المستخدم وعن قواعد اللعب وعن تفاصيل جهاز الصوت، وأن يقدّم عقوداً ثابتة لمحرك الصوت والـ Workstation والأنظمة الأعلى.

الموجود حالياً نواة فعلية باسم `AudioDspChain`، مع سلسلة مؤثرات ثابتة السعة، وبيانات PCM عائمة متداخلة، والتحقق من بعض المعاملات، وإحصاءات معالجة، ومجموعة من 15 نوع مؤثر. توجد أيضاً واجهة CMake عامة واختبار دخاني لكل نوع مؤثر.

لكن هذه النواة ليست بعد منصة DSP احترافية كاملة. أهم الفجوات المعمارية هي: سلامة التعديل المتزامن أثناء تشغيل callback، غياب نموذج Graph عام، محدودية قابلية التوسع والإضافات، عدم وجود اختبارات صوتية مرجعية وقياسات أداء موثقة، وعدم كفاية عقود القنوات والكمون والدقة الداخلية وإدارة الحالات.

**الهدف المقترح:** تحويل AudioDSP من سلسلة مؤثرات ثابتة إلى محرك معالجة معياري deterministic، قابل للتكوين والاختبار والتوسعة، يدعم الوقت الحقيقي والمعالجة غير المتصلة، ويقدّم جودة صوت قابلة للقياس على Desktop وAndroid.

## 2. النطاق والمسؤوليات

يتولى AudioDSP حصراً:

- خوارزميات DSP ومراحل المعالجة الصوتية.
- عقود إدخال وإخراج الإشارات، القنوات، معدلات العينات، صيغ العينات، والكمون.
- تهيئة حالات المؤثرات وتحديثها وإعادة ضبطها.
- تنفيذ سلاسل المعالجة والرسوم البيانية DSP.
- القياس والتحليل المرتبط مباشرة بصحة وجودة الإشارة.
- واجهات المؤثرات الداخلية والعامة، واختبارات الخوارزميات.
- تحسينات SIMD وعمليات المعالجة المتوازية عندما تكون آمنة ومثبتة الفائدة.
- المعالجة الحية Real-Time والمعالجة غير المتصلة Offline عبر نفس عقود الخوارزميات.

لا يملك AudioDSP أجهزة الصوت أو دورة حياة الجهاز أو إدارة الأصوات والـ voices أو أصول المشروع أو واجهة الـ Workstation. هذه مسؤوليات أنظمة Level 7 الأخرى أو المستويات المالكة لها.

## 3. ما يحتويه النظام حالياً وفق الملفات التي تمت مراجعتها

### 3.1 الواجهة العامة

- الملف العام: `include/GPlatform/AudioDSP/AudioDspChain.hpp`.
- مساحة الأسماء: `GPlatform::Audio`.
- هدف CMake: `GPlatformAudioDSP` والاسم المستعار `GPlatform::AudioDSP`.
- معيار اللغة: C++20.
- هدف المكتبة الحالي من نوع `INTERFACE`؛ أي أن التنفيذ المعلن في الرأس Header-only حالياً، وليس مكتبة DSP مترجمة مستقلة.

### 3.2 عقد PCM الحالي

- عينات IEEE-754 binary32 float.
- PCM متداخل Interleaved.
- معدل العينة المقبول: 8 kHz إلى 192 kHz.
- عدد القنوات: قناة واحدة إلى 8 قنوات.
- السلسلة تسمح بحد أقصى 8 مؤثرات.
- يوجد مسار معالجة لكل إطار صوتي، مع scratch محدود السعة.
- توجد عدادات للإطارات والمخازن والعينات غير المحدودة والقيم المقصوصة وتجاوزات True Peak.

هذه حدود تنفيذ حالية وليست بالضرورة الحدود النهائية التي يجب فرضها على النظام كله.

### 3.3 أنواع المؤثرات المعلنة

1. Parametric EQ
2. Low-Pass Filter
3. High-Pass Filter
4. Low Shelf
5. High Shelf
6. Compressor
7. Look-ahead Limiter مع قياس True-Peak داخلي
8. Reverb
9. Room Reverb
10. Delay
11. Saturation
12. Gain Ramp
13. Stereo Pan
14. Tremolo
15. Bit Crusher

يوجد تحقق من عدد من حدود المعاملات قبل إضافة المؤثر أو تحديثه. كما توجد عمليات إضافة وحذف ونقل وتفعيل وتعطيل وقراءة إعدادات المؤثر.

### 3.4 الاختبارات الحالية

الملف `tests/AudioDspChainTests.cpp` ينفذ اختباراً دخانياً يتأكد من إنشاء كل نوع مؤثر، ومعالجة بيانات بسيطة، وبقاء العينات finite، وإمكانية التفعيل والتعطيل والحذف، وترتيب بعض المؤثرات، ورفض إعداد Compressor غير صالح.

هذه بداية مفيدة، لكنها لا تثبت الاستجابة الترددية أو دقة منحنيات الديناميكس أو سلامة True Peak أو غياب النقرات أو استقرار الخوارزميات أو الوفاء بميزانية الوقت الحقيقي.

---

## 4. التقييم الهندسي: ما ينقص النظام ولماذا

الحالات التالية هي فجوات في التصميم أو التحقق المستهدف، وليست ادعاءً بأن كل خاصية غير موجودة في أي مكان آخر بالمستودع.

### P0 — سلامة الوقت الحقيقي والتزامن

1. **تعديل السلسلة أثناء المعالجة:** عمليات Add/Remove/Move/Set تعدّل حالة السلسلة مباشرة، وتستخدم ملكية ديناميكية عبر `unique_ptr`. يجب منع استدعائها بالتزامن مع callback. لا يكفي القول إن المعالجة نفسها لا تخصص ذاكرة؛ يجب أن يكون انتقال الإعدادات آمناً ومحدداً.
2. **نشر الإعدادات:** إنشاء نموذج Control Thread / Audio Thread مع أوامر محدودة السعة أو snapshots غير قابلة للتغيير، وتبديلها عند حدود آمنة.
3. **إعادة تدوير الذاكرة:** لا يجوز أن يؤدي تحرير آخر مرجع إلى تدمير مؤثر أو تحرير ذاكرة داخل callback. يجب أن تتم reclamation خارج مسار الصوت.
4. **عدم الحجب:** لا أقفال غير محدودة، ولا I/O، ولا logging متزامن، ولا تخصيص ذاكرة، ولا انتظار على خيط آخر داخل callback.
5. **ميزانية زمنية:** قياس أسوأ زمن معالجة للكتلة، لا المتوسط فقط، عند أحجام buffer ومعدلات عينات وعدد مؤثرات مختلفة.
6. **الذرّيات:** شرط `is_always_lock_free` لعداد 64-bit قد يمنع البناء على بعض المنصات. يجب أن يحدد عقد المنصة الاستراتيجية المدعومة بدلاً من فرض افتراض غير متحقق على كل هدف.

### P0 — سلامة الإشارة وجودة الصوت

1. توثيق headroom وgain staging ومكان السماح بالـ clipping.
2. عدم فرض clamp عام إلى [-1, 1] داخل كل سلسلة معالجة قبل تحديد مرحلة التسليم إلى PCM أو DAC. المعالجة العائمة الداخلية قد تحتاج headroom أعلى من 0 dBFS؛ القص المبكر يغيّر الصوت ويمنع تراكمات مؤثرات صحيحة.
3. فصل sample peak عن true peak، والتحقق من مرشح oversampling ومعاملاته وزمنه وتأثير حدود الكتل.
4. اختبار limiter ضد إشارات impulse وsine وmultitone وinter-sample peaks، والتحقق من ceiling بعد إعادة بناء الإشارة.
5. معالجة denormals وNaN/Inf وDC offset بشكل معلن وقابل للقياس.
6. اختبار الاستقرار العددي لمرشحات IIR عند الترددات المنخفضة وعند الاقتراب من Nyquist ومع تغير المعاملات.
7. التحقق من عدم وجود clicks عند bypass أو تغيير الإعدادات أو إعادة تهيئة الحالة.

### P0 — عقود القنوات والكمون

1. تعريف Channel Layout صريح (Mono, Stereo, 5.1, 7.1 وغيرها عند الدعم)، لا مجرد عدد قنوات.
2. تحديد سلوك كل مؤثر مع كل تخطيط: mono-compatible، stereo-only، multichannel-aware، أو رفض واضح.
3. Stereo Pan الحالي يعالج أول قناتين فقط؛ يجب ألا يفسر هذا تلقائياً على أنه panning عام لكل تخطيط متعدد القنوات.
4. كل Node يعلن latency بالعينات، tail duration، in-place/out-of-place، channel mapping، وسلوك reset.
5. Graph compiler يجمع كمون المسارات ويعوض فرق الكمون عند الجمع أو يرفض المخطط إذا تعذر ضمان المحاذاة.
6. توحيد التعامل مع block sizes المتغيرة، بما فيها الكتل الصغيرة والكتل غير المتوقعة.

### P1 — محرك DSP Graph

السلسلة الخطية الحالية لا تكفي لمحطة عمل احترافية. المطلوب Graph يدعم:

- Nodes وPorts وConnections ذات أنواع واضحة.
- مسارات متوازية وفروع Dry/Wet وSend/Return.
- Mixer وSumming Nodes مع headroom معلوم.
- Side-chain routing للـ Compressor وGate وDucker.
- Bus processing وSubmixes.
- Feedback loops فقط عند دعمها صراحة مع تأخير موجب يضمن الاستقرار والتنفيذ المحدود.
- كشف الدورات غير الصالحة ومنعها وقت بناء المخطط.
- Graph validation ثم compilation إلى خطة تنفيذ ثابتة قبل تشغيل الصوت.
- ترتيب التنفيذ، buffer planning، channel adaptation، latency compensation، وscratch-memory planning.
- إعادة بناء المخطط خارج callback ثم نشر نسخة جاهزة عند نقطة آمنة.

### P1 — نموذج مؤثرات قابل للتوسع

إنشاء عقد موحد للمؤثرات، يتضمن مفاهيم مثل:

- `Prepare(ProcessSpec)`
- `Process(AudioBlock)`
- `Reset()`
- `GetLatencySamples()`
- `GetTailSamples()`
- `GetParameterDescriptor()`
- `SetParameterRealtime()` أو أوامر parameter queue آمنة.
- `SupportsLayout()` و`GetInPlaceCapability()`.

يجب أن تكون المعاملات typed ومحددة المجال والوحدة والقيمة الافتراضية والاستجابة للـ automation. لا تستخدم بنية إعدادات ضخمة مشتركة لكل المؤثرات بوصفها العقد الوحيد طويل الأمد؛ الأفضل إعدادات typed لكل نوع مع واجهة موحدة.

### P1 — مكتبة DSP أوسع

أضف تدريجياً، وفق الأولوية والاختبار:

**Filters & EQ**
- Notch / Band-Pass / All-Pass.
- Filter slopes متعددة، مثل 12/24/36/48 dB per octave.
- Parametric bands متعددة مع Q وfrequency وgain.
- Linear-phase FIR EQ كخيار Offline أو عند توافر ميزانية كمون مناسبة.
- Oversampled nonlinear filtering عند الحاجة.

**Dynamics**
- Gate وExpander.
- Upward/Downward compression.
- Multiband compressor.
- Side-chain compressor وDucker.
- De-esser.
- Transient shaper.
- Brickwall limiter وtrue-peak limiter مع تحقق مستقل.

**Time & Modulation**
- Chorus، Flanger، Phaser.
- Multi-tap delay وPing-Pong delay.
- Early reflections وalgorithmic reverb متقدم.
- Convolution reverb، مع إدارة IR والكمون والـ partitioning.
- Pitch/time processing عند تحديد خوارزمية وجودة وكمون قابلة للقياس.

**Spatial & Utility**
- Stereo width وmid/side processing.
- Channel matrix وdownmix/upmix صريح.
- Binaural/HRTF عبر واجهة spatial متخصصة أو تكامل محدد.
- DC blocker وNoise gate وDither وmetering nodes.

**Analysis**
- FFT/STFT.
- Spectrum analyzer.
- RMS/Peak/True-Peak meters.
- Loudness meters وفق ITU-R BS.1770 / EBU R128 عند تنفيذها والتحقق منها.
- Correlation وcrest factor وfrequency response وspectrogram data.

لا تُضاف أسماء مؤثرات على أنها مدعومة قبل وجود تنفيذ فعلي واختبارات وقياسات.

### P1 — Automation وParameter Smoothing

- دعم ramp/interpolation للمعاملات لتجنب zipper noise.
- أنواع interpolation مناسبة: linear، logarithmic للتردد/الزمن، وdB-aware للـ gain.
- أحداث مؤتمتة ذات sample offsets داخل الكتلة عند الحاجة.
- أولوية واضحة بين automation ويد المستخدم وpreset والـ runtime control.
- استعادة حالة المؤثر بصورة deterministic.

### P1 — SIMD والأداء

- Scalar reference implementation هي المرجع الصحيح.
- مسارات SSE/AVX/AVX2/AVX-512 وARM NEON تُضاف فقط عند دعمها من منصة البناء.
- runtime capability detection عند الحاجة، وعدم تنفيذ تعليمات غير مدعومة.
- اختبارات مقارنة scalar مقابل SIMD ضمن tolerance محدد.
- معالجة tails والأحجام غير المضاعفة لعرض المتجه.
- عدم التضحية بالدقة أو الاستقرار لمجرد زيادة throughput.
- Benchmark منفصل عن unit tests، مع تسجيل compiler وCPU وsample rate وblock size.

### P1 — Offline Processing

- واجهة Offline renderer تستخدم نفس DSP nodes.
- دعم معالجة ملفات طويلة على دفعات دون تحميل الملف كاملاً إلى الذاكرة.
- deterministic output عند تثبيت الإعدادات والمدخلات.
- معالجة اختيارية أعلى جودة من real-time (oversampling أو convolution partitioning أكبر).
- cancellation وprogress خارج callback.
- عدم خلط قواعد offline مع شروط real-time في واجهة واحدة مبهمة.

### P2 — Interchange وPresets

- مخطط JSON versioned للـ DSP Graph والـ parameters.
- schema validation قبل إنشاء graph.
- حفظ معرفات nodes وروابط ports ومعاملات typed.
- presets لكل مؤثر وrack وmaster chain.
- migration بين إصدارات session مع رفض البيانات غير المفهومة بدلاً من إسقاطها بصمت.
- عدم تضمين المؤشرات أو الذاكرة الخام أو عناوين الكائنات في الملفات المحفوظة.

---

## 5. المعمارية المستهدفة

التقسيم المقترح داخل AudioDSP:

```text
AudioDSP/
├── CMakeLists.txt
├── README.md
├── PROFESSIONAL_ARCHITECTURE.md
├── include/GPlatform/AudioDSP/
│   ├── Core/
│   │   ├── AudioBlock.hpp
│   │   ├── AudioBufferView.hpp
│   │   ├── ProcessSpec.hpp
│   │   ├── ChannelLayout.hpp
│   │   ├── AudioFormat.hpp
│   │   ├── ProcessContext.hpp
│   │   └── DspStatus.hpp
│   ├── Graph/
│   │   ├── DspNode.hpp
│   │   ├── DspGraph.hpp
│   │   ├── DspGraphBuilder.hpp
│   │   ├── DspGraphValidator.hpp
│   │   ├── DspGraphCompiler.hpp
│   │   ├── DspExecutionPlan.hpp
│   │   └── LatencyCompensator.hpp
│   ├── Effects/
│   │   ├── Filters/
│   │   ├── Equalizers/
│   │   ├── Dynamics/
│   │   ├── Reverb/
│   │   ├── Delay/
│   │   ├── Modulation/
│   │   ├── Distortion/
│   │   ├── Spatial/
│   │   └── Utility/
│   ├── Analysis/
│   │   ├── PeakMeter.hpp
│   │   ├── LoudnessMeter.hpp
│   │   ├── SpectrumAnalyzer.hpp
│   │   └── AudioMetrics.hpp
│   ├── Automation/
│   │   ├── ParameterDescriptor.hpp
│   │   ├── ParameterSmoother.hpp
│   │   └── AutomationEvent.hpp
│   ├── Realtime/
│   │   ├── RealtimeCommandQueue.hpp
│   │   ├── GraphSwap.hpp
│   │   └── DeferredReclaimer.hpp
│   ├── Offline/
│   │   └── OfflineProcessor.hpp
│   └── AudioDspChain.hpp
├── src/
│   ├── Core/
│   ├── Graph/
│   ├── Effects/
│   ├── Analysis/
│   ├── Automation/
│   ├── Realtime/
│   └── Offline/
├── tests/
│   ├── Unit/
│   ├── Numerical/
│   ├── Signal/
│   ├── Realtime/
│   ├── Graph/
│   ├── Regression/
│   └── TestAssets/
├── benchmarks/
│   ├── EffectBenchmarks.cpp
│   ├── GraphBenchmarks.cpp
│   └── RealtimeBudgetBenchmarks.cpp
└── docs/
    ├── DSP_CONTRACTS.md
    ├── EFFECT_CATALOG.md
    ├── REALTIME_SAFETY.md
    ├── NUMERICAL_VALIDATION.md
    └── PERFORMANCE_BUDGETS.md
```

هذه خريطة هدف وليست تصريحاً بوجود هذه الملفات الآن. يجب تنفيذها تدريجياً، وعدم إنشاء ملفات فارغة أو stubs لمجرد مطابقة الشجرة.

### 5.1 طبقات التنفيذ

1. **Core Contracts:** أنواع البيانات والعقود المستقلة عن المنصة.
2. **DSP Primitives:** العمليات الرياضية والمرشحات الأساسية.
3. **Effect Nodes:** المؤثرات المستقلة وحالاتها.
4. **Graph Model:** بناء العقد والتوصيلات والتحقق منها.
5. **Graph Compiler:** تحويل الرسم إلى خطة ثابتة الذاكرة والتنفيذ.
6. **Realtime Runtime:** نشر الأوامر وتبديل الخطط بأمان.
7. **Offline Runtime:** المعالجة عالية الجودة للملفات والمقاطع.
8. **Analysis & Diagnostics:** قياس صحة الإشارة والأداء.
9. **Platform Optimization:** SIMD واختلافات المنصات دون تغيير العقد العامة.

### 5.2 تدفق البيانات

```text
Source AudioBlock
      |
Format / Layout Validation
      |
Input Conditioning (optional)
      |
Compiled DSP Graph
  |      |       |
 EQ   Dynamics  Spatial
  |      |       |
  +--- Mixer / Sends ---+
             |
      Master Processing
             |
    Peak / True-Peak Check
             |
  Output Conversion / Dither
             |
      Audio Engine Output
```

يجب أن يظل المسار الداخلي floating-point مع headroom مناسب، وأن تتم quantization وdither عند حد الإخراج الرقمي المناسب، لا في كل عقدة.

---

## 6. العقود التقنية الإلزامية

### 6.1 ProcessSpec

كل Node يجب أن يستقبل مواصفات تحضير ثابتة تشمل:
- sample rate.
- maximum block size.
- channel layout أو عدد القنوات مع mapping صريح.
- sample format.
- processing mode: real-time أو offline.
- precision المطلوبة إن دعمت.
- حدود الذاكرة والكمون المتاحة عند الحاجة.

### 6.2 AudioBlock

- views غير مالكة للذاكرة.
- عدد frames والقنوات واضح.
- stride/layout واضح.
- لا تخصيص داخل Process.
- دعم in-place فقط عندما يعلن المؤثر ذلك.
- فحص null/invalid ranges عند حدود الثقة، دون فحوص مكلفة غير ضرورية داخل كل عينة.

### 6.3 Node lifecycle

`Create → Configure → Prepare → Process* → Reset/Reconfigure → Release`

- Prepare وRelease خارج callback.
- Process لا يرمي استثناءات ولا يحجز ذاكرة.
- كل فشل وقت المعالجة له سياسة bounded ومحددة.
- Reset لا يترك state قديمة غير مقصودة.
- Reconfigure لا يغير كائناً قيد التنفيذ مباشرة.

### 6.4 معاملات الصوت

كل parameter يجب أن يحدد:
- ID ثابت.
- النوع والوحدة.
- minimum/maximum/default.
- linear أو logarithmic mapping.
- smoothing policy.
- هل يسمح بتغييره realtime؟
- هل يؤثر في latency أو memory؟
- طريقة حفظه واستعادته.

### 6.5 إدارة التزامن

- خيط التحكم يبني graph ويهيئ nodes.
- خيط الصوت يقرأ execution plan منشوراً فقط.
- التغييرات تمر عبر bounded queue أو snapshot publication.
- لا تحرير لذاكرة الخطة القديمة من callback.
- عند امتلاء queue، تكون سياسة الرفض أو الدمج أو الاستبدال محددة ومقاسة.
- لا توجد عملية انتظار غير محدودة في مسار الصوت.

---

## 7. خطة الاختبار والتحقق

### 7.1 Unit Tests لكل خوارزمية

- الحدود الدنيا والعليا والـ defaults.
- القيم غير finite.
- sample rates المختلفة.
- أحجام كتل مختلفة.
- mono/stereo والقنوات المدعومة.
- Reset وreconfigure.
- bypass.
- parameter smoothing.

### 7.2 اختبارات رقمية وصوتية

| الاختبار | معيار النجاح |
|---|---|
| Impulse response | استجابة متوقعة ضمن tolerance مرجعي |
| Frequency sweep | cutoff وQ وgain ضمن tolerance موثق |
| Sine sweep | عدم وجود تشوه أو تذبذب غير مقصود |
| Multitone | سلوك متوقع وعدم توليد قمم غير مبررة |
| Silence / DC | عدم تضخيم الضوضاء أو توليد DC غير مقصود |
| NaN / Inf | سياسة تنظيف محددة مع عدادات صحيحة |
| Denormal stress | لا توجد قفزات زمنية غير مقبولة |
| True-peak | قياس ومحدِّد موثوقان عبر حدود الكتل |
| Long-run stability | لا نمو غير محدود للطاقة أو state |
| Parameter automation | لا zipper noise أو discontinuity غير مقصود |

### 7.3 اختبارات Graph

- رفض التوصيلات غير المتوافقة.
- كشف الدورات غير المسموحة.
- كشف العقد غير المتصلة أو المخارج غير المحددة.
- محاذاة الكمون عند الجمع.
- التحقق من channel mapping.
- اختبار graph swap أثناء التشغيل.
- اختبار امتلاء command queue وسلوك الاسترداد.

### 7.4 اختبارات الوقت الحقيقي

- instrumented allocator يثبت عدم التخصيص في callback.
- مراقبة lock/wait calls في callback.
- اختبار ضغط مع أقصى عدد nodes والقنوات.
- قياس p50 وp95 وp99 وmaximum callback time.
- اختبار 44.1/48/96/192 kHz وأحجام 64/128/256/512/1024 frames.
- اختبار Desktop وAndroid على عتاد فعلي.
- اختبار device interruption في طبقة Engine/Recovery، مع اختبار أن DSP state تعود بشكل صحيح بعد إعادة التهيئة.

### 7.5 Benchmarks

لا تعتمد على رقم FPS أو متوسط زمن واحد. يجب تسجيل:
- CPU time لكل block ولكل node.
- worst-case execution time المرصود.
- cycles/sample عند الإمكان.
- memory footprint لكل node وgraph.
- graph compile time.
- queue pressure.
- عدد xrun/underrun في تكامل المحرك.
- compiler/flags/CPU/OS/sample rate/block size.

لا توصف أي نتيجة بأنها real-time safe قبل إثباتها على أهداف البناء المدعومة.

---

## 8. مؤشرات الجودة والقبول

لا بد من اعتماد Performance Budgets بعد قياس baseline على الأجهزة المستهدفة، لا اختراع أرقام غير مستندة إلى القياس.

يجب أن يحقق النظام عند اعتماده:

- لا allocations أو blocking في callback.
- لا races عند نشر الإعدادات أو تبديل graph.
- لا تجاوز غير مفسر لميزانية block.
- عدم قص الإشارة داخلياً دون سياسة معلنة.
- تطابق scalar وSIMD ضمن tolerance.
- نتائج اختبارات مرجعية مستقرة بين الإصدارات.
- حفظ واستعادة إعدادات graph مع versioning.
- سلوك واضح عند فشل node أو عدم توافق layout.
- عدم فقدان حالة الصوت بصمت عند تغيير الجهاز أو معدل العينة.
- توثيق كل مؤثر مدعوم مع قياس latency وCPU وmemory وقيود القنوات.

### بوابات الإصدار

**Gate A — Correctness:** كل اختبارات الخوارزميات والحدود تمر.

**Gate B — Real-Time Safety:** لا تخصيص/حجب/تزامن غير آمن داخل callback، مع دليل اختبار.

**Gate C — Audio Quality:** استجابة التردد والديناميكس والـ true peak موثقة.

**Gate D — Performance:** budgets مقاسة على Desktop وAndroid.

**Gate E — Compatibility:** API وGraph serialization وmigration موثقة.

**Gate F — Integration:** Engine وWorkstation يستهلكان العقود العامة دون نسخ DSP أو تجاوز الملكية.

---

## 9. مراحل التنفيذ ذات الأولوية

### المرحلة 0 — تثبيت خط الأساس
- مراجعة كل استخدامات `AudioDspChain` في Engine والأنظمة المستهلكة.
- توثيق ما يستدعي Process ومن يملك السلسلة.
- إضافة benchmarks وsignal reference tests قبل إعادة التصميم.
- تحديد المنصات وأحجام buffer المدعومة فعلياً.

**شرط الخروج:** خريطة استدعاءات واختبارات baseline موثقة.

### المرحلة 1 — إصلاح عقد الوقت الحقيقي
- منع التعديل المتزامن المباشر.
- إضافة command queue/snapshot publication.
- تأجيل تحرير الموارد إلى control thread.
- فصل المعالجة الداخلية floating-point عن output clipping.
- تثبيت عقود القنوات والـ block size والكمون.

**شرط الخروج:** إثبات عدم وجود allocation/blocking/race في callback.

### المرحلة 2 — Core API وEffect Contract
- إدخال AudioBlock وProcessSpec وChannelLayout.
- توحيد lifecycle للمؤثرات.
- تقسيم EffectConfig إلى typed parameter structures مع migration.
- الحفاظ على AudioDspChain كواجهة توافقية مؤقتة عند الحاجة.

**شرط الخروج:** كل المؤثرات الحالية تعمل من خلال العقد الجديد واختباراتها.

### المرحلة 3 — DSP Graph
- Graph builder وvalidator وcompiler.
- execution plan ثابت الذاكرة.
- mixer/send/return/sidechain.
- latency compensation.
- graph swap آمن.

**شرط الخروج:** Graph متعدد الفروع يعمل مع اختبار التزامن والكمون.

### المرحلة 4 — مكتبة المؤثرات الاحترافية
- توسيع filters وdynamics وmodulation وreverb.
- إضافة FFT وconvolution عند وجود use cases وbenchmarks.
- قياس جودة كل مؤثر قبل إعلان دعمه.

**شرط الخروج:** كتالوج موثق واختبارات رقمية لكل مؤثر.

### المرحلة 5 — Automation وOffline
- parameter events وsmoothing.
- Offline processing.
- deterministic presets وserialization.
- حفظ واستعادة graph versioned.

**شرط الخروج:** مشروع DSP يمكن حفظه واستعادته وتشغيله حياً وغير متصل.

### المرحلة 6 — Optimization وProduction Hardening
- SIMD بعد تثبيت scalar correctness.
- تحسين الذاكرة والـ cache locality.
- fuzzing وlong-run tests.
- قياس Desktop وAndroid.
- وثائق API وmigration وperformance budgets.

**شرط الخروج:** كل بوابات الإصدار A–F موثقة بنتائج فعلية.

---

## 10. الملفات المطلوب إضافتها

هذه ملفات مستهدفة، وليست ملفات موجودة حالياً:

| الملف/المجموعة | الغرض | الأولوية |
|---|---|---|
| `Core/AudioBlock.hpp` | view آمن للكتل الصوتية | P0 |
| `Core/ProcessSpec.hpp` | مواصفات تهيئة المعالجة | P0 |
| `Core/ChannelLayout.hpp` | تعريف تخطيط القنوات | P0 |
| `Core/DspStatus.hpp` | أخطاء وحالات DSP | P0 |
| `Realtime/RealtimeCommandQueue.hpp` | نشر التغييرات بأمان | P0 |
| `Realtime/GraphSwap.hpp` | تبديل الخطط عند safe point | P0 |
| `Core/DspNode.hpp` | عقد موحد للمؤثرات | P1 |
| `Graph/DspGraph.hpp` | نموذج graph | P1 |
| `Graph/DspGraphValidator.hpp` | التحقق من التوصيلات | P1 |
| `Graph/DspGraphCompiler.hpp` | إنشاء خطة تنفيذ | P1 |
| `Graph/LatencyCompensator.hpp` | محاذاة المسارات | P1 |
| `Automation/ParameterSmoother.hpp` | انتقالات معاملات ناعمة | P1 |
| `Analysis/SpectrumAnalyzer.hpp` | تحليل الطيف | P1 |
| `Analysis/LoudnessMeter.hpp` | قياس loudness | P1 |
| `Offline/OfflineProcessor.hpp` | معالجة غير متصلة | P1 |
| `tests/Numerical/` | اختبارات الاستجابة الرقمية | P0 |
| `tests/Realtime/` | اختبارات سلامة callback | P0 |
| `benchmarks/` | قياسات الأداء | P0 |
| `docs/DSP_CONTRACTS.md` | عقود API | P1 |
| `docs/REALTIME_SAFETY.md` | قواعد realtime | P0 |
| `docs/PERFORMANCE_BUDGETS.md` | حدود الأداء المقاسة | P1 |

لا تضف كل الملفات دفعة واحدة. كل ملف يجب أن يحمل تنفيذاً فعلياً أو عقداً موثقاً واختباراً مناسباً.

---

## 11. قواعد البناء والملكية والتكامل

- يظل `AudioDSP/` المالك الوحيد لخوارزميات DSP وواجهاتها واختباراتها ووثائقها.
- لا تنسخ الخوارزميات إلى `Engine/` أو `Runtime/` أو `Foundation/`.
- Engine يستهلك `GPlatform::AudioDSP` من خلال public API.
- لا يعتمد DSP على Workstation UI أو Game Runtime أو Graphics.
- التبعيات إلى الأنظمة الأخرى تكون عبر عقود معلنة وباتجاه dependency صحيح.
- يفضّل الانتقال من Header-only monolith إلى وحدات public headers + compiled implementation عندما يبرر ذلك زمن البناء والعزل والـ ABI.
- يجب أن يظل دعم C++20 متوافقاً مع إعدادات GPlatform المعتمدة.
- لا تضف dependency خارجية دون مبرر تقني، مراجعة الترخيص، دعم المنصات، وحجم البناء.
- أي API عامة جديدة يجب أن تتضمن compatibility/migration note.
- لا تعتبر وجود CMake target دليلاً على أن جميع الخوارزميات أو اختبارات المنصات قد بُنيت أو شُغلت.

## 12. قرارات تصميم يجب حسمها قبل التوسع

1. هل AudioDSP يدعم فقط float32 في realtime أم float64 أيضاً في offline؟
2. ما تخطيطات القنوات الرسمية؟ Mono/Stereo أولاً، ثم multichannel وspatial.
3. ما maximum block size لكل backend؟ وكيف تعالج الكتل الأكبر؟
4. هل graph يسمح بالـ feedback؟ وما شرط التأخير والاستقرار؟
5. ما نموذج parameter IDs وserialization versioning؟
6. ما سياسة failure داخل node: bypass، silence، أو إيقاف graph؟
7. كيف تتم graph swap وmemory reclamation بلا انتظار في callback؟
8. ما مستوى ضمان deterministic بين scalar وSIMD والمنصات؟
9. ما متطلبات convolution IR من حيث التخزين والـ partitioning والكمون؟
10. ما الميزانية الواقعية للـ CPU والذاكرة لكل منصة؟

يجب تسجيل القرارات في وثائق ADR صغيرة قبل اعتماد تغيير معماري مؤثر.

## 13. تعريف النجاح النهائي

يُعد AudioDSP بمستوى احترافي عندما يكون:

- محركاً حقيقياً للمعالجة، لا مجرد مجموعة sliders أو قائمة أسماء مؤثرات.
- قادراً على تشغيل graph متعدد المسارات بأمان وكمون معلوم.
- مستقراً عددياً وقابلاً للقياس والمقارنة.
- آمناً على callback مع تحديثات حية دون تخصيص أو blocking.
- قابلاً للتوسعة بمؤثرات جديدة دون تعديل جوهر المحرك في كل مرة.
- متوافقاً مع Desktop وAndroid عبر عقود مشتركة وتنفيذ platform-aware.
- قابلاً للحفظ والاستعادة والعمل في real-time وoffline.
- موثقاً باختبارات صوتية ونتائج أداء فعلية.
- متكاملاً مع Engine وWorkstation دون تكرار ملكية أو خلط المسؤوليات.

**المعيار الحاسم:** لا يُعلن عن أي قدرة على أنها مكتملة لمجرد وجود class أو header أو CMake target. الاكتمال يعني تنفيذ الخوارزمية، وربطها بمسار الاستهلاك، واختبار صحة الإشارة، والتحقق من realtime safety، وقياس الأداء، وتوثيق القيود.

---

## 14. المراجع الداخلية التي بُنيت عليها المراجعة

- `README.md` — تعريف System 60 والملكية والعقد الحالي.
- `CMakeLists.txt` — هدف `GPlatform::AudioDSP` والاختبار والتثبيت.
- `include/GPlatform/AudioDSP/AudioDspChain.hpp` — API الحالي، أنواع المؤثرات، القيود، المعالجة والحالات.
- `tests/AudioDspChainTests.cpp` — نطاق الاختبارات الحالية.
- `../README.md` — مسؤوليات Level 7 وحدود الملكية والتبعيات.
- `../Engine/CMakeLists.txt` — استهلاك AudioDSP بواسطة محرك الصوت.

هذه الوثيقة مراجعة تصميم وخطة تطوير. لم يتم الادعاء ببناء المشروع أو تشغيل الاختبارات أو إجراء قياسات صوتية/زمنية خلال إعدادها.
