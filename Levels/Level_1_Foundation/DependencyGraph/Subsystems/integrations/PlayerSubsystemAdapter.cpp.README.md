# PlayerSubsystemAdapter.cpp — الدليل الهندسي والعقد المستهدف

> **نوع الوثيقة:** مواصفة هندسية معيارية للملف، وليست تقريراً يصف التنفيذ الحالي على أنه مكتمل.
>
> **المسار الموثوق:** `Levels/Level_1_Foundation/DependencyGraph/Subsystems/integrations/PlayerSubsystemAdapter.cpp`
>
> **النطاق:** ربط جلسة `GPlatform::Player::PlayerHost` بدورة حياة `GPlatform::Subsystems::LifecycleOrchestrator` مع الحفاظ على ملكية الخدمات، وترتيب الاعتماديات، وسلامة خيط نافذة Windows.

---

## 1. الغاية والمسؤولية

يجب أن يكون `PlayerSubsystemAdapter.cpp` محول تكامل إنتاجياً يربط مشغل GPlatform الأصلي (Player Host) بنظام تسجيل الأنظمة الفرعية وإدارة دورة حياتها. وظيفته ليست تنفيذ محرك التشغيل أو نظام الإدخال أو محرك الرسم، بل ترجمة عقد `PlayerHost` إلى عقد `SubsystemDescriptor` بصورة صحيحة، صريحة، قابلة للتشخيص والاختبار.

يجب أن يحقق المحول ما يلي:

1. تسجيل Player بوصفه وحدة فرعية ذات هوية وإصدار ووصف واعتماديات صحيحة.
2. التحقق قبل التسجيل من أن المضيف والخدمات المشتركة والمعرّفات وبيانات نافذة Windows صالحة ومتطابقة.
3. فرض اعتماد Player على وحدة Runtime المسؤولة عن تهيئة وتشغيل `GameRuntime` وتهيئة سياق الإدخال المشترك.
4. تحويل مراحل Lifecycle إلى استدعاءات حقيقية على `PlayerHost`: التهيئة، البدء، الإيقاف، والإغلاق.
5. احترام ملكية خيط النافذة وCOM وموارد D3D11؛ لا يجوز نقل عمليات الإنشاء أو التدمير إلى خيط اعتباطي.
6. تمرير الإطارات إلى المضيف عبر واجهة غير حاجبة مناسبة لحلقة التطبيق، مع التحقق من مدخلات الزمن وحالة التشغيل.
7. إعادة أخطاء مفهومة تحمل رمز الخطأ وهوية الوحدة الفرعية والسياق التشغيلي، دون ابتلاع فشل التنظيف.
8. الحفاظ على عمر المضيف والخدمات طوال مدة callbacks، ومنع المؤشرات المعلقة أو الملكية المزدوجة.
9. أن يكون سلوكه قابلاً للاختبار عبر اختبارات عقد ودورة حياة وتكامل وفشل وخيط تنفيذ، لا بمجرد نجاح التسجيل.

**قاعدة حدود المسؤولية:** المحول يربط دورة حياة Player فقط. لا ينشئ `GameRuntime` أو `InputSystem` ولا يهيئهما ولا يبدأهما ولا يوقفهما ولا يغلقهما؛ فهذه مسؤولية Runtime subsystem. كما لا يحل محل حلقة التطبيق الرئيسية ولا ينفذ منطق اللعبة أو الرسم بنفسه.

## 2. مكان الملف ضمن المعمارية

ينتمي الملف إلى Level 1 — Foundation، ضمن طبقة تكامل DependencyGraph Subsystems. أما التنفيذ المتخصص للمضيف فيوجد في وحدة RuntimeRenderer، ويظل هو المصدر الوحيد لسلوك النافذة والرسم وضخ رسائل Windows.

العلاقات المعمارية:

- **DependencyGraph / Subsystems:** يملك تسجيل الوحدات، حل الاعتماديات، ترتيب Lifecycle، التشخيص، والتراجع.
- **RuntimeSubsystemAdapter:** يملك دورة حياة `GameRuntime` وتهيئة محتوى المشروع/المشهد وسياق الإدخال المشترك وفق عقده.
- **PlayerSubsystemAdapter:** يسجل Player ويستدعي دورة حياة `PlayerHost` ويقدم نقطة دخول لضخ الإطار.
- **PlayerHost:** يملك موارد جلسة المشغل المحلية: نافذة HWND، تسجيل صنف النافذة، COM apartment، ومصمم D3D11، ويستخدم Runtime/Input المشتركين دون امتلاك دورة حياتهما.
- **GameRuntime:** يملك حالة التشغيل والمشهد وعمليات الإطار.
- **InputSystem:** يظل خدمة مشتركة يهيئها Runtime أو مالكها المعماري، ويستهلك Player رسائلها.
- **D3D11RuntimeRenderer:** يملك موارد الرسم التي يستخدمها PlayerHost.

لا يجوز أن ينشأ اعتماد عكسي يجعل Runtime يعتمد على Player أو على طبقة Adapters. يجب أن يبقى ربط Player طبقة تكامل اختيارية أعلى من أهداف Foundation الأساسية، وألا يؤدي إدخال المحول إلى دورة CMake أو دورة ملكية في وقت التشغيل.

## 3. نموذج الملكية وعمر الكائنات

### 3.1 الملكية المطلوبة

يجب أن يحتفظ المحول بـ`std::shared_ptr<Player::PlayerHost>` داخل callbacks المسجلة، بحيث يبقى المضيف حياً طوال تنفيذ مراحل Lifecycle وحتى اكتمال الإغلاق. هذه الملكية المشتركة تمنع انتهاء عمر المضيف قبل استدعاء `shutdown`.

لكن الاحتفاظ بـshared_ptr لا يعني أن المحول يملك Runtime أو Input. يجب أن يكون المضيف قد أُنشئ أصلاً باستخدام نفس مثيلي الخدمات اللذين يمررهما `PlayerSubsystemOptions`.

### 3.2 تطابق الخدمات

قبل تسجيل أي descriptor، يجب التحقق من:

- أن `host` غير فارغ.
- أن `options.runtime` و`options.input` غير فارغين.
- أن `host->RuntimeHandle() == options.runtime` و`host->InputHandle() == options.input`؛ أي تطابق كائن الخدمة نفسه، لا مجرد تطابق النوع أو الحالة.
- أن `HINSTANCE` صالح وغير فارغ.
- أن هوية Player وهوية Runtime صالحتان.
- ألا تكون هوية Player مساوية لهوية Runtime.
- أن إعدادات التسجيل متماسكة ولا تنشئ اعتماداً ذاتياً أو تعريفاً ملتبساً.

يجب أن يكون الرفض مبكراً وحتمياً، قبل إضافة descriptor إلى السجل. لا يجوز تسجيل وحدة غير قابلة للتشغيل ثم اكتشاف نقص الخدمات أثناء Initialize.

### 3.3 عدم نقل ملكية الخدمات المشتركة

يحظر على callbacks الخاصة بـPlayer تنفيذ أي مما يلي:

- `runtime->Initialize` أو `runtime->Start` أو `runtime->Stop` أو `runtime->Shutdown`.
- إنشاء InputSystem بديل أو إعادة تهيئته أو إغلاقه.
- الاحتفاظ بنسخة مستقلة من Runtime أو Input تختلف عن النسخ التي يستخدمها المضيف.
- تحرير موارد Runtime أو Input عند فشل Player.
- استخدام `host->Shutdown()` بوصفه بديلاً عن Lifecycle الخاص بـRuntime.

عند إغلاق Player، يحرر المضيف موارده المحلية فقط. ثم يتولى Runtime subsystem إغلاق الخدمات المشتركة وفق ترتيب الاعتماديات.

## 4. عقد الخيارات والهوية

يجب أن تظل خيارات التسجيل متوافقة مع الواجهة العامة في `PlayerSubsystemAdapter.hpp`، وأن تكون دلالتها موثقة بوضوح:

| الخيار | المعنى والعقد |
|---|---|
| `instance` | مقبض وحدة Windows المستخدم لإنشاء النافذة وتسجيل صنفها؛ يجب أن يظل صالحاً طوال عمر النافذة. |
| `showCommand` | قيمة عرض النافذة التي تمرر إلى ShowWindow؛ لا تغير ملكية النافذة أو دورة حياة المضيف. |
| `runtime` | shared_ptr إلى GameRuntime المشترك نفسه الذي يستخدمه PlayerHost. |
| `input` | shared_ptr إلى InputSystem المشترك نفسه الذي يستخدمه PlayerHost. |
| `runtimeSubsystemId` | هوية الوحدة التي تضمن جاهزية Runtime قبل تهيئة Player وبدء تشغيله. |
| `id` | هوية Player المسجلة في SubsystemRegistry؛ يجب أن تكون مستقرة وصالحة وغير متعارضة. |

ينبغي أن يحمل descriptor إصداراً واضحاً ووصفاً دقيقاً يبين أن الوحدة تدير واجهة Player الأصلية وتستهلك Runtime المشترك. لا ينبغي أن يَعِد الوصف بامتلاك Runtime أو Input.

يجب أن تكون أخطاء المحول مرتبطة دائماً بـ`options.id` أو بهوية Player الفعلية. لا تستخدم هوية ثابتة مثل `player.host` داخل مسار يمكن للمستخدم فيه تخصيص هوية الوحدة، لأن ذلك يجعل التشخيص مضللاً.

## 5. عقد الاعتماديات وترتيب Lifecycle

### 5.1 الاعتماد المطلوب

يجب أن يعلن descriptor عن اعتماد مطلوب على `runtimeSubsystemId`. لا يكفي أن تكون shared_ptr إلى Runtime موجودة؛ وجود الكائن في الذاكرة لا يثبت أن الخدمة مهيأة أو أن محتوى المشهد محمّل أو أن Runtime في حالة التشغيل المطلوبة.

يجب أن يضمن حل الاعتماديات أن Runtime يسبق Player في التهيئة والبدء، وأن Player يسبق Runtime في الإيقاف والإغلاق (ترتيب عكسي للاعتماد).

### 5.2 التسلسل الصحيح

| المرحلة | Runtime subsystem | Player subsystem |
|---|---|---|
| التسجيل | يسجل Runtime وخدماته | يسجل Player واعتماده المطلوب على Runtime |
| Initialize | يهيئ Runtime ويحمل المشروع/المشهد | ينشئ COM/نافذة/مصمم D3D11 عبر PlayerHost |
| Start | ينقل Runtime إلى Playing | يبدأ PlayerHost بعد جاهزية Runtime |
| حلقة الإطار | يبقى Runtime في Playing | يضخ Player الإطار ويستدعي TickFrame من خلال المضيف |
| Stop | يتوقف بعد Player | يوقف ضخ Player أولاً |
| Shutdown | يغلق Runtime بعد تحرير Player لموارده | يدمر renderer والنافذة وصنفها وCOM أولاً |

يجب أن يفشل Initialize الخاص بـPlayer إذا لم يكن Runtime قد وصل إلى الحالة التي يتطلبها المضيف، مثل SceneLoaded. ويجب أن يفشل Start إذا لم يكن Runtime في Playing. لا يجوز للمحول تجاوز هذه الشروط أو تغيير حالة Runtime لإرضاء Player.

### 5.3 عدم افتراض ترتيب التسجيل

الترتيب الصحيح يجب أن ينتج عن DependencyResolver والاعتماد المعلن، لا عن ترتيب استدعاء `Register` أو ترتيب الملفات أو ترتيب الإدراج في الخريطة. يجب أن يظل السلوك صحيحاً عند تسجيل Player قبل Runtime، على أن يفشل حل الخطة برسالة اعتماد مفقود واضحة إذا لم يسجل Runtime أصلاً.

## 6. مواصفات callbacks

### 6.1 Initialize

يجب أن يقوم callback بالآتي:

1. تنفيذ التهيئة على خيط المضيف الذي سيملك النافذة.
2. تمرير `HINSTANCE` و`showCommand` إلى `PlayerHost::Initialize`.
3. الاعتماد على PlayerHost لإنشاء COM apartment والنافذة ومصمم D3D11 وربط نافذة الرسائل.
4. إذا فشلت أي خطوة، إعادة `Result<void>::Failure` مع رمز `CallbackFailed` وهوية Player ورسالة أصلية آمنة.
5. عدم ترك موارد جزئية؛ يجب أن يضمن PlayerHost تنظيف ما اكتسبه أثناء التهيئة الفاشلة، وأن يسجل أي فشل تنظيف ثانوي بدلاً من محوه.
6. عدم اعتبار وجود HWND وحده دليلاً على نجاح التهيئة؛ يجب فحص نتيجة العملية وحالة المضيف الفعلية.

يجب أن يتعامل المحول مع الاستثناءات عند حدود callback، لأن LifecycleOrchestrator يتعامل مع الاستثناءات أيضاً، لكن المحول ينبغي أن يضيف هوية Player والسياق الخاص به قبل إرجاع الخطأ. لا تحول الاستثناء إلى نجاح ولا تتركه يخرج دون سياق.

### 6.2 Start

يجب أن يتحقق callback من أن Player مهيأ وأن Runtime بدأ بالفعل وأصبح في حالة Playing. ثم يستدعي `PlayerHost::Start` على خيط المالك.

إذا فشل Start، يجب إرجاع رسالة `LastError` من المضيف بعد تحويلها إلى UTF-8 بصورة آمنة، مع fallback مفهوم إذا لم يقدم المضيف رسالة. يجب ألا يحاول المحول تشغيل Runtime بنفسه أو إعادة تهيئته.

### 6.3 Stop

الإيقاف ليس إغلاقاً للموارد. يجب أن يوقف Player ضخ الإطارات أولاً، مع إبقاء النافذة وموارد الرسم قابلة للإغلاق المنظم في Shutdown.

لأن `PlayerHost::Stop` لا يعيد Result، يجب أن يتحقق المحول من خيط الملكية قبل استدعائه. يفضل استخدام `LifecycleCallbacks::stop_result` حتى لا يضيع خطأ thread-affinity أو أي فشل قابل للإبلاغ. لا يجوز اعتبار عودة void نجاحاً إذا كان المضيف قد رفض تنفيذ العملية بصمت.

إذا كان الإيقاف مطلوباً من خيط آخر، يستخدم ذلك الخيط طلب إيقاف آمن مثل `RequestStop` وفق عقد المضيف، ثم ينفذ Stop الفعلي والتنظيف على خيط المالك. لا يجوز تدمير HWND أو renderer أو COM من خيط الطلب.

### 6.4 Shutdown

يجب أن يغلق Shutdown الموارد المحلية للمضيف بعد توقف ضخ الإطارات:

- إيقاف حالة التشغيل.
- إغلاق موارد D3D11 قبل تدمير النافذة.
- تدمير HWND على خيط المالك.
- إلغاء تسجيل صنف النافذة بعد زوال النافذة.
- استدعاء `CoUninitialize` فقط إذا نجح اكتساب COM apartment سابقاً وعلى خيطه.
- تصفير حالات الملكية والمقابض بعد اكتمال التحرير.
- عدم إغلاق Runtime أو Input.

يجب أن يكون الإغلاق آمناً عند التكرار، وأن يكون آمناً بعد Initialize جزئي فشل في منتصف الطريق. لا ينبغي أن يؤدي استدعاء Shutdown مرتين إلى تحرير مزدوج أو إفساد الحالة.

يجب استخدام `shutdown_result` متى أمكن للإبلاغ عن فشل التنظيف، مع الحفاظ على أول خطأ وإلحاق إخفاقات الاسترداد اللاحقة في `recovery_failures` بدلاً من استبدال الخطأ الأصلي أو إسقاط التفاصيل.

### 6.5 التراجع عند فشل مرحلة لاحقة

إذا نجح Initialize ثم فشل Initialize لوحدة لاحقة، يستدعي StartupTransaction عملية rollback. يجب أن يكون Player قابلاً للتراجع الكامل: تحرير موارده المحلية وإعادة حالته إلى وضع معروف، مع عدم المساس بخدمات Runtime المشتركة خارج ما تقتضيه LifecycleOrchestrator.

إذا فشل Start بعد بدء Player، يجب أن يعيد المحرك الوحدات التي بدأت بنجاح إلى حالة Initialized بترتيب عكسي، وأن يبلغ عن فشل rollback بصورة مستقلة. يجب أن تظل أخطاء cleanup ظاهرة في diagnostics ولا يجوز ابتلاعها.

## 7. ملكية خيط Windows وCOM

### 7.1 خيط المالك

يجب أن يحدد Initialize خيطاً واحداً مالكاً للنافذة والموارد المرتبطة بها. جميع العمليات التالية يجب أن تنفذ على ذلك الخيط ما لم ينص عقد المكون صراحة على غير ذلك:

- Initialize وإنشاء HWND.
- Start وStop المنفذان فعلياً.
- PeekMessage / TranslateMessage / DispatchMessage.
- PumpFrame وعمليات الرسم.
- Shutdown وتدمير HWND ومصادر D3D11.
- CoUninitialize.

يجب أن تكون ملكية الخيط واضحة وقابلة للتحقق، لا مجرد افتراض أن LifecycleOrchestrator يعمل دائماً على خيط UI.

### 7.2 الطلبات العابرة للخيوط

يجب الفصل بين طلب إيقاف آمن من خيط آخر وبين عملية الإيقاف الفعلية. `RequestStop` يمكن أن يغير إشارة التشغيل الذرية، لكنه لا يمنح الخيط الطالب حق تدمير الموارد. يجب توثيق أن Stop/Shutdown الفعليين يحتاجان إلى خيط المالك.

لا يجوز قراءة أو كتابة `LastError` أو `Window()` أو حقول حالة غير ذرية من خيط آخر دون مزامنة صريحة. لا تجعل المحول مرجع `std::wstring` إلى الخطأ قناة اتصال عابرة للخيوط.

### 7.3 COM

يجب التعامل مع كل نتيجة من `CoInitializeEx` وفق قواعد COM: كل نتيجة نجاح تتطلب موازنة بـ`CoUninitialize` على الخيط نفسه، بما في ذلك `S_FALSE`. أما `RPC_E_CHANGED_MODE` أو أي HRESULT فاشل فلا يجوز موازنته بـCoUninitialize. لا يحتفظ المحول بCOM apartment منفصل عن المضيف ولا ينقله.

## 8. ضخ الإطار (PumpFrame)

يجب أن يوفر المحول مدخلاً غير حاجب لدمج Player في حلقة التطبيق الرئيسية. لا ينبغي أن ينشئ المحول حلقة Run ثانية أو خيطاً داخلياً يتنافس مع حلقة التطبيق على رسائل النافذة.

العقد المستهدف لـPumpFrame:

1. يجب أن يكون `deltaSeconds` محدوداً بقيمة finite وغير سالبة.
2. يجب رفض NaN و+/-Infinity والقيم السالبة قبل لمس المضيف.
3. ينبغي تحديد سياسة موثقة للقيمة القصوى المقبولة للـdelta أو ترك clamp إلى طبقة توقيت معروفة؛ لا تخترع قيمة ثابتة غير متفق عليها.
4. يجب التحقق من أن Player في حالة Running وأن المضيف مهيأ وعلى خيطه.
5. يجب تمرير الإطار إلى `PlayerHost::PumpFrame` مرة واحدة فقط لكل استدعاء ناجح.
6. يجب أن يبقى ضخ الرسائل والرسم وتنفيذ TickFrame مسؤولية PlayerHost/Runtime، لا أن يكررها المحول.
7. عند فشل الإطار، يجب إرجاع خطأ قابل للتشخيص وعدم الإبلاغ عن نجاح زائف.
8. يجب ربط الخطأ بهوية Player المخصصة لا بهوية ثابتة.
9. يجب ألا يحاول المحول إصلاح حالة Runtime أو استئناف Player تلقائياً بعد خطأ إطار.
10. يجب تحديد سلوك إغلاق النافذة ورسالة WM_QUIT بوضوح، بحيث لا يستمر المضيف في TickFrame بعد طلب الإيقاف.

تظل حلقة التطبيق هي التي تحدد متى تستدعي PumpFrame، ومصدر delta، وسياسة fixed-step أو variable-step، ومعدل الإطارات. لا يجوز أن يفترض المحول أن استدعاء Lifecycle Start يبدأ تلقائياً ضخ الإطارات.

## 9. تحويل الأخطاء وUTF-8

قد يعيد PlayerHost رسالة خطأ بصيغة `std::wstring`. يجب أن يكون تحويلها إلى UTF-8 صحيحاً وآمناً:

- التعامل مع النص الفارغ.
- رفض الأطوال التي لا يمكن تمثيلها في معاملات Win32 من نوع int قبل التحويل.
- استخدام WideCharToMultiByte مع CP_UTF8 وحجم محسوب بدقة.
- فحص نتيجة الاستدعاء الأول والثاني وعدم افتراض نجاح الكتابة.
- عدم قراءة مخزن غير مكتمل أو إرجاع نص جزئي كأنه رسالة موثوقة.
- توفير fallback ثابت وآمن إذا كان النص غير قابل للتحويل.
- عدم تسريب تفاصيل داخلية حساسة أو بيانات مسار خاصة في رسائل المستخدم النهائية؛ يمكن الاحتفاظ بتفاصيل تشخيصية محلية منقحة.

كل خطأ يجب أن يتضمن:

- `ErrorCode` مناسباً مثل InvalidArgument أو CallbackFailed أو InvalidState أو Busy.
- رسالة تشرح العملية التي فشلت.
- هوية Player الفعلية.
- سياق المرحلة (Register / Initialize / Start / Stop / Shutdown / PumpFrame).
- أخطاء الاسترداد اللاحقة عند وجودها.

لا تستخدم catch عامّاً لإرجاع رسالة واحدة لجميع الحالات إذا أمكن الاحتفاظ برسالة الاستثناء القياسية. وفي الوقت نفسه لا تسمح للاستثناءات بتجاوز حدود Lifecycle callbacks.

## 10. الثوابت (Invariants)

يجب أن تبقى الثوابت التالية صحيحة دائماً:

1. لا يوجد Player مسجل دون Host صالح وخدمات Runtime/Input مطابقة.
2. لا يسبق Player Runtime في Initialize أو Start.
3. لا يتوقف Runtime قبل توقف Player.
4. لا يغلق Runtime قبل Shutdown الخاص بـPlayer.
5. لا ينشئ Player Runtime أو Input بديلين.
6. لا يستدعي المحول TickFrame إذا لم يكن المضيف Running ومهيأ وعلى خيط المالك.
7. لا يتم تدمير HWND أو D3D11 أو COM من خيط غير المالك.
8. كل مورد يكتسب أثناء Initialize له مسار تنظيف محدد حتى عند فشل مرحلة وسيطة.
9. تكرار Shutdown لا يؤدي إلى double-free.
10. فشل cleanup لا يمحى بسبب خطأ سابق ولا يتحول إلى نجاح.
11. كل Result فاشل يحمل هوية Player الصحيحة.
12. لا يتغير ترتيب الاعتماديات بسبب ترتيب التسجيل.
13. لا يعلن المحول نجاحاً إذا رفض PlayerHost تنفيذ العملية.
14. لا يغير المحول حالة Runtime أو Input خارج حدود تكامل Player.
15. لا ينشئ المحول خيطاً أو message loop إضافياً غير معلن.

## 11. الأمان والمتانة

على الرغم من أن المحول يعمل داخل العملية نفسها، فإنه يعبر حدوداً حساسة لنظام التشغيل:

- يجب التحقق من HINSTANCE وعدم تخزين مقبض غير صالح.
- يجب ألا يُمرر HWND أو مؤشرات إلى إجراءات نافذة بعد انتهاء عمر PlayerHost.
- يجب منع callbacks من الاحتفاظ بمراجع إلى خيارات محلية قصيرة العمر؛ استخدم نسخاً آمنة من الخيارات أو قيماً ثابتة العمر.
- يجب ألا تلتقط callbacks مراجع إلى `registry` أو كائنات stack قد تنتهي قبل lifecycle.
- يجب أن تكون callbacks قابلة للاستدعاء المتكرر وفق حالات Lifecycle المحددة، وأن ترفض الانتقالات غير الصالحة بوضوح.
- يجب أن تتعامل مع فشل CreateWindowExW وRegisterClassExW وتهيئة D3D11 وCOM دون ترك موارد نصف مهيأة.
- يجب عدم تمرير أخطاء Win32 غير مفحوصة إلى المستخدم على أنها نجاح.
- يجب تجنب data races على حقول PlayerHost غير الذرية.
- يجب أن تكون عمليات التنظيف idempotent أو محمية بحالة ملكية دقيقة.

## 12. الأداء والسلوك أثناء التشغيل

لا ينبغي للمحول القيام بعمل ثقيل في كل إطار. يجب أن تقتصر PumpFrame على التحقق السريع ثم تفويض العمل إلى PlayerHost. يحظر فيها:

- إعادة تسجيل descriptor أو إعادة حل الرسم البياني.
- إعادة إنشاء النافذة أو مصمم D3D11 كل إطار.
- نسخ كائنات Runtime أو مشهد كبير دون حاجة.
- إجراء عمليات ملفات أو تحميل محتوى متزامنة.
- انتظار خيط آخر أو استخدام قفل عالمي حول TickFrame.
- تسجيل رسائل نجاح متكررة بمعدل الإطارات.

يجب أن تكون diagnostics قابلة للربط بمعرف الوحدة والمرحلة، لكن لا ينبغي أن تؤدي إلى إغراق السجلات أثناء التشغيل الطبيعي.

## 13. واجهة الاستخدام المتوقعة

الاستخدام القياسي يجب أن يتبع هذا النمط المفاهيمي:

```cpp
auto runtime = std::make_shared<GPlatform::Runtime::GameRuntime>();
auto input = std::make_shared<GPlatform::Input::InputSystem>();
auto player = std::make_shared<GPlatform::Player::PlayerHost>(runtime, input);

GPlatform::Subsystems::SubsystemRegistry registry;

GPlatform::Subsystems::Integrations::RuntimeSubsystemOptions runtimeOptions;
// Configure the content/configuration paths before registration.
auto runtimeRegistration =
    GPlatform::Subsystems::Integrations::RuntimeSubsystemAdapter::Register(
        registry, runtime, input, runtimeOptions);

GPlatform::Subsystems::Integrations::PlayerSubsystemOptions playerOptions;
playerOptions.instance = GetModuleHandleW(nullptr);
playerOptions.runtime = runtime;
playerOptions.input = input;
playerOptions.runtimeSubsystemId = runtimeOptions.id;

auto playerRegistration =
    GPlatform::Subsystems::Integrations::PlayerSubsystemAdapter::Register(
        registry, player, playerOptions);

// Check every Result. Then initialize and start the LifecycleOrchestrator.
// The application's owning window thread calls PumpFrame from its main loop.
// Stop and Shutdown are executed in reverse dependency order on that thread.
```

هذا مثال توضيحي للعقد وليس وصفاً لبرنامج مكتمل أو ضماناً بأن كل هدف بناء خارجي يملك هذه الاعتمادات تلقائياً. يجب على المستهلك التعامل مع كل Result وإظهار الخطأ المناسب.

## 14. الاختبارات المطلوبة ومعايير القبول

وجود ملفات اختبار لا يثبت نجاحها. يجب تشغيل الاختبارات في بيئة Windows/MSVC مناسبة وتسجيل النتائج الفعلية، مع السماح بتخطي اختبار يعتمد على D3D11 فقط عند وجود سبب بيئي موثق ورمز تخطٍ صريح.

### 14.1 اختبارات التسجيل والتحقق

- رفض Host فارغ.
- رفض Runtime أو Input فارغ.
- رفض HINSTANCE فارغ.
- رفض SubsystemId غير صالح.
- رفض RuntimeSubsystemId غير صالح.
- رفض عدم تطابق RuntimeHandle مع Runtime الممرر.
- رفض عدم تطابق InputHandle مع Input الممرر.
- رفض هوية Player مساوية لهوية Runtime.
- رفض التسجيل المكرر وفق قواعد Registry.
- قبول تسجيل صالح مع descriptor يحمل الاعتماد المطلوب والإصدار والوصف الصحيح.
- إثبات أن فشل Register لا يغير حجم Registry ولا يترك descriptor جزئياً.

### 14.2 اختبارات حل الاعتماديات

- Player دون Runtime مسجل: فشل MissingDependency.
- Player مع Runtime مسجل: خطة بدء تضع Runtime قبل Player.
- خطة الإيقاف والإغلاق تضع Player قبل Runtime.
- تبديل ترتيب Register لا يغير الترتيب المحلول.
- تحقق من عدم وجود دورة اعتماد ذاتية أو غير مباشرة.

### 14.3 اختبارات دورة الحياة

- Initialize ينجح فقط بعد تحميل المشهد وحالة Runtime المناسبة.
- Start ينجح فقط بعد انتقال Runtime إلى Playing.
- Stop يوقف Player دون إغلاق Runtime.
- Shutdown يحرر موارد Player دون إغلاق Runtime بنفسه.
- Shutdown المتكرر آمن.
- فشل Initialize الجزئي لا يترك COM أو HWND أو renderer حياً.
- فشل Start يؤدي إلى rollback صحيح.
- فشل وحدة لاحقة بعد Initialize الخاص بـPlayer يؤدي إلى تنظيف Player.
- فشل cleanup يظهر في diagnostics وrecovery_failures.

### 14.4 اختبارات ضخ الإطار

- قبول delta موجب صالح.
- رفض delta سالب.
- رفض NaN وInfinity.
- رفض PumpFrame قبل Initialize أو قبل Start أو بعد Stop.
- رفض PumpFrame من خيط غير المالك.
- عدم استدعاء TickFrame بعد طلب الإيقاف أو WM_QUIT.
- الإبلاغ عن خطأ Runtime frame execution دون إخفائه.
- استخدام هوية Player المخصصة في كل الأخطاء.

### 14.5 اختبارات الخيوط وWindows

- Initialize وStart وPumpFrame وStop وShutdown على خيط المالك.
- RequestStop من خيط آخر لا يدمر أي مورد.
- Shutdown من خيط مخالف يرفض العملية ويبلغ عن ذلك.
- موازنة CoInitializeEx/CoUninitialize مرة واحدة وعلى الخيط نفسه.
- اختبار فشل تسجيل صنف النافذة وإنشاء النافذة وتهيئة renderer.
- التأكد من عدم بقاء HWND أو صنف مسجل بعد التنظيف.

### 14.6 اختبارات التكامل

- تكامل حقيقي مع RuntimeSubsystemAdapter وLifecycleOrchestrator.
- تحقق من أن Player يستخدم نفس Runtime/Input instances.
- تحقق من أن Runtime لا يغلق قبل Player.
- اختبار إغلاق النافذة أثناء التشغيل.
- اختبار rollback عند فشل وحدة تابعة أو لاحقة.
- اختبار بناء وربط هدف `GPlatformSubsystemAdapters` على Windows.
- اختبار عدم إنشاء اعتماد CMake عكسي بين Runtime وFoundation adapters.

### 14.7 الاختبارات غير الوظيفية

- تشغيل متكرر لدورات Initialize/Start/Stop/Shutdown لاكتشاف التسرب.
- Stress لتكرار PumpFrame مع إيقاف متزامن عبر RequestStop.
- Failure-injection لكل نقطة تخصيص/إنشاء مورد ممكنة.
- Security/robustness لفشل Win32 ورسائل الخطأ غير القابلة للتحويل.
- قياس زمن PumpFrame دون ادعاء أرقام غير مقاسة.
- فحص التحذيرات مع /W4 و/ WX عند تفعيل خيار المشروع.

### 14.8 شروط قبول نهائية

لا يعتبر المحول مكتملاً إلا إذا:

- نجحت اختبارات التسجيل والاعتماديات ودورة الحياة.
- ثبت احترام خيط المالك في كل عمليات الموارد.
- ثبت عدم امتلاك Player لخدمات Runtime/Input.
- ثبت تنظيف كل الموارد المكتسبة عند النجاح والفشل.
- ثبت وصول أخطاء Stop/Shutdown إلى LifecycleOrchestrator.
- ثبت أن PumpFrame لا يكرر مسؤولية Runtime أو يخلق حلقة رسائل ثانية.
- نجح بناء الهدف والاختبارات ذات الصلة في بيئة Windows مدعومة.
- وثقت الاختبارات المتخطاة وأسبابها بوضوح.

## 15. تكامل CMake والتوزيع

يجب أن يظل `PlayerSubsystemAdapter.cpp` ضمن هدف `GPlatformSubsystemAdapters`، وأن ترتبط التبعيات التي يحتاجها الهدف صراحة بالأهداف المالكة لها. يجب أن يتوفر include path الخاص بـPlayerHost وSubsystems من خلال أهداف CMake العامة لا من خلال مسارات عرضية تعتمد على ترتيب بناء غير موثق.

يجب التحقق من:

- أن `PlayerSubsystemAdapter.cpp` يترجم بوصفه جزءاً من هدف adapters.
- أن `PlayerSubsystemAdapter.hpp` متاح للمستهلكين الذين يحتاجون واجهة التسجيل.
- أن هدف adapters لا يفرض على DependencyGraphCore الاعتماد على RuntimeRenderer.
- أن Runtime لا يعتمد على PlayerSubsystemAdapter.
- أن خيارات Windows/UNICODE/NOMINMAX متسقة مع واجهات Win32.
- أن إعدادات التحذيرات في MSVC مفعلة كما يحدد المشروع.
- أن اختبارات adapters مرتبطة بالهدف الصحيح ولا تُخلط باختبارات محرك DependencyGraph المستقل.

## 16. المراقبة والتشخيص

يجب أن تكون الأحداث التشخيصية قابلة للربط بهوية Player والمرحلة، مع عدم تسجيل كل إطار ناجح. الأحداث المهمة تشمل:

- رفض التسجيل وسبب التحقق.
- بدء Initialize ونجاحه أو فشله.
- بدء Start ونجاحه أو فشله.
- طلب Stop وتنفيذه.
- فشل PumpFrame.
- بدء Shutdown ونتائج تحرير renderer/window/COM.
- فشل rollback أو cleanup.

ينبغي ألا يسجل المحول أسراراً أو بيانات اعتماد أو محتوى ملفات المشروع. ويمكن تسجيل HWND أو قيم زمنية تشخيصية فقط إذا كانت سياسة السجلات تسمح بذلك، مع تجنب اعتبار المقبض هوية دائمة.

## 17. ما لا ينبغي أن يفعله الملف

يجب ألا يتحول الملف إلى PlayerHost بديل أو Runtime manager. يحظر عليه:

- إنشاء نافذة Win32 أو تسجيل WNDCLASS مباشرة.
- استدعاء D3D11 أو إدارة swap chain مباشرة.
- تنفيذ رسائل Windows بنفسه خارج تفويض PlayerHost.
- إنشاء أو تحميل مشهد أو مشروع.
- تشغيل أو إيقاف GameRuntime.
- تهيئة أو إغلاق InputSystem.
- إدارة Audio أو Renderer كخدمات مستقلة.
- بدء خيط rendering أو message loop غير معلن.
- إخفاء أخطاء callbacks أو cleanup.
- افتراض أن shared_ptr يضمن thread safety.
- اعتبار وجود descriptor دليلاً على جاهزية Player.
- وصف اختبارات لم تُشغّل بأنها ناجحة.

## 18. خريطة الملفات ذات الصلة

هذه الملفات هي نقاط الربط المباشرة التي يجب أن تبقى عقودها متوافقة مع المحول:

| الملف | سبب الصلة |
|---|---|
| `PlayerSubsystemAdapter.hpp` | الواجهة العامة وخيارات التسجيل. |
| `PlayerHost.hpp` | ملكية PlayerHost وواجهات Initialize/Start/Stop/PumpFrame/Shutdown وخيط المالك. |
| `PlayerHost.cpp` | السلوك الحقيقي لموارد Windows وCOM والنافذة وD3D11 وضخ الرسائل. |
| `RuntimeSubsystemAdapter.hpp/.cpp` | مالك دورة حياة GameRuntime وخدمات الإدخال المشتركة. |
| `SubsystemDescriptor.hpp` | وصف الوحدة واعتمادياتها وcallbacks. |
| `LifecycleCallbacks.hpp` | عقود callbacks، بما فيها stop_result وshutdown_result. |
| `Registry.hpp` و`SubsystemErrors.hpp` | التسجيل والهوية وResult والأخطاء. |
| `SubsystemLifecycle.cpp` | ترتيب التنفيذ والتراجع والإيقاف والإغلاق وتجميع أخطاء الاسترداد. |
| `SubsystemAdaptersTests.cpp` | اختبارات تكامل تسجيل المحولات والتحقق من الفشل. |
| `PlayerHostLifecycleTests.cpp` | اختبار دورة حياة PlayerHost الحقيقية على Windows. |
| `Subsystems/integrations/CMakeLists.txt` | إدراج الملف ضمن هدف adapters وربط التبعيات والاختبارات. |
| `RuntimeRenderer/CMakeLists.txt` | بناء PlayerHost وهدف renderer والاختبار المرتبط به. |

يجب مراجعة هذه العقود عند أي تغيير في توقيع الواجهة أو Lifecycle أو ملكية الخدمات أو نظام Windows؛ لا ينبغي نسخ تنفيذها داخل هذا المحول.

## 19. قراءة حالة التنفيذ دون مبالغة

هذه الوثيقة تحدد الحالة المستهدفة، ولا تحول المتطلبات إلى حقائق تنفيذية. عند مراجعة الملف الفعلي يجب الفصل بين:

- **موجود في المصدر:** يمكن إثباته بقراءة الشيفرة.
- **موجود كاختبار:** يوجد له test case، دون افتراض أنه نجح.
- **تم تشغيله بنجاح:** توجد نتيجة تشغيل فعلية في بيئة محددة.
- **مطلوب مستقبلاً:** مواصفة لم يثبت تنفيذها بعد.

لا تستخدم عبارات مثل production-ready أو fully integrated أو thread-safe أو leak-free إلا إذا كانت مدعومة بالتنفيذ والاختبارات الفعلية. كما لا تعتبر README أو وجود ملف اختبار أو نجاح التسجيل وحده دليلاً على اكتمال التكامل.

## 20. المبدأ النهائي

يجب أن يكون `PlayerSubsystemAdapter.cpp` جسراً صغيراً ودقيقاً بين دورة حياة المنصة وجلسة Player الأصلية: يعلن الاعتماد الصحيح، يحتفظ بعمر المضيف، يستدعي العمليات على خيطها الصحيح، يعيد الأخطاء دون إخفاء، ولا يتجاوز ملكية Runtime أو Input.

**نجاح المحول لا يقاس بعدد الأسطر أو callbacks المسجلة، بل بقدرته على ضمان أن Player يبدأ بعد جاهزية Runtime، ويتوقف قبله، ويحرر موارده بأمان، ويظل قابلاً للتشخيص والاختبار في كل مسارات النجاح والفشل.**
