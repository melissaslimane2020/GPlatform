# عقد واجهة Android Graphics Backend بلغة C

## 1. الغرض والنطاق

يوثّق هذا الملف المتطلبات المعمارية والتعاقدية التي ينبغي أن يحققها الملف `AndroidGraphicsBackendC.cpp`. هذا الملف هو طبقة الربط (C ABI Adapter) بين المستهلكين الذين يحتاجون واجهة C مستقرة وبين التنفيذ الداخلي `GPlatform::Renderer::Android::AndroidGraphicsBackend` المكتوب بلغة C++.

المبدأ الحاكم: **يجب أن تبقى هذه الطبقة رقيقة، مستقرة، قابلة للاستهلاك من C، وصريحة في إدارة الموارد والأخطاء؛ ولا ينبغي أن تتحول إلى مكان لتنفيذ Vulkan أو OpenGL ES أو إدارة دورة حياة GPU مباشرة.**

يشمل النطاق:
- واجهة C المعلنة في `include/GPlatform/Renderer/Android/AndroidGraphicsBackendC.h`.
- تحويل المقابض والأنواع والوسائط بين C ABI والواجهة الداخلية C++.
- تمرير عمليات تهيئة النافذة والعرض والـ shaders والـ meshes والتحقق التشخيصي.
- قواعد ABI، وعمر الكائنات، والأخطاء، والتوافق الثنائي، والتزامن.

لا يملك هذا الملف تنفيذ swapchain أو EGL context أو VkDevice أو VkQueue أو VkBuffer أو VkShaderModule؛ تلك مسؤولية التنفيذ الداخلي وموارده المتخصصة.

## 2. الموقع في المعمارية

المسار المنطقي للنداء:

`C caller / Android integration`
→ `AndroidGraphicsBackendC.h`
→ `AndroidGraphicsBackendC.cpp`
→ `AndroidGraphicsBackend.hpp`
→ `AndroidGraphicsBackend.cpp`
→ `Vulkan / EGL / OpenGL ES / VulkanMeshResources`

يجب أن يظل اتجاه الاعتماد أحادي الاتجاه. لا ينبغي للواجهة C أن تكشف أصناف C++ أو قوالبها أو استثناءاتها أو أنواع Vulkan الداخلية. كما لا ينبغي للطبقة الداخلية أن تعتمد على تفاصيل مستهلك C.

## 3. مبادئ التصميم الملزمة

1. **C ABI حقيقي:** كل الرموز العامة ذات ربط `extern "C"`، وتستخدم أنواعاً ثابتة العرض مثل `uint32_t` و`uint64_t` و`int32_t`، ومؤشرات معتمة عند الحاجة.
2. **عدم تسريب C++ ABI:** لا تمرير `std::string` أو `std::vector` أو مراجع أو استثناءات أو أصناف C++ عبر الحدود الثنائية.
3. **ملكية واضحة:** المقبض الذي تعيده دالة الإنشاء مملوك للمستدعي، ويجب تحريره مرة واحدة بواسطة دالة التدمير المطابقة. لا يجوز نسخ المقبض باعتباره كائناً مستقلاً.
4. **لا استثناءات عبر ABI:** يجب أن تمنع كل نقطة دخول C عبور أي استثناء إلى المستدعي. ينبغي التقاط الاستثناءات عند الحدود وتقديم فشل متوقع وتشخيص مناسب، مع مراعاة أن دوال C++ الداخلية المعلنة `noexcept` لا تعفي من ضرورة سلامة حدود ABI.
5. **فشل آمن:** فحص المقابض والمؤشرات والأطوال ومخرجات الدوال قبل فك المقابض أو تمرير البيانات إلى التنفيذ الداخلي.
6. **لا ملكية ضمنية للموارد الخارجية:** لا تدّعي الواجهة امتلاك `ANativeWindow*` أو `VkCommandBuffer` الذي يقدمه المستدعي إلا إذا نص العقد صراحة على ذلك.
7. **لا تنفيذ GPU داخل المحوّل:** لا استدعاءات Vulkan أو GLES مباشرة في هذا الملف؛ يقتصر على التحقق الضروري للوسائط والتحويل والتفويض.
8. **سلوك محدد:** لكل دالة يجب توثيق شروط النجاح والفشل، والقيم الابتدائية للمخرجات، وعمر المقابض، ومتطلبات الخيط، وسلوك الاستدعاء المتكرر.

## 4. دورة حياة مقبض المحرك

### الإنشاء

`gplatform_android_renderer_create()` تنشئ كائن backend وتعيد مقبضاً معتماً. عند فشل التخصيص يجب إعادة قيمة null. لا يعني نجاح الإنشاء أن Vulkan أو OpenGL ES أصبح مهيأً؛ التهيئة الرسومية لا تتم إلا عند ربط نافذة صالحة بنجاح.

### الربط والتهيئة

`gplatform_android_renderer_attach_window(handle, window, prefer_vulkan)` تربط نافذة Android وتطلب تهيئة backend. يجب أن تكون النافذة صالحة وفق عقد Android NDK طوال المدة التي يستخدمها backend. قيمة التفضيل ليست ضماناً لاختيار Vulkan؛ يجب أن يعبّر الاستعلام عن API الفعلي بعد التهيئة.

ينبغي أن يحدد العقد بدقة:
- هل يسمح بإعادة الربط على backend مهيأ، وهل يجري إيقاف الموارد القديمة أولاً؟
- ماذا يحدث عند فشل API المفضل، وهل يسمح بالرجوع إلى API بديل؟
- كيف تُدار مراجع النافذة وعمليات acquire/release إن كانت مطلوبة؟
- ما متطلبات خيط Android / خيط العرض؟

### الفصل والتدمير

`gplatform_android_renderer_detach_window(handle)` توقف موارد العرض المرتبطة بالنافذة وتترك كائن backend صالحاً لإعادة التهيئة، ما لم ينص عقد موحد خلاف ذلك.

`gplatform_android_renderer_destroy(handle)` تنهي عمر الكائن وتحرر جميع الموارد المملوكة له. بعد التدمير يصبح أي استعمال للمقبض غير صالح. يجب ألا يُستخدم detach بديلاً عن destroy، ولا destroy بديلاً عن detach عند الحاجة إلى إعادة الاستخدام.

ينبغي أن يكون الفصل المتكرر آمناً، وأن يكون التدمير لمقبض null محدداً وآمناً. أما المقبض العشوائي أو المكرر بعد التدمير فلا يمكن التحقق من صلاحيته بأمان بمجرد تحويل `void*`؛ لذلك يجب أن يلتزم المستدعي بملكية المقبض وعدم استعماله بعد التحرير.

## 5. واجهات العرض والنافذة

- `gplatform_android_renderer_resize` تمرر تغير النافذة/أبعاد السطح إلى backend لإعادة إنشاء الموارد التابعة للحجم عند الحاجة. يجب التعامل مع الأحجام الصفرية أو حالة السطح غير القابل للعرض وفق سياسة معلنة، لا باعتبارها انهياراً.
- `gplatform_android_renderer_present_clear` تنفذ عملية clear/present المبسطة التي يوفرها backend. يجب التحقق من أن القيم اللونية finite ومحدودة إلى المجال الذي يقرره العقد، أو توثيق سياسة clamp صريحة.
- `gplatform_android_renderer_api` تعيد قيمة enum C موثقة ومستقرة تمثل API الفعلي، مع قيمة محددة لحالة backend غير المهيأ. يجب ألا تعتمد قيمة ABI على ترتيب enum داخلي غير مثبت.
- لا يجوز افتراض أن نجاح resize يضمن نجاح الإطار التالي؛ أخطاء surface/swapchain قد تظهر لاحقاً ويجب أن تصل إلى قناة التشخيص.

## 6. مقابض الموارد

مقابض البرامج والوحدات والشبكات هي **رموز backend معتمة** وليست مقابض API أصلية. يجب ألا يكشف العقد `GLuint` أو `VkShaderModule` أو `VkBuffer` للمستهلك.

### OpenGL ES Programs

`gplatform_android_renderer_create_gles_program` تستقبل مصدري vertex وfragment مع أطوالهما الصريحة، وبصمتي SHA-256 المتوقعتين، ومخرجات المقبض والتشخيص.

المتطلبات:
- لا تعتمد على null termination؛ الأطوال هي المرجع لحدود البيانات.
- تحقق من المؤشرات والأطوال وتناسق المخرجات قبل التفويض.
- تحقق من البصمات وفق سياسة موحدة، وارفض المصدر الذي لا يطابق البصمة المتوقعة.
- عرّف بدقة ما إذا كانت البصمة محسوبة على البايتات الخام كما استلمت أم على تمثيل مطبّع.
- صفّر `*program_handle` عند الفشل متى كان المؤشر صالحاً.
- يجب ألا يعيد النجاح إلا مقبضاً صالحاً ضمن backend الحالي.

`gplatform_android_renderer_destroy_gles_program` تحرر البرنامج الذي أنشأه backend نفسه. المقابض المجهولة أو المحررة سابقاً ينبغي أن تتبع سياسة موحدة وآمنة ومعلنة.

### Vulkan Shader Modules

`gplatform_android_renderer_create_vulkan_shader_module` تستقبل SPIR-V كبايتات، وبيئة الهدف، وبصمة SHA-256، ومخرجات المقبض والتشخيص.

المتطلبات:
- رفض البيانات الفارغة أو غير المتوافقة مع محاذاة/حجم SPIR-V المطلوب.
- التحقق من البصمة قبل إنشاء الوحدة.
- التحقق من بيئة الهدف وإصدار SPIR-V مقابل الجهاز/الـ runtime الفعلي، لا الاكتفاء بسلسلة غير مفحوصة.
- عدم اعتبار إنشاء `VkShaderModule` دليلاً على صلاحية shader pipeline أو توافق واجهة shader مع مواد المحرك.
- إعادة المقبض إلى صفر عند الفشل.
- إتلاف الوحدة فقط عبر backend الذي أنشأها، وبعد مراعاة اعتماديات GPU.

### Vulkan Meshes

`gplatform_android_renderer_create_vulkan_mesh` تستقبل بيانات vertices وindices مع أحجامها وعدد العناصر وstride ونوع عنصر الفهرسة.

يجب فرض invariants التالية قبل رفع البيانات:
- `vertex_bytes == vertex_count * vertex_stride` مع كشف overflow قبل الضرب.
- `index_element_size` يساوي 2 أو 4 فقط.
- `index_bytes == index_count * index_element_size` مع كشف overflow.
- المؤشرات غير null عند وجود بيانات، والأعداد والأحجام غير صفرية وفق السياسة.
- كل index ضمن مجال vertices.
- التحقق من حدود أحجام الذاكرة وقيود الجهاز قبل التخصيص.
- عدم الاحتفاظ بمؤشرات CPU التي تعود ملكيتها للمستدعي بعد انتهاء النداء؛ يجب نسخ البيانات أو توثيق ownership مختلف بوضوح.

تُدار عمليات الرفع الفعلية والـ staging والـ device-local buffers في مكوّن الموارد المتخصص، لا في ملف C ABI.

### تسجيل أوامر الرسم

`gplatform_android_renderer_record_vulkan_mesh_draw` تسجل draw على command buffer يملكه المستدعي. لذلك:
- command buffer يجب أن يكون صالحاً وفي حالة recording.
- يجب أن يكون تابعاً إلى الجهاز/العائلة المتوافقة مع موارد backend.
- يجب أن يكون graphics pipeline متوافقاً ومربوطاً مسبقاً، وفق العقد الحالي.
- يجب أن يكون mesh handle معروفاً وصالحاً، وinstance_count أكبر من صفر.
- الدالة لا تنهي command buffer ولا ترسله إلى queue ولا تقدمه.
- يجب ألا تحتفظ الواجهة بملكية command buffer.
- يجب توثيق أن تسجيل الأوامر لا يضمن بقاء موارد mesh حية حتى التنفيذ؛ على المستدعي ضمان عدم تدمير الموارد قبل اكتمال GPU.

## 7. ABI والإصدارات والتوافق

الواجهة تعرض:
- `gplatform_android_renderer_abi_version`
- `gplatform_android_renderer_shader_runtime_abi_version`
- `GPLATFORM_ANDROID_VULKAN_VALIDATION_ABI_V1`
- `GPLATFORM_ANDROID_SHADER_RUNTIME_ABI_V1`

يجب اعتبار هذه القيم عقود توافق وليست أرقاماً تجميلية. أي تغيير غير متوافق في التواقيع أو دلالات الحقول أو قواعد الملكية يتطلب إصدار ABI جديداً أو واجهة جديدة، مع إبقاء الرموز القديمة متاحة طوال فترة التوافق المطلوبة.

بنى الإعداد والحالة تستخدم `struct_size` و`abi_version`. يجب:
- التحقق من الإصدار قبل قراءة حقول إصدار غير مدعوم.
- التحقق من الحد الأدنى للحجم قبل قراءة أي حقل.
- وضع سياسة forward/backward compatibility صريحة للحقول اللاحقة.
- عدم قراءة ذاكرة خارج الحجم الذي أعلنه المستدعي.
- تهيئة كل حقول الإخراج التي يملكها backend بصورة حتمية.
- تثبيت قيم flags والـ enum في header C باستخدام أرقام صريحة ومستقرة.

لا تغيّر معنى قيمة ABI قائمة بصمت. أضف إصداراً جديداً عند الحاجة إلى تغيير بنية البيانات أو semantics.

## 8. التحقق من Vulkan والتشخيص

### إعداد التحقق

`gplatform_android_renderer_configure_validation` تقبل `GpAndroidVulkanValidationConfigV1`. يجب التحقق من:
- المؤشر و`struct_size` و`abi_version`.
- عدم وجود bits غير معروفة في `mode`.
- أن حقول boolean لا تقبل إلا 0 أو 1.
- أن طلب layer أو feature إلزامي يؤدي إلى فشل واضح إذا لم يتوفر.
- عدم الإيحاء بأن طلب validation feature يعني أنها فُعّلت فعلاً.

### حالة التحقق

`gplatform_android_renderer_get_validation_status` تعيد requested mode والأعلام الفعلية وعدّادات الأخطاء والتحذيرات والرسائل المسقطة. يجب التفريق بين:
- ما طلبه المستهلك.
- ما تم اكتشافه على الجهاز.
- ما تم تفعيله فعلياً.
- ما تعذر تفعيله اختيارياً أو إلزامياً.

لا يجوز اختزال هذه الحالات في boolean واحد مضلل.

### طابور الرسائل

`gplatform_android_renderer_pop_validation_message` تسحب رسالة تشخيصية إلى buffer يقدمه المستدعي. يجب أن يكون عقد buffer موحداً:
- تحديد هل `required_bytes` يشمل null terminator أم لا.
- تحديد هل الرسالة تُستهلك عند عدم كفاية السعة أم تبقى في الطابور.
- تحديد سلوك destination=null أو capacity=0 للاستعلام عن الحجم.
- كتابة null terminator عند وجود مساحة كافية.
- عدم الكتابة خارج capacity.
- تعريف ترتيب الرسائل وسلوك overflow والعدادات.

Callback الخاص بـ Vulkan يجب أن يظل سريعاً وغير حاجب قدر الإمكان؛ لا ينبغي تنفيذ logging بطيء أو تخصيصات غير محدودة أو عمليات UI داخله.

## 9. الأخطاء وعقد المخرجات

تستخدم الواجهة الحالية نمط نجاح رقمي للدوال التي تعيد `int32_t`: قيمة نجاح موحدة وقيمة فشل موحدة. يجب توثيق هذا النمط في header وعدم إدخال معانٍ مختلفة بين الدوال.

لكل دالة ذات مخرجات:
- افحص مؤشر المخرج قبل الكتابة.
- صفّر/هيّئ المخرج إلى قيمة آمنة قبل بدء العمل متى أمكن.
- لا تترك قيمة قديمة تبدو كأنها نتيجة نجاح بعد فشل.
- اكتب التشخيص بطريقة bounded لا تتجاوز سعة المستدعي.
- اجعل `required_bytes` محدداً حتى عند اقتطاع الرسالة، مع سياسة terminator معلنة.
- لا تعِد مؤشراً إلى ذاكرة مؤقتة أو كائن داخلي غير مضمون العمر دون توثيق صريح.

`gplatform_android_renderer_last_error` تعيد نص آخر خطأ. يجب تحديد عمر النص، وهل يبقى صالحاً حتى النداء التالي أم حتى تغيير حالة backend، وكيف يتصرف عند مقبض غير صالح. يجب ألا يحتفظ المستهلك بالمؤشر بعد انتهاء العمر المعلن.

## 10. التزامن وسلامة الخيوط

يجب أن يعلن العقد صراحة ما إذا كان backend:
- single-thread-affine (مقيداً بخيط واحد)، أو
- thread-safe بالكامل، أو
- يدعم مجموعة محددة من العمليات المتزامنة.

لا يكفي وجود mutex داخلي في بعض الموارد لإعلان الواجهة كلها thread-safe. يجب منع السباقات بين destroy وعمليات الموارد، وبين resize وpresent، وبين detach واستدعاءات shader/mesh، وبين تحرير resource وتسجيل draw.

الحد الأدنى الموصى به:
- عدم استعمال handle بعد بدء destroy.
- عدم تنفيذ عمليات متزامنة على الكائن نفسه إلا إذا أجاز العقد ذلك صراحة.
- توثيق خيط إنشاء/استخدام EGL context.
- مزامنة queue/command pool والموارد المشتركة وفق Vulkan external synchronization rules.
- عدم الاحتفاظ بمؤشر `ANativeWindow` دون ضمان ownership/lifetime صحيح.

## 11. الأداء والاعتمادية

لأن هذا الملف محوّل ABI، يجب أن تكون كلفته صغيرة ويمكن توقعها:
- لا نسخ غير ضروري لبيانات shader أو mesh في طبقة الربط.
- لا تخصيصات مؤقتة غير لازمة.
- لا تسجيل متكرر أو بناء سلاسل تشخيصية في المسار الساخن إلا عند الخطأ.
- لا انتظار GPU أو `vkDeviceWaitIdle` في دوال C عادية إلا إذا كان جزءاً موثقاً من عملية lifecycle.
- لا عمليات Vulkan متزامنة داخل callback التشخيصي.
- لا افتراض لحجم صفحة نظام ثابت؛ إعدادات linker وAndroid packaging مسؤولية build configuration.

ينبغي أن تبقى دوال ABI رقيقة وألا تخفي تكاليف ثقيلة أو مزامنة ضمنية عن المستهلك.

## 12. مصفوفة مسؤوليات الدوال

| الدالة | المسؤولية التعاقدية |
|---|---|
| `gplatform_android_renderer_abi_version` | إصدار عقد C ABI الأساسي |
| `gplatform_android_renderer_shader_runtime_abi_version` | إصدار عقد shader runtime |
| `gplatform_android_renderer_create` | إنشاء backend وإرجاع handle معتم |
| `gplatform_android_renderer_destroy` | إنهاء عمر backend وتحرير موارده |
| `gplatform_android_renderer_attach_window` | ربط نافذة Android وتهيئة API |
| `gplatform_android_renderer_detach_window` | فصل النافذة وإيقاف موارد العرض |
| `gplatform_android_renderer_resize` | معالجة تغير النافذة/سطح العرض |
| `gplatform_android_renderer_present_clear` | clear/present وفق قدرات backend |
| `gplatform_android_renderer_api` | الاستعلام عن API الفعلي |
| `gplatform_android_renderer_create_gles_program` | إنشاء برنامج GLES والتحقق من مصدره |
| `gplatform_android_renderer_destroy_gles_program` | تحرير برنامج GLES |
| `gplatform_android_renderer_create_vulkan_shader_module` | إنشاء Shader Module من SPIR-V |
| `gplatform_android_renderer_destroy_vulkan_shader_module` | تحرير Shader Module |
| `gplatform_android_renderer_create_vulkan_mesh` | إنشاء mesh GPU من بيانات CPU |
| `gplatform_android_renderer_record_vulkan_mesh_draw` | تسجيل indexed draw في command buffer خارجي |
| `gplatform_android_renderer_destroy_vulkan_mesh` | تحرير موارد mesh |
| `gplatform_android_renderer_last_error` | قراءة آخر تشخيص نصي |
| `gplatform_android_renderer_configure_validation` | ضبط سياسة Vulkan validation |
| `gplatform_android_renderer_get_validation_status` | قراءة الحالة الفعلية والعدادات |
| `gplatform_android_renderer_pop_validation_message` | سحب رسالة من طابور التشخيص |

## 13. متطلبات الاختبار

يجب أن تغطي الاختبارات عقد C ABI نفسه، لا تنفيذ C++ فقط:

1. **ABI smoke tests:** تضمين header من ملف C خالص (C compiler) وإثبات أن التصريحات قابلة للترجمة والربط.
2. **Symbol tests:** التحقق من وجود أسماء الرموز C المتوقعة وعدم تشوهها بأسماء C++ mangling.
3. **Lifecycle:** create/destroy، وnull handles، وdetach المتكرر، وإعادة attach، وفشل التهيئة.
4. **Output invariants:** تصفير مقابض الموارد عند الفشل، وعدم تعديل ذاكرة خارج buffer.
5. **Validation structs:** أحجام أصغر/أكبر، وإصدارات غير مدعومة، وbits مجهولة، وboolean غير صالح.
6. **Diagnostics:** buffer صفري، buffer أصغر من الرسالة، required_bytes، terminator، queue empty، overflow، dropped count.
7. **Resource validation:** أحجام vertex/index غير المتطابقة، overflow حسابي، index خارج النطاق، index element size غير مدعوم، وبيانات shader غير صالحة.
8. **Ownership:** رفض أو معالجة handles المجهولة، وعدم تحرير المورد مرتين أو عبر backend آخر.
9. **Threading:** اختبارات التزامن المسموح بها فقط، مع اختبارات stress لـ resize/detach/destroy حيث يدعم العقد ذلك.
10. **Device integration:** تشغيل اختبارات تكامل على أجهزة Android فعلية تغطي Vulkan وOpenGL ES ومسارات fallback وفقد/إعادة إنشاء surface.
11. **Regression:** الحفاظ على توافق ABI مع المستهلكين السابقين، وإضافة اختبارات عند كل تغيير إصدار.

اختبارات العقد الحالية في `Tests/VulkanValidationContractTests.cpp` نقطة تكامل مهمة، لكنها لا تغني عن اختبار header من C خالص ولا عن اختبارات أجهزة Android الفعلية.

## 14. علاقة الملف ببقية مكونات Level 5

- `AndroidGraphicsBackendC.h`: المصدر المرجعي للتواقيع العامة، أنواع C، ثوابت ABI وبنى validation.
- `AndroidGraphicsBackend.hpp`: واجهة C++ الداخلية التي يفوض إليها المحوّل.
- `AndroidGraphicsBackend.cpp`: المالك الفعلي لدورة حياة Vulkan/EGL/GLES، التهيئة، العرض، التحقق والتشخيص.
- `Resources/VulkanMeshResources.*`: مسؤولية رفع mesh وإدارة buffers والموارد التابعة لها.
- `ShaderPipeline/Android/AndroidShaderVariantSelector.hpp`: مسؤولية اختيار shader variant المتوافق مع API والجهاز وعقد shader.
- `Tests/VulkanValidationContractTests.cpp`: اختبار عقود التحقق والتكامل المتاحة.

يجب تجنب تكرار منطق اختيار shader أو إنشاء الموارد أو إدارة swapchain في طبقة C. دورها هو تمرير البيانات والتحقق من حدود ABI فقط.

## 15. معايير القبول النهائية

يعد الملف محققاً لغرضه عندما تتحقق الشروط التالية:

- جميع الرموز العامة مطابقة تماماً للـ header وتصدر كـ C ABI مستقر.
- لا تتسرب أنواع C++ أو Vulkan الداخلية إلى المستهلك.
- لا تعبر استثناءات أو حالات undefined behavior حدود C.
- كل مدخل ومخرج يخضع لفحص حدودي واضح.
- كل handle له مالك وعمر وقواعد تحرير محددة.
- فشل أي عملية لا يترك مخرجات تبدو صالحة ولا يسبب انهياراً.
- سلوك النافذة والـ surface والـ resize والفصل وإعادة التهيئة موثق.
- موارد shader وmesh لا تُستخدم بعد تحريرها ولا تُحرر قبل اكتمال استخدامها على GPU.
- command buffer يبقى ملكاً للمستدعي وتظل متطلبات Vulkan الخاصة بحالته ومزامنته واضحة.
- ABI versions وstruct_size semantics قابلة للتطور دون كسر صامت.
- رسائل validation bounded وآمنة ولا تحجب callback.
- اختبارات C ABI وC++ contract واختبارات Android integration تثبت السلوك.
- يبقى الملف محوّلاً رقيقاً، ولا يصبح backend رسوميّاً موازياً.

## 16. حدود هذا المستند

هذه الوثيقة تحدد العقد والمعايير المستهدفة للملف، ولا تعني أن كل معيار مطبق بالفعل في المصدر الحالي. كما أنها لا تدّعي إجراء بناء أو تشغيل اختبارات أو تحقق على جهاز Android. يجب اعتبار header والتنفيذ والاختبارات الفعلية مرجعاً عند مراجعة أي تغيير، وتحديث هذا المستند عندما يتغير عقد ABI أو تتوسع مسؤوليات backend.
