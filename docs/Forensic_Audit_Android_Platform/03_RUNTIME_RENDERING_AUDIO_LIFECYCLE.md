# 03 — Runtime والرسم والصوت ودورة الحياة

## 3.1 الحكم على Runtime

**لا يوجد Runtime Android تنفيذي متكامل للعبة.**

الدليل المباشر:
- `Levels/Level_6_Game_Runtime_and_Execution/AndroidGameRuntime/CMakeLists.txt` يعرّف `GPlatformAndroidLifecycle` و`GPlatformAndroidHostCoordinator` كـ `INTERFACE` libraries.
- لا يعرّف هذا CMake هدف shared library باسم `gplatform_runtime` ولا ينتج `libgplatform_runtime.so`.
- `AndroidGameRuntime/README.md` يذكر صراحة أن مكتبة اللعبة المطلوبة يجب أن تكون `libgplatform_runtime.so` وتصدر `gplatform_android_runtime_get_api(1)`، ثم يصرح أن المستودع لا يحتوي تنفيذاً ملموساً لهذه المكتبة وأن orchestrator الأصلي لا يبنيها.
- المجلدات الخاصة بالتطبيق والإدخال والتخزين والنافذة والخدمات في AndroidGameRuntime هي README فقط.

توجد عقود C/C++ حقيقية وHost Coordinator وLifecycle State واختبارات. هذا يعني أن حدود التكامل موجودة، لا أن runtime اللعبة موجود.

## 3.2 معنى playableRuntimeReady

يجب الفصل بين ثلاث إشارات مختلفة:
1. تشغيل Activity/وجود process.
2. عرض أول frame على surface.
3. جاهزية محتوى اللعبة فعلياً (runtime startup/content readiness).

الـ README يقرر صراحة أن إطلاق Activity ووجود process وظهور clear frame لا تعني جاهزية اللعب. ويصف `is_ready` في `AndroidGameSessionApi.h` بأنه إشارة readiness صريحة يجب أن يصدرها runtime بعد تجهيز المحتوى. لكن لا يوجد runtime concrete يملك دورة إنشاء الجلسة وتحميل entry scene واستدعاء هذا المسار على نحو إنتاجي.

في workflow، يتم البحث في Logcat عن:
- `GPLATFORM_ANDROID_RUNTIME_READY`
- `GPLATFORM_ANDROID_SURFACE_FRAME_PRESENTED`

ثم يُعد smoke test ناجحاً عند ظهور العلامتين معاً. هذا دليل أقوى من مجرد `am start`، لكنه لا يثبت وحده أن `is_ready` تم اشتقاقه من اكتمال تحميل مشهد قابل للعب، أو أن الإدخال والتحديث والرسم يعملان. وهو أيضاً لا يُنفذ أصلاً إذا لم يُمرر `android_project_dir`.

**النتيجة:** الاسم أو marker لا يصنعان readiness. في الوضع الحالي لا يمكن اعتبار playableRuntimeReady موثوقاً كحكم إنتاجي مستقل؛ مصدر الإشارة المطلوبة (Runtime اللعبة) غير موجود في المستودع.

## 3.3 Android VulkanBackend

`VulkanBackend/AndroidGraphicsBackend.cpp` كود فعلي، وليس README فقط. ينفذ:
- إنشاء Vulkan instance وAndroid surface.
- اختيار physical device وqueue يدعم presentation.
- إنشاء swapchain وصور العرض والمزامنات.
- تسجيل أوامر انتقال layout وclear.
- submit/present ومعالجة بعض أخطاء out-of-date/suboptimal.
- مسار GLES3 احتياطي عند تعذر Vulkan.
- تحميل/التحقق من shader module وواجهات تشخيص compile/link في GLES.

لكن المسار المرئي الحالي في `PresentClear` هو مسار مسح وتقديم. لا تظهر فيه دورة رسم مشهد كاملة تشمل graphics pipeline وrender pass/dynamic rendering وdescriptor sets وvertex/index buffers وtextures/materials وdraw calls وربط ECS/scene. كما أن `AndroidGraphicsBackendC.cpp` يعرض `gplatform_android_renderer_present_clear` لا واجهة submit-scene. وتؤكد readiness analyzer في `Tests/android_platform_readiness.py` غياب رموز مثل `vkCreateGraphicsPipelines` و`vkCmdDraw` و`vkCreateRenderPass` و`vkCmdBeginRendering` و`vkCreateImageView`، وتضع Vulkan 3D draw pipeline في BLOCKED.

**التصنيف: منفذ جزئياً (45%)** — backend تأسيسي حقيقي للسطح والمزامنة والشيدرز، لكنه ليس renderer لعبة ثلاثية الأبعاد end-to-end.

## 3.4 OpenGL ES

لا يوجد OpenGLESBackend مستقل فعلي في المسار المسمى `OpenGLESBackend`; هذا المجلد يحوي README فقط. تنفيذ GLES3 موجود كمسار احتياطي داخل `VulkanBackend/AndroidGraphicsBackend.cpp` ويهيئ EGL context/window surface ويمسح اللون ثم ينفذ swap buffers. يوجد أيضاً shader compile/link لـ GLES.

هذا لا يساوي renderer GLES كاملاً للمشهد؛ لا توجد في مسار العرض الحالي واجهة draw scene ولا material/mesh pipeline. لذلك:
- **OpenGLESBackend المستقل:** موثق فقط بدون تنفيذ حقيقي.
- **GLES fallback داخل AndroidGraphicsBackend:** منفذ جزئياً (40%)، مع surface/clear/present وshader compilation، دون رسم مشهد متكامل.

## 3.5 Shaders

يوجد عمل حقيقي:
- Level 5 Android shader variant selector.
- Python shader pipelines لـ GLES وVulkan.
- runtime shader manifest parser/loader في Level 6.
- تحقق hashes وSPIR-V/device target وGLES source-only contract.
- schemas واختبارات للـ shader build/runtime manifest والـ validation.

لكن تحميل/إنشاء shader module ليس إنشاء graphics pipeline. كما يوضح AndroidGameRuntime README أن التكامل لا ينشئ pipeline أو descriptor layout أو material binding أو scene submission. بالتالي الشيدرز قابلة للمعالجة والتحقق في أجزاء من المسار، لكن لا يوجد مسار مشهد مكتمل يستهلكها.

## 3.6 دورة حياة Android

توجد `AndroidLifecycleState` و`AndroidHostCoordinator` واختبارات pause/resume وstop/start وsurface notifications وgeneration/focus gating. هذا تنفيذ لعقود التنسيق. وتصف README تدفق GameActivity وsurface generation وinput gating.

لكن لا يوجد Runtime لعبة فعلي يثبت الاستجابة end-to-end لكل حالة على أجهزة حقيقية. في Level 5:
- GLES يفشل عند فقد surface/context ويشير إلى الحاجة لإعادة الإنشاء؛
- Vulkan يكتشف out-of-date/suboptimal ويبلغ أن إعادة إنشاء swapchain مطلوبة؛
- هذا ليس دليلاً على دورة استعادة كاملة تلقائية تشمل الموارد والـ renderer والمشهد بعد device loss أو surface recreation.

Orientation وتغير أبعاد السطح يمكن أن يمر عبر قياسات السطح/إشعاراته، لكن لا توجد أدلة جهازية تثبت صحة إعادة إنشاء swapchain/context والموارد التابعة عند تدوير الجهاز أو الانتقال بين نوافذ. كما أن device loss الكامل واستعادة GPU resources لا يثبتها وجود status API أو lifecycle state tests.

## 3.7 Audio

يوجد C API فعلي في `Level_7/.../Engine/src/Audio/AndroidAudioDeviceC.cpp`، يتيح create/start/pause/resume/focus/stop وقراءة format/recovery stats. ويوجد هدف `GPlatformAndroidAudio` في native build orchestrator ينتج `libgplatform_audio.so`.

لكن مجلد AndroidAudioBackend نفسه README فقط، ولا توجد أدلة على ربط audio runtime بمكتبة اللعبة المفقودة، أو تشغيل الصوت على جهاز فعلي، أو تغطية تغيّر audio route/focus/interruption على أجهزة مختلفة. الصوت جزء منفذ، لكنه ليس دليلاً على اكتمال Android platform.

## 3.8 خلاصة runtime

العقد والـ host والـ lifecycle والـ shader loader والـ surface backend موجودة بدرجات مختلفة. الحلقة الناقصة هي runtime اللعبة الذي ينشئ GameSessionController، يقرأ entry scene من export manifest، يحمّل المحتوى، يربط الإدخال والصوت، ويصدر أوامر رسم فعلية إلى Level 5. لذلك لا يمكن تشغيل لعبة GPlatform كاملة اعتماداً على ما هو موجود حالياً.
