# دليل تأسيس Runtime لعبة Android مكتمل وربطه بمنصة GPlatform

> **نوع الوثيقة:** عقد معماري وتنفيذي ومعيار قبول إنتاجي  
> **النطاق:** Android Native Runtime داخل لعبة GPlatform، وليس تطبيق Android Studio نفسه  
> **المستويات المعنية:** Level 1 وLevel 2 وLevel 5 وLevel 6 وLevel 7 وLevel 10  
> **الحالة:** مواصفة الهدف والتنفيذ المطلوب؛ لا تعني أن Runtime مكتمل أو أن اختبارات الجهاز قد نجحت.

---

## 1. الغرض والحكم التنفيذي

هذه الوثيقة تحدد بالتفصيل ما الذي يجب بناؤه حتى تتحول منصة Android من مشروع يفتح Activity ويحمّل مكتبات native ويعرض clear frame إلى منصة تشغّل لعبة GPlatform فعلية: تفتح المشروع والمشهد الابتدائي، تحمّل الأصول والاعتماديات، تنشئ جلسة لعب واحدة، تعالج الإدخال، تحدّث المحاكاة، ترسم المشهد عبر GPU، تشغّل الصوت، تتعامل مع lifecycle وتغيّر surface وفقد الجهاز، ثم تحفظ الحالة وتغلق بأمان.

**Runtime اللعبة ليس ملفاً واحداً باسم `libgplatform_runtime.so`.** إنه مجموعة مكونات مترابطة وعقود ABI وعمليات تهيئة وإدارة موارد واختبارات. المكتبة المشتركة هي نقطة الدخول/التجميع الأصلية لهذه المجموعة، وليست بديلاً عن المحرك أو renderer أو نظام الأصول.

### 1.1 الحالة الحالية التي يجب عدم تجاوزها

استناداً إلى ملفات المستودع التي تمت مراجعتها:

- Level 6 يحتوي `AndroidLifecycleState` و`AndroidHostCoordinator` وواجهات تجريدية للجلسة والعارض والصوت، لكنه يعرّف حالياً أهداف CMake من نوع `INTERFACE` ولا يبني Runtime shared library ملموسة.
- GameActivity host في Android template يحمّل أسماء مكتبات runtime/renderer/audio ويتعامل مع lifecycle وChoreographer وAsset API، لكن وجود التحميل الديناميكي أو نجاحه لا يثبت أن GameSession أو scene loader موصولان.
- Level 5 يملك Android surface/swapchain ومسار clear/present وواجهات C ABI وأجزاء shader/resource، لكن clear/present ليسا مشهداً ثلاثي الأبعاد ولا render graph مكتملاً.
- Level 7 يملك AudioEngine وAndroid device adapter وC ABI، لكن يجب إثبات تحميل محتوى الصوت وتشغيله من جلسة اللعبة وربطه بأوامر اللعبة.
- Level 2 يملك export/runtime manifest وأصولاً وملفات محتوى وخرائط مكتبات وshader artifacts؛ يجب أن يستهلكها Runtime ويتحقق منها فعلياً، لا أن يكتفي بوجودها داخل APK.
- اختبارات Level 6 الحالية تثبت سلوك coordinator بعقود mock/host، ولا تثبت وحدها عمل Runtime على Android.

لذلك لا يجوز وصف الوضع الحالي بأنه Runtime لعبة مكتمل، ولا ضبط `playableRuntimeReady=true` قبل اجتياز بوابات القبول في هذه الوثيقة.

## 2. تعريف Runtime المكتمل وحدود المسؤولية

يتكون Runtime Android من الطبقات التالية:

1. **Android Host:** GameActivity، native entry point، event pump، frame callback، window وinput callbacks.
2. **Runtime Core:** lifecycle/session state، project context، service registry، frame orchestration، error handling.
3. **Project & Content Runtime:** قراءة runtime manifest، mount للأصول، dependency resolution، scene/project/timeline deserialization.
4. **Game Session:** إنشاء العالم/المشهد، entity/component systems، simulation/update، time-step، game state.
5. **Rendering Runtime:** scene extraction، render graph، camera، mesh/material/texture، GPU resources، shaders، command submission، present.
6. **Audio Runtime:** AudioEngine، bank/clip loading، buses/voices، spatial parameters، focus/interruption/recovery.
7. **Input Runtime:** touch/mouse/keyboard/gamepad، mapping، coordinate transforms، event queue، focus policy.
8. **Platform Services:** clock، filesystem/asset provider، logging، diagnostics، memory budget، threading، Android configuration.
9. **Packaging & ABI:** المكتبات لكل ABI، manifest، assets، shaders، native dependencies، symbols، signing/build metadata.

يجب أن تكون ملكية كل مورد واضحة: من ينشئه، من يملكه، من يحتفظ بمرجع إليه، من يحرره، وعلى أي thread يسمح باستخدامه.

### 2.1 توزيع الملكية بين مستويات GPlatform

| المستوى | الملكية التنفيذية | ما يقدمه إلى Android Runtime |
|---|---|---|
| Level 1 Foundation | JobSystem، primitives، containers، logging/base utilities بحسب الوحدات القائمة | خدمات الأساس والمهام دون اعتماد Android داخل الوحدات المحايدة |
| Level 2 Project & Asset | project documents، scene/timeline، asset cooking، dependency closure، Android export، runtime manifest | بيانات اللعبة والأصول وواجهات القراءة والتحقق وخرائط artifacts |
| Level 5 Rendering | renderer، GPU resources، Vulkan/GLES، shader ABI، surface integration | واجهة renderer مستقرة وعمليات attach/resize/render/detach/recover |
| Level 6 Runtime | GameSession، lifecycle، frame orchestration، input routing، project boot/shutdown | المكتبة الأساسية `libgplatform_runtime.so` وعقد runtime ABI |
| Level 7 Audio | AudioEngine، device lifecycle، content/playback integration | خدمة صوت موحدة تستخدم backend الجهاز الحالي |
| Level 10 Editor/Studio | export settings، toolchain readiness، generate/build/open، logs/reports | واجهة تدير عملية التصدير ولا تنقل منطق اللعبة إلى IDE |

لا يجوز أن يصبح Level 6 مالكاً لنسخة ثانية من أنظمة Level 2 أو Level 5 أو Level 7. دوره تنسيقها وإدارة دورة حياة الجلسة وربطها.

## 3. المعمارية المستهدفة من التصدير إلى أول إطار لعب

```text
GPlatform Project / Editor (Level 10)
          |
          | Export profile + selected scene
          v
Android Exporter (Level 2)
          |-- validate project / scene / dependency closure
          |-- cook assets + hash every artifact
          |-- compile shaders for selected backends
          |-- build native libraries for each ABI
          |-- generate runtime manifest + Gradle project
          v
Generated Android Project
          |-- GameActivity host
          |-- libgplatform_runtime.so
          |-- libgplatform_renderer.so
          |-- libgplatform_audio.so
          |-- assets / scenes / shaders / metadata
          v
Android OS
          |
          v
GameActivity native entry
          |-- load and validate runtime ABI
          |-- create platform services
          |-- mount content
          |-- create Runtime + GameSession
          |-- attach renderer to ANativeWindow
          |-- start audio and input routing
          v
Frame Scheduler (single owner)
          |-- collect input
          |-- advance fixed/variable simulation
          |-- extract render scene
          |-- submit GPU work
          |-- mix/play audio through Level 7
          v
Visible playable game scene
```

### 3.1 قاعدة الترتيب

يجب ألا يبدأ تحميل المشهد قبل التحقق من توافق runtime API وmanifest وABI ووجود الملفات الأساسية. ويجب ألا يبدأ تقديم الإطارات قبل تحقق الشروط التالية معاً:

- Runtime مهيأ بنجاح.
- GameSession موجودة وفي حالة تسمح بالتحديث.
- Activity في حالة resumed.
- Surface صالحة ومتصلة بالـ renderer.
- renderer في حالة Ready وليس Recovering/DeviceLost.
- لا يوجد shutdown جارٍ.

## 4. عقد المكتبة الأصلية Runtime ABI

### 4.1 المكتبة ومكانها

يجب أن ينتج Level 6 target حقيقياً باسم واضح مثل `GPlatformAndroidRuntime` ينتج:

- `libgplatform_runtime.so` لكل ABI مدعوم.
- public headers لعقد C ABI.
- versioned runtime API descriptor.
- symbols map / debug symbols.
- تقرير build يربط الملف بـ source revision وtoolchain lock وABI وhash.

لا تستخدم C++ classes أو STL types أو exceptions أو ownership مبهم عبر حدود المكتبات. اجعل الواجهة الخارجية C ABI، واستخدم `struct_size` و`abi_version` في كل struct قابل للتوسع.

### 4.2 وظائف ABI المطلوبة

يجب أن يغطي العقد، كحد أدنى، الوظائف المنطقية التالية (الأسماء النهائية تتبع نمط التسمية المعتمد في headers الحالية):

| المجموعة | الوظيفة المطلوبة |
|---|---|
| ABI discovery | إرجاع ABI version وruntime build identity وfeature flags |
| Runtime creation | إنشاء runtime instance من host services وconfiguration |
| Project boot | تهيئة runtime من manifest وasset provider وتحديد entry scene |
| Session control | start/pause/resume/stop/destroy للجلسة |
| Surface | attach/detach/resize مع generation token |
| Input | submit input event أو batch مع timestamp وcoordinate space |
| Frame | advance simulation ثم render/extract وفق frame token وdelta |
| Audio | تمرير أوامر اللعبة إلى Level 7 من خلال adapter داخلي، لا إنشاء mixer ثانٍ |
| Diagnostics | قراءة error state وstructured diagnostics وcounters |
| Shutdown | إيقاف آمن idempotent وتحرير الموارد بالترتيب الصحيح |

### 4.3 قواعد ABI والأمان

- كل struct يبدأ بـ `struct_size` و`abi_version` حيث يلزم.
- لا تمرر `std::string` أو `std::vector` أو C++ virtual interface عبر ABI.
- كل pointer له lifetime موثق، ولا يحتفظ Runtime بمؤشر host مؤقت بعد انتهاء callback.
- كل handle opaque ولا يعاد استخدامه بعد destroy.
- كل دالة تعيد status code محدداً، مع diagnostic قابل للقراءة دون رمي exception عبر C ABI.
- ارفض ABI version غير المدعوم وstruct أصغر من الحد المطلوب.
- أضف اختبارات توافق بين host headers والمكتبة المبنية، واختبارات negative للـ invalid handles وversion mismatch.
- لا تستخدم `dlopen` كبديل عن وجود المكتبة في package manifest؛ يجب التحقق من artifact وhash قبل التحميل، ثم التحقق من الرموز المطلوبة بعد التحميل.

## 5. مكونات Level 6 التي يجب تنفيذها

### 5.1 Runtime instance وGameSession

أنشئ كائناً مركزياً مسؤولاً عن عمر Runtime، لكن افصل عمر المكتبة عن عمر جلسة اللعبة:

- Runtime instance: يعيش من boot إلى shutdown.
- Project context: يحتفظ بوثائق المشروع وasset database وloaded content.
- GameSession: تمثل جلسة لعب واحدة؛ يمكن أن تتوقف مؤقتاً وتستأنف دون إعادة إنشاء العالم من الصفر ما لم تتطلب سياسة اللعبة ذلك.
- Scene instance: المشهد الجاري، مع عمليات load/unload/transition صريحة.
- Frame scheduler: مصدر واحد لاستدعاءات frame؛ لا تنشئ حلقة مستقلة داخل Runtime إذا كان GameActivity host يملك Choreographer.

يجب أن تمنع state machine الحالات غير القانونية مثل frame قبل boot، أو تحميل مشهد بعد shutdown، أو استخدام surface generation قديمة.

### 5.2 ربط AndroidHostCoordinator

العقد الحالي `AndroidHostCoordinator` نقطة بداية جيدة لتنسيق lifecycle بين session وrenderer وaudio. لكنه لا يصبح Runtime ملموساً بمجرد وجوده. المطلوب:

1. تنفيذ `IAndroidGameSession` بواسطة adapter حقيقي يربط CoreEngineRuntime وProject/Scene systems.
2. تنفيذ `IAndroidRendererHost` بواسطة adapter إلى Level 5 C ABI.
3. تنفيذ `IAndroidAudioHost` بواسطة adapter إلى Level 7 C ABI/AudioEngine.
4. إنشاء coordinator واحد داخل Runtime host composition root.
5. توصيل callbacks الفعلية من GameActivity إليه، وعدم الاحتفاظ بمنطق lifecycle مكرر داخل host.
6. إضافة اختبارات adapter لكل نتيجة فشل من المكتبات الثلاث.
7. تعريف سياسة rollback: إذا فشل renderer attach أو audio start أو scene load، يعاد النظام إلى حالة معلومة ولا يترك جزئياً initialized.

### 5.3 إدارة الأخطاء

استخدم تصنيفاً ثابتاً للأخطاء، على سبيل المثال:

- configuration/manifest invalid
- runtime ABI mismatch
- missing native dependency
- asset missing/corrupt/hash mismatch
- unsupported renderer capability
- shader ABI mismatch
- surface lost/recreated
- GPU device lost
- audio device unavailable/recovery failed
- scene deserialize failure
- out-of-memory
- internal invariant violation

كل خطأ يجب أن يحمل subsystem، stage، stable code، severity، recoverability، artifact/asset ID إن وجد، وdiagnostic مختصراً. لا تكتفِ برسالة عامة أو `false` بلا سجل.

## 6. Lifecycle وSurface وFrame Scheduling

### 6.1 دورة الحياة

استخدم انتقالات صريحة ومختبرة:

| حدث Android | استجابة Runtime المطلوبة |
|---|---|
| Start | تجهيز موارد foreground غير المرتبطة بالنافذة عند الحاجة |
| Resume | استئناف الجلسة والصوت وفق حالة focus؛ إعادة جدولة frame callback |
| Pause | إيقاف تحديث gameplay/render مؤقتاً، إيقاف/تخفيف الصوت وفق policy، حفظ state الضروري |
| Stop | تحرير موارد foreground المؤقتة وتقليل العمل بالخلفية |
| Focus gained/lost | إرسال focus مستقل إلى input/audio؛ لا تخلط focus مع pause |
| Surface created | إنشاء/ربط swapchain أو EGL surface باستخدام generation جديدة |
| Surface changed | تحديث viewport/projection وswapchain extent |
| Surface destroyed | detach قبل زوال النافذة، وإيقاف تقديم الإطارات |
| Destroy | shutdown نهائي idempotent وترتيب تحرير كامل |

لا تفترض أن Surface تعيش بقدر Activity. قد تتغير النافذة بينما تبقى جلسة اللعبة نفسها. يجب الاحتفاظ بمرجع ANativeWindow فقط وفق قواعد Android، وإسقاط المراجع عند detach.

### 6.2 ملكية الإطارات

- GameActivity/Choreographer هو scheduler الوحيد في Android host.
- callback يستدعي Runtime frame API؛ لا تنشئ busy loop ولا thread render إضافياً دون تصميم صريح.
- افصل simulation time عن wall-clock؛ استخدم fixed timestep عند حاجة اللعبة إلى determinism، مع accumulator وحد أقصى لعدد خطوات catch-up.
- ضع سقفاً للـ delta بعد background stall ولا تمرر delta ضخماً إلى الفيزياء.
- لا تقبل delta غير finite أو سالبة أو صفرية إذا كانت دلالة API تمنعها.
- frame token متزايد لتشخيص التكرار/الترتيب.
- عند pause أو surface loss يجب إلغاء callback أو جعله no-op وفق حالة موثقة.
- لا تنفذ file I/O أو asset decode ثقيل أو shader compile على UI thread.

### 6.3 تعدد الخيوط

حدد نموذج threading صريحاً:

| Thread | المسؤوليات | ممنوع |
|---|---|---|
| Android/UI thread | callbacks وواجهة Activity والتغييرات التي تتطلب Android UI | تحميل أصول ثقيل أو انتظار GPU/audio |
| Game thread | input consume وsimulation وscene state | عمليات Android UI مباشرة |
| Render thread (إن وجد) | GPU submission وresource synchronization | تعديل scene state بلا snapshot/ownership |
| Asset workers | read/decompress/decode/deserialize | تغيير GPU objects مباشرة دون upload queue |
| Audio callback/device thread | real-time audio processing | allocations وlocks غير محدودة وI/O وlogging ثقيل |

لا تضف Render thread ثانياً لمجرد أنه شائع في محركات أخرى. ابدأ بنموذج واضح متوافق مع renderer الحالي، ثم أضف threading عندما توجد مزايا مقاسة واختبارات synchronization.

## 7. ربط Level 2: Project وRuntime Manifest وAssets

### 7.1 manifest هو عقد boot

يجب أن يقرأ Runtime الملف `gplatform-runtime-manifest.json` ويطبّق schema validation والتحقق الدلالي. وجود JSON صالح شكلياً لا يكفي. تحقق من:

- schema version وruntime API version.
- project ID/version وentrySceneId.
- applicationId وABI list.
- renderer backend والقدرات المطلوبة.
- native libraries حسب ABI مع role وownerLevel وpath وsize وSHA-256.
- dependency closure للأصول.
- content documents للمشروع والمشاهد وtimelines.
- shader artifacts وbackend/target/interface contract.
- توافق جميع المسارات مع package namespace وعدم وجود traversal أو absolute path.
- وجود كل artifact فعلياً ومطابقة حجمه وhash قبل استخدامه.

يجب أن تكون نتيجة التحقق structured report تتضمن كل check وحالته، لا boolean فقط.

### 7.2 Asset Provider

استعمل Android Asset Provider المملوك لـ Level 2 كواجهة موحدة لفتح وقراءة/seek/close. لا تنشئ filesystem abstraction مكررة داخل Level 6.

المطلوب:

1. mount package assets عند boot.
2. تحويل asset ID إلى packaged path من manifest/database.
3. التحقق من الحجم والhash حسب سياسة integrity.
4. دعم القراءة المتدفقة للأصول الكبيرة دون تحميل كل شيء إلى RAM.
5. cache محدود الحجم مع eviction policy وpinning للأصول المستخدمة.
6. إرجاع أخطاء مميزة للـ not-found وcorrupt وpermission وI/O.
7. إلغاء/إنهاء عمليات التحميل بأمان عند scene unload أو shutdown.
8. عدم افتراض أن Android content URI مسار ملف؛ SAF يحتاج ContentResolver وpersisted URI permissions ضمن خدمة منفصلة.

### 7.3 Scene loading

عملية تحميل المشهد يجب أن تكون pipeline محددة:

1. resolve entrySceneId إلى scene document.
2. deserialize وفق schema/version.
3. resolve entity/component references.
4. resolve asset dependencies بصورة transitive.
5. تحقق من component/system versions.
6. تحميل CPU-side data بالتوازي حيث يمكن.
7. إنشاء GPU resources عبر renderer upload interface.
8. تجهيز audio resources عبر Level 7.
9. commit scene atomically عندما تصبح كل الموارد الإلزامية Ready.
10. عند الفشل rollback وتحرير كل الموارد الجزئية وإظهار تقرير.

لا تعرض مشهداً نصف محمّل على أنه جاهز. ويمكن دعم placeholders اختيارية فقط إذا كان manifest يعلنها كـ optional policy.

### 7.4 Streaming وMemory

- حدد budgets مستقلة للـ CPU assets وGPU resources وaudio.
- اجعل cache policy واعية بالذاكرة المنخفضة.
- لا تخزن نسخاً غير لازمة من texture data وdecoded images.
- استخدم asynchronous loading مع cancellation tokens.
- سجّل peak memory وresident bytes وcache hit/miss وload latency.
- اختبر asset corruption وانقطاع/فشل القراءة والضغط غير المتوقع.

## 8. ربط Level 5: Renderer حقيقي وليس Clear Frame

### 8.1 ما الذي يعنيه Renderer إنتاجي؟

يجب أن يمر المسار من scene إلى pixels:

`Scene -> Render Extraction -> Render Graph -> GPU Resources -> Pipeline/Descriptors -> Draw Submission -> Present`

لا يكفي إنشاء Vulkan instance أو swapchain أو تنفيذ clear. المطلوب أن يستهلك renderer بيانات scene فعلية ويعرض meshes/materials/textures/camera/lights ضمن render passes.

### 8.2 واجهة Runtime/Renderer

يجب أن يقدم Level 5 واجهة مستقرة تشمل:

- initialize backend واختيار Vulkan أو GLES وفق capabilities/policy.
- attach/detach/resize surface مع surface generation.
- create/destroy GPU resource handles.
- upload mesh/texture/material data.
- create pipeline من shader artifacts مع ABI/reflection validation.
- update camera and per-object data.
- render scene snapshot أو render packet.
- submit/present مع synchronization.
- readback/diagnostics في وضع الاختبار فقط.
- recover من surface out-of-date/suboptimal وdevice loss وفق سياسة واضحة.
- report selected API/device/vendor/driver/features/memory.

### 8.3 Vulkan وOpenGL ES

- Vulkan هو backend مستقل، وGLES fallback مستقل؛ لا تجعل اختيار fallback يخفي فشل Vulkan إذا كانت اللعبة أعلنت Vulkan كمتطلب إلزامي.
- اختبر capabilities قبل اختيار shader variant.
- طابق SPIR-V target environment مع Vulkan version المدعومة.
- طابق GLES shader language/version مع سياق EGL الفعلي.
- لا تستخدم shader source-policy validation كدليل أن shader compiled/runtime-valid.
- تحقق من reflection وdescriptor bindings وvertex inputs وpush constants/uniform layouts مقابل engine shader ABI.
- عند تغير surface أعد إنشاء swapchain-dependent resources فقط، ولا تعِد تحميل كل project content.
- عند device loss أعد بناء GPU resources من CPU-side asset cache أو أوقف اللعبة برسالة واضحة إذا recovery غير مدعوم.

### 8.4 قبول الرسم

يجب أن يتضمن اختبار renderer مشهداً معيارياً فيه على الأقل:

- camera projection/view.
- عدة meshes مع transforms.
- materials مختلفة.
- textures مع sampling.
- depth test/write.
- alpha/blending حيث يدعمها العقد.
- shader variants.
- resize/rotation.
- scene transition أو resource release.

يجب حفظ screenshot/reference image وGPU/API/device metadata وshader hashes. لا تقبل عبارة “3D ready” دون صورة وبيانات تشغيل فعلية على Android.

## 9. ربط Level 7: Audio Runtime

Level 7 هو مالك الصوت الوحيد. لا تنشئ mixer أو output device ثانياً في Level 6.

المطلوب من Runtime:

- boot audio service بعد تهيئة configuration وcontent.
- تحميل clips/banks من Asset Provider عبر عقد Level 7.
- ربط gameplay events بأوامر audio (play/stop/pause/parameters).
- دعم volume buses وvoice limits وpriority وspatial data حسب قدرات AudioEngine.
- فصل application pause عن window focus؛ يجب ألا يستأنف الصوت حتى تزول كل أسباب interruption.
- إدارة audio device removal/recovery ومراقبة recovery counters.
- تفريغ الموارد الصوتية عند scene unload/shutdown.

يجب أن تكون audio callback real-time safe: لا allocation ولا blocking I/O ولا locks غير محدودة ولا logging كثيف. اختبر الصوت على جهاز حقيقي، وقس underruns وlatency وformat وrecovery. وجود `libgplatform_audio.so` لا يثبت أن اللعبة تشغّل أصوات المشهد.

## 10. Input Runtime

يجب أن ينشئ Level 6 Input Router يترجم Android input إلى أحداث GPlatform موحدة:

- Touch: pointer down/move/up/cancel، multi-touch، pressure/size إذا توفر.
- Keyboard: key down/up وrepeat وtext input عند الحاجة.
- Mouse: position/buttons/scroll.
- Game controller: buttons/axes/device connect/disconnect عند دعم GameController.
- Motion/orientation: لا تضفها إلا إذا كانت ميزة لعبة فعلية ومختبرة.

العقد يجب أن يتضمن timestamp monotonic، device ID، pointer ID، action، coordinates، normalized coordinates، modifiers، axis values وflags. حدد coordinate space ومتى تطبق rotation/insets/density transform.

قواعد أساسية:

- لا تقبل gameplay input عندما لا تكون النافذة focused أو اللعبة paused.
- لا تفقد pointer cancel عند انتقال التطبيق إلى الخلفية.
- لا تعالج event نفسه مرتين في host وruntime.
- لا تخلط Android key codes مع game actions داخل game logic؛ استخدم mapping layer.
- اختبر touch multi-pointer وrotation وfocus loss وcontroller disconnect.

## 11. Runtime boot وshutdown: تسلسل تنفيذي

### 11.1 Boot

1. إنشاء diagnostics/logger بحدود آمنة.
2. التحقق من host ABI وruntime library version.
3. قراءة manifest والتحقق من schema والدلالات والـ hashes.
4. التحقق من ABI والـ native dependency closure.
5. إنشاء platform services وAsset Provider.
6. إنشاء renderer service دون attach قبل surface availability.
7. إنشاء AudioEngine adapter وفق policy.
8. إنشاء project context وdeserialize project metadata.
9. تحميل entry scene وdependencies المطلوبة.
10. إنشاء GameSession وربط systems.
11. عند توفر surface، attach renderer وإنشاء swapchain.
12. تفعيل input routing.
13. Resume session/audio وفق lifecycle state.
14. جدولة أول frame عبر Choreographer.
15. إعلان `playableRuntimeReady` فقط بعد أول frame ناجح يحتوي scene draw حقيقياً، وليس clear.

### 11.2 Shutdown

1. منع استقبال frame/input جديد.
2. إلغاء frame callbacks والمهام التي يمكن إلغاؤها.
3. إيقاف session وscene systems.
4. إيقاف audio playback ثم device.
5. detach renderer عن surface الحالية.
6. تحرير GPU resources وscene resources بالترتيب العكسي.
7. unmount content وإغلاق handles.
8. تحرير host callbacks/services.
9. destroy runtime instance.
10. إصدار final diagnostics/report.

يجب أن يكون shutdown idempotent، وألا ينتظر إلى الأبد worker أو audio callback. لا تحرر موارد GPU من thread غير مسموح به في backend.

## 12. CMake وGradle وPackaging

### 12.1 CMake

حوّل Level 6 من واجهات INTERFACE فقط إلى targets تنفيذية فعلية. الهيكل المنطقي المتوقع:

- core runtime implementation target.
- Android platform adapter target.
- C ABI export target.
- GameSession/Project/Scene integration target.
- host-independent unit tests.
- Android shared library target `gplatform_runtime`.

لا تضع جميع ملفات Level 2/5/7 داخل target ضخم. اربط عبر public interfaces واضحة، واحتفظ بالاعتماديات الخاصة داخل owner level.

يجب أن يفشل configure/build إذا كانت dependency أو source أو ABI contract ناقصة، ولا ينشئ stub library أو dummy symbols بغرض اجتياز packaging.

### 12.2 Gradle وGameActivity

- GameActivity تبقى Android host.
- اسم المكتبة في `System.loadLibrary` وManifest metadata وCMake output يجب أن يتطابق.
- Prefab/GameActivity native glue يجب أن يستخدم من dependency الصحيحة، دون خلطه مع NDK native_app_glue.
- Gradle يضم المكتبات الصحيحة لكل ABI داخل `lib/<abi>/`.
- يتحقق package verifier من المكتبات والـ manifest والـ assets والـ shaders.
- Gradle Wrapper يجب أن يكون كاملاً ومثبت الإصدار حتى يعاد البناء من بيئة نظيفة دون Gradle عالمي.
- لا تضع SDK/NDK/JDK أو absolute machine paths أو secrets في Git.

### 12.3 ABIs و16 KB pages

لكل ABI معلن:

- بناء runtime/renderer/audio وأي native dependencies.
- تحقق ELF architecture وneeded libraries وsymbol exports.
- تحقق من وجود كل المكتبات التي يذكرها runtime manifest.
- تحقق من 16 KB page-size compatibility لكل ELF dependency.
- تحقق من APK/AAB النهائي بعد packaging.
- اختبار install/launch على جهاز أو emulator مناسب، مع الاحتفاظ بدليل.
- لا تعتبر نجاح ABI واحد إثباتاً للـ ABI الآخر.

لا تعلن ABI في manifest إذا لم تنتج المكتبات التابعة له ولم تختبرها.

## 13. الأمان والثبات

- لا تثق بملفات manifest أو asset metadata قبل التحقق.
- ارفض path traversal وabsolute paths وsymlink escapes في أي unpack/staging.
- افحص الحجم قبل allocation/decompression، وضع حدوداً للـ asset dimensions وarchive expansion.
- تحقق من hashes للملفات التنفيذية وshader artifacts وcritical content.
- لا تنفذ scripts أو native code من project assets.
- لا تسجل secrets أو tokens أو signing material.
- لا تمنح صلاحيات Android لا تحتاجها اللعبة.
- تعامل مع malformed scene documents وshader reflection وinput payloads كمدخلات غير موثوقة.
- استخدم bounded queues وbackpressure للـ input/audio/asset jobs.
- تجنب use-after-free للـ ANativeWindow وGPU handles وasset handles.
- اجعل كل service state machine قابلة للاختبار، وكل failure path له cleanup.

## 14. الأداء والجودة الإنتاجية

حدد أهدافاً قابلة للقياس حسب فئة الجهاز، ولا تضع أرقاماً تسويقية عامة بلا قياس. يجب أن تقيس التقارير:

- CPU frame time وp50/p95/p99.
- GPU frame time وpresent wait.
- missed frames وframe pacing.
- memory resident/peak وGPU memory.
- asset loading latency/cache hit.
- audio underruns/recovery.
- thermal state وsustained performance.
- battery/power indicators حيث تتوفر أدوات القياس.

يجب اختبار low/mid/high device classes، Android versions، GPU vendors، orientation، background/resume، memory pressure، storage pressure وlong sessions. لا تستخدم نتيجة Emulator وحدها كدليل أداء أجهزة فعلية.

## 15. الاختبارات المطلوبة

### 15.1 Unit tests (host-independent)

- lifecycle state transitions وكل الحالات غير القانونية.
- coordinator session/renderer/audio adapters.
- boot/shutdown rollback.
- manifest semantic validation وhash/path validation.
- scene deserialization وdependency resolution.
- input mapping وcoordinate transforms.
- fixed timestep وdelta clamping.
- asset cache eviction/cancellation.
- error propagation وdiagnostic stability.

### 15.2 Integration tests

- runtime C ABI create/destroy وversion mismatch.
- تحميل project/entry scene من packaged assets.
- native library dependency closure لكل ABI.
- renderer shader reflection وmesh/material/texture upload.
- scene render ثم resize ثم scene transition.
- audio event من gameplay إلى output.
- input event من GameActivity إلى game action.
- lifecycle pause/resume مع بقاء session واحدة.
- surface destroy/recreate مع generation جديدة.
- failure injection: missing asset، bad hash، shader mismatch، audio unavailable، renderer failure، OOM.

### 15.3 Android device acceptance

على Emulator وعلى أجهزة فعلية ممثلة:

1. install APK.
2. launch Activity.
3. التحقق من تحميل runtime ABI الصحيح.
4. التحقق من project manifest وentry scene.
5. ظهور مشهد 3D معروف، لا شاشة clear فقط.
6. تنفيذ input يغير حالة اللعبة أو المشهد.
7. تشغيل صوت مرتبط بحدث gameplay.
8. background/foreground وfocus transitions.
9. rotation/resize/surface recreation.
10. memory pressure وasset failure behavior.
11. إغلاق التطبيق دون crash/leak ظاهر.
12. جمع Logcat وtombstone وruntime report وscreenshot وdevice metadata.

### 15.4 الأدلة التي تحفظ مع كل إصدار

- source revision وtoolchain lock hash.
- runtime ABI version وhash لكل .so.
- ABI وAndroid API/device model/GPU/driver.
- manifest validation report.
- asset/shader integrity report.
- build/APK/AAB verification report.
- scene-render screenshot.
- input/audio/lifecycle test report.
- profiler metrics وknown limitations.
- test status لكل اختبار: PASS / FAIL / NOT RUN / BLOCKED.

لا تحول NOT RUN أو BLOCKED إلى PASS بسبب وجود الاختبار في المصدر.

## 16. بوابات الإنجاز المتدرجة

| البوابة | شرط النجاح | ما لا يكفي |
|---|---|---|
| G0 – Contracts | ABI وmanifest وownership وthreading موثقة ومتوافقة | أسماء ملفات أو README |
| G1 – Runtime binary | .so حقيقي مبني لكل ABI ورموزه مطابقة للعقد | INTERFACE target أو dummy library |
| G2 – Boot | إنشاء runtime وقراءة manifest وmount assets | تحميل مكتبة فقط |
| G3 – GameSession | تحميل entry scene وتشغيل simulation | coordinator mock |
| G4 – Rendering | mesh/material/texture/shader scene draw فعلي | clear/present |
| G5 – Input | أحداث Android تغير game state بطريقة قابلة للاختبار | callback موجود بلا mapping |
| G6 – Audio | gameplay event ينتج audio output مع recovery | audio .so موجود |
| G7 – Lifecycle | pause/resume/surface recreate/shutdown دون فساد | Activity launch فقط |
| G8 – Package | APK/AAB لكل ABI وفحوص ELF/16 KB/manifest/signing | Gradle success فقط |
| G9 – Device | smoke + scene + input + audio على أجهزة فعلية | Emulator وحده |
| G10 – Production | performance/stability/security matrix وتقارير إصدار | نجاح جلسة قصيرة واحدة |

يجب أن تحفظ كل بوابة نتيجة قابلة للتدقيق. أي بوابة فاشلة تمنع ترقية الحالة إلى المرحلة التالية.

## 17. تغييرات التنفيذ المطلوبة في المستودع

هذه قائمة نطاق تنفيذ وليست ادعاء بأن الملفات قد أُنشئت:

1. Level 6: concrete runtime implementation وCMake shared target وC ABI exports.
2. Level 6: concrete GameSession adapter يربط CoreEngineRuntime وproject/scene systems.
3. Level 6: adapters فعلية إلى Level 5 renderer وLevel 7 audio.
4. Level 2: runtime boot contract وasset mounting/scene loading وربط dependency closure.
5. Level 5: scene renderer end-to-end وGPU resource lifecycle وshader pipeline integration.
6. GameActivity host: استبدال أي lifecycle logic مكرر بتركيب Runtime واحد وربط callbacks الفعلية.
7. Exporter: بناء كل runtime native artifacts حسب ABI وإدراجها في manifest/package والتحقق من hashes.
8. Gradle/CMake: wrapper reproducibility وnative dependency verification و16 KB checks.
9. Tests: unit/integration/device acceptance مع تقارير أدلة.
10. Level 10: عرض حالة كل بوابة ومخرجاتها دون إعلان جاهزية قبل تحققها.

كل تغيير يجب أن يبقى في المستوى المالك له، مع public contract موثق واختبارات cross-level. لا تنقل implementation إلى مجلد Android Studio لمجرد أن IDE هو المستهلك.

## 18. شروط منع الادعاء بالجاهزية

يمنع إعلان Runtime إنتاجي إذا تحقق أي مما يلي:

- لا يوجد `libgplatform_runtime.so` حقيقي مبني ومربوط.
- GameActivity لا تنشئ Runtime/Session فعلية.
- لا يوجد entry scene loaded من project export.
- renderer يعرض clear frame فقط.
- shader artifacts لا يتم التحقق منها واستخدامها في draw pipeline.
- input callbacks لا تصل إلى gameplay systems.
- الصوت غير مرتبط بأحداث اللعبة أو لا ينجح على جهاز.
- lifecycle أو surface recreation غير مختبر.
- manifest يعلن مكتبات/ABIs غير موجودة.
- package verification أو 16 KB compatibility غير مثبت.
- لا توجد أدلة Android device حقيقية.
- أي اختبار مطلوب بقي NOT RUN أو BLOCKED دون استثناء معتمد ومعلن.

## 19. علاقة هذه الوثيقة ببقية أدلة Android Studio

هذه الوثيقة توسع وتجمع متطلبات التنفيذ الخاصة بالـ Runtime، ولا تلغي العقود الأكثر تخصصاً:

- `01_Architecture_and_Level_Integration.md`: حدود ملكية المستويات والتكامل العام.
- `05_GameActivity_Native_Runtime_and_Rendering.md`: GameActivity وLevel 5/6/7 والوضع الحالي.
- `06_Production_Quality_Security_and_Release.md`: الجودة والأمان والتوقيع والإصدار.
- `07_Implementation_Roadmap_and_Acceptance.md`: مراحل التنفيذ والقبول.
- `18_Android_GameActivity_Native_Runtime_Integration_and_Production_Guide.md`: GameActivity والـ host.
- `26_Android_Studio_Integration_Gap_Report.md`: الأدلة والفجوات الحالية.

عند التعارض، تكون source code وCMake وschemas والاختبارات الفعلية هي أدلة الحالة الراهنة؛ أما هذه الوثيقة فهي عقد للهدف المطلوب، وليست شهادة إنجاز.

## 20. مراجع Android الرسمية

- Android GameActivity: https://developer.android.com/games/agdk/game-activity
- GameActivity setup: https://developer.android.com/games/agdk/game-activity/get-started
- Android game development: https://developer.android.com/games/guides
- Android NDK: https://developer.android.com/ndk
- Vulkan on Android: https://developer.android.com/games/develop/vulkan
- Android performance: https://developer.android.com/games/optimize
- Android App Bundle: https://developer.android.com/guide/app-bundle

---

**الخلاصة:** Runtime الإنتاجي هو تنفيذ فعلي يربط المشروع والمشهد والأصول والمحاكاة والإدخال والرسم والصوت ودورة حياة Android داخل جلسة واحدة متماسكة، ويثبت ذلك ببناء حقيقي واختبارات جهاز وتقارير قابلة لإعادة الإنتاج. لا يكفي وجود الواجهات أو المكتبات أو ملفات التوثيق أو نجاح Activity في الإقلاع.
