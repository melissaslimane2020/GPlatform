# المواصفات الهندسية المرجعية لملف D3D11SceneRenderer.cpp

## 1. الغرض من هذه الوثيقة

تحدد هذه الوثيقة العقد الهندسي والسلوكي الذي يجب أن يحققه الملف:

`Levels/Level_5_Rendering_and_3D_Engine/ModelRendering/src/Renderer/D3D11SceneRenderer.cpp`

يمثل هذا الملف تنفيذ محول العرض الخاص بـ Direct3D 11 داخل وحدة `ModelRendering`. وتتمثل مسؤوليته في تحويل بيانات المشهد والأصول والمواد والتحريك إلى أوامر وموارد GPU صحيحة، ثم تقديمها عبر خط رسم D3D11 مع احترام دورة حياة الجهاز والموارد.

هذه وثيقة مواصفات لما ينبغي أن يكون عليه التنفيذ النهائي؛ وليست تقريراً عن النواقص الحالية، ولا تعني أن كل خاصية موصوفة أصبحت منفذة. ويجب أن تبقى واجهة الملف متوافقة مع العقود المعلنة في `D3D11SceneRenderer.hpp` و`SceneRenderer.hpp` ومعمارية المستويات المالكة للبيانات.

## 2. الموقع المعماري وحدود المسؤولية

ينتمي التنفيذ إلى Level 5، ضمن `ModelRendering`، ويعمل بوصفه Backend متخصصاً في D3D11 خلف واجهة العرض المجردة `SceneRenderer`.

### 2.1 ما يجب أن يملكه

- إنشاء موارد العرض الخاصة بهذا المسار: shaders وinput layout وconstant buffers وsamplers وvertex/index buffers وtexture views.
- تحويل MeshAsset وMaterialDefinition وTextureAsset إلى تمثيلات GPU مناسبة.
- ربط الموارد المسجلة بمعرفات الأصول المستقرة.
- إعداد حالة خط الرسم وإرسال أوامر الرسم للكيانات المرئية.
- تنفيذ أو تمرير مسار skeletal skinning وفق حدود العتاد وسياسة CPU fallback.
- احترام نتائج visibility/culling وعدم رسم العناصر المستبعدة.
- الاستجابة لفقد الجهاز وإعادة إنشائه وإعادة بناء الموارد المعتمدة عليه.
- تنظيف الحالة والموارد التي يملكها دون إتلاف موارد المكونات الأخرى.

### 2.2 ما يجب ألا يملكه

- لا يكون مالكاً لـ Scene أو World أو Entity أو أنظمة Gameplay.
- لا يفسر ملفات glTF أو FBX أو الصور ولا ينفذ import/cooking؛ يستقبل الأصول بعد تجهيزها من طبقات Level 2.
- لا يقرر قواعد تحرير النموذج أو تعديل بيانات المصدر.
- لا ينشئ نافذة أو swap chain أو جهاز D3D11؛ هذه مسؤولية `D3D11RenderCore`.
- لا يخلط بين إدارة الأصول المنطقية وإدارة الموارد التابعة لجهاز GPU.
- لا يفرض تفاصيل D3D11 على الواجهة المجردة أو على وحدات العرض الأخرى.
- لا يقدم وعوداً بخصائص رسومية غير موجودة في shader/pipeline الفعلي.

يجب أن يكون الاعتماد أحادي الاتجاه: بيانات المشهد والأصول تأتي من الأنظمة المالكة، وملف renderer يستهلكها ويصدر أوامر العرض فقط.

## 3. العقد العام والسلوك المرئي للمستهلك

يجب أن يحقق التنفيذ واجهة `SceneRenderer` كاملة، وأن يظل قابلاً للاستخدام من خلال النوع المجرد دون حاجة المستهلك إلى معرفة تفاصيل D3D11.

السلوك المتوقع:

1. `Initialize()` ينشئ جميع الموارد الثابتة اللازمة للرسم، أو يعيد حالة النجاح إذا كان الكائن مهيأ بالفعل وبالجهاز نفسه.
2. `IsInitialized()` يعكس حالة موارد backend الصالحة فعلياً، لا مجرد نجاح سابق لعملية إنشاء.
3. `Render(request)` يستهلك طلباً واحداً ويصدر الرسم فقط عندما تكون المتطلبات الأساسية والجهاز صالحين.
4. `RenderScene(...)` يبقى مسار التنفيذ الداخلي/المتخصص، ويجب أن يتفق مع عقد `Render` في التحويلات والحالة والنتائج.
5. عمليات Set/Remove/Clear للأصول تحدث انتقالات حالة واضحة ومتسقة، سواء كان الجهاز متاحاً أم مفقوداً.
6. `Shutdown()` آمن عند التكرار، ويحرر كل ما يملكه الكائن ويفصل callbacks المسجلة.
7. جميع الدوال المعلنة `noexcept` يجب أن تمنع تسرب الاستثناءات، وتعيد فشلاً صريحاً عند تعذر العملية بدلاً من إنهاء البرنامج.

يجب توثيق معنى كل قيمة إرجاع، ومتطلبات الخيط، وعمر المؤشرات والمراجع، وما إذا كانت العملية ذرية أو قد تترك حالة سابقة صالحة عند الفشل.

## 4. دورة الحياة والتهيئة

### 4.1 متطلبات التهيئة

- لا تبدأ التهيئة قبل أن يؤكد `D3D11RenderCore::IsReady()` صلاحية الجهاز والسياق والهدف.
- تحقق من جميع واجهات D3D11 التي ستستخدمها قبل استدعائها.
- أنشئ shaders وinput layout وconstant buffers وsampler وموارد الشبكة المساعدة ضمن معاملة تهيئة واضحة.
- لا تعلن `m_initialized = true` إلا بعد اكتمال جميع الموارد الإلزامية.
- إذا فشل أي إنشاء، أعد الموارد التي أنشئت جزئياً إلى حالة نظيفة، واحتفظ بإمكانية إعادة المحاولة.
- لا تسجل callback مكرراً عند تكرار Initialize.
- يجب أن تكون callbacks آمنة تجاه الترتيب الفعلي للإشعار والفصل، وألا تستخدم كائناً بعد بدء تدميره.

### 4.2 إعادة التهيئة

يجب أن تكون إعادة التهيئة بعد فقد الجهاز أو استعادته محددة السلوك. لا يجوز اعتبار وجود CPU assets دليلاً على صلاحية GPU objects. كما يجب منع تكرار التسجيل أو ازدواج الموارد أو الاحتفاظ بمراجع من device generation قديمة.

## 5. الفصل بين بيانات CPU وموارد GPU

يجب الحفاظ على فصل صريح بين:

- **الأصول المصدرية:** MeshAsset وMaterialDefinition وTextureAsset والبيانات التي يمكن إعادة رفعها.
- **البيانات المشتقة على CPU:** bounds، tangents، skinning palette، قوائم batches، وأي تحويلات لازمة.
- **موارد GPU:** buffers وshader resource views وshaders وsamplers وغيرها من COM objects.

قواعد إلزامية:

- تحتفظ خرائط الأصول بملكية واضحة وآمنة للبيانات المصدرية وفق العقود الحالية.
- موارد GPU لا تصبح المصدر الوحيد لأي معلومة لازمة لإعادة البناء.
- لا يحتفظ backend بمؤشرات خام إلى ذاكرة مؤقتة انتهى عمرها.
- استبدال أصل بمعرف GUID نفسه يجب أن يستبدل تمثيله GPU ويحدث كل المراجع التابعة له.
- إزالة أصل يجب أن تفك ارتباطاته أو تجعلها غير صالحة بوضوح، دون dangling references.
- يجب ألا يؤدي فشل رفع GPU إلى إفساد آخر نسخة صالحة من الأصل أو مورده المعروض.

## 6. رفع MeshAsset إلى D3D11

تعد عملية `UploadModel` نقطة تحويل حرجة، ويجب أن تكون صحيحة وقابلة للفشل الآمن.

### 6.1 التحقق من المدخلات

قبل تخصيص أو رفع الموارد، يجب التحقق من:

- عدم فراغ vertices وindices عندما يشترط مسار الرسم وجودهما.
- أن كل index أصغر من عدد vertices.
- أن أعداد العناصر وأحجام البايتات لا تتجاوز حدود `UINT` أو حدود API.
- عدم حدوث overflow في حسابات الحجم والـ stride والـ offsets.
- أن مواضع الرؤوس وUVs وnormals والسمات المستخدمة finite.
- أن ranges الخاصة بالمواد تقع ضمن index buffer، ولا تتداخل أو تخرج عن حدودها خلافاً لعقد importer.
- أن index count متوافق مع primitive topology المختارة؛ وأي بقايا لا تشكل primitive كاملة يجب رفضها أو معالجتها وفق سياسة معلنة.
- رفض البيانات غير الصالحة برسالة تشخيصية مفيدة، لا بتجاهلها بصمت.

يجب أن تكون جميع حسابات الحجم آمنة قبل الضرب أو التحويل إلى نوع أصغر.

### 6.2 الحفاظ على فضاء الأصل

رفع الشبكة عملية تمثيل، وليست عملية تحجيم للكاميرا أو معاينة المحرر. يجب الاحتفاظ بإحداثيات mesh المحلية كما جاءت من asset pipeline. التحويل إلى العالم مسؤولية transform الخاص بالكيان، والتحويل إلى clip space مسؤولية مصفوفات الكاميرا.

لا يجوز تعديل مواضع المصدر لإجبار النموذج على الظهور ضمن حجم ثابت أو لتصحيح إعداد كاميرا.

### 6.3 Vertex ABI

يجب أن يكون تخطيط `Vertex` متطابقاً تماماً مع:

- `D3D11_INPUT_ELEMENT_DESC`
- `PBRVertex.hlsl`
- أنواع DXGI formats
- `offsetof` وsizeof وstride الفعلي
- ترتيب semantics ومؤشراتها

يجب أن تغطي المدخلات على الأقل POSITION وCOLOR وNORMAL وTANGENT وTEXCOORD، وأن تكون بيانات joints/weights موجودة ومتوافقة عندما يكون مسار skinning فعالاً.

يجب استخدام static assertions حيثما أمكن لإثبات offsets والأحجام المهمة، وتجنب الاعتماد على padding غير موثق أو اختلافات ABI بين المترجم والشيدر.

### 6.4 Normals وTangents

- يجب أن تكون normals معرفة ومطبعة، وألا تنتج NaN أو اتجاهات غير معرفة.
- عندما تكون tangents غير متاحة في عقد الأصول، يجوز اشتقاقها من مثلثات المواضع وUV وفق خوارزمية محددة.
- يجب التعامل مع UV degeneracy والمثلثات ذات المساحة شبه الصفرية دون قسمة غير آمنة.
- يجب الحفاظ على tangent handedness لدعم mirrored UV islands.
- يجب إسقاط tangent على المستوى العمودي على normal قبل التطبيع.
- عند غياب tangent صالح، يستخدم fallback متعامد ومستقر.
- لا يجوز اعتبار fallback الهندسي بديلاً عن التحقق من جودة بيانات الاستيراد.

### 6.5 حدود الشبكة

تحسب local bounds من المواضع الصالحة في فضاء النموذج، وتخزن مع مورد النموذج. يجب أن تكون النتيجة finite وصحيحة حتى في الحالات الحدية. إذا تعذر حساب حدود موثوقة، يجب تعطيل culling لهذا العنصر بدلاً من إنشاء حدود مضللة قد تخفيه.

## 7. إدارة المواد والخامات

يجب أن يمثل كل material batch نطاقاً صحيحاً من index buffer ومجموعة إعدادات مادة محددة.

### 7.1 ربط المواد

- ربط material range بهوية مادة مستقرة لا باسم عرض فقط عندما تتوفر هوية asset.
- احترام variant identity عند وجود material variants.
- معالجة المواد المفقودة وفق fallback صريح ومحدد.
- تطبيق diffuse/base color وopacity والخصائص التي يدعمها shader فعلياً.
- عدم الادعاء بدعم metallic/roughness أو normal maps أو emissive أو alpha modes ما لم يكن لها ABI وshader/resource bindings وتنفيذ واختبارات.
- تحديث كل batches التابعة للمادة عند استبدالها أو إزالة ارتباطها.
- منع خلط material override الخاص بالكيان مع المادة الأساسية بطريقة غير محددة الأولوية.

### 7.2 إدارة TextureAsset

- التحقق من width وheight وformat وحجم RGBA قبل الرفع.
- حساب row pitch وtotal bytes دون overflow.
- إنشاء texture resource وshader resource view كعملية مترابطة؛ لا تسجل view جزئية.
- دعم إعادة الاستيراد تحت GUID نفسه واستبدال كل المراجع التابعة.
- معالجة texture المفقودة أو غير الصالحة عبر fallback آمن ومعلن.
- عدم فك ملفات الصور الخارجية داخل renderer؛ تستقبل البيانات المفكوكة من طبقة الأصول.
- يجب أن تكون سياسة color space وsRGB واضحة ومتوافقة مع material/shader.
- يجب أن تكون mip levels وfiltering وaddress modes قابلة للضبط وفق خصائص المادة وجودة العرض، لا قيماً مبعثرة داخل مسارات الرسم.

### 7.3 embedded textures

إذا وصلت خامة مضمنة مع مادة، يجب التحقق من بياناتها بالطريقة نفسها المتبعة للخامات المستقلة. يجب أن يكون cache key مستقراً طوال عمر الأصل، وألا يعتمد على عنوان ذاكرة مؤقت يمكن إعادة استخدامه بما يسبب تصادم الهوية. كما يجب ضمان تحرير cache عند إزالة الأصل أو عند تبدل device generation.

## 8. Shader pipeline وعقد الثوابت

### 8.1 بناء الشيدرات

- يجب أن يكون مصدر shader واضحاً ومحدداً، مع مصدر موحد أو توليد مضبوط يمنع اختلاف نسخة HLSL بين الملف المضمن وملف المصدر.
- يجب تحديد shader profile المطلوب بناءً على الحد الأدنى المعلن لدعم D3D11.
- يجب إظهار compiler diagnostics كاملة عند الفشل، بما يشمل اسم المرحلة وentry point وprofile ورسالة compiler.
- لا يجوز تجاهل blob الأخطاء أو إرجاع false بلا أي أثر تشخيصي.
- يجب التحقق من إنشاء shader objects وinput layout قبل نشر حالة التهيئة.
- يجب أن تكون shader permutations محددة ومختبرة، لا مشتقة من افتراضات runtime غير موثقة.

### 8.2 Constant-buffer ABI

يجب أن تكون بنية C++ مطابقة لترتيب HLSL register layout، مع:

- محاذاة أحجام constant buffers إلى متطلبات D3D11 (مضاعفات 16 بايت).
- التحقق من sizeof وoffsetof عبر static assertions.
- فصل بيانات المشهد عن المادة وعن skinning.
- عدم إرسال قيم غير finite أو غير مهيأة.
- تحديث كل constant buffer قبل draw الذي يستهلكه.
- عدم مشاركة buffer واحد بين بيانات ذات عمر أو تزامن مختلف بطريقة تؤدي إلى قراءة قيم draw آخر.

تظل registers الحالية في HLSL، مثل b0 للمشهد وb1 للمادة وb2 للـ skinning، عقداً بين CPU وGPU ويجب تغيير الطرفين واختبارهما معاً عند تعديلها.

### 8.3 الإضاءة وPBR

يجب أن يطابق اسم المسار وسلوكه الحسابات المنفذة فعلياً. إذا كان المسار يقدم إضاءة مبسطة أو نموذجاً أولياً، فيجب توثيق ذلك بدقة. أما PBR إنتاجي فيتطلب عقداً واضحاً للـ base color وmetallic وroughness وnormal وocclusion وemissive، وفضاء ألوان خطياً، ومعالجة صحيحة للـ gamma/HDR، وإضاءة وبيئة مناسبة. لا يجوز وصف shader محدود بأنه نظام PBR كامل لمجرد اسم الملف.

## 9. التحويلات والفضاءات والمصفوفات

يجب تعريف اتفاقية واحدة غير ملتبسة للمصفوفات عبر DirectXMath وCPU constant buffers وHLSL.

يجب توثيق:

- row-vector أو column-vector convention.
- ترتيب world/view/projection.
- موضع transpose في مسار النقل.
- handedness وعمق الإسقاط واتجاه المحور الرأسي.
- تفسير مصفوفات runtime transforms ومصفوفات الكاميرا.
- طريقة استخراج camera position من view matrix.
- التعامل مع determinant قريب من الصفر والتحويلات ذات scale صفري أو غير finite.

يجب أن تكون مصفوفة normal هي inverse-transpose المناسبة لتحويل normals، مع معالجة singular transforms بسياسة معلنة. لا يجوز تمرير identity كحل صامت إذا كان ذلك يخفي خطأ هندسياً؛ يجب أن يصاحب fallback تشخيص أو سياسة محددة.

يجب اختبار تحويلات translation وrotation وnon-uniform scale وnegative scale وsingular scale، والتحقق من مواضع ونورمالات النتائج.

## 10. خط الرسم وإعداد الحالة

يجب أن يكون كل draw مستقلاً من ناحية الحالة التي يحتاجها، وأن يحدد بوضوح:

- input layout وvertex/index buffers وstride/offset.
- primitive topology وindex format.
- vertex/pixel shaders.
- constant buffers لكل مرحلة.
- shader resource views وsamplers.
- blend/depth/rasterizer state.
- viewport/scissor إن كانت مسؤولية هذا المسار.
- render target/depth target وفق عقد RenderCore.

يجب ألا يعتمد draw على state متبقية من كائن أو frame سابق. يجب إعادة ضبط الموارد غير المستخدمة، خصوصاً shader resource slots، لتجنب resource hazards. كما يجب عدم تغيير state مشتركة خارج نطاق المسؤولية دون إعادة الحالة أو توثيق ملكيتها.

### 10.1 Grid والمعاينة

إذا كان المحرر يحتاج grid أو preview mesh، فيجب أن تكون هذه موارد editor-only واضحة ومفصولة عن رسم runtime. لا يجوز أن تؤثر على تعداد كيانات المشهد أو على نتائج visibility أو أن تظهر تلقائياً في وضع التشغيل. يجب أن يكون غياب preview mesh حالة طبيعية لا خطأ.

### 10.2 ترتيب الرسم

ينبغي أن يستفيد المسار من RenderItemBatch وRenderQueueBuilder أو من طبقة تجهيز مكافئة معتمدة، بحيث لا يكرر استخراج المشهد لكل pass دون داعٍ. يجب أن تكون opaque وtransparent queues منفصلة؛ opaque يمكن تجميعها حسب pipeline/material مع ترتيب ملائم، بينما الشفاف يرتب back-to-front وفق عمق كاميرا خطي وسياسة blending صحيحة.

لا يجوز خلط شفافية المادة مع مجرد قيمة alpha دون تفعيل blend state وفرز صحيح. إذا لم يدعم المسار الشفاف بعد، فيجب رفض/تصنيف المواد أو توثيق fallback بدلاً من عرضها بترتيب opaque مضلل.

## 11. التكامل مع المشهد والكيانات

- يجب قراءة المكونات من World دون تعديلها.
- يجب تجاهل الكيانات المعطلة أو غير القابلة للرسم وفق قواعد المشهد.
- يجب التحقق من وجود transform وmodel references قبل إصدار draw.
- يجب حل runtime world transform قبل local transform عندما يكون runtime transform صالحاً، وفق عقد runtime.
- يجب التعامل مع asset GUID غير المسجل بطريقة تشخيصية ومحددة.
- يجب عدم افتراض أن وجود ModelComponent يعني توفر GPU resource.
- يجب الحفاظ على صلاحية scene/world طوال مدة القراءة، أو استهلاك snapshot immutable يضمن ذلك.
- يجب ألا يحتفظ renderer بمؤشر إلى مكون أو كيان بعد انتهاء مدة الطلب.

## 12. Visibility وFrustum Culling

يجب أن تكون عملية culling محافظة: لا تستبعد عنصراً قد يكون مرئياً.

- تحول local bounds إلى world bounds بطريقة صحيحة مع الدوران والـ non-uniform scale.
- يجب أن تتعامل bounds مع negative scale.
- يجب أن تكون view/projection matrices المستخدمة هي نفسها التي ستستخدم للرسم.
- يجب ألا يؤدي غياب bounds أو عدم صلاحيتها إلى إسقاط العنصر؛ fallback الصحيح هو اعتباره مرئياً.
- الأصول المتحركة/المشوهة يجب أن تستخدم pose-aware bounds أو bounds موسعة ومحافظة.
- لا يجوز استخدام bounds ساكنة لشبكة متحركة بطريقة تسبب popping.
- يجب التحقق من أن entity IDs التي يعاد رسمها هي نفسها التي اجتازت culling، دون stale IDs أو خلط بين worlds.
- يجب اختبار حالات داخل frustum وخارجه وعلى المستويات القريبة والبعيدة وحدود planes.

## 13. Skeletal Skinning

يجب أن يكون skinning متسقاً بين GPU وCPU:

- التحقق من عدد influences المطابق لعدد vertices.
- التحقق من finite weights وعدم سلبية الأوزان ومجموعها وفق tolerance موثق.
- التحقق من joint indices مقابل عدد joints الفعلي.
- بناء palette من inverse-bind وjoint-global pose وفق convention موحد.
- تحديث palette عند تغير pose دون إعادة رفع mesh كاملاً إذا أمكن.
- تفعيل GPU path فقط عندما تتسع palette والموارد ضمن حد shader profile.
- عدم قطع palette أو تجاهل joints بصمت عند تجاوز الحد.
- استخدام CPU fallback عند تجاوز سعة GPU المعلنة، مع حد أقصى موثق للموارد.
- تحديث vertex buffer للنسخة المشوهة مع الحفاظ على base vertices لإعادة حساب pose لاحق.
- المحافظة على normal/tangent orthogonality وhandedness بعد التشوه.
- عند إزالة skinning، يجب إعادة mesh إلى بياناتها الأساسية وعدم ترك آخر pose مطبق.
- يجب أن تبقى animated bounds محافظة وصحيحة.

أي فشل في بناء palette أو deformation يجب أن يرفض تحديث pose ويحافظ على آخر حالة سليمة.

## 14. Device loss والاستعادة

يجب أن يتكامل renderer مع callbacks الخاصة بـ `D3D11RenderCore` وdevice generation.

### عند فقد الجهاز

- تحرير كل COM resource تابع للجهاز القديم.
- الاحتفاظ ببيانات CPU والأصول اللازمة لإعادة البناء.
- إبطال GPU handles القديمة وعدم إعادة استخدامها.
- جعل `IsInitialized()` يعكس عدم صلاحية الموارد.
- عدم إصدار أوامر إلى immediate context مفقود.

### عند استعادة الجهاز

- إنشاء shaders/input layout/buffers/samplers الثابتة من جديد.
- إعادة رفع textures ثم materials ثم models وفق ترتيب يحافظ على المراجع.
- إعادة بناء preview resource إن وجدت.
- إعادة تطبيق skinning bindings والـ palettes الحالية.
- عدم الإعلان عن النجاح قبل اكتمال كل الموارد الإلزامية.
- التعامل مع فشل أصل منفرد وفق سياسة معلنة، مع تحديد هل يمنع استعادة renderer كله أم يبقى الأصل غير متاح.
- التأكد من أن callbacks لا تعيد استدعاء Initialize بطريقة تؤدي إلى deadlock أو تسجيل callback إضافي.

يجب اختبار دورة فقد/استعادة فعلية على الجهاز، لا الاكتفاء بمحاكاة تغيير flag.

## 15. التزامن وملكية immediate context

D3D11 immediate context ليس مساحة عمل عامة متعددة الخيوط. يجب تحديد خيط render owner صراحة.

- كل استدعاءات immediate context وإنشاء/تحديث الموارد التي تتطلب تنفيذاً على خيط محدد يجب أن تلتزم بعقد D3D11RenderCore/GpuLifetime.
- يمكن السماح لعدة خيوط بطلب تسجيل أو إزالة CPU assets فقط إذا كانت العمليات محمية وتنتج snapshots/commands آمنة.
- يجب ألا تمسك mutex أثناء انتظار GPU fence أو أثناء callback قد يعيد الدخول إلى renderer.
- يجب تجنب deadlocks بين renderer mutex وcore callback mutex وasset resolver.
- يجب تعريف ترتيب القفل وملكية كل map.
- لا يجوز أن تتداخل إزالة مورد مع draw يستخدمه دون ضمان lifetime صحيح.
- إذا كان `D3D11GpuLifetime` هو مسار التقاعد المعتمد، فيجب استخدامه بما يتفق مع قواعد Enqueue/Retire/Process وخيط التنفيذ؛ ولا يجوز تجاوزه بمسار يحرر مورداً ما زالت أوامر GPU تستخدمه.
- يجب أن تكون عمليات shutdown/device loss استثنائية وآمنة حتى مع وجود طلبات أصول معلقة.

## 16. إدارة الأخطاء والتشخيص

يجب أن يوفر التنفيذ تشخيصاً يجيب عن: ما العملية التي فشلت؟ أي asset أو entity؟ أي D3D11 call؟ وما HRESULT أو shader compiler output؟

متطلبات أساسية:

- لا تبتلع HRESULT أو shader diagnostics.
- صنف الفشل إلى input validation، resource allocation، shader compilation، device lost، invalid state، أو synchronization.
- لا تترك خرائط CPU وGPU في حالة متناقضة بعد الفشل.
- استخدم replacement-then-swap أو نمط معاملة عند استبدال الموارد.
- لا تحول الفشل إلى نجاح افتراضي أو draw صامت غير مفهوم.
- لا ترمِ استثناءات عبر دوال noexcept.
- تجنب logging داخل حلقات draw لكل عنصر دون rate limiting.
- أتح أدوات قياس لأعداد draw calls وbatches والموارد المرفوعة وعمليات fallback وأسباب culling وفشل الاستعادة.

## 17. الأداء وقابلية التوسع

يجب أن يكون المسار قابلاً للتوسع إلى مشاهد كبيرة دون تضخم غير مبرر في CPU/GPU cost.

- لا تعِد إنشاء الموارد الثابتة كل frame.
- قلل UpdateSubresource المتكرر، واجمع بيانات per-frame/per-draw وفق استراتيجية مدروسة.
- اجمع draw calls حسب pipeline/material عندما لا يكسر ذلك ترتيب الشفافية.
- تجنب البحث الخطي المتكرر عن material لكل range في المسارات الساخنة، واستخدم فهارس/خرائط مشتقة عند الحاجة.
- لا تنشئ `unordered_set` أو vectors كبيرة كل frame دون قياس؛ أعد استخدام buffers أو استخدم بنية frame-local مناسبة.
- لا تعالج كل كيانات المشهد عدة مرات إذا أمكن استخراج snapshot واحد.
- حافظ على حدود GPU memory واستخدم cache eviction محدداً عند الحاجة.
- قس CPU submission time وGPU time وupload bytes وdraw count وbatch count وculling ratio.
- يجب قياس الأداء على مشاهد مرجعية بأحجام وتعقيدات مختلفة، لا الاكتفاء بانطباع بصري.

## 18. الاختبارات المطلوبة

يجب أن تتجاوز الاختبارات مجرد التحقق من أن الدوال تعيد true.

### 18.1 اختبارات دورة حياة الأصول

- رفع mesh صحيح ورفض mesh فارغ أو indices خارج النطاق.
- استبدال GUID نفسه والتحقق من تحديث vertex/index buffers.
- إزالة model/material/texture والتحقق من عدم بقاء روابط قديمة.
- ClearModelAssets والتحقق من تنظيف جميع الخرائط والموارد التابعة.
- تسجيل assets قبل جاهزية الجهاز ثم استعادتها بعد Initialize.
- فشل upload والتحقق من بقاء النسخة السابقة سليمة.
- استبدال texture والتحقق من تحديث كل material/batch مستخدم لها.
- إزالة texture والتحقق من fallback وعدم وجود stale SRV.

### 18.2 اختبارات هندسية وABI

- التحقق من مواضع vertices بعد الرفع دون تحجيم أو تحوير.
- التحقق من normals وtangents وhandedness.
- UV degenerate triangles وzero-area triangles وnon-finite input.
- فحص offsets وstride وconstant buffer sizes.
- اختبار التحويلات والمصفوفات بما يشمل non-uniform وnegative scale.

### 18.3 اختبارات الرسم

- draw لمشهد يحوي عدة كيانات وأصول ومواد.
- entity معطّل أو يفتقد transform/model أو asset غير موجود.
- material override وtexture override وتحديد أولوية كل منهما.
- التحقق من grid/preview لا يظهران في runtime.
- التحقق من depth/blend/culling state وعدم تسرب state بين draws.
- opaque وtransparent sorting إن كان المسار يدعمهما.
- frustum culling مع حدود متحركة وثابتة وحالات حدودية.

### 18.4 اختبارات Skinning

- GPU palette ضمن الحد.
- CPU fallback فوق الحد.
- invalid joints/weights/matrices.
- تحديث pose عدة مرات والتحقق من vertex output.
- إزالة skinning والعودة إلى base mesh.
- pose-aware bounds تمنع popping.

### 18.5 اختبارات الجهاز والتزامن

- فقد الجهاز ثم استعادته وإعادة بناء كل الموارد.
- فشل إعادة إنشاء shader أو texture أو model.
- Shutdown مكرر.
- تبديل assets أثناء وجود طلبات render متزامنة وفق العقد المسموح.
- عدم تحرير COM resources قبل اكتمال GPU work.
- عدم وجود deadlocks أو data races في الاختبارات المخصصة.

### 18.6 اختبارات التكامل

يجب التحقق من سلسلة الأصول الحقيقية: استيراد/cooking في Level 2، حل asset references، تسليم MeshAsset/MaterialDefinition/TextureAsset، رفعها في ModelRendering، ثم رسمها في D3D11 runtime أو viewport. يجب أن تستخدم الاختبارات أصولاً فعلية أو fixtures معلومة، لا mocks توحي بنجاح مسار GPU دون تنفيذه.

## 19. معايير القبول النهائية

لا يعد الملف جاهزاً للإنتاج إلا عند تحقق ما يلي:

1. التزامه الكامل بواجهة SceneRenderer وعدم تسريب تفاصيل backend إلى المستهلكين.
2. عدم امتلاكه للمشهد أو نافذة العرض أو جهاز D3D11.
3. صحة Vertex ABI وconstant-buffer ABI مع HLSL.
4. التحقق الآمن من mesh/index/material/texture inputs قبل GPU allocation.
5. الحفاظ على إحداثيات الأصول المحلية دون تحجيم عرضي.
6. اتساق material/texture references بعد التسجيل والاستبدال والإزالة.
7. صحة المصفوفات وnormal transforms وcamera position.
8. عدم فقد عناصر مرئية بسبب bounds أو culling غير محافظة.
9. تطابق نتائج skinning بين المسارين ضمن tolerance موثق.
10. استعادة GPU resources من بيانات CPU بعد device recreation.
11. سلامة التزامن وCOM lifetime وimmediate-context ownership.
12. تشخيص كل فشل جوهري دون ابتلاع HRESULT أو shader errors.
13. وجود اختبارات GPU/integration فعلية تغطي دورة حياة الموارد والرسم.
14. وجود قياسات أداء قابلة لإعادة الإنتاج.
15. عدم وجود placeholders أو نجاح مصطنع أو سلوك غير موثق في المسارات الأساسية.

## 20. قواعد التطوير والصيانة

- حافظ على هذا الملف مخصصاً لتنفيذ D3D11؛ ضع الخوارزميات المشتركة أو المنطق backend-neutral في وحدات مستقلة.
- عند إضافة shader input أو material property، حدّث C++ vertex/constant ABI وHLSL وasset contract والاختبارات في تغيير متسق.
- عند تغيير device lifecycle، راجع D3D11RenderCore وD3D11GpuLifetime وRuntimeAssetResolver واختبارات الاستعادة.
- عند تغيير culling أو transforms، راجع FrustumCulling وRenderItem وruntime transform contracts.
- عند تغيير skinning، راجع SkinningPass وPBRVertex.hlsl وبيانات rig/pose واختبارات GPU/CPU fallback.
- لا تضف اعتماداً جديداً أو pass رسوميّاً دون تحديد مالكه وعقده واختباراته.
- لا توسع واجهة SceneRenderer لمتطلب D3D11 خاص؛ أبقِ التفاصيل الخاصة في التنفيذ أو في واجهة backend صريحة عند الضرورة.
- وثق القيود الحقيقية للـ feature level وshader profile وعدد joints وحجم الموارد.

## 21. الملفات والعقود المرتبطة

يجب مراجعة هذا الملف وتحديثه بالتزامن مع العقود التالية عند أي تغيير مؤثر:

| المسار | سبب الارتباط |
|---|---|
| `ModelRendering/src/Renderer/D3D11SceneRenderer.hpp` | ملكية الموارد والواجهة الداخلية وخرائط CPU/GPU |
| `ModelRendering/include/GPlatform/Renderer/SceneRenderer.hpp` | الواجهة المجردة وSceneRenderRequest |
| `ModelRendering/include/GPlatform/Renderer/SkinningPass.hpp` و`src/Renderer/SkinningPass.cpp` | التحقق من influences وبناء palette وCPU deformation |
| `ModelRendering/Shaders/PBRVertex.hlsl` | Vertex input وmatrix/skinning constant-buffer ABI |
| `ModelRendering/src/Renderer/PBRVertexShaderSource.hpp.in` | تضمين مصدر vertex shader في البناء |
| `ModelRendering/tests/D3D11SceneRendererAssetLifecycleTests.cpp` | اختبارات رفع الأصول ودورة الحياة وskinning |
| `Direct3D11RenderCore/include/GPlatform/Renderer/D3D11RenderCore.hpp` | الجهاز والسياق والـ swap chain والـ callbacks |
| `Direct3D11RenderCore/include/GPlatform/Renderer/D3D11GpuLifetime.hpp` | ملكية GPU work وتقاعد الموارد |
| `Direct3D11RenderCore/src/Renderer/D3D11RenderCore.cpp` | فقد الجهاز واستعادته وإنشاء موارد الإطار |
| `SceneRendering/include/GPlatform/Renderer/RenderItem.hpp` و`RenderQueueBuilder.hpp` | بيانات العرض المحايدة وتجهيز قوائم الرسم |
| `Visibility/include/GPlatform/Renderer/FrustumCulling.hpp` | bounds وقرار الظهور |
| `RuntimeRenderer/src/Renderer/D3D11RuntimeRenderer.cpp` | استدعاء renderer ضمن دورة runtime |
| `RuntimeRenderer/src/Renderer/RuntimeAssetResolver.cpp` | حل الأصول ومزامنتها مع renderer |
| Level 2 AssetCooking integration tests | إثبات عبور الأصول الحقيقية من الاستيراد إلى العرض |

هذه قائمة بالعقود ذات الصلة المباشرة وليست قائمة بكل ملفات المستودع.

## 22. تعريف الاكتمال

يكون `D3D11SceneRenderer.cpp` مكتملاً عندما ينفذ دورة عرض موثوقة من بيانات أصل صحيحة إلى draw calls صحيحة، مع توافق كامل بين CPU وHLSL، وإدارة متماسكة للأصول والمواد والخامات، وتحويلات وvisibility وskinning سليمة، واستعادة موثوقة بعد فقد الجهاز، وملكية موارد GPU آمنة، واختبارات تثبت السلوك الفعلي.

المعيار ليس مجرد ظهور مجسم على الشاشة. المعيار هو صحة دورة الحياة الكاملة: تسجيل الأصل، رفعه، ربطه بمادة وخامة، استخدامه في مشهد، رسمه وفق الكاميرا والرؤية، تحديثه أو استبداله أو إزالته، التعامل مع الفشل، ثم استعادة الموارد بعد إعادة إنشاء الجهاز دون فقد بيانات المصدر أو فساد حالة العرض.

**هذه مواصفات الوجهة الهندسية المطلوبة، وليست شهادة بأن التنفيذ الحالي يحقق كل بند منها.**
