# دليل مكونات Android Runtime Platform Adapters: AndroidApplication وAndroidInput وAndroidLifecycle وAndroidServices وAndroidStorage وAndroidWindow

## 1. الغرض والنتيجة المطلوبة

يحدد هذا الدليل المعمارية التفصيلية وخطة التنفيذ والاختبار اللازمة لتحويل مكونات Android الستة في Level 6 إلى طبقة Android Platform Integration متماسكة، مستقرة، قابلة للصيانة والإصدار:

- `AndroidApplication/`
- `AndroidInput/`
- `AndroidLifecycle/`
- `AndroidServices/`
- `AndroidStorage/`
- `AndroidWindow/`

المطلوب ليس إنشاء ستة مجلدات أو ستة wrappers شكلية حول Android NDK. المطلوب تقديم حدود ملكية واضحة، وعقود API مستقرة، وعمليات lifecycle آمنة، وربط فعلي مع Runtime وRenderer وAudio وAsset Cooker وExporter، واختبارات تثبت السلوك على Android.

هذه المكونات تقع ضمن:
`Levels/Level_6_Game_Runtime_and_Execution/AndroidGameRuntime/`

وهي adapters/ports بين نظام Android وبين GPlatform Runtime. لا ينبغي أن تتحول إلى محرك ألعاب موازٍ أو إلى نسخة ثانية من AndroidHost أو AndroidApplicationTemplate.

## 2. خلاصة الوضع الحالي الذي تمت مراجعته

الحالة التالية مبنية على ملفات المصدر الموجودة على فرع `main` وقت إعداد الدليل:

| المكون | الموجود حالياً | ما لا يثبته الموجود |
|---|---|---|
| AndroidApplication | README يحدد Activity/application integration وGameActivity وnative library loading | لا يثبت وجود adapter تنفيذي مستقل أو تكامل كامل مع Activity |
| AndroidInput | README يحدد touch/multitouch/gesture/keyboard/mouse/controller | لا يثبت وجود event translation implementation أو اختبارات Android input |
| AndroidLifecycle | README، و`AndroidLifecycleState.hpp`، واختبار state model | لا يثبت وجود Android callback adapter متصل فعلياً بكل transitions |
| AndroidServices | README يحدد vibration/display/insets/clipboard/connectivity/app state | لا يثبت وجود service implementations أو permission/capability registry |
| AndroidStorage | README يحدد private save/cache وpackaged assets وcontent URIs | لا يثبت وجود StorageProvider كامل أو تكامل كل عمليات القراءة/الكتابة |
| AndroidWindow | README يحدد native window/surface transitions | لا يثبت وجود window adapter مستقل أو ownership implementation متكامل |
| AndroidHost | README وCoordinator contracts/tests؛ GameActivity host في قالب Level 2 | README يصرح بأن GameActivity host لا ينشئ Coordinator أو canonical GameSessionController بعد |
| Level 6 CMake | أهداف `GPlatformAndroidLifecycle` و`GPlatformAndroidHostCoordinator` من نوع `INTERFACE` | لا ينتج ذلك مكتبة Runtime تنفيذية أو يثبت ربط ملفات adapters |

الملف `AndroidLifecycleState.hpp` يوفر نموذج حالة محايداً نسبياً يتعامل مع Start/Resume/Pause/Stop/Focus/Surface/Destroy، ويحسب `canPresent()` و`canAcceptGameplayInput()` ويزيد surface generation. واختبارات الحالة تغطي بعض الانتقالات وإعادة إنشاء Surface.

الملف `AndroidHostCoordinator.hpp` يعرّف عقود Session وRenderer وAudio ويجمع lifecycle/frame orchestration، لكنه يصرح بأنه لا يملك thread ولا ينشئ loop. الاختبارات تتحقق من بعض سلوكاته. وجود هذه العقود والاختبارات لا يثبت أن AndroidApplicationTemplate يربط جميع المكونات الستة أو أن APK يشغّل لعبة مكتملة.

**حالة القبول الحالية للمكونات الستة: عقود ووثائق أولية مع أجزاء lifecycle/host قابلة للاختبار؛ التنفيذ المتكامل end-to-end غير مثبت.**

## 3. المبادئ المعمارية الحاكمة

1. **Android boundary only:** Android framework/NDK types تبقى عند حافة Android adapters. لا تتسرب `Activity` أو `AInputEvent` أو `ANativeWindow` أو `ContentResolver` إلى gameplay/domain APIs.
2. **Single owner:** كل مورد له مالك واحد محدد: Activity lifecycle لدى Application/Host، input event translation لدى Input، state projection لدى Lifecycle، GPU surface لدى Window/Renderer وفق العقد، والملفات لدى Storage.
3. **Single event pump:** لا ينشئ أي adapter game loop أو thread منافساً. GameActivity host هو مصدر callbacks/frame scheduling، وCoordinator ينسقها.
4. **No duplicated policy:** Level 6 لا يعيد تنفيذ Renderer أو Audio أو Asset Cooking؛ بل يستهلك public contracts من Level 5 وLevel 7 وLevel 2.
5. **Explicit capability:** كل خدمة اختيارية تعلن availability وpermission وfailure mode؛ لا توجد نجاحات وهمية أو silent fallbacks.
6. **Deterministic shutdown:** التدمير idempotent، ويوقف callbacks أولاً، ثم يفصل الموارد التابعة، ثم يحرر handles.
7. **Versioned boundaries:** C ABI أو C++ ABI مضبوط الإصدار، مع `struct_size` وversion negotiation حيث يلزم.
8. **Evidence-based readiness:** نجاح compile أو وجود ملفات لا يساوي تشغيل Android حقيقي.

## 4. مكان كل مكون وحدود ملكيته

### 4.1 AndroidApplication

يمثل application-level adapter: ربط Activity/Application lifecycle، intents، configuration changes، native library bootstrap، process/application callbacks، وإيصالها إلى AndroidHost/Lifecycle.

لا يملك:
- GameSession أو simulation.
- Game loop أو frame pacing.
- Vulkan/EGL objects.
- Gameplay input mapping.
- ملفات اللعبة أو save schema.

### 4.2 AndroidInput

يحول أحداث Android إلى GPlatform semantic input events. يحافظ على pointer identity والتوقيت والترتيب وdevice identity، ويدعم cancellation/focus transitions.

لا يقرر:
- معنى الفعل داخل اللعبة.
- gameplay bindings الخاصة بكل مشروع.
- editor shortcuts.
- simulation tick أو input prediction policy.

### 4.3 AndroidLifecycle

يقدم state machine محايدة لتمثيل حالة Activity/Focus/Surface/Process، ويحدد متى يسمح بالتقديم أو قبول gameplay input، ويرسل transitions إلى Session/Renderer/Audio.

لا يملك Android callbacks نفسها ولا موارد GPU/Audio؛ هذه تأتي من Application/Host وWindow/Renderer وServices/Audio adapters.

### 4.4 AndroidServices

يوفر خدمات النظام التي تحتاجها اللعبة من خلال capability-based API: haptics، display metrics، insets، clipboard عند الحاجة، connectivity، app/device state، وغيرها حسب scope معلن.

لا يجعل كل خدمة mandatory، ولا يطلب permissions بلا حاجة، ولا يسمح لـ gameplay باستدعاء Android APIs مباشرة.

### 4.5 AndroidStorage

يوفر app-private files/cache، packaged asset access، وdocument/content URI access عند تفويض المستخدم. يترجم Android storage semantics إلى عقود GPlatform.

لا يفترض أن كل URI هو filesystem path، ولا يملك Asset Cooking أو تنسيق save-game نفسه.

### 4.6 AndroidWindow

يمثل native window/surface lifecycle والقياسات والاتجاه وinsets عند حدود العرض. ينقل window transitions إلى Level 5 Renderer عبر contract.

لا ينشئ Vulkan instance أو swapchain أو EGL context؛ هذه ملك Level 5. ولا يحتفظ بمؤشر native window بعد انتهاء ملكيته.

## 5. التفاعل بين المكونات الستة

التدفق المقترح:

```text
Android OS / AndroidX GameActivity
        |
        v
AndroidApplication + AndroidHost
        |
        +------> AndroidLifecycle <------> AndroidWindow
        |                |                       |
        |                v                       v
        |          Level 6 Session          Level 5 Renderer
        |
        +------> AndroidInput -----------> Level 6 Input API
        |
        +------> AndroidServices --------> capability APIs / Level 7 Audio focus
        |
        +------> AndroidStorage ---------> Level 2 Asset API / Level 6 Save API
        |
        v
AndroidHostCoordinator
        |
        +------> Level 6 GameSession
        +------> Level 5 Renderer
        +------> Level 7 Audio
```

هذا رسم ملكية منطقي وليس إذناً بإنشاء اتصالات مباشرة عشوائية. يجب أن يحدد implementation dependency graph الفعلي نقطة واحدة لتسليم callbacks إلى Coordinator، وألا يرسل الحدث نفسه مرتين عبر مسارين مختلفين.

## 6. بنية الملفات المقترحة

البنية التالية هدف تنظيمي. قبل إنشائها يجب مراجعة ما إذا كانت العقود الحالية موجودة في include directories أخرى، وإعادة استخدامها بدلاً من نسخها:

```text
AndroidGameRuntime/
  AndroidApplication/
    include/GPlatform/Runtime/Android/Application/
    src/
    tests/
    README.md
  AndroidInput/
    include/GPlatform/Runtime/Android/Input/
    src/
    tests/
    README.md
  AndroidLifecycle/
    include/GPlatform/Runtime/Android/Lifecycle/
    src/
    tests/
    README.md
  AndroidServices/
    include/GPlatform/Runtime/Android/Services/
    src/
    tests/
    README.md
  AndroidStorage/
    include/GPlatform/Runtime/Android/Storage/
    src/
    tests/
    README.md
  AndroidWindow/
    include/GPlatform/Runtime/Android/Window/
    src/
    tests/
    README.md
  include/GPlatform/Runtime/Android/
    AndroidLifecycleState.hpp
    AndroidHostCoordinator.hpp
  CMakeLists.txt
```

لا تنقل `AndroidLifecycleState.hpp` أو `AndroidHostCoordinator.hpp` لمجرد مطابقة هذا الرسم. حافظ على public include paths الحالية أو قدم migration موثقاً مع تحديث جميع المستهلكين. لا تنشئ ملفات فارغة أو implementations تعيد `true` دون عمل.

## 7. العقود العامة المشتركة

أنشئ contract layer محايداً عن Android قدر الإمكان:

- `PlatformResult`: success/error code، operation، diagnostic ID.
- `PlatformCapability`: supported/available/permission-required/temporarily-unavailable.
- `PlatformEventTimestamp`: monotonic timestamp ووحدة محددة.
- `PlatformHandle`: opaque handle مع owner/lifetime موثق.
- `PlatformVersion`: API version وstruct size.
- `PlatformCallbacks`: callbacks لا تحتفظ بمراجع caller بعد انتهاء callback إلا وفق ownership صريح.

متطلبات ABI:
- استخدم fixed-width integer types.
- لا تمرر STL containers أو exceptions أو RTTI عبر C ABI.
- لا تسمح بـ C++ exceptions عبر JNI/NDK callback boundaries.
- أضف `struct_size` لكل struct قابل للتوسع.
- تحقق من ABI version قبل استخدام function table.
- عرف من يخصص ويفرغ كل buffer.
- حدد thread affinity وreentrancy لكل function.
- لا تستخدم raw pointers كهوية دائمة لموارد Android.

إذا كانت المكونات تُبنى كلها ضمن C++ ABI موحد ومقفل، يمكن استخدام interfaces داخلية، لكن الحدود العابرة للمكتبات أو plugins تحتاج ABI contract واضحاً.

## 8. AndroidApplication: التصميم والتنفيذ

### 8.1 نطاق التنفيذ

يجب أن يكون AndroidApplication adapter مسؤولاً عن:
- نقطة الدخول AndroidX GameActivity المعتمدة.
- native library loading والتحقق من entry symbols.
- استقبال app commands/intents/configuration.
- إنشاء ApplicationContext adapter.
- تمرير lifecycle events إلى AndroidLifecycle/Coordinator.
- إدارة callbacks registration/unregistration.
- process-level termination والتوقف النهائي.
- تقديم diagnostics عن package/version/device/build.

### 8.2 Java/Kotlin boundary

ابقِ Activity رفيعة:
- لا تضع game logic داخل Activity.
- لا تنشئ Executor أو render loop إضافياً.
- لا تحتفظ بمرجع Activity في native globals بعد onDestroy.
- مرر application context للخدمات التي تحتاجه، مع تجنب تسريب Activity context.
- عالج configuration changes وفق سياسة موثقة.
- لا تستخدم reflection أو class-name strings غير متحقق منها كعقد native.

### 8.3 Native bootstrap

التسلسل:
1. تحميل المكتبات بالترتيب المعلن في runtime manifest.
2. التحقق من version/symbols لكل ABI.
3. تهيئة diagnostics.
4. إنشاء platform adapters.
5. إنشاء Runtime composition مرة واحدة.
6. تسجيل callbacks بعد نجاح الإنشاء.
7. إعلان READY بعد تحقق capabilities المطلوبة.

عند فشل خطوة، نفذ rollback عكسياً وأوقف callbacks. يجب ألا يترك التطبيق حالة نصف مهيأة.

### 8.4 intents وconfiguration

عرّف schema للأحداث التي تهم اللعبة مثل deep link أو share/open document. تحقق من URI/action/MIME type، ولا تمرر extras غير موثوقة مباشرة إلى Runtime. لا تجعل تغيير اللغة أو orientation يعيد إنشاء Runtime دون ضرورة.

## 9. AndroidInput: التصميم والتنفيذ

### 9.1 أنواع الأحداث

الحد الأدنى:
- Touch down/move/up/cancel مع pointer ID.
- Multi-touch وترتيب الأحداث.
- Stylus إذا كان مدعوماً.
- Mouse move/button/scroll/hover.
- Keyboard down/up مع keycode وmeta state.
- Game controller axes/buttons/device connect/disconnect.
- Focus loss/cancel.
- Text input/IME إذا كانت اللعبة تتطلب إدخال نص.

### 9.2 عقد الحدث

كل event يحمل:
- event type وsequence number.
- monotonic timestamp.
- source/device ID.
- pointer ID عند اللزوم.
- coordinates بوحدة موثقة (pixels أو normalized أو logical points).
- pressure/tilt/axes فقط إذا كانت متاحة.
- action/button/key/meta state.
- display/surface generation حتى يمكن إسقاط أحداث قديمة بعد إعادة إنشاء النافذة.

لا تحول event time إلى wall clock. لا تفقد ترتيب down/move/up. لا تفترض pointer 0 هو اللمسة الوحيدة.

### 9.3 تحويل الإحداثيات

افصل بين:
- physical display pixels.
- window/surface pixels.
- logical game viewport coordinates.
- safe-area adjusted coordinates.

استخدم transform snapshot مرتبطاً بـ surface generation. عند resize/rotation/insets change حدّث transform atomically؛ الأحداث القديمة إما تُحوّل بالـ snapshot الذي استقبلت معه أو تُرفض وفق policy.

### 9.4 threading وqueue

- استقبل Android input في المسار الذي يفرضه GameActivity.
- انسخ event data قبل انتهاء صلاحية Android event object.
- مرر إلى bounded queue أو Input API بترتيب معلوم.
- لا تحجب UI/event thread بانتظار gameplay.
- عند overflow، سجل metric وطبق سياسة واضحة: لا تسقط key/button up بما يسبب stuck input.
- افصل high-frequency move coalescing عن down/up/cancel التي يجب الحفاظ عليها.

### 9.5 تحويل الدلالة

AndroidInput مسؤول عن raw-to-semantic platform events، بينما Level 6/Input Mapping يقرر action bindings. لا تضع قواعد لعبة محددة في adapter. لا تسرّب اختصارات Android Studio/Editor إلى build اللعبة.

## 10. AndroidLifecycle: state machine والتنفيذ

### 10.1 نموذج الحالة الحالي

`AndroidLifecycleState.hpp` يعرّف:
- Start، Resume، Pause، Stop.
- FocusGained، FocusLost.
- SurfaceCreated، SurfaceDestroyed.
- Destroy.

كما يعرف:
- `canPresent()` = started + resumed + surface available + not destroyed.
- `canAcceptGameplayInput()` = canPresent + focused.
- `surfaceGeneration` يزيد عند إنشاء Surface جديدة بعد غيابها.
- Destroy حالة نهائية، بينما Stop قابلة للعكس.

حافظ على هذه الدلالات أو غيّرها عبر tests/migration، لا بتعديل صامت.

### 10.2 مسؤوليات adapter

- تحويل Android callbacks إلى LifecycleEvent canonical.
- تسلسل الأحداث على thread واحد أو عبر serialized dispatcher.
- التعامل مع تكرار callbacks دون مضاعفة start/attach.
- منع render عند Pause أو غياب surface.
- فصل SurfaceDestroyed عن Activity Destroy.
- ضمان terminal Destroy لا يعقبه callback يعيد تشغيل Runtime.
- تنسيق audio focus وinput focus وwindow detach.

### 10.3 الترتيب والتعويض

لكل transition حدد:
- preconditions.
- side effects.
- rollback إذا فشل side effect.
- هل state يتغير قبل أو بعد نجاح side effect؟
- كيف تعالج event مكرر أو متأخر؟

لا تترك state model في حالة تقول surfaceAvailable بينما renderer غير attached دون توثيق حالة pending/retry. يجب أن تفرق بين OS state وresource attachment state.

### 10.4 اختبارات lifecycle

اختبر permutations واقعية: Start→Resume→Pause→Resume، Stop→Start، Focus loss أثناء Resume، Surface destroy/recreate أثناء Resume، Destroy متكرر، callback متأخر بعد Destroy، وfailure عند attach/start/audio start. أضف property/state-transition tests بدلاً من الاعتماد على happy path فقط.

## 11. AndroidServices: capability registry

### 11.1 تصميم API

كل خدمة تقدم:
- capability identifier/version.
- availability status.
- permission requirement.
- asynchronous result عند الحاجة.
- error taxonomy.
- cancellation/lifetime.
- privacy/data collection declaration.

لا تجعل طلب permission مسؤولية gameplay code؛ اجعل Permission Broker أو Application boundary ينسق الطلب ويعيد النتيجة.

### 11.2 الخدمات المحتملة

| الخدمة | واجهة GPlatform | شروط الإنتاج |
|---|---|---|
| Haptics/Vibration | play pattern/effect | تحقق من الجهاز/permission/version، rate limit |
| Display metrics | size/density/refresh | تحديث عند configuration/window changes |
| Insets/safe area | safe rect/cutouts/IME | وحدات وإحداثيات موحدة |
| Clipboard | read/write محدود | احترام قيود Android وخصوصية المستخدم |
| Connectivity | coarse network state | لا تجمع بيانات أكثر من الحاجة |
| App state | package/version/process state | لا تعتمد على API خاص بإصدار واحد |
| Battery/thermal (اختياري) | hints/thermal state | capability optional ولا تفرض polling مكلفاً |

لا تضف خدمات غير مطلوبة لمجرد ملء القائمة. يجب أن يكون لكل خدمة use case وowner وpermission justification.

### 11.3 Permissions

- أقل صلاحية ممكنة.
- لا تطلب permission عند startup إن لم تكن مطلوبة فوراً.
- افصل denied عن unavailable وrestricted.
- لا تفترض permission granted بعد العودة من Settings.
- أعد التحقق من capability بعد resume.
- لا تطلب صلاحيات حساسة لخدمة غير مستخدمة.
- اختبر API levels المختلفة ورفض المستخدم.

### 11.4 threading

الخدمات التي تتطلب Android main thread تُنفذ عبر dispatcher مخصص. لا تحجب render/audio callbacks. لا تستدعِ JNI من real-time audio callback. اجعل كل async request cancellable عند app shutdown.

## 12. AndroidStorage: الملفات والأصول والحفظ

### 12.1 أنواع التخزين

افصل بين:
- Internal app files: بيانات دائمة خاصة بالتطبيق.
- Cache: بيانات قابلة لإعادة الإنشاء.
- No-backup files: بيانات لا يجب نقلها ضمن backup.
- Packaged assets: موارد مطبوخة/مضمنة.
- App-specific external storage عند الحاجة.
- User-selected documents عبر Storage Access Framework وcontent URIs.
- Save-game data وuser settings وفق schema يملكه Level 6/اللعبة.

### 12.2 لا تعامل content URI كمسار ملف

`content://` ليس filesystem path. استخدم ContentResolver/PFD/stream abstraction، واحترم persisted URI permissions عندما تكون مطلوبة. لا تحوّل URI إلى path عبر تخمين provider internals. لا تفترض أن المستند متاح دون اتصال أو أن صلاحية الوصول دائمة.

### 12.3 العقود

قدّم واجهات منفصلة:
- `IAppFileStore`: open/read/write/rename/delete/stat.
- `IPackagedAssetProvider`: open/size/read/seek/close.
- `IUserDocumentProvider`: picker grant/URI stream/metadata.
- `ICacheStore`: eviction/size/clear policy.

حدد atomicity وdurability وconcurrency وmaximum file size وerror codes. لا تجعل مسار التخزين raw string متاحاً لكل gameplay systems.

### 12.4 حفظ موثوق

- استخدم write-to-temp ثم fsync/close ثم atomic rename حيث يدعم filesystem ذلك.
- version save schema واحتفظ بمهاجرات.
- لا تكتب فوق آخر save صالح قبل اكتمال الجديد.
- تعامل مع ENOSPC وpermission revoked وI/O interruption.
- لا تكتب من render thread.
- لا تعتبر cache مكاناً لبيانات لا يمكن فقدها.
- اختبر process kill أثناء الحفظ واستعادة النسخة السابقة.

### 12.5 Level 2 Asset Cooker/Exporter

Level 2 يملك cooking وpackage manifest وasset staging/delivery. AndroidStorage يستهلك هذه المخرجات عبر AssetProvider contract فقط. يجب أن تتطابق:
- asset IDs وpackage ID.
- schema/version.
- compression/codec.
- file offsets/sizes.
- hashes/integrity.
- streaming/seek semantics.
- Play Asset Delivery location إذا اعتمد.

لا تضع cooker داخل Level 6 ولا تنسخ parser آخر إلى AndroidStorage. لا تعتبر وجود assets داخل APK دليلاً على أن Runtime يستطيع قراءتها وتحميل scene.

## 13. AndroidWindow: Native Window وSurface

### 13.1 الملكية

Android يمرر `ANativeWindow*` ضمن callback lifecycle. يجب توثيق ما إذا كان pointer borrowed أو retained. إن احتفظ Renderer به بعد callback، فعليه acquire reference وفق NDK contract، ويحرره عند detach. لا يحتفظ AndroidWindow بمؤشر غير صالح بعد SurfaceDestroyed.

### 13.2 الوظائف

- SurfaceCreated/Destroyed.
- Resize/format/dimensions.
- display rotation/orientation changes.
- density/insets/safe area.
- surface generation.
- window focus/display state.
- إشعار Level 5 Renderer بالـ attach/resize/detach.

### 13.3 فصل Window عن Renderer

AndroidWindow لا ينشئ:
- Vulkan instance/device.
- VkSurfaceKHR أو swapchain.
- EGLDisplay/EGLSurface/context.
- render pass/pipeline/resources.

Level 5 يملك هذه التفاصيل. AndroidWindow يقدم native window handle/metrics/events عبر عقد واضح، وRenderer ينشئ ويدمر GPU presentation resources. عند SurfaceDestroyed يجب أن يتوقف التقديم قبل تحرير native window.

### 13.4 Resize وrotation

عند تغير الحجم:
1. التقط metrics/insets الجديدة.
2. أنشئ generation/snapshot جديداً.
3. أوقف استخدام أبعاد قديمة.
4. أبلغ Renderer resize/recreate وفق API.
5. حدث input coordinate transform.
6. حدث viewport/camera عبر Level 6/5 contracts.
7. استأنف presentation بعد نجاح الموارد.

لا تنفذ swapchain recreation داخل AndroidWindow.

## 14. التكامل مع AndroidHost وGameActivity

قالب Level 2 الحالي يستخدم AndroidX GameActivity وPrefab `game-activity::game-activity_static` وملف `GameActivityHost.cpp`. الـ README الخاص بـ AndroidHost يحدد أن host يملك native entry-point orchestration وserialized application-command callback، ولا يملك simulation policy أو renderer internals.

يجب أن تكون العلاقة:
- AndroidApplication: lifecycle/app integration boundary.
- AndroidHost: native event pump وorchestration.
- AndroidLifecycle: canonical state projection/transition rules.
- AndroidInput: input event conversion.
- AndroidWindow: native window/surface abstraction.
- AndroidServices: OS capabilities.
- AndroidStorage: file/asset/document adapters.

لا تضف NDK `android_native_app_glue` ثانية. لا تنشئ `android_main` آخر. لا تنشئ Choreographer callback loop داخل كل adapter. GameActivity host يظل مصدر frame scheduling واحداً، وCoordinator يستهلك callbacks ولا ينشئ loop.

## 15. التكامل مع AndroidHostCoordinator

Coordinator الحالي يقبل IAndroidGameSession وIAndroidRendererHost وIAndroidAudioHost ويعالج LifecycleEvent، ويقدم OnWindowChanged وOnFrame. لكنه لا يملك Android threads أو callbacks.

التكامل المطلوب:
- AndroidApplication/Host يحول OS commands إلى events.
- AndroidLifecycle يتحقق من transition ويقدم state.
- AndroidWindow يوفر native window صالحاً وgeneration.
- Coordinator ينفذ orchestration بالترتيب.
- AndroidInput يرسل أحداثاً إلى Runtime input API فقط عندما تسمح state.
- AndroidServices يحدث focus/capabilities.
- AndroidStorage يوفر asset/save providers عند إنشاء Runtime.

لا تكرر lifecycle state machine في Host وApplication وCoordinator. اختر canonical owner وعرّف projection/forwarding صريحاً. إذا فشل renderer attach أو audio start، يجب أن تكون rollback semantics متسقة بين state model وresource state.

## 16. التكامل مع Level 6 Runtime وGameplay

Level 6 يستهلك platform-neutral events:
- application/session start-stop.
- input events.
- display/window metrics.
- focus/pause/resume.
- storage/asset provider interfaces.
- service capability snapshots.

يجب أن يبقى gameplay code قابلاً للبناء والاختبار خارج Android. استخدم fake adapters للاختبارات، ولا تربط game systems بـ JNI أو Android framework.

## 17. التكامل مع Level 5 Renderer

AndroidWindow يمرر window/surface lifecycle وmetrics فقط. Level 5:
- ينشئ backend.
- يملك GPU device/resources.
- ينشئ swapchain/EGL surface.
- يعالج resize/loss/recreate.
- يقدم frame diagnostics.

Lifecycle يمنع frame عند عدم وجود foreground surface. AndroidWindow يضمن window lifetime. لا تعتبر clear/present smoke test رسماً لمشهد 3D. يجب أن يكون اختبار renderer مستقلاً ويثبت mesh/material/texture/shader/scene submission.

## 18. التكامل مع Level 7 Audio

AndroidApplication/Lifecycle/Services قد تقدم focus/interruption/device state. Level 7 يملك audio engine/device/mixer/voices. يجب:
- pause/resume على lifecycle وفق policy.
- audio focus transient/permanent loss.
- ducking عند الحاجة.
- device route changes.
- stop/cleanup آمن.
- عدم تشغيل JNI أو I/O داخل real-time audio callback.

AndroidServices لا يعيد تنفيذ audio engine ولا يخلط vibration مع audio API.

## 19. التكامل مع Level 2 Exporter وAndroidApplicationTemplate

Level 2 يملك:
- AndroidApplicationTemplate.
- Manifest/Gradle/AGP/CMake project generation.
- toolchain/ABI selection.
- asset cooking/package manifest.
- native library staging والتحقق.
- APK/AAB packaging/signing.

المكونات الستة تقدم مصدر native adapters/contracts الذي يدمجه القالب أو يربطه كـ library. يجب أن يحدد exporter:
- أي adapters مطلوبة لكل feature profile.
- CMake target لكل adapter.
- source/include/library dependencies.
- Android permissions/manifest declarations الضرورية فقط.
- API/ABI compatibility.
- asset/storage manifest integration.
- version/hash لكل مكون.

لا تجعل AndroidApplication (Level 6) بديلاً عن AndroidApplicationTemplate (Level 2). الأول adapter runtime؛ الثاني مشروع Android قابل للبناء.

## 20. CMake/build architecture

يجب تحويل أهداف CMake من INTERFACE-only إلى targets تنفيذية فقط عندما توجد مصادر حقيقية واختبارات. مثال تنظيمي غير قابل للنسخ حرفياً قبل معرفة الملفات الفعلية:

```cmake
add_library(GPlatformAndroidLifecycle STATIC
    AndroidLifecycle/src/AndroidLifecycleAdapter.cpp)
target_link_libraries(GPlatformAndroidLifecycle PUBLIC GPlatformRuntimeContracts)

add_library(GPlatformAndroidInput STATIC
    AndroidInput/src/AndroidInputAdapter.cpp)
target_link_libraries(GPlatformAndroidInput PUBLIC GPlatformInputContracts)

add_library(GPlatformAndroidWindow STATIC
    AndroidWindow/src/AndroidWindowAdapter.cpp)
target_link_libraries(GPlatformAndroidWindow PUBLIC GPlatformRendererContracts)

add_library(GPlatformAndroidPlatformAdapters STATIC
    AndroidApplication/src/AndroidApplicationAdapter.cpp
    AndroidServices/src/AndroidServicesAdapter.cpp
    AndroidStorage/src/AndroidStorageAdapter.cpp)
target_link_libraries(GPlatformAndroidPlatformAdapters PUBLIC
    GPlatformAndroidLifecycle GPlatformAndroidInput GPlatformAndroidWindow)
```

هذا مثال معماري، وليس وصفاً لأهداف موجودة حالياً. لا تنشئ targets وهمية أو تربط ملفات غير موجودة. كل target يجب أن يعلن:
- include visibility.
- compile features/options.
- Android system libraries اللازمة فقط.
- dependencies وlink order.
- API/ABI version.
- platform guards.
- tests.

يجب أن تكون الوحدات قابلة لاختبار host-side حيث يمكن، مع فصل Android-specific compilation في targets مناسبة. لا تضع `android` أو `log` dependencies في pure contract libraries دون حاجة.

## 21. Threading وSynchronization

حدد affinity صريحاً:
- Android main/UI thread: Activity callbacks وبعض Android services.
- GameActivity event thread: app/input event processing وفق integration.
- Game thread: simulation/Runtime.
- Render thread: GPU operations إذا كان backend يستخدمه.
- Audio callback thread: real-time processing.
- Storage worker: blocking file/URI I/O.

لا تفترض أن كل callbacks تأتي على thread واحد دون مراجعة GameActivity contract. لا تنقل ANativeWindow أو JNI local refs عبر threads بلا ownership/global-ref policy. استخدم queues bounded وatomics/mutexes مناسبة؛ تجنب locks غير المحدودة في render/audio hot paths. عند shutdown أوقف producers أولاً ثم drain/cancel queues ثم destroy consumers.

## 22. Error model وRecovery

استخدم error taxonomy موحداً:
- unsupported API/device.
- permission denied/revoked.
- resource unavailable.
- stale surface/window generation.
- ABI/version mismatch.
- invalid URI/path.
- storage full/I/O failure.
- queue overflow.
- callback after destroy.
- native library/symbol load failure.
- initialization/rollback failure.

كل error يجب أن يحمل operation/context وdiagnostic ID، دون كشف مسارات حساسة أو بيانات المستخدم. حدد recoverable vs fatal. لا تحوّل كل الفشل إلى log warning ثم تواصل بحالة غير صالحة.

## 23. الأمن والخصوصية

- تحقق من intent/deep-link inputs وcontent URIs.
- لا تثق بمسارات أو أسماء ملفات يرسلها المشروع أو المستخدم.
- امنع path traversal وsymlink escape في file adapters.
- لا تسجل محتوى الملفات أو clipboard أو document URI tokens.
- أقل permissions ممكنة.
- لا تخزن credentials في app files أو logs.
- استخدم app-private storage افتراضياً.
- راعِ Android scoped storage وSAF.
- لا تسمح لخدمات غير مطلوبة بجمع network/device data.
- افحص native library loading وABI artifacts عبر manifest/hash.

## 24. الأداء والموثوقية

- input path منخفض الكمون ويحافظ على ترتيب الأحداث الحرجة.
- لا تنفذ I/O أو permission dialogs في frame callback.
- لا تعمل busy loop عندما لا توجد frames.
- قلل allocations في touch move/render callbacks.
- coalesce high-rate motion events دون إسقاط transitions.
- استخدم monotonic timestamps.
- اجعل storage asynchronous.
- تجنب polling للخدمات عندما يمكن استخدام callbacks.
- راقب frame time وinput queue depth وstorage latency وsurface recreation وservice failures.
- اختبر على أجهزة منخفضة الذاكرة ومعدلات refresh مختلفة وAPI levels ممثلة.

## 25. استراتيجية الاختبار

### Unit/host-side
- lifecycle state transition matrix.
- duplicate/out-of-order events.
- surface generation overflow/stale events.
- input ordering/pointer cancel/queue overflow.
- coordinate transforms.
- capability availability/permission mapping.
- storage path validation/atomic writes/schema migration.
- URI error handling عبر fake provider.
- window ownership state machine عبر fake native window.
- idempotent shutdown and rollback.

### Android instrumentation
- Activity start/resume/pause/stop/destroy.
- process recreation.
- configuration/orientation changes.
- focus loss/gain.
- GameActivity touch/mouse/keyboard/controller.
- content picker and persisted URI permission.
- scoped storage behavior.
- vibration/display/insets APIs.
- surface resize/recreate.
- memory pressure and background/foreground.

### Integration/device acceptance
- build APK/AAB لكل ABI مدعوم.
- install/launch على emulator وجهاز فعلي.
- إثبات Runtime initialization وentry scene load.
- إثبات input يغير game state.
- إثبات renderer يرسم مشهداً فعلياً.
- إثبات storage save/reload.
- إثبات services المطلوبة فقط.
- إثبات pause/resume/surface recovery.
- جمع Logcat/tombstone/Perfetto/artifact hashes.

لا تعتبر mock tests دليلاً على Android device integration. لا تعتبر build ناجحاً دليلاً على لعبة قابلة للعب.

## 26. مصفوفة القبول الإنتاجي

| Gate | معيار القبول | دليل مطلوب |
|---|---|---|
| A1 Application | Activity/native bootstrap/cleanup يعمل دون duplicate entry | instrumentation + logs |
| A2 Input | كل sources المدعومة تحفظ identity/order/cancel | input test report |
| A3 Lifecycle | transitions وrollback/recovery صحيحة | state matrix + device trace |
| A4 Services | capabilities/permissions/failures معلنة | permission/API test matrix |
| A5 Storage | private/save/assets/SAF تعمل مع interruption | read/write/recovery report |
| A6 Window | ownership/generation/resize/recreate سليمة | surface stress report |
| A7 Composition | لا duplicate loops/owners/callbacks | dependency graph + code review |
| A8 Runtime | session + package + entry scene تعمل | runtime evidence |
| A9 Renderer | scene rendering فعلي | frame capture/device evidence |
| A10 Audio | focus/lifecycle/output حسب profile | device audio evidence |
| A11 Packaging | APK/AAB يحتوي المكتبات والبيانات الصحيحة | package inspection + hashes |
| A12 Release | security/performance/symbols/reproducibility | release evidence bundle |

أي gate بحالة NOT RUN أو BLOCKED يعني أن الجاهزية غير مثبتة.

## 27. خطة التنفيذ المرحلية

1. **Inventory:** حصر كل callbacks وheaders وCMake targets والملفات الحالية ومستهلكيها.
2. **Ownership map:** اعتماد dependency graph ومنع التداخل بين الستة وAndroidHost.
3. **Contracts:** توحيد result/capability/handle/timestamp/version conventions.
4. **Lifecycle foundation:** إكمال adapter حول state model الحالي وربطه بـ Coordinator.
5. **Application/Host:** توصيل GameActivity callbacks وnative bootstrap مرة واحدة.
6. **Window:** تنفيذ native window ownership/generation/resize contract مع Level 5.
7. **Input:** تنفيذ event conversion والqueue والcoordinate transforms مع Level 6 Input.
8. **Storage:** تنفيذ app-private/asset/SAF providers وربط Level 2 manifests.
9. **Services:** تنفيذ الخدمات المطلوبة فقط مع permission broker/capability registry.
10. **Build integration:** targets حقيقية في CMake وربطها بقالب Level 2.
11. **Tests:** host-side + instrumentation + ABI/device matrix.
12. **Hardening:** recovery/performance/privacy/release evidence.

كل مرحلة يجب أن تنتج implementation وtests وتقريراً عن الأدلة. لا تغلق مرحلة بإضافة README فقط.

## 28. Definition of Done

لا تعتبر المكونات الستة إنتاجية إلا عندما:
- لكل مكون source implementation واختبارات وAPI ownership موثق.
- لا يوجد تكرار AndroidHost/GameActivity glue أو frame loop.
- Android framework types لا تتسرب إلى gameplay/domain.
- Lifecycle state وresource state متزامنتان مع rollback واضح.
- Input يحافظ على pointer/device/timestamp/order/cancel semantics.
- Services capability/permission aware.
- Storage يحترم scoped storage وcontent URI وatomic save.
- Window/native handle lifetime صحيح مع surface recreation.
- Level 2 exporter يبني ويعبئ كل target/artifact المطلوب لكل ABI.
- Runtime/Renderer/Audio تتكامل عبر العقود العامة.
- APK/AAB يثبت ويشغل لعبة فعلية على جهاز Android.
- توجد أدلة قابلة لإعادة الإنتاج لكل gate.

## 29. الملفات الحالية ذات الصلة داخل المستودع

- `Levels/Level_6_Game_Runtime_and_Execution/AndroidGameRuntime/AndroidApplication/README.md`
- `Levels/Level_6_Game_Runtime_and_Execution/AndroidGameRuntime/AndroidInput/README.md`
- `Levels/Level_6_Game_Runtime_and_Execution/AndroidGameRuntime/AndroidLifecycle/README.md`
- `Levels/Level_6_Game_Runtime_and_Execution/AndroidGameRuntime/AndroidServices/README.md`
- `Levels/Level_6_Game_Runtime_and_Execution/AndroidGameRuntime/AndroidStorage/README.md`
- `Levels/Level_6_Game_Runtime_and_Execution/AndroidGameRuntime/AndroidWindow/README.md`
- `Levels/Level_6_Game_Runtime_and_Execution/AndroidGameRuntime/AndroidHost/README.md`
- `Levels/Level_6_Game_Runtime_and_Execution/AndroidGameRuntime/include/GPlatform/Runtime/Android/AndroidLifecycleState.hpp`
- `Levels/Level_6_Game_Runtime_and_Execution/AndroidGameRuntime/include/GPlatform/Runtime/Android/AndroidHostCoordinator.hpp`
- `Levels/Level_6_Game_Runtime_and_Execution/AndroidGameRuntime/Tests/AndroidLifecycleStateTests.cpp`
- `Levels/Level_6_Game_Runtime_and_Execution/AndroidGameRuntime/Tests/AndroidHostCoordinatorTests.cpp`
- `Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Templates/AndroidApplicationTemplate/app/src/main/cpp/GameActivityHost.cpp`
- `Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Templates/AndroidApplicationTemplate/app/src/main/cpp/CMakeLists.txt`
- `32_Android_Runtime_Platform_Adapters_Application_Input_Lifecycle_Services_Storage_Window_Production_Guide.md`

## 30. مراجع Android الرسمية

- Android Activity lifecycle: https://developer.android.com/guide/components/activities/activity-lifecycle
- GameActivity: https://developer.android.com/games/agdk/game-activity
- Android input events: https://developer.android.com/develop/ui/views/touch-and-input
- Native window API: https://developer.android.com/ndk/reference/group/a-native-window
- Android storage access framework: https://developer.android.com/guide/topics/providers/document-provider
- App-specific storage: https://developer.android.com/training/data-storage/app-specific
- Android permissions: https://developer.android.com/guide/topics/permissions/overview
- Android display cutouts/insets: https://developer.android.com/develop/ui/views/layout/display-cutout

---

**الخلاصة:** المكونات الستة هي adapters متخصصة داخل Level 6، وليست ستة أنظمة مستقلة عن بعضها. AndroidApplication/Host يستقبلان أحداث النظام، AndroidLifecycle يضبط الحالة، AndroidInput يترجم المدخلات، AndroidWindow يضبط عمر النافذة، AndroidServices يقدم قدرات النظام، وAndroidStorage يربط التخزين والأصول. Level 2 يبني ويعبئ التطبيق، Level 5 يملك الرسوميات، Level 6 يملك الجلسة، وLevel 7 يملك الصوت. معيار النجاح هو تكامل قابل للاختبار على جهاز Android، لا مجرد وجود المجلدات.
