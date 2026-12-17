# التصميم الرسمي المستهدف — نظام المعالجة غير المتزامنة للوسائط (Async Media Processing)

> **المستوى:** Level 2 — Project & Asset Content Management  
> **النظام:** System 16 — AsyncMediaProcessing  
> **الحالة:** وثيقة تدقيق وتصميم مستهدف وخطة تنفيذ؛ ليست ادعاءً بأن جميع الميزات المقترحة منفّذة.  
> **آخر مراجعة للمصدر:** 2026-12-16  
> **المالك الوحيد:** هذا المجلد داخل هذا المستوى. لا تنشئ تنفيذًا موازيًا للنظام في مستوى آخر.

---

## 1. الملخص التنفيذي

نظام AsyncMediaProcessing هو خدمة خلفية مسؤولة عن تنفيذ أعمال معالجة الوسائط المرتبطة بأصول المشروع دون تعطيل واجهة المستخدم أو مسارات التحرير. يستقبل أصلًا معروفًا من Asset Registry، ينشئ مهمة، يضعها في طابور، ينفذها عبر عمال خلفيين، ويتيح متابعة الحالة والتقدم والإلغاء والنتائج.

الهدف الاحترافي ليس مجرد تشغيل Thread في الخلفية؛ بل بناء **منصة معالجة وسائط موثوقة وقابلة للتوسع** تدير دورة حياة المهمة والموارد والذاكرة والكاش والأخطاء والتوافق بين الأنظمة، وتوفر نتائج قابلة لإعادة الاستخدام لكل مستهلك مخوّل.

### الحكم الحالي

يوفر التنفيذ الحالي أساسًا وظيفيًا أوليًا جيدًا: طابور محدود، عمال متعددون، حالات مهام، تقدم، إلغاء تعاوني، إيقاف منظم، حساب SHA-256، توليد صور مصغرة لبعض الصور، وإنشاء بيانات موجة صوتية. لكنه **ليس بعد منصة معالجة وسائط شاملة أو متعددة المنصات أو مكتملة الإنتاج**. أهم القيود هي الاعتماد المباشر على Windows APIs، وعدم تنفيذ صور الفيديو المصغرة، وضيق تغطية الاختبارات، وغياب سياسات الإنتاج الخاصة بإعادة المحاولة والأولوية والاستمرارية وإدارة الكاش والمراقبة.

---

## 2. ما يحتويه النظام حاليًا — حسب الملفات التي تمت مراجعتها

### 2.1 العقد العام

الملف:
- `include/GPlatform/Project/MediaProcessingService.hpp`

يعرّف:
- `MediaJobState`: الحالات Queued وRunning وCompleted وFailed وCancelled.
- `MediaProcessingSnapshot`: رقم المهمة، هوية الأصل، الحالة، نسبة التقدم، البيانات الوصفية، مسارات thumbnail وwaveform، عينات Peak وRMS، التحذيرات ورسالة الخطأ.
- `MediaAssetReference`: مرجع موحد للأصل ونتائج المعالجة كي يعيد المستهلكون استخدام هوية Asset Registry بدل إنشاء فهارس متكررة.
- `MediaProcessingService`: Start وEnqueue وCancel وGetSnapshot وGetSnapshots وGetAssetReference وPendingCount وIsRunning وShutdown.
- عمال `std::thread` وطابور `std::deque` وحماية التزامن عبر mutex وcondition_variable.

### 2.2 التنفيذ

الملف:
- `src/MediaProcessingService.cpp`

القدرات الظاهرة في التنفيذ:
- تشغيل مجموعة عمال بعدد افتراضي مشتق من عدد المعالجات، مع حد أقصى حالي قدره 8.
- حدود حماية للطابور وسجل المهام (حتى 1024 عنصرًا في الطابور و4096 مهمة في السجل وفق الشروط الحالية).
- التحقق من هوية الأصل ومن وجود الملف داخل مجلد الأصول المسموح.
- حساب SHA-256 على دفعات مع فحص الإلغاء وتحديث جزئي للتقدم.
- استدعاء عقد استخراج البيانات الوصفية بدل إنشاء محلل مكرر داخل هذا النظام.
- إنشاء PNG thumbnail للصور عبر Windows Imaging Component وبحد أقصى حالي 512 بكسل للبعد الأكبر.
- إنشاء waveform للصوت: تحليل WAV PCM ومحاولة فك الصوت عبر Media Foundation، مع حساب Peak وRMS وتقسيم العينات إلى 512 حاوية في المسار الحالي.
- إلغاء تعاوني، نشر حالات المهمة، التقاط الاستثناءات، وإيقاف العمال والانتظار لانتهائهم.

### 2.3 الاختبارات

الملف:
- `tests/MediaProcessingTests.cpp`

الاختبار الحالي ينشئ ملف WAV تجريبيًا، يبدأ الخدمة بعامل واحد، يرسل مهمة، ينتظر النتيجة، ويتحقق من:
- اكتمال المهمة ووصول التقدم إلى 100%.
- وجود SHA-256 بطول 64 محرفًا.
- إنشاء ملف waveform.
- عدد حاويات waveform وقيمة Peak متوقعة.
- إرجاع MediaAssetReference متسق.

هذا اختبار تكاملي/انحداري أساسي لمسار الصوت، وليس تغطية شاملة لكل الحالات أو كل أنواع الوسائط.

### 2.4 البناء والتوثيق الموجودان

- `CMakeLists.txt` المحلي يضيف `MediaProcessingService.cpp` إلى `GPlatformRuntime` ويضيف مجلد include إلى واجهات الهدف.
- `README.md` يحدد ملكية النظام وحدوده ومسؤولياته.
- `ARCHITECTURE_FILE_MAP.md` يسجل مواضع الملفات الأساسية.

---

## 3. الحدود والفجوات المؤكدة

| المجال | الوضع الظاهر حاليًا | المطلوب للوصول إلى مستوى إنتاجي |
|---|---|---|
| المنصات | التنفيذ يتضمن Windows.h وBCrypt وWIC وWRL وMedia Foundation مباشرة | فصل واجهات المعالجة عن مزودي المنصة، وتوفير Backend لكل منصة مدعومة |
| الصور | توليد PNG thumbnail لمسار Texture | صيغ متعددة، EXIF orientation، ICC/color profile، alpha، animation، حدود ذاكرة وفك آمن |
| الصوت | WAV PCM وMedia Foundation مع Peak/RMS | دعم صيغ/قنوات/معدلات عينة أوسع، resampling اختياري، loudness، waveform versioning |
| الفيديو | يظهر تحذير صريح بأن توليد frame thumbnail غير منفذ | استخراج إطارات، poster frame، keyframe seeking، metadata وthumbnail آمنان |
| الطابور | FIFO عمليًا مع حدود عددية | أولوية، fairness، backpressure، quotas لكل مشروع/مستخدم، جدولة موارد |
| الفشل | Failed ورسالة خطأ وتحذيرات | تصنيف أخطاء، retry policy، backoff، dead-letter queue، error codes مستقرة |
| الاستمرارية | سجل المهام في الذاكرة | سجل دائم اختياري، استعادة آمنة، تنظيف المهام القديمة، منع إعادة تشغيل مهمة غير آمنة |
| الكاش | مجلد cache لكل asset ID | مفتاح مبني على المحتوى والإصدار والإعدادات، atomic writes، invalidation، eviction وquota |
| التقدم | نسبة واحدة عامة | مراحل مسماة، وزن للمراحل، progress events، ETA اختياري دون ادعاءات زائفة |
| الإلغاء | إلغاء تعاوني | نقاط إلغاء معيارية لكل مرحلة، ضمان تنظيف الملفات المؤقتة، واختبارات سباقات |
| التزامن | mutex واحد يحمي حالة الخدمة | تقليل زمن القفل، حدود ذاكرة، قياس contention، قواعد واضحة لملكية البيانات |
| المراقبة | snapshots وwarnings وerror | metrics وstructured logs وtrace/correlation IDs وdiagnostics |
| الاختبارات | مسار WAV أساسي | اختبارات وحدة وتكامل وفشل وأمن وأداء وPlatform matrix |
| البناء | يربط المصدر مع GPlatformRuntime | توثيق واعتماد تبعيات المنصات، أهداف اختبار واضحة، وفصل backend الاختياري |

### ملاحظات تقنية مهمة

1. **قابلية النقل:** وجود Windows headers وواجهات WIC/Media Foundation في ملف التنفيذ يعني أن هذا التنفيذ ليس محايدًا للمنصة. لا ينبغي وصفه بأنه يعمل على Linux أو macOS أو Android قبل توفير backends وبناء واختبار فعلي لكل منصة.
2. **الفيديو:** التنفيذ يضيف تحذيرًا صريحًا عند Video بأن استخراج صورة إطار لم يُنفذ بعد.
3. **الاستمرارية:** لا يظهر في العقد العام أو التنفيذ الحالي مخزن دائم للمهام؛ لذلك لا ينبغي الادعاء بأن المهام تستعاد بعد إغلاق التطبيق.
4. **إعادة المحاولة والأولوية:** لا توجد واجهات عامة حالية لإعادة المحاولة أو تغيير أولوية المهمة.
5. **الكاش:** المسار الحالي يعتمد على asset ID؛ يجب أن يتطور إلى مفتاح يميز محتوى الملف وإصدار المعالج وإعداداته، وإلا قد تُعاد نتائج قديمة بعد استبدال الملف مع الاحتفاظ بالهوية.
6. **الاختبارات:** الاختبار الموجود يثبت مسار WAV محددًا فقط. عدم ظهور تسجيل test target في CMakeLists.txt المحلي يعني أن ربط الاختبار بالبناء يحتاج إلى تحقق وتوثيق في إعدادات البناء الفعلية؛ لا نستنتج من الملف المحلي وحده أنه غير مربوط في أي مكان آخر.
7. **سلامة المسارات:** التحقق الحالي من المسار والهوية نقطة جيدة، لكنه لا يغني عن اختبارات symlink/race/path traversal، والتحقق من الملف بعد الفتح، وحدود حجم الملف والبيانات المفكوكة.
8. **صيغة waveform:** الملف الثنائي الحالي يحتاج إلى عقد موثق يتضمن magic/version/endianness/types/length/checksum وحدود قراءة، ويفضل أن يكون قابلًا للتطور دون كسر المستهلكين.

---

## 4. المسؤوليات وحدود الملكية

### هذا النظام يملك
- دورة حياة مهام معالجة الوسائط.
- طوابير المعالجة والعمال المخصصين لمهام الوسائط.
- إلغاء المهام وإدارة التقدم والنتائج والتحذيرات.
- إنشاء مشتقات الوسائط مثل thumbnails وwaveforms وproxy/preview derivatives مستقبلًا.
- سياسات الكاش الخاصة بمخرجات المعالجة.
- ربط نتائج المعالجة بهوية الأصل عبر مرجع Asset Registry.

### أنظمة أخرى تملك مسؤوليات لا ينبغي تكرارها هنا
- **AssetRegistry:** الهوية الرسمية للأصول وسجلها؛ لا تنشئ الخدمة فهرس أصول بديلًا.
- **MediaMetadataExtraction:** استخراج metadata الأساسي؛ لا تنشئ الخدمة محلل metadata مكررًا.
- **Level 1 Foundation:** primitives العامة للتزامن والوقت والملفات والسجلات والأحداث عند توفرها؛ لا تنشئ طبقة Threading عامة ثانية هنا.
- **Media Library / Project Management:** عمليات المشروع والملفات ذات الملكية المحددة لها؛ لا تجعل هذه الخدمة مالكًا لواجهة المكتبة أو دورة حياة المشروع.
- **Video Editor / Audio Mixer / Asset Browser:** مستهلكون للنتائج عبر API/Events/Asset references؛ لا ينشئون نسخ معالجة موازية.

### قاعدة الاعتماد
- Level 2 يعتمد على Level 1 وعلى عقود Level 2 الموثقة فقط.
- لا يجوز لأي مستوى أدنى الاعتماد على هذا النظام أو على مستوى أعلى.
- أي تكامل بين أنظمة المستوى نفسه يجب أن يكون عبر واجهات عامة موثقة وأن يبقى الرسم البياني للاعتماديات بلا دورات.
- لا تنقل هذا النظام إلى مجلد آخر ولا تنشئ نسخة authoritative ثانية.

---

## 5. التخطيط المعماري الأفضل

التوصية هي تحويل التنفيذ من خدمة واحدة كبيرة إلى **طبقات داخل نفس الوحدة**، مع إبقاء واجهة الخدمة العامة مستقرة قدر الإمكان.

```text
Consumers
  Asset Browser | Video Editor | Audio Mixer | Import Pipeline
                         |
                         v
              MediaProcessingFacade
                         |
              Job Orchestrator / API
                         |
       +-----------------+------------------+
       |                 |                  |
       v                 v                  v
  Queue Manager     Job State Store    Event/Progress Publisher
       |                 |                  |
       +-----------------+------------------+
                         |
                  Scheduler / Policies
                         |
              Worker Execution Runtime
                         |
          +--------------+----------------+
          |              |                |
          v              v                v
    Image Pipeline  Audio Pipeline  Video Pipeline
          |              |                |
          +--------------+----------------+
                         |
               Platform Codec Adapters
       Windows | Linux | macOS | Android (as supported)
                         |
              Artifact & Cache Manager
                         |
        Atomic Storage + Content-addressed Cache
                         |
                AssetRegistry references
```

### الطبقات

1. **Facade / Public API:** واجهة مستقرة للمستهلكين؛ لا تكشف تفاصيل Windows أو WIC أو Media Foundation.
2. **Job Orchestrator:** التحقق من الطلب، إنشاء Job ID، deduplication، الانتقالات القانونية للحالة، وسياسات lifecycle.
3. **Queue & Scheduler:** طوابير محدودة، أولوية، fairness، backpressure، وإدارة حصص الموارد.
4. **Worker Runtime:** إدارة العمال، إيقاف graceful، cancellation tokens، ومراقبة عمر المهمة.
5. **Pipelines:** معالجة منفصلة للصور والصوت والفيديو، مع مراحل قابلة للاختبار وإعادة الاستخدام.
6. **Platform Adapters:** واجهات مجردة لمفككات الترميز ومكتبات النظام؛ عزل الاعتماد على المنصة داخل ملفات backend.
7. **Artifact Manager:** كتابة ذرية، أسماء آمنة، manifests، التحقق من سلامة الملفات، وإدارة التنظيف.
8. **Cache Manager:** content-addressed cache، versioning، invalidation، quotas، LRU/size-based eviction.
9. **Observability:** سجلات منظمة وmetrics وأحداث تقدم وأسباب فشل قابلة للتحليل.
10. **Persistence (اختياري حسب المنتج):** حفظ حالة المهام/النتائج عند الحاجة، مع قواعد استعادة تمنع فساد البيانات أو إعادة تنفيذ غير آمنة.

---

## 6. تصميم API المستهدف

حافظ على أسماء الواجهة الحالية عند الإمكان، وأضف إمكانيات جديدة عبر أنواع واضحة بدل توسيع دالة واحدة بمعاملات كثيرة.

### أنواع مقترحة

- `MediaJobRequest`: asset reference، نوع العملية، إعداداتها، الأولوية، سياسة cache، وقيود الموارد.
- `MediaJobId`: معرف قوي النوع بدل الاعتماد على integer عارٍ في الواجهات الجديدة.
- `MediaJobState`: الحالات الحالية مع إضافة Blocked/Retrying عند الحاجة، مع تحديد انتقالات قانونية.
- `MediaJobStage`: Validating، Hashing، Metadata، Decoding، Transforming، Encoding، Publishing.
- `MediaProgress`: المرحلة الحالية، نسبة المرحلة، النسبة الإجمالية، bytes processed/total إن كانت معروفة.
- `MediaArtifact`: النوع، URI/path، MIME، الحجم، hash، dimensions/duration، version، provenance.
- `MediaProcessingError`: code ثابت، category، retryable، message آمن، diagnostic context.
- `MediaProcessingOptions`: memory budget، timeout، cancellation، quality، output dimensions، codec policy.

### API مقترح

- `Submit(request) -> MediaJobId`
- `Cancel(jobId) -> CancelResult`
- `Query(jobId) -> MediaJobSnapshot`
- `Subscribe(jobId, observer) -> Subscription`
- `GetArtifacts(jobId) -> ArtifactList`
- `Retry(jobId, policy) -> MediaJobId`
- `Shutdown(mode, deadline)`

هذه واجهات مستهدفة وليست أسماء APIs مدعاة الوجود حاليًا. يجب اعتمادها بعد مراجعة توافق المستهلكين.

### قواعد الحالات

- لا تنتقل المهمة من Completed إلى Running.
- لا تُعلن Completed إلا بعد كتابة جميع المخرجات والتحقق منها ونشرها ذريًا.
- الإلغاء قبل البدء ينقل Queued إلى Cancelled دون تشغيل المعالج.
- الإلغاء أثناء العمل تعاوني؛ لا يجوز نشر Artifact جزئي باعتباره صالحًا.
- Retry ينشئ محاولة جديدة أو سجل Attempt واضحًا؛ لا يمحو سجل الفشل السابق.
- التقدم لا يتراجع، ولا يصل إلى 100% قبل نجاح نشر النتيجة.
- كل انتقال حالة يسجل timestamp وسببًا ومعرف محاولة.

---

## 7. ملفات مقترحة للوصول إلى البنية الاحترافية

**لا تنشئ كل هذه الملفات دفعة واحدة دون حاجة.** أضفها تدريجيًا عند تنفيذ الطبقات، وتجنب تفتيت الملفات إلى وحدات صغيرة بلا مسؤولية حقيقية.

### ملفات عامة مقترحة

```text
include/GPlatform/Project/MediaProcessingService.hpp   # الواجهة العامة الحالية؛ تطور بحذر
include/GPlatform/Project/MediaProcessingTypes.hpp      # الأنواع والعقود المشتركة
include/GPlatform/Project/MediaProcessingEvents.hpp     # أحداث الحالة والتقدم
include/GPlatform/Project/MediaProcessingOptions.hpp    # خيارات وقيود المعالجة
include/GPlatform/Project/MediaArtifact.hpp             # وصف موحد للمخرجات
include/GPlatform/Project/MediaProcessingErrors.hpp     # أخطاء مستقرة قابلة للتصنيف
```

### ملفات التنفيذ المقترحة

```text
src/MediaProcessingService.cpp
src/MediaJobOrchestrator.cpp
src/MediaJobQueue.cpp
src/MediaJobScheduler.cpp
src/MediaWorkerPool.cpp
src/MediaJobStateStore.cpp
src/MediaProgressReporter.cpp
src/MediaArtifactManager.cpp
src/MediaCacheManager.cpp
src/MediaProcessingDiagnostics.cpp
src/pipelines/ImageProcessingPipeline.cpp
src/pipelines/AudioProcessingPipeline.cpp
src/pipelines/VideoProcessingPipeline.cpp
src/platform/MediaCodecBackendFactory.cpp
src/platform/windows/WindowsImageBackend.cpp
src/platform/windows/WindowsAudioVideoBackend.cpp
src/platform/linux/LinuxMediaBackend.cpp
src/platform/macos/MacOSMediaBackend.cpp
src/platform/android/AndroidMediaBackend.cpp
```

### الاختبارات والمستندات المقترحة

```text
tests/unit/MediaJobStateTests.cpp
tests/unit/MediaJobQueueTests.cpp
tests/unit/MediaCacheKeyTests.cpp
tests/unit/MediaPathSecurityTests.cpp
tests/integration/MediaImageProcessingTests.cpp
tests/integration/MediaAudioProcessingTests.cpp
tests/integration/MediaVideoProcessingTests.cpp
tests/integration/MediaCancellationTests.cpp
tests/integration/MediaShutdownTests.cpp
tests/integration/MediaCacheInvalidationTests.cpp
tests/platform/MediaBackendCapabilityTests.cpp
tests/performance/MediaProcessingBenchmarks.cpp
docs/ARCHITECTURE.md
docs/API_CONTRACT.md
docs/FORMATS_AND_ARTIFACTS.md
docs/SECURITY_MODEL.md
docs/PERFORMANCE_BUDGETS.md
docs/PLATFORM_SUPPORT.md
docs/FAILURE_AND_RECOVERY.md
```

هذه أسماء تصميمية مقترحة. قبل إنشاء أي ملف، تحقق من عدم وجود مالك قائم لنفس المسؤولية في مستوى أدنى أو في نظام آخر.

---

## 8. متطلبات الوظائف المستهدفة

### 8.1 الصور
- JPEG/PNG/WebP/TIFF/BMP وغيرها حسب قدرات backend المعلنة.
- thumbnails بأحجام متعددة وpreview/proxy عند الحاجة.
- الحفاظ على orientation وalpha وcolor profile.
- التعامل الصحيح مع animated formats عند دعمها.
- كشف الملفات التالفة والملفات ذات الأبعاد المفرطة قبل تخصيص الذاكرة.
- حد أقصى للذاكرة المفكوكة ومعدل التوازي.
- عدم تحميل ملف ضخم بالكامل في الذاكرة إذا أمكن stream/tile processing.

### 8.2 الصوت
- WAV PCM/float وصيغ أخرى عبر backend موثوق.
- قراءة القنوات ومعدل العينة والمدة بدقة.
- waveform Peak وRMS مع إصدار واضح للصيغة.
- خيارات loudness analysis وsilence detection وpreview generation عند الحاجة.
- معالجة الملفات متعددة القنوات دون إسقاط معلومات بصمت.
- اختبار ملفات truncated وmalformed وملفات طويلة جدًا.

### 8.3 الفيديو
- metadata أساسي: codec/container/duration/dimensions/frame rate/audio streams.
- poster frame وthumbnails متعددة الدقة.
- استخراج keyframes أو frame محدد وفق سياسة seek واضحة.
- proxy generation اختياري وفق profile.
- عدم فك كل الإطارات افتراضيًا إذا كان المطلوب thumbnail واحدًا.
- limits للمدة والدقة والذاكرة ووقت المعالجة.
- فصل فك الفيديو عن واجهة الخدمة العامة.

### 8.4 أنواع مشتقات مستقبلية
- previews وproxies.
- contact sheets.
- audio waveform pyramids للملفات الطويلة.
- image mip/preview pyramids عند الحاجة.
- استخراج metadata تقني إضافي دون تكرار MediaMetadataExtraction.
- تحويل صيغ فقط إذا كانت مسؤولية المنتج موضحة ومملوكة لهذه الخدمة.

---

## 9. الأداء وإدارة الموارد

- تحديد worker count وفق نوع المهمة، لا وفق عدد الأنوية وحده.
- فصل CPU-bound عن I/O-bound وعن مهام فك الترميز التي قد تستخدم موارد GPU.
- ميزانية ذاكرة لكل مهمة ولكل مشروع، مع semaphore أو resource governor.
- backpressure عند امتلاء الطابور، مع نتيجة رفض واضحة أو انتظار محدود.
- منع starvation بين المهام العاجلة والعادية.
- دعم أولوية مرنة دون تجويع المهام القديمة.
- قياس throughput وlatency وqueue wait وpeak memory وcache hit ratio.
- benchmarks على ملفات صغيرة ومتوسطة وكبيرة، وصيغ متنوعة.
- لا تستخدم أرقام أداء مستهدفة على أنها نتائج مقاسة قبل تشغيل benchmarks موثقة على أجهزة محددة.

---

## 10. الكاش والملفات الناتجة

### مفتاح الكاش المقترح

يجب أن يعتمد cache key على:
- SHA-256 للمحتوى الأصلي.
- نوع المعالجة.
- إصدار pipeline/codec.
- إعدادات الإخراج المؤثرة في النتيجة.
- إصدار schema الخاص بالـ artifact.

بهذا لا يعاد استخدام thumbnail أو waveform قديم عند تغيير الملف أو إعدادات المعالجة.

### قواعد التخزين
- الكتابة إلى ملف مؤقت ثم atomic rename بعد التحقق.
- manifest لكل Artifact يتضمن version/hash/size/format/options/source hash.
- التحقق من سلامة المخرجات قبل نشر Completed.
- تنظيف الملفات المؤقتة عند cancellation أو crash recovery.
- quota لكل مشروع، وسياسة eviction معلنة.
- عدم حذف مخرجات ما زالت مستخدمة من مستهلك آخر.
- عدم الوثوق بمسار أو اسم ملف يأتي من metadata خارجية.
- منع traversal والروابط الرمزية غير المصرح بها.

---

## 11. الأمان والمتانة

- التحقق من المسار والهوية والامتداد والحجم الفعلي، وعدم اعتبار الامتداد دليلًا على نوع المحتوى.
- decoder sandbox أو process isolation للملفات غير الموثوقة عندما تسمح المنصة.
- حدود للعرض/الارتفاع/عدد الإطارات/المدة/القنوات/معدل العينة/حجم الذاكرة.
- حماية من decompression bombs وmalformed media وinteger overflow.
- منع الكتابة خارج cache root.
- عدم تسجيل بيانات حساسة أو مسارات شخصية كاملة في السجلات العامة.
- استخدام أخطاء آمنة للمستخدم مع diagnostics تفصيلية للمطور.
- اختبار symlinks وTOCTOU وملفات تتغير أثناء المعالجة.
- تنظيف الموارد دائمًا عبر RAII وإغلاق handles حتى عند الفشل والإلغاء.
- عدم قبول ملفات مؤقتة أو ناقصة باعتبارها Artifacts صالحة.

---

## 12. قابلية النقل والمنصات

يجب ألا تحتوي الطبقة العامة أو منطق الطابور على Windows headers أو WIC أو Media Foundation أو APIs خاصة بمنصة.

استخدم عقودًا مثل:
- `IImageDecoder`
- `IAudioDecoder`
- `IVideoDecoder`
- `IMediaEncoder`
- `IMediaPlatformCapabilities`

ثم backend خاص بكل منصة، ولا يتم الإعلان عن منصة مدعومة إلا بعد:
1. اكتمال البناء على المنصة.
2. نجاح اختبارات backend.
3. توثيق codecs المدعومة وغير المدعومة.
4. التحقق من الإلغاء وتنظيف الموارد.
5. قياس الذاكرة والأداء.
6. اختبار الملفات التالفة والحدود القصوى.

لا تفترض أن backend Windows الحالي يعمل على Android أو Linux أو macOS.

---

## 13. خطة التنفيذ المرحلية

### المرحلة 0 — تثبيت العقد والتدقيق
- توثيق السلوك الحالي بدقة.
- رسم الاعتماديات الفعلية مع AssetRegistry وMediaMetadataExtraction وLevel 1.
- تحديد المستهلكين الحاليين وواجهات التكامل.
- إضافة اختبارات تغطي السلوك الحالي قبل إعادة الهيكلة.
- وضع baseline للبناء والاختبارات دون تغيير سلوك المستخدم.

**بوابة الخروج:** فهم موثق لكل API ومستندات تبعية واختبارات baseline قابلة للتكرار.

### المرحلة 1 — صلابة دورة حياة المهام
- فصل state machine وqueue عن تفاصيل decoding.
- تعريف أخطاء ثابتة وprogress stages.
- تقوية الإلغاء والإيقاف والسباقات.
- معالجة إعادة التشغيل المتكرر للخدمة وحالات فشل إنشاء العمال.
- إضافة اختبارات cancellation/shutdown/queue saturation.

**بوابة الخروج:** لا تعليق أو deadlock أو نشر نتيجة جزئية في الاختبارات المحددة.

### المرحلة 2 — Artifact & Cache
- بناء Artifact Manager وcache key versioned.
- atomic writes وmanifest والتحقق من hashes.
- invalidation وeviction وquota.
- اختبارات إعادة استخدام الكاش وتغيير المصدر وتلف artifact.

**بوابة الخروج:** نتائج قابلة لإعادة الاستخدام دون stale artifacts أو ملفات نصف مكتوبة.

### المرحلة 3 — فصل Backends
- استخراج واجهات المنصة.
- عزل Windows implementation خلف backend.
- إضافة capability reporting.
- منع compilation لملفات backend غير المستهدفة.
- إعداد مصفوفة بناء واختبارات المنصات.

**بوابة الخروج:** بناء المنصة المختارة لا يسحب تبعيات منصة أخرى.

### المرحلة 4 — اكتمال Pipelines
- إكمال الصور.
- تقوية الصوت والصيغ.
- تنفيذ video frame thumbnails.
- إضافة صيغ artifacts وإصداراتها.

**بوابة الخروج:** اختبارات ملفات حقيقية وfixtures تالفة وحدود موارد لكل pipeline.

### المرحلة 5 — Scheduler & Observability
- الأولوية والعدالة والحدود لكل مشروع.
- metrics وسجلات منظمة وأحداث.
- retry/backoff وdead-letter policy عند الحاجة.
- تقارير تشخيصية قابلة للتصدير.

**بوابة الخروج:** يمكن تشخيص سبب بطء/فشل/ازدحام أي مهمة من بيانات قابلة للقياس.

### المرحلة 6 — التكامل مع GPlatform
- ربط Asset Browser وVideo Editor وAudio Mixer عبر العقود العامة.
- عدم تكرار asset identity أو metadata.
- اختبار التزامن بين المستهلكين.
- توثيق versioning وmigration لأي تغيير API.

**بوابة الخروج:** مستهلك واحد أو أكثر يستخدم النتائج الفعلية من هذه الخدمة دون تنفيذ موازٍ.

### المرحلة 7 — اعتماد الإنتاج
- اختبارات ضغط واستقرار طويلة.
- فحص الذاكرة والموارد.
- اختبار إغلاق التطبيق أثناء المعالجة واستعادة الحالة إن كانت persistence مفعلة.
- security review.
- توثيق الدعم والقيود والنتائج المقاسة.

**بوابة الخروج:** كل ادعاء دعم أو أداء مرتبط بدليل اختبار أو قياس محفوظ.

---

## 14. مصفوفة الاختبارات المطلوبة

| الفئة | السيناريوهات |
|---|---|
| State machine | كل انتقال صالح وغير صالح، terminal states |
| Queue | فارغ، ممتلئ، تكرار asset، تزامن enqueue/cancel |
| Worker pool | عامل واحد، عدة عمال، فشل إنشاء thread، shutdown |
| Cancellation | قبل البدء، أثناء hashing، decoding، encoding، publishing |
| Images | PNG/JPEG/WebP، alpha، orientation، corrupt، dimensions ضخمة |
| Audio | WAV PCM/float، mono/stereo/multichannel، truncated، zero samples |
| Video | ملفات سليمة/تالفة، seek، poster frame، streams متعددة |
| Cache | hit/miss، تغير المصدر، تغير الإعدادات، version bump، corruption |
| Security | traversal، symlink، TOCTOU، oversized input، malformed metadata |
| Resource limits | memory budget، queue backpressure، timeouts |
| Recovery | crash قبل/بعد atomic rename، stale temp files، persistence recovery |
| Integration | AssetRegistry identity، metadata contract، Video Editor، Audio Mixer |
| Performance | throughput، latency، peak memory، queue wait، cache hit ratio |

كل اختبار يجب أن يكون deterministic قدر الإمكان، ويستخدم fixtures مرخصة/مولدة، ولا يعتمد على اتصال إنترنت أو codecs غير مثبتة دون إعلان ذلك.

---

## 15. معايير القبول النهائية

لا يُعلن النظام Production Ready إلا إذا تحققت جميع النقاط التالية:

- واجهة عامة مستقرة ولا تكشف APIs خاصة بمنصة.
- لا توجد نسخة موازية لملكية Asset Registry أو metadata extraction.
- state transitions موثقة ومختبرة.
- الإلغاء والإيقاف لا يتركان ملفات ناقصة أو موارد مفتوحة.
- الصور والصوت والفيديو مدعومة وفق مصفوفة قدرات فعلية موثقة.
- cache keys تشمل المحتوى وإصدار pipeline والإعدادات.
- المخرجات تكتب ذريًا وتتحقق قبل النشر.
- حدود للذاكرة والطابور والوقت وحجم الملف.
- أخطاء قابلة للتصنيف، وسجلات ومقاييس قابلة للتشخيص.
- اختبارات وحدة وتكامل وأمن وأداء على المنصات المعلنة.
- كل مستهلك يستخدم الخدمة عبر API موثق.
- لا توجد stubs أو placeholders معلنة على أنها ميزات مكتملة.
- لا توجد ادعاءات بناء أو اختبار أو تشغيل أو أداء دون تنفيذ فعلي وتقرير موثق.

---

## 16. قائمة التحقق التنفيذية

- [ ] جرد جميع مستهلكي MediaProcessingService في المستودع.
- [ ] مراجعة AssetRegistry وMediaMetadataExtraction APIs الفعلية.
- [ ] تحديد منصة البناء الحالية وحدودها.
- [ ] إضافة اختبارات حالات المهام والإلغاء والإيقاف.
- [ ] فصل Image/Audio/Video pipelines.
- [ ] تنفيذ video thumbnail extraction.
- [ ] تصميم artifact schema/versioning.
- [ ] تنفيذ content-addressed cache وinvalidation.
- [ ] إضافة priority/backpressure/resource limits.
- [ ] إضافة error taxonomy/retry policy.
- [ ] فصل platform adapters.
- [ ] إضافة platform capability tests.
- [ ] إضافة observability.
- [ ] ربط الاختبارات في نظام البناء والتحقق من اكتشافها فعليًا.
- [ ] تنفيذ security/performance test suites.
- [ ] توثيق API compatibility وmigration.
- [ ] اعتماد Production Readiness بعد أدلة فعلية.

---

## 17. قواعد التغيير في المستودع

- هذا المجلد هو المالك الرسمي الوحيد لنظام AsyncMediaProcessing.
- كل تطوير يخص هذا النظام يبقى هنا، مع احترام ملكية الأنظمة الأخرى.
- التعديلات على العقود العامة تستلزم فحص جميع المستهلكين وتوثيق أثر التوافق.
- لا تنشئ ملفات أو طبقات شكلية لا تستدعيها مسؤولية حقيقية.
- لا تضف dependency ثقيلة قبل مقارنة البدائل وتوثيق الترخيص والحجم والدعم والمنصات.
- لا تعتبر وجود header أو class أو test file دليلًا على تكامل وظيفي.
- لا تعلن عن ميزة بأنها مكتملة إلا إذا كانت موصولة بمسار التنفيذ الفعلي ومغطاة باختبار مناسب.
- لا تدّعِ نجاح build أو tests أو runtime أو visual validation ما لم يتم تنفيذها والتحقق من نتائجها.
- كل تغيير للمستودع يجب أن يكون مباشرًا على `main` فقط؛ لا تنشئ أو تستخدم فرعًا آخر.
- بعد أي push، لا تشغّل أو تعِد تشغيل أو تحفّز GitHub Actions أو أي workflow؛ التشغيل اليدوي من المستخدم وحده.

---

## 18. مراجع الملفات الحالية

- `README.md` — مسؤوليات النظام وحدود الملكية.
- `ARCHITECTURE_FILE_MAP.md` — خريطة الملفات الحالية.
- `CMakeLists.txt` — تسجيل المصدر وinclude directory.
- `include/GPlatform/Project/MediaProcessingService.hpp` — العقد العام الحالي.
- `src/MediaProcessingService.cpp` — تنفيذ العمال والمعالجة.
- `tests/MediaProcessingTests.cpp` — اختبار مسار WAV الحالي.
- `../AssetRegistry/` — المالك الرسمي لهوية الأصول.
- `../MediaMetadataExtraction/` — المالك الرسمي لاستخراج metadata.

> **الخلاصة:** أفضل مسار ليس إضافة المزيد من الوظائف داخل `MediaProcessingService.cpp`، بل تثبيت العقد أولًا، ثم فصل orchestration والطوابير والـ pipelines والـ backends والكاش والـ artifacts، وبعد ذلك استكمال الفيديو والمنصات والاختبارات. بهذه الطريقة يصبح النظام قابلًا للصيانة والتوسع والقياس والتكامل، بدل أن يتحول إلى ملف ضخم مرتبط بمنصة واحدة.


---

## 19. تدقيق إضافي مباشر للكود — ملاحظات يجب ألا تضيع أثناء التنفيذ

هذا القسم يميز بين ما تمت ملاحظته مباشرة في ملفات المصدر وبين التحسينات المقترحة. لا يعني وجود المشكلة أن النظام غير صالح كليًا؛ بل يعني أن حدود الاستخدام الحالية يجب أن تبقى واضحة إلى أن تعالج.

### 19.1 ملاحظات مؤكدة من التنفيذ الحالي

| الموضع | الملاحظة من الكود | الأثر الهندسي | الإجراء المطلوب |
|---|---|---|---|
| `src/MediaProcessingService.cpp` includes | تضمين `Windows.h` و`bcrypt.h` و`wincodec.h` وWRL مباشرة | المصدر نفسه غير قابل للبناء على منصات لا توفر هذه الواجهات | نقل كل API خاص بالمنصة إلى backend منفصل خلف واجهة محايدة |
| `ComputeSha256` | SHA-256 يعتمد على BCrypt | لا توجد خدمة hash محايدة للمنصة في هذا المسار | واجهة HashProvider أو خدمة Hash مشتركة موجودة في مستوى أدنى |
| `WritePngThumbnail` | WIC هو decoder/encoder المباشر، وحد الصورة المصغرة الحالي 512px | صيغ وقدرات وجودة المخرجات مرتبطة بما يوفره WIC | توثيق capabilities، واختبار orientation/alpha/color profile والملفات التالفة |
| `BuildWaveform` | يوجد parser مباشر لـ RIFF/WAVE لعدة أنواع PCM/float | المسار لا يمثل دعمًا عامًا لكل صيغ الصوت أو كل امتدادات WAV | تثبيت حدود الصيغ المدعومة، وفصل parser واختبار malformed/truncated/extensible WAV |
| `BuildDecodedWaveform` | يعتمد على `MediaFoundationDecoder` | مسار فك الصوت مرتبط حاليًا ببيئة Windows decoder | استخدام واجهة decoder محايدة وتحديد codecs المدعومة لكل backend |
| فرع `AssetType::Video` | يضيف warning بأن استخراج frame thumbnail غير منفذ | لا توجد صورة معاينة فعلية للفيديو | تنفيذ Video pipeline واختبار frame selection وseek وposter frame |
| `Start` | عدد العمال الافتراضي مشتق من hardware concurrency ثم يقيّد إلى 1..8 | لا توجد ميزانية ذاكرة/نوع مهمة ضمن قرار التوازي | جدولة حسب CPU/I/O/decoder limits وmemory budget |
| `Enqueue` | حدود ثابتة حالية: 4096 سجلًا و1024 عنصرًا بالطابور، مع إعادة استخدام job النشط لنفس asset ID | الحدود ليست quotas واعية بالمشروع، ولا توجد سياسة تنظيف للسجل المكتمل | Queue policy وhistory retention وproject quotas |
| `Process` | مجلد مشتقات باسم asset ID وملفات بأسماء ثابتة | استبدال المصدر أو تغير إعدادات المعالجة قد ينتج stale artifact | content hash + pipeline version + options hash ضمن cache key |
| مولدات المخرجات | تكتب بعض المخرجات مباشرة إلى الوجهة النهائية | crash أو cancellation أو فشل متأخر قد يترك مخرجات جزئية/يتيمة | temporary output + validation + atomic publish + orphan cleanup |
| `Cancel` و`Shutdown` | الإلغاء تعاوني ويعتمد على نقاط فحص داخل العمليات | يجب إثبات سلوك كل backend عند حجب decoder أو I/O طويل | cancellation contract لكل مرحلة واختبارات timeout/shutdown |
| `GetSnapshots` و`GetAssetReference` | نسخ snapshots/arrays يتم أثناء حماية mutex | نسخ نتائج كبيرة قد يطيل زمن القفل ويؤثر في enqueue/progress | immutable result snapshots أو تقليل critical sections |
| `m_jobs` | سجل المهام يبقى في الذاكرة ويوقف قبول مهام جديدة عند بلوغ الحد | قد تتوقف الخدمة بعد تراكم مهام مكتملة/فاشلة حتى إعادة تهيئتها | retention policy وbounded history وmetrics |
| `Start` / `Shutdown` | توجد دورة تشغيل وإيقاف للعمال، لكن إعادة الاستخدام المتكرر تحتاج اختبارات مستقلة | قد تظهر أخطاء lifecycle عند Start/Shutdown المتكرر أو أثناء تزامن المستهلكين | اختبارات lifecycle متعددة الدورات والتزامن |

### 19.2 نقاط تحقق أمنية يجب اختبارها قبل الاعتماد

- إعادة فحص هوية الملف ومساره عند فتحه فعليًا، وليس الاكتفاء بفحص المسار قبل فتحه؛ لمنع TOCTOU وتبديل symlink بين الفحص والاستخدام.
- التأكد من أن مجلد cache نفسه لا يمكن تحويله إلى رابط رمزي يقود خارج project root.
- منع نشر Artifact إذا تغير الملف الأصلي أثناء hashing أو decoding.
- فحص حجم الملف الحقيقي، ونتائج فك الترميز، والأبعاد، وعدد القنوات، ومعدل العينة، والمدة، وأي حسابات ضرب/جمع قد تتجاوز الحدود.
- اختبار RIFF chunks غير المرتبة، وامتدادات chunks، وWAVE_FORMAT_EXTENSIBLE، والملفات ذات أطوال غير متوافقة.
- التحقق من قيم float الصوتية غير المحدودة/غير الرقمية، والقيم الخارجة عن المجال المتوقع، وعدم السماح بتلويث بيانات waveform.
- عدم كشف absolute paths أو معلومات المشروع الحساسة في رسائل الأخطاء التي تصل للمستخدم النهائي.
- التأكد من أن كل مسار فشل أو إلغاء يغلق decoder/handles ويزيل الملفات المؤقتة ويحرر الذاكرة.

### 19.3 ملاحظة مهمة حول التسجيل في نظام البناء

ملف `AsyncMediaProcessing/CMakeLists.txt` الحالي يضيف ملف المصدر إلى `GPlatformRuntime` ويضيف include directory. وجود `tests/MediaProcessingTests.cpp` داخل المجلد لا يثبت وحده أن الاختبار يُبنى أو يُكتشف بواسطة CTest. يجب تتبع CMake الأعلى وكل test registration فعليًا، ثم إثبات ظهور الاختبار في قائمة الاختبارات وتنفيذه يدويًا في بيئة التطوير. لا تغيّر نظام CI ولا تشغّل GitHub Actions لهذا الغرض.

---

## 20. ترتيب ملفات التنفيذ — من المسؤولية الأساسية إلى التفاصيل

هذه خريطة تنفيذ مقترحة وليست أمرًا بإنشاء ملفات فارغة. أنشئ الملف فقط عندما تنتقل إليه شيفرة حقيقية ويكون له اختبار أو عقد واضح.

### الدفعة الأولى: تثبيت العقود

1. `include/GPlatform/Project/MediaProcessingTypes.hpp` — أنواع مستقرة وstrong IDs وحالات/مراحل وأخطاء.
2. `include/GPlatform/Project/MediaArtifact.hpp` — عقد artifact وmanifest وversion.
3. `include/GPlatform/Project/MediaProcessingOptions.hpp` — سياسات الجودة والموارد والكاش والمهلة.
4. `include/GPlatform/Project/MediaProcessingEvents.hpp` — إشعارات تقدم/حالة دون ربط الخدمة بواجهة المستخدم.
5. إبقاء `MediaProcessingService.hpp` facade متوافقًا مع المستهلكين، مع انتقال تدريجي موثق.

### الدفعة الثانية: فصل دورة الحياة

1. `src/MediaJobStateMachine.cpp` — انتقالات الحالات والتحقق منها.
2. `src/MediaJobQueue.cpp` — bounded queue وbackpressure.
3. `src/MediaJobScheduler.cpp` — الأولوية والعدالة وحدود الموارد.
4. `src/MediaWorkerPool.cpp` — دورة العمال وshutdown.
5. `src/MediaJobOrchestrator.cpp` — idempotency وربط المراحل وإدارة المحاولات.

### الدفعة الثالثة: النتائج والكاش

1. `src/MediaArtifactManager.cpp` — كتابة ذرية والتحقق والنشر.
2. `src/MediaCacheKey.cpp` — بناء مفتاح قابل لإعادة الإنتاج من المصدر والإصدار والخيارات.
3. `src/MediaCacheManager.cpp` — lookup/invalidation/eviction/quotas.
4. `src/MediaJobHistoryStore.cpp` — retention أو persistence إذا ثبتت الحاجة.
5. `src/MediaProcessingDiagnostics.cpp` — counters وdurations وcorrelation IDs.

### الدفعة الرابعة: Pipelines وPlatform adapters

1. `src/pipelines/ImageProcessingPipeline.cpp`
2. `src/pipelines/AudioProcessingPipeline.cpp`
3. `src/pipelines/VideoProcessingPipeline.cpp`
4. `src/platform/MediaBackendFactory.cpp`
5. `src/platform/windows/WindowsMediaBackend.cpp`
6. Backends إضافية فقط للمنصات التي يقرر المشروع دعمها ويستطيع بناءها واختبارها فعليًا.

لا تنشئ `LinuxMediaBackend.cpp` أو `AndroidMediaBackend.cpp` أو `MacOSMediaBackend.cpp` كملفات placeholders. يجب أن يحتوي كل backend على تكامل حقيقي، capability declaration، وإثبات بناء واختبار على منصته.

---

## 21. سجل المخاطر والأولوية

| الأولوية | الخطر | لماذا هو مهم؟ | شرط الإغلاق |
|---|---|---|---|
| P0 | كتابة artifacts مباشرة إلى المسار النهائي | قد تظهر ملفات ناقصة أو غير صالحة للمستهلكين | atomic publish واختبارات crash/cancel |
| P0 | الاعتماد المباشر على Windows APIs | يمنع portability ويخلط المنطق العام بالمنصة | platform boundary واختبار build لكل منصة معلنة |
| P0 | مسار الفيديو غير منفذ | نوع رئيسي من الوسائط لا ينتج preview | video thumbnail pipeline حقيقي |
| P0 | cache key يعتمد على asset ID فقط | احتمال نتائج قديمة عند تغيير المصدر أو الإعدادات | content-addressed/versioned cache |
| P1 | TOCTOU وsymlink/cache-root hardening | احتمال تجاوز حدود الملفات بعد التحقق | فتح آمن واختبارات security regression |
| P1 | لا توجد سياسة retention لسجل jobs | امتلاء سجل الخدمة مع التشغيل الطويل | history retention وقياس memory |
| P1 | غياب priority/backpressure/resource governor | قد تتأثر استجابة المحرر والذاكرة عند الاستيراد الكبير | scheduler وحدود موارد قابلة للضبط |
| P1 | تغطية اختبار ضيقة | أخطاء الإلغاء والفشل والتزامن غير مثبتة | unit/integration/stress/security suites |
| P2 | غياب persistence/recovery | ضياع حالة المهام بعد إغلاق التطبيق | قرار منتج موثق؛ persistence فقط عند الحاجة |
| P2 | غياب observability | صعوبة تشخيص الأداء والفشل ميدانيًا | structured logs/metrics/diagnostics |

**قاعدة الأولوية:** عالج سلامة الملفات والحدود الأمنية والـ cache وصحة lifecycle قبل إضافة codecs كثيرة أو واجهات تحكم جديدة.

---

## 22. تعريف الإنجاز لكل ميزة

لا تنتقل أي ميزة من Planned إلى Implemented إلا بوجود جميع الأدلة ذات الصلة:

- عقد API واضح ومراجع.
- تنفيذ فعلي موصول بمسار الخدمة، لا class غير مستدعى.
- اختبار يثبت السلوك الطبيعي وحالة فشل واحدة على الأقل.
- اختبار إلغاء/تنظيف إذا كانت الميزة تنشئ موارد أو ملفات.
- تحقق من platform capability قبل إعلان الدعم.
- تحديث README وArchitecture File Map عند تغير الملكية أو الملفات.
- تحديث هذا التصميم بحالة الميزة ومرجع الاختبار وقيودها.
- تسجيل نتائج البناء والاختبار الفعلية؛ وإذا لم تنفذ تكتب `NOT_RUN` ولا تستنتج النجاح.

---

## 23. الحالة الرسمية بعد هذا التدقيق

- **Implemented (source-visible):** bounded in-memory queue، worker threads، job snapshots، progress percentage، cooperative cancellation، orderly shutdown، SHA-256 عبر BCrypt، image thumbnail عبر WIC، audio waveform عبر WAV parser/Media Foundation، وربط metadata/asset identity عبر العقود المشتركة.
- **Partial:** image/audio format coverage، resource limits، cancellation cleanup، error diagnostics، lifecycle robustness. أضيف MediaArtifactCache وربط فعلي مع مساري Texture/Audio: lookup للمشتقات، إعادة استخدام PNG وwaveform، تحديث وقت الوصول، وإخلاء LRU حسب حد البايتات وعدد الملفات. التخزين مبني على SHA-256 + pipeline version + asset type. لا يزال cache manifest/checksum verification وper-project policy المتقدمة غير منفذين.
- **Not implemented in the reviewed path:** video frame thumbnail generation، persistent job storage/recovery، priority scheduler، retry/backoff/dead-letter handling، generic cross-platform decoder abstraction، video pipeline، persistence/retry/priority، cache manifest/checksum verification.
- **Not verified in this review:** build result، CTest discovery/execution، runtime behavior على Windows، وأي دعم Linux/macOS/Android.
- **Production status:** `NOT_PRODUCTION_READY` حتى تُغلق مخاطر P0/P1 وتُثبت الاختبارات على المنصات المعلنة.

هذه الحالة تصف مراجعة المصدر فقط، ولا تدعي تشغيل build أو tests أو runtime.


---

## 24. تنفيذ فعلي لاحق للتدقيق — Atomic Artifact Publication

هذه الدفعة تنفذ جزءًا محددًا من مخاطر P0 دون الادعاء بإغلاق بقية النظام:

- مخرجات PNG وwaveform تُكتب أولًا إلى ملف مؤقت مميز برقم المهمة.
- لا يصبح الملف مرئيًا عبر المسار النهائي إلا بعد نجاح المعالجة والإلغاء، ثم يُنشر عبر `MoveFileExW` مع `MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH` على نفس وحدة التخزين.
- عند فشل المعالجة أو الإلغاء أو النشر، يُحذف الملف المؤقت ولا يُعاد مساره باعتباره Artifact مكتملًا.
- مساحة تخزين المشتقات أصبحت مشتقة من SHA-256 للمصدر + `pipeline-v1` + نوع الأصل. إعادة استخدام Asset ID بعد تغيير بايتات المصدر تنتج مسار مشتق مختلفًا.
- عند تغيير خوارزمية المشتقات أو إعداداتها الثابتة يجب رفع pipeline version قبل نشر إصدار جديد.
- أُضيف اختبار انحدار يعيد كتابة WAV مع الاحتفاظ بنفس Asset ID ويتحقق من اختلاف SHA-256 ومسار waveform ومن وجود الملف المنشور.
- أُضيف ربط فعلي للاختبار مع CTest عبر `GPLATFORM_BUILD_TESTS` في CMake الخاص بالنظام.

**حدود هذه الدفعة:** مساحة التخزين content-derived، لكنها ليست بعد Cache Manager كاملًا؛ لا يوجد حتى الآن lookup/reuse للنتائج السابقة أو eviction/quota أو manifest موحد. كما أن backend لا يزال Windows-only، وVideo thumbnail وpersistence وretry/priority غير منفذة.

**نتائج التحقق:** Build = `NOT_RUN`; CTest = `NOT_RUN`; Runtime = `NOT_RUN`. لا يوجد ادعاء بأن الاختبار اجتاز التنفيذ.


---

## 25. تنفيذ فعلي — Cache lookup/reuse/quotas

- MediaArtifactCache أصبح جزءًا من GPlatformRuntime ويُستخدم من MediaProcessingService.
- مفتاح التخزين مشتق من SHA-256 للمصدر وإصدار pipeline ونوع الأصل.
- الصور: cache hit يعيد استخدام PNG الموجود بدل فك الصورة مجددًا.
- الصوت: cache hit يتحقق من ترويسة waveform وأبعادها وقيم Peak/RMS ثم يعيد تحميل العينات إلى نتيجة المهمة؛ لا يكتفي بإرجاع المسار.
- Register يحدّث وقت الوصول، وEnforceQuota يزيل الأقدم وصولًا حتى يتحقق حد البايتات وحد عدد الملفات.
- الاختبار يغطي إعادة استخدام waveform لنفس المحتوى وتغيير المصدر مع نفس Asset ID، واختبار إخلاء LRU بميزانية صغيرة.

**حدود متبقية:** لا يوجد manifest دائم مستقل، ولا checksum لكل artifact عند lookup، ولا استعادة cache statistics بعد إعادة التشغيل. اختبار eviction الحالي يغطي مسار quota صغيرًا ولا يمثل benchmark أداء.

**التحقق:** Build = NOT_RUN; CTest = NOT_RUN; Runtime = NOT_RUN.


## Platform backend and video thumbnail implementation

The media job service depends on the injectable `IMediaProcessingBackend` contract. The Windows implementation isolates BCrypt hashing, WIC image decode/PNG encode, COM initialization, Media Foundation source-reader video decode, decoded audio waveform generation, and atomic file publication.

Video jobs decode the first available video sample as RGB32, validate the decoded dimensions and buffer length, convert the frame to BGRA, scale the longest edge to at most 512 pixels, encode PNG, and publish it atomically into the content-addressed artifact cache. The integration test generates a small uncompressed AVI file, processes it through the real worker service, and reopens the thumbnail with WIC to validate that it is a decodable PNG.

The test is registered as `GPlatform.AsyncMediaProcessing`. It has not been run as part of this change, so runtime codec availability and successful test execution remain to be confirmed on the target Windows environment.


## 26. Implemented scheduler, retry and persistent recovery

The service now exposes four job priorities (Low, Normal, High, Critical). The worker scheduler selects the highest-priority ready item and retains FIFO ordering for equal priorities. A retry waiting for its backoff deadline does not prevent other ready work from being dispatched.

Transient SHA-256/backend failures and caught execution exceptions may be retried, with at most three total attempts and 250ms/500ms exponential delays. Decoder rejection of malformed media remains a non-retryable warning/result path, avoiding repeated work on deterministic invalid inputs.

Pending and in-flight job descriptors are stored atomically in the project-root journal `.gplatform-media-jobs.bin`. The versioned binary format retains job ID, asset ID, relative source path, priority, attempt count, sequence, and remaining retry delay. A Running entry recovered after a crash is queued again. Journal input is bounded (8 MiB, 1024 jobs), validates IDs and enum/range values, rejects duplicate job IDs and unsafe paths, and verifies that source files resolve inside the configured asset root.

Graceful Shutdown now pauses the service: queued work is preserved, and currently executing work is allowed to complete. Explicitly cancelled jobs are omitted from recovery. Completed/failed/cancelled history and finished snapshots are not persisted.

The integration test source now covers deterministic priority ordering through an injected gated backend, two transient hash failures followed by success, queued-job recovery with stable IDs, multi-worker pressure and cancellation, traversal rejection, malformed WAV/AVI handling, corrupt journal rejection, and video thumbnail PNG validation.

**Verification remains NOT_RUN:** no local Windows build, CTest execution, or runtime test has been performed for this implementation.
