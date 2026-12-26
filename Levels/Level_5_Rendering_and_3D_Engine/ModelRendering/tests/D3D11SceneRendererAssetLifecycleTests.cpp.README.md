# المواصفة الهندسية المرجعية لاختبارات دورة حياة أصول D3D11 في SceneRenderer

## 1. الغرض من هذه الوثيقة

تحدد هذه الوثيقة العقد الهندسي ومعايير الجودة والسلوك الذي يجب أن يثبته الملف:

`tests/D3D11SceneRendererAssetLifecycleTests.cpp`

هذا الملف هو مجموعة اختبارات تكامل/عقد على مستوى نظام **ModelRendering**، وهدفه إثبات أن تنفيذ `D3D11SceneRenderer` يستطيع استقبال أصول النموذج والخامة والمادة، تحويلها إلى موارد Direct3D 11، استعمالها بأمان أثناء تقديم المشهد، ثم استبدالها أو إزالتها أو استعادة مواردها من دون فساد أو تسرب أو استعمال لمورد منتهي الصلاحية.

هذه الوثيقة تصف **الحالة الهندسية المستهدفة**. وجود بند هنا لا يعني أن الاختبار أو التنفيذ الحالي يحققه بالفعل، ولا تعد هذه الوثيقة بديلاً عن تشغيل الاختبارات على Windows/D3D11.

## 2. موضع الاختبار وملكيته

- المستوى: Level 5 — Rendering and 3D Engine.
- النظام المالك: ModelRendering.
- المصدر المختبر: `src/Renderer/D3D11SceneRenderer.cpp` وواجهته الداخلية `src/Renderer/D3D11SceneRenderer.hpp`.
- العقد المحايد: `include/GPlatform/Renderer/SceneRenderer.hpp`.
- هدف CMake: `GPlatformD3D11SceneRendererAssetLifecycleTests`.
- اسم CTest: `GPlatform.D3D11SceneRendererAssetLifecycle`.

يجب أن يبقى هذا الاختبار بجوار النظام الذي يختبره، وأن يرتبط بهدف المكتبة المالكة `GPlatformModelRendering` وبهدف RenderCore الذي يوفر جهاز D3D11. لا ينبغي نقل الاختبار إلى اختبارات جذر المستودع أو تحويله إلى اختبار عام لا يملك تفاصيل التنفيذ التي يحتاجها.

هذا الاختبار ليس بديلاً عن اختبار التكامل العابر للمستويات `GPlatform.ThreeDAssetPipelineIntegration`. الاختبار الحالي مسؤول عن دورة حياة renderer وموارده؛ أما اختبار AssetCooking فيثبت عبور أصل حقيقي من الاستيراد والطبخ والحل إلى الرفع والرسم.

## 3. حدود المسؤولية

### ما يجب أن يثبته الاختبار

1. صحة قبول الأصول الصالحة ورفض المدخلات غير الصالحة قبل نشر حالة جزئية.
2. سلامة رفع Mesh وMaterial وTexture إلى موارد GPU.
3. صحة استبدال الأصل الذي يحمل المعرف نفسه، وإزالة الأصل، وتنظيف كل الارتباطات التابعة.
4. بقاء النسخة المنشورة سابقاً قابلة للاستخدام عند فشل استيراد/رفع بديل.
5. صحة ربط دفعات النموذج بموادها وخاماتها وفق معرفات الأصول.
6. المحافظة على بيانات النموذج المحلية، وصحة بنية الرؤوس وبيانات Normal/Tangent/UV.
7. صحة GPU skinning وCPU fallback وتحديث pose وإزالة بيانات الجلد.
8. سلامة التزامن وفق العقد المعلن بين خيط العرض وطلبات الأصول.
9. عدم تحرير موارد COM أو بيانات CPU قبل انتهاء كل استخدام لها.
10. صحة دورة فقد جهاز D3D11 واستعادته وإعادة بناء الموارد من بيانات CPU.
11. سلامة Shutdown والتدمير والتنظيف حتى بعد فشل جزئي أو تكرار الاستدعاء حيث يسمح العقد بذلك.
12. أن تكون نتائج الاختبار قابلة للتشخيص وإعادة الإنتاج، لا مجرد عدم حدوث crash في تشغيل واحد.

### ما لا يملكه الاختبار

- لا ينشئ محرك عرض أو جهاز D3D11 موازياً لـ `D3D11RenderCore`.
- لا يعيد اختبار تفاصيل إنشاء swap chain أو back buffer أو resize التي يملكها Direct3D11RenderCore.
- لا يعيد تنفيذ AssetRegistry أو AssetCooking أو AssetPipeline أو RuntimeAssetResolver.
- لا يختبر ملكية World/ECS أو يسمح بتعديل المشهد من داخل renderer.
- لا يفرض أن يكون `SceneRenderer` المحايد على علم بـ D3D11 أو COM.
- لا يختبر جودة الصورة بصرياً عبر مقارنة screenshots ما لم توجد آلية golden-image مستقرة ومبررة.
- لا يطلق GitHub Actions أو يغير سياسات CI.

## 4. مصادر الحقيقة والعقود التي يجب احترامها

ينبغي أن يظل الاختبار متوافقاً مع الملفات التالية، وأن يراجعها المطور عند تعديل أي عقد مؤثر:

| الملف/النظام | العقد الذي يقدمه |
|---|---|
| `ModelRendering/include/GPlatform/Renderer/SceneRenderer.hpp` | الواجهة المحايدة: Initialize، IsInitialized، Render، Shutdown وبيانات SceneRenderRequest |
| `ModelRendering/src/Renderer/D3D11SceneRenderer.hpp` | واجهات تسجيل وإزالة الأصول، موارد GPU، خرائط CPU، skinning وملكية renderer |
| `ModelRendering/src/Renderer/D3D11SceneRenderer.cpp` | السلوك الفعلي للرفع والرسم والاستبدال والإزالة والاستعادة |
| `ModelRendering/include/GPlatform/Renderer/SkinningPass.hpp` و`src/Renderer/SkinningPass.cpp` | التحقق من influences، بناء bone palette، وتشويه CPU |
| `ModelRendering/Shaders/PBRVertex.hlsl` | ABI مدخلات vertex وconstant buffers وحد GPU skinning |
| `Direct3D11RenderCore/include/GPlatform/Renderer/D3D11RenderCore.hpp` | ملكية الجهاز والسياق والجيل وإشعارات فقد/استعادة الجهاز |
| `Direct3D11RenderCore/include/GPlatform/Renderer/D3D11GpuLifetime.hpp` | طابور العمل وتقاعد COM/CPU resources بعد اكتمال GPU |
| `SceneRuntimeSynchronization/.../RenderSnapshot.hpp` | حدود بيانات المشهد/لقطة العرض وثباتها |
| `RuntimeRenderer/.../RuntimeAssetResolver.cpp` | نشر الأصول المحلولة إلى renderer والاحتفاظ بالـ leases |
| `AssetCooking/tests/ThreeDAssetPipelineIntegrationTests.cpp` | اختبار مستقل للمسار الحقيقي من glTF إلى GPU |

تبقى ملكية الهوية الدائمة للأصول في Level 2، وملكية World/Scene في Level 3، وملكية الجهاز والسياق وتقاعد GPU في Direct3D11RenderCore. لا يجوز أن تفسر اختبارات ModelRendering هذه الحدود على نحو ينشئ مالكاً ثانياً.

## 5. نموذج الاختبار والبنية المقترحة

ينبغي تنظيم المصدر إلى مجموعات واضحة، حتى لو بقي في ملف ترجمة واحد:

- **Fixtures:** إنشاء نافذة Win32 مؤقتة، MeshAsset صالح، مادة، خامة، scene صغير، ومصفوفات معروفة.
- **GPU readback helpers:** نسخ نطاق محدد من buffer/texture إلى staging resource وقراءة البيانات بعد التزامن الصحيح.
- **Lifecycle tests:** initialize، register، replace، remove، clear، shutdown، restore.
- **Validation/failure tests:** مدخلات مشوهة، موارد ناقصة، وفشل D3D11 مصطنع عبر seam اختبار مضبوط.
- **Concurrency tests:** producer threads لطلبات CPU asset، وخيط render واحد يملك Immediate Context.
- **Skinning tests:** GPU palette وCPU deformation ومقارنة النتائج.
- **Device recovery tests:** فقد الجهاز، إعادة إنشاء الجهاز، وإعادة بناء موارد renderer.
- **Test runner:** تشغيل جميع الحالات مع تقرير فشل واضح وإرجاع exit code غير صفري.

يجب أن تكون أسماء الاختبارات وصفية، وأن تكون كل حالة مستقلة في الإعداد والتنظيف. تجنب الاعتماد على ترتيب تنفيذ الحالات أو على حالة GPU تركتها حالة سابقة.

## 6. بيئة التشغيل وتهيئة الاختبارات

لأن الاختبار يتعامل مع D3D11 وWin32، فهو اختبار منصة Windows وليس اختباراً محمولاً لكل الأنظمة.

يجب أن:

1. يتحقق من توافر Windows وواجهة D3D11 المدعومة قبل بدء الحالة، ويعلن بوضوح عن عدم توافر البيئة بدلاً من تحويل الاختبار إلى نجاح صامت.
2. ينشئ نافذة مخفية/غير تفاعلية بأبعاد ثابتة وصالحة، ويضمن تسجيل فئة النافذة مرة واحدة وتنظيفها حتى عند فشل خطوة وسيطة.
3. ينشئ `D3D11RenderCore` واحداً ويستخدم جهازه وسياقه، ثم ينشئ renderer تابعاً له.
4. يحدد خيط render owner بوضوح؛ لا يجوز استخدام Immediate Context بالتوازي من worker thread.
5. يستخدم WARP عند الحاجة إلى بيئة اختبار افتراضية مستقرة، مع إضافة اختبار منفصل للجهاز العتادي عند توفره. يجب عدم اعتبار WARP إثباتاً لتوافق جميع تعريفات GPU.
6. يحدد سياسة Debug Layer: تفعيلها عندما تكون متاحة، وجمع رسائلها ذات الصلة، وعدم جعل غياب SDK layer سبباً لفشل غير مبرر.
7. يضمن تنظيف renderer قبل core، ثم النافذة وفئة النافذة، مع RAII guards لكل مورد نظامي.
8. يتجنب `assert` وحده إذا كان تعطيل assertions ممكناً في إعداد البناء؛ يجب أن تكون شروط الاختبار فعالة في تكوينات الاختبار، وأن ينتج الفشل exit code غير صفري ورسالة مفيدة.

يجب أن يكون لكل اختبار حد زمني معقول، وأن تنتهي خيوط العمل دائماً قبل تدمير renderer أو core.

## 7. دورة حياة renderer الأساسية

يجب إثبات الحالات التالية:

### 7.1 التهيئة والإغلاق

- Initialize على core جاهز ينجح مرة واحدة ويجعل IsInitialized متسقاً.
- تكرار Initialize يتبع عقداً محدداً: نجاح idempotent إن كان مدعوماً، أو رفض آمن بلا موارد مكررة.
- Initialize مع core غير جاهز أو جهاز مفقود يفشل بوضوح.
- فشل جزئي في إنشاء shader أو input layout أو buffers أو sampler لا يترك renderer في حالة initialized زائفة.
- بعد الفشل الجزئي يمكن إجراء Shutdown بأمان، ثم إعادة المحاولة بعد إصلاح السبب.
- Shutdown يحرر كل موارد renderer ويفصل callbacks المسجلة، ولا يحرر موارد core التي لا يملكها.
- تكرار Shutdown والمدمر بعده لا يؤديان إلى double release أو access violation.
- IsInitialized يعكس صلاحية موارد renderer الفعلية، لا مجرد أن Initialize سبق أن أعيدت منه قيمة true.

### 7.2 ترتيب الملكية

يجب أن يبقى `D3D11RenderCore` مالك الجهاز والسياق والـ swap chain. يحتفظ renderer بمراجع COM للموارد التي أنشأها لنفسه فقط، ويستعمل core لإنشاء الموارد وتلقي إشعارات دورة حياة الجهاز.

يجب اختبار الترتيب الصحيح لإغلاق renderer قبل core. وإذا كان عقد النظام يسمح بإشعار renderer بفقد الجهاز أثناء إغلاق core، فيجب اختبار هذا المسار صراحة.

## 8. دورة حياة MeshAsset

### 8.1 الرفع الصحيح

باستخدام MeshAsset صغير معلوم البيانات، يجب إثبات:

- قبول mesh صالح ذي vertices وindices صالحة.
- إنشاء Vertex Buffer وIndex Buffer بأحجام تتفق مع عدد العناصر وstride وصيغة الفهرس.
- تطابق أول وآخر vertex بعد GPU readback مع المصدر ضمن tolerance محدد.
- عدم خبز World Transform أو Preview Transform داخل بيانات الأصل؛ تبقى إحداثيات vertices في asset/local space.
- عدم تجاوز حساب ByteWidth حدود UINT أو حجم الموارد المدعوم.
- أن تكون جميع حقول vertex المرسلة إلى Input Layout موجودة وبالترتيب والـ offsets والـ formats المطابقة لـ HLSL.
- عدم الاعتماد على padding غير مضمون في بنية C++؛ يجب اختبار `sizeof` و`offsetof` للعقد الثابت أو استعمال بنية upload ذات ABI صريح.
- صحة Local Bounds أو تعليمها غير صالحة بوضوح إذا لم تتوفر بيانات كافية.

### 8.2 المدخلات غير الصالحة

يجب رفض كل حالة مناسبة، على الأقل:

- mesh فارغ أو بلا vertices.
- indices فارغة أو غير صالحة وفق سياسة النظام.
- index يشير خارج vertices.
- عدد vertices/indices يؤدي إلى overflow في حساب حجم buffer.
- بيانات position/normal/tangent/UV تحتوي NaN أو Infinity.
- نطاقات material ranges خارج index buffer أو متداخلة دون سماح صريح.
- بيانات هندسية degenerate لا يمكن منها توليد tangent موثوق؛ يجب تطبيق fallback موثق أو رفض الأصل وفق السياسة.
- معرف أصل فارغ أو غير صالح وفق عقد الهوية.

لا يكفي أن تعيد الدالة false؛ يجب إثبات أن الرفض لم ينشر GPU resource جزئياً ولم يفسد أصلًا سابقاً يحمل المعرف نفسه.

### 8.3 استبدال وإزالة النموذج

- تسجيل نموذج بمعرف جديد ينشئ مورداً قابلاً للاستخدام.
- تسجيل نموذج جديد بالمعرف نفسه يستبدل النسخة القديمة كوحدة متماسكة.
- إذا فشل بناء النسخة الجديدة، تبقى النسخة السابقة وبياناتها وارتباطاتها قابلة للاستخدام.
- إزالة نموذج تزيل GPU buffers وCPU source reference وskin binding والدفعات/المراجع التابعة وفق عقد الملكية.
- ClearModelAssets يزيل كل النماذج والبيانات التابعة دون حذف المواد والخامات المستقلة إلا إذا نص العقد على ذلك.
- إعادة تسجيل المعرف بعد الإزالة تنشئ جيلاً جديداً ولا تسمح لمراجع قديمة بالعودة إلى الحياة.
- يجب اختبار عدم وجود تداخل بين معرفين مختلفين أو تسرب بيانات أحدهما إلى الآخر.

## 9. دورة حياة TextureAsset

ينبغي أن يغطي الاختبار:

- خامة RGBA8 صحيحة ذات width/height موجبين وبيانات بحجم محسوب دون overflow.
- رفض البيانات الناقصة أو الزائدة أو الأبعاد غير الصالحة أو صيغة غير مدعومة.
- إنشاء Texture2D وShader Resource View صالحين.
- التحقق من أبعاد المورد وصيغته ومحتوى texels عبر staging readback عند الحاجة.
- استبدال texture بالمعرف نفسه مع تحديث كل مستهلك فعلي وفق سياسة renderer.
- إزالة texture دون ترك SRV قديم في material batch أو cache.
- السلوك عند غياب texture: fallback معلن أو عدم رسم الدفعة وفق العقد، لا stale binding.
- عدم استخدام SRV بعد فقد الجهاز أو بعد إزالة الأصل.
- عدم خلط texture asset identity مع عنوان COM أو عنوان GPU.

يجب أن تراعي الحالات المستقبلية mip levels وformat/color space وsampler policy إذا أصبحت هذه الخصائص جزءاً من Asset contract؛ لا تفترض أن RGBA8 بمستوى mip واحد هو الصيغة الدائمة الوحيدة.

## 10. دورة حياة MaterialAsset والربط بين الأصول

يجب إثبات أن المادة والدفعة والخامة تشكل علاقة متسقة:

1. تسجيل مادة صحيحة والتحقق من قيمها الرقمية finite وضمن الحدود التي يحددها العقد.
2. ربط material ID بالدفعات التي تشير إليها عبر MaterialRange أو مراجع Mesh.
3. حل diffuse texture ID إلى TextureAsset/SRV صحيح.
4. تطبيق أولوية material override وtexture override إن كان Scene contract يدعمهما.
5. تبديل مادة أو خامة مع بقاء بقية النموذج سليمة.
6. إزالة مادة أو خامة مع تطبيق fallback محدد وعدم الاحتفاظ بمرجع stale.
7. دعم المادة المضمنة في MeshAsset مقابل المادة المسجلة خارجياً وفق قاعدة أولوية موحدة.
8. التحقق من أن جميع ranges تقع داخل Index Buffer وأن indexCount ملائم لطوبولوجيا الرسم.
9. عدم استخدام خرائط متوازية بطريقة تسمح باختلاف مفاتيحها أو قيمها؛ إذا استُخدمت، يجب اختبار invariant اتساقها بعد كل عملية.
10. اختبار معرف مادة مفقود، خامة مفقودة، ومواد متعددة في mesh واحد.

يجب اختبار النتيجة عبر state/resource readback أو instrumentation موثوق، وليس فقط التأكد من نجاح SetMaterialAsset.

## 11. صحة Vertex ABI والتحويلات الهندسية

يجب أن يتضمن الاختبار بيانات غير متناظرة وقيم موضعية غير وحدية حتى يكشف التحويل العرضي أو تبديل المحاور.

التحقق المطلوب:

- POSITION وCOLOR وNORMAL وTANGENT وTEXCOORD، إضافة إلى BLENDINDICES وBLENDWEIGHT عند تفعيل skinning.
- stride وoffset وDXGI_FORMAT متطابقة بين C++ وInput Layout وHLSL.
- الحفاظ على local-space coordinates بعد الرفع.
- توليد tangent من positions/UVs عندما تسمح البيانات، مع معالجة UV degeneracy وzero-area triangles وfinite checks.
- normal vector يبقى اتجاهياً ولا يتأثر بترجمة World.
- orthogonality بين normal وtangent بعد التحويل/الجلد ضمن tolerance.
- الحفاظ على tangent handedness، مع مراعاة determinant للتحويلات ذات negative scale.
- اختبار identity وtranslation وrotation وuniform scale وnon-uniform scale وnegative scale.
- صحة normal matrix عند non-uniform scale، والتعامل الآمن مع singular/near-singular transforms.
- توثيق convention للمصفوفات (row/column vector، storage، transpose) ومطابقته لـ DirectXMath وHLSL.

لا ينبغي استخدام اختبار أول vertex وحده لإثبات ABI كامل؛ يجب فحص عدة vertices وحقول وبيانات حدية.

## 12. Skinning: GPU وCPU

الاختبار مسؤول عن إثبات أن تكامل renderer مع SkinningPass لا يغير معنى بيانات الهيكل العظمي.

### 12.1 صحة البيانات

- عدد SkinningInfluence يساوي عدد vertices.
- كل وزن finite وغير سالب.
- مجموع الأوزان يطابق tolerance الموثق، مع سياسة واضحة للأوزان الصفرية بالكامل.
- joint index لكل وزن موجب يقع داخل عدد joints.
- inverse bind وjoint global pose متساويان في العدد وغير محتويين على NaN/Infinity.
- palette الناتجة finite وتستخدم convention المصفوفات المتفق عليه.
- رفض pose غير صالح يحافظ على آخر pose صالح بالكامل.

### 12.2 GPU path

- عدد joints ضمن `SkinningPass::MaxGpuBoneCount` يتيح GPU path.
- تحديث pose يحدّث palette دون إعادة رفع mesh الأساسي بلا ضرورة.
- shader constant buffer لا يتجاوز حجمه/حدوده.
- joints/weights في Vertex Buffer تطابق ترتيب semantics في HLSL.
- اختبار pose ذات ترجمة ودوران ومصفوفة غير identity، مع مقارنة موضع vertex المتوقع.
- لا يسمح shader بتجاهل joint صالح بصمت أو قراءة خارج palette.

### 12.3 CPU fallback

- تجاوز حد GPU لا يؤدي إلى قص palette أو تجاهل joints.
- rig ضمن `MaxCpuBoneCount` يستخدم CPU fallback كاملاً.
- مقارنة vertices الناتجة مع مرجع رياضي معروف، وقياس فروق GPU/CPU ضمن tolerance حيثما تتطابق conventions.
- لا يتم تشويه بيانات base mesh نفسها بطريقة تراكمية؛ كل pose جديد يُحسب من المصدر الأصلي.
- normals/tangents يعاد تطبيعها وإعادة تعامدها حسب العقد.
- تجاوز الحد الأقصى لـ CPU أو invalid joint يرفض العملية ويحافظ على الحالة السابقة.
- إزالة skinning تعيد النموذج إلى base vertices أو الحالة غير المتحركة المعتمدة.
- اختبار zero-weight vertex وفق fallback الموثق.

## 13. مشهد الاختبار وثبات بيانات Scene

يجب إنشاء Scene صغيرة حقيقية باستخدام عقود Level 3، ثم إضافة Model/Transform/Material/Texture components اللازمة.

ينبغي أن يغطي الاختبار:

- مشهداً فارغاً.
- كيانا صالحاً يملك Transform وModel ويرتبط بأصل مسجل.
- كيانات تفتقد مكوناً مطلوباً.
- كياناً يشير إلى asset ID غير موجود.
- كيانات معطلة أو غير قابلة للرسم وفق flags الموجودة فعلياً في Scene contract.
- إنشاء/حذف كيان بين إطارات الرسم.
- حذف الكيان بعد بناء بيانات العرض وقبل الإطار التالي، دون الاحتفاظ بمؤشر إلى مكون منتهي الصلاحية.
- تعدد الكيانات التي تشترك في أصل واحد.
- مشهدين مختلفين يستخدمان asset ID نفسه دون تلوث حالة بينهما.

يجب أن يظل World/Scene ثابتاً طوال مدة قراءة renderer، أو أن يستهلك renderer RenderSnapshot immutable وفق العقد. لا يثبت اختبار حذف الكيانات بين الإطارات سلامة تعديل World بالتزامن مع قراءة World داخل الإطار نفسه. إذا لم يكن التعديل المتزامن مدعوماً، يجب ألا يصنع الاختبار سباقاً غير معرف ثم يسميه اختبار concurrency ناجحاً.

## 14. التزامن وملكية Immediate Context

يجب التمييز بوضوح بين:

- **Render thread:** المالك الوحيد لعمليات Immediate Context وأعمال GPU التي يتطلب عقد D3D11GpuLifetime تنفيذها عليه.
- **Worker threads:** يمكنها إنشاء/تحضير CPU-side immutable assets أو إرسال طلبات/أوامر آمنة إذا كانت الواجهة تدعم ذلك.
- **Scene owner:** مسؤول عن ثبات بيانات Scene/World أثناء استهلاكها.

لا يجوز أن يستدعي worker thread `Map` أو `CopySubresourceRegion` أو `UpdateSubresource` أو أوامر Immediate Context مباشرة بالتوازي مع Render thread.

اختبارات التزامن المطلوبة:

1. استبدال CPU asset payloads من عدة منتجين مع تنفيذ renderer للعرض على خيطه المالك.
2. تداخل طلبات add/replace/remove لنفس المعرفات، مع تعريف ترتيب النشر والنتيجة النهائية.
3. إزالة أصل بينما توجد draw submissions تستخدم snapshot قديم، وإثبات بقاء COM resources حية حتى اكتمال GPU work.
4. Shutdown أثناء وجود طلبات معلقة: إما انتظار/إلغاء منظم أو رفض آمن، وفق العقد.
5. فقد الجهاز أثناء وجود عمل منتظر: إلغاء أو إسقاط أو إعادة جدولة الأعمال القديمة وفق generation token، ومنع تنفيذها على الجهاز الجديد.
6. منع deadlock بين mutex الخاص بالrenderer وcallback registry وGpuLifetime.
7. اختبار reentrancy إذا كانت callbacks قد تستدعي API من جديد؛ وإلا توثيق منعها.

يجب أن تكون الاختبارات حتمية قدر الإمكان: استخدم barriers/latches أو test hooks لتحديد نقاط التداخل، ولا تعتمد على `yield` أو عدد إطارات ثابت كدليل وحيد على حدوث السباق المطلوب.

## 15. GPU lifetime وCOM retirement

وجود `ComPtr` يمنع تحرير COM object من CPU عند زوال آخر مرجع، لكنه لا يثبت وحده أن المورد لم يعد مستخدماً من أوامر GPU غير المكتملة.

لذلك يجب اختبار التكامل مع `D3D11GpuLifetime`:

- عند استبدال أو إزالة مورد استُخدم في أوامر سابقة، يبقى المرجع محفوظاً حتى إشارة اكتمال GPU المناسبة.
- Retire لمورد COM أو CPU payload لا يفقد المرجع عند وجود batch قيد التنفيذ.
- تنفيذ Process/WaitIdle/Shutdown على render thread فقط.
- معالجة فشل enqueue/retire بطريقة لا تؤدي إلى تحرير مبكر.
- عدم إعادة استخدام completion query قبل اكتمال batch السابق.
- لا يحدث انتظار غير محدود؛ تستخدم المهلات وسياسة device-lost موثقة.
- عند فقد الجهاز، AbandonDevice لا يخلط موارد الجيل القديم بموارد الجيل الجديد.
- بعد اكتمال GPU work، تتحرر الموارد المتقاعدة فعلاً ويعود عداد retained resources إلى القيمة المتوقعة.

يجب ألا يعتمد اختبار التحرير على تعداد COM references الداخلي وحده؛ الأفضل الجمع بين counters المعلنة وGPU event query وDebug Layer أو instrumentation مخصص.

## 16. فقد الجهاز والاستعادة

هذه دورة حياة أساسية وليست حالة استثنائية يمكن تجاهلها.

### عند فقد الجهاز

- يوقف renderer إصدار أوامر GPU إلى الجهاز القديم.
- يحرر الموارد التابعة للجهاز فقط، ولا يحذف CPU MeshAsset/MaterialDefinition/TextureAsset أو بيانات preview اللازمة لإعادة البناء.
- يبطل كل resource handle أو generation token تابع للجهاز القديم.
- يعكس IsInitialized الحالة الصحيحة وفق عقد النظام.
- يفصل أو يعطل أي callback لم يعد صالحاً دون ترك تسجيل مكرر.
- يتعامل مع الأعمال المعلقة التي تحمل generation قديم.

### عند الاستعادة

- ينشئ core جهازاً وسياقاً جديدين ويزيد DeviceGeneration.
- يعيد renderer إنشاء shader وinput layout وbuffers وsamplers الثابتة.
- يعيد رفع textures ثم المواد/روابطها ثم models والدفعات.
- يعيد بناء preview resource وskin bindings/palettes وفق المصدر CPU المحفوظ.
- لا يعيد استخدام COM pointer من الجهاز القديم.
- لا يعلن نجاح الاستعادة قبل اكتمال كل الموارد الإلزامية.
- يحدد سياسة واضحة لفشل أصل منفرد: هل يفشل renderer كله أم يصبح الأصل غير متاح مع تشخيص، دون حالة نصف منشورة.
- يمكن تكرار دورة loss/restore أكثر من مرة دون تراكم callbacks أو موارد مكررة.

يجب استخدام مسار فقد/استعادة حقيقي عبر RenderCore أو seam محاكاة موثوق يختبر نفس انتقالات الحالة. مجرد ضبط boolean في renderer ليس اختباراً لاستعادة D3D11.

## 17. الفشل والذرية وقابلية التشخيص

كل عملية تغيير أصل يجب أن تتصرف كمعاملة:

1. تحقق من المدخلات.
2. أنشئ موارد CPU/GPU البديلة في نطاق مؤقت.
3. تحقق من نجاح كل خطوة وكل HRESULT.
4. جهّز العلاقات التابعة والـ descriptors.
5. انشر البديل كوحدة واحدة (commit/swap).
6. تقاعد المورد السابق بعد أن يصبح آمناً تحريره.
7. عند الفشل، نظف المؤقتات واحتفظ بالحالة السابقة.

يجب اختبار فشل كل مرحلة جوهرية: CreateBuffer، CreateTexture2D، CreateShaderResourceView، shader/input-layout initialization، skinning palette update، وإعادة الرفع بعد device restore.

يجب أن تتيح نتيجة الاختبار تحديد:
- العملية التي فشلت.
- معرف الأصل أو الحالة المعنية.
- مرحلة D3D11 أو validation التي فشلت.
- HRESULT أو سبب الفشل عند توفره.
- هل بقي الأصل السابق صالحاً.
- هل توجد موارد معلقة تحتاج إلى retirement.

تجنب رسائل عامة مثل "asset failed" عندما يمكن إظهار نوع الأصل والمرحلة. لا تبتلع الأخطاء ولا تحولها إلى نجاح افتراضي.

## 18. أدوات القياس والـ GPU readback

يجب أن تكون أدوات readback في الاختبار:

- مخصصة للاختبار وليست API إنتاجية عامة.
- تتحقق من source buffer وdevice/context وصحة ByteWidth وD3D11_BOX.
- تنشئ staging resource بوصف Usage/CPUAccessFlags مناسبين.
- تتحقق من HRESULT لكل إنشاء/نسخ/Map.
- تنفذ Unmap دائماً بعد Map الناجح، حتى عند فشل التحقق اللاحق.
- تراعي synchronization حتى لا تقرأ نتيجة GPU قبل اكتمالها.
- تقرأ الحقول التي تحتاجها الحالة فقط ولا تفترض أن VertexProbe يطابق layout دون static_assert.
- لا تترك staging resources أو mapped resources مفتوحة بعد فشل.

يجب ألا يصبح readback نفسه مصدراً لسباق على Immediate Context. جميع أوامر النسخ والـ Map تتم وفق render-thread contract.

## 19. مصفوفة الاختبارات المطلوبة

| المجال | الحالات الأساسية | الدليل المقبول |
|---|---|---|
| Renderer lifecycle | Initialize/Shutdown، تكرار، فشل جزئي، مدمر | الحالة والموارد والـ callbacks متسقة |
| Mesh upload | mesh صحيح، فارغ، index خارج النطاق، overflow | GPU buffers ومحتواها ورفض المدخلات |
| Asset replacement | استبدال نفس ID بنجاح وفشل | النسخة الجديدة منشورة أو القديمة محفوظة بالكامل |
| Asset removal | إزالة منفردة وClear | لا روابط stale ولا موارد متبقية غير مبررة |
| Texture | أبعاد وpayload صحيحان/خاطئان، SRV، replacement | وصف المورد وreadback والارتباطات |
| Material | عدة مواد وranges، texture missing، override | batch binding وfallback متوقع |
| Vertex ABI | stride/offset/format، tangent، normal، UV | فحص بنية upload وGPU readback |
| Transforms | identity وnon-uniform/negative/singular | نتائج هندسية معروفة ضمن tolerance |
| Skinning GPU | palette ضمن 64 وتحديث pose | palette وvertex/shader output |
| Skinning CPU | 65+ حتى الحد CPU، invalid pose | تشوه مرجعي وعدم قص joints |
| Scene lifetime | empty scene، missing assets، entity teardown | لا stale component/entity access |
| Concurrency | producers، replace/remove أثناء render | ترتيب معروف ولا races/deadlocks |
| GPU retirement | إزالة مورد مستخدم في batch | يبقى حياً حتى اكتمال fence ثم يتحرر |
| Device loss | فقد ثم restore، تكرار الاستعادة | موارد جديدة من generation الجديد |
| Failure injection | فشل allocation/upload/restore | rollback وحالة سابقة صالحة وتشخيص |
| Shutdown | إغلاق مع موارد/طلبات/retire pending | تنظيف منظم بلا تسرب أو انتظار لا نهائي |
| Integration boundary | أصل محضر من Level 2 | يظل ضمن اختبار التكامل المستقل لا تكراراً داخل هذا الملف |

هذه المصفوفة هي الحد الأدنى. تضاف الحالات عند ظهور خصائص جديدة في Asset contract أو renderer.

## 20. متطلبات C++ وجودة الاختبار

- استخدم RAII لكل نافذة وموارد COM والـ staging resources والخيوط.
- لا تستخدم raw owning pointers.
- لا تترك thread قابلاً للانفصال؛ يجب join أو إلغاء وانتظار موثق.
- لا تستخدم sleep عشوائياً لتنسيق السباقات؛ استخدم synchronization primitives.
- اجعل fixtures صغيرة ومحددة، وتجنب بيانات ضخمة لا تضيف تغطية.
- لا تكرر خوارزميات SkinningPass أو Mesh upload داخل الاختبار؛ جهز المدخلات وقارن المخرجات.
- لا تستخدم mocks لإثبات إنشاء GPU resource فعلي. يمكن استخدام failure seam محدود لاختبار rollback فقط.
- افصل الاختبارات التي تتطلب device recovery أو hardware-specific capability عن الحالات الأساسية إذا كانت بيئتها اختيارية، مع وسمها صراحة.
- اجعل tolerance رقمياً ومبرراً حسب الدقة ومسار GPU/CPU.
- لا تعتمد على تفاصيل ترتيب عناصر unordered_map.
- لا تجعل النجاح يعتمد على أن Debug Layer غير موجودة أو أن تعريفاً بعينه يتسامح مع خطأ.
- لا تستخدم صوراً مرئية أو FPS كبديل عن إثبات صحة موارد lifecycle.

## 21. تكامل CMake وCTest

يجب أن يظل التسجيل في `ModelRendering/CMakeLists.txt` متوافقاً مع القواعد التالية:

- يبنى الاختبار فقط عندما يكون `GPLATFORM_BUILD_TESTS` مفعلاً.
- يرتبط بـ `GPlatformModelRendering` و`GPlatformD3D11RenderCore` واحتياجات Win32 الفعلية فقط.
- يحصل على include path الخاص بمصدر الاختبار الداخلي عند الحاجة، دون نشره كواجهة عامة.
- يستخدم إعدادات MSVC المتوافقة مع بقية المشروع والتحذيرات المعتمدة.
- يبقى اسم CTest ثابتاً ما لم يوجد قرار تغيير متعمد.
- يحمل labels تعكس renderer وD3D11 وassets وscene وGPU lifetime وconcurrency.
- يحدد TIMEOUT يمنع تعليق CI إلى أجل غير محدد.
- لا يكرر تجميع ملفات تنفيذ المكتبة داخل executable الاختبار.
- لا يسجل اختبار Level 2 integration على أنه اختبار وحدة لـ ModelRendering.

لا ينبغي أن يستدعي بناء الاختبار أو تشغيله أي GitHub Actions. تشغيل CTest محلياً، عندما تكون بيئة Windows/D3D11 متاحة، منفصل تماماً عن dispatch أو rerun workflows.

## 22. التشغيل والتحقق

أوامر التشغيل الدقيقة تعتمد على preset وbuild directory المستخدمين في المشروع، ويجب أخذها من CMake/Windows build configuration الحالية بدلاً من اختراع مسار ثابت.

على بيئة Windows/MSVC مهيأة:

1. Configure المشروع مع `GPLATFORM_BUILD_TESTS=ON`.
2. Build الهدف `GPlatformD3D11SceneRendererAssetLifecycleTests`.
3. تشغيل CTest بالاسم `GPlatform.D3D11SceneRendererAssetLifecycle`.
4. تشغيل اختبار `GPlatform.ThreeDAssetPipelineIntegration` بصورة مستقلة للتحقق من حد Level 2→Level 5.
5. مراجعة Debug Layer ورسائل D3D11 ذات الصلة.
6. تكرار الاختبارات الحساسة للتزامن والاستعادة بعدد مرات معلوم، مع تسجيل النتائج.
7. عند دعمها، تشغيل أدوات فحص الذاكرة وAddressSanitizer أو أدوات Windows المناسبة، وعدم الادعاء بأنها شغلت إن لم يحدث ذلك.

يجب أن يتضمن تقرير التحقق: نظام التشغيل، إصدار MSVC/Windows SDK، GPU أو WARP، Feature Level، إعداد البناء، أوامر التنفيذ، exit codes، الاختبارات التي شغلت فعلاً، والاختبارات التي لم تشغل وسبب ذلك.

لا يجوز وصف الاختبار بأنه Passed أو Verified لمجرد وجوده أو نجاح compilation. Compilation لا يثبت سلامة runtime أو GPU lifetime.

## 23. شروط القبول النهائية

يعد الاختبار ناضجاً عندما يثبت، بأدلة قابلة لإعادة الإنتاج، أن:

1. دورة حياة renderer مستقرة من التهيئة إلى الإغلاق.
2. mesh/material/texture uploads صحيحة ومتحقق منها.
3. الاستبدال ذري ويحافظ على النسخة السابقة عند الفشل.
4. الإزالة والتنظيف لا يتركان مراجع أو موارد stale.
5. بيانات vertex وmatrix وshader ABI متطابقة.
6. skinning GPU وCPU يحافظان على pose دون truncation أو فساد.
7. scene/entity lifetime لا ينتج عنه stale access.
8. Immediate Context يستخدم وفق render-thread ownership.
9. COM/CPU resources لا تحرر قبل اكتمال GPU work.
10. device loss/restore يعيدان بناء الموارد من CPU assets دون إعادة استخدام pointers قديمة.
11. الفشل قابل للتشخيص ولا يتحول إلى نجاح صامت.
12. جميع الخيوط والموارد والنوافذ تنظف بصورة حتمية.
13. الاختبار مسجل في CTest ضمن النظام المالك وبحد زمني وlabels صحيحة.
14. اختبار AssetCooking العابر للمستويات يبقى منفصلاً ويثبت المسار الحقيقي.
15. لا توجد mocks أو placeholders تدعي نجاح GPU lifecycle دون موارد D3D11 حقيقية.

## 24. ما يجب تجنبه

- اختبار يتأكد فقط من أن SetModelAsset أعادت true دون فحص المورد الناتج.
- اعتبار `ComPtr` وحده دليلاً على سلامة استخدام GPU بعد draw submission.
- تنفيذ أوامر Immediate Context من أكثر من خيط دون عقد صريح.
- تعديل Scene/World بالتزامن مع قراءة غير محمية ثم تفسير عدم crash على أنه سلامة.
- قبول index أو byte-size غير صالح ثم الاعتماد على D3D11 كي يرفضه.
- نشر material/model/texture جزئياً قبل اكتمال عملية الاستبدال.
- حذف CPU source data عند device loss إذا كانت مطلوبة لإعادة البناء.
- إعادة استخدام موارد أو callbacks من device generation قديم.
- قص bone palette لتناسب حد shader.
- الاعتماد على assert فقط إذا كان يمكن تعطيله في إعداد الاختبار.
- استخدام sleep/yield كضمان لتوقيت السباق.
- إخفاء HRESULT أو تجاهل فشل Map/Unmap/CreateBuffer.
- تكرار اختبار AssetCooking داخل هذا الملف بدلاً من اختبار حد النظامين.
- ادعاء نجاح الاختبارات دون تنفيذ فعلي على منصة مناسبة.

## 25. تعريف الاكتمال

المعيار النهائي لهذا الملف ليس أن يرسم مثلثاً أو أن ينتهي دون crash. المعيار هو إثبات سلسلة دورة الحياة كاملة وبالترتيب الصحيح:

**مصدر CPU صالح → تحقق → إنشاء موارد GPU → نشر ذري → ربط بالمادة والخامة والمشهد → استخدام في أوامر الرسم → استبدال/إزالة آمنة → تقاعد بعد اكتمال GPU → فقد الجهاز → إعادة إنشاء الموارد من CPU → إغلاق حتمي.**

يجب أن تكون كل مرحلة قابلة للاختبار، وأن يكون فشلها قابلاً للرصد، وأن تظل مسؤوليات Level 2 وLevel 3 وDirect3D11RenderCore منفصلة. هذه هي المواصفة المرجعية التي ينبغي أن توجه تطوير `D3D11SceneRendererAssetLifecycleTests.cpp` وصيانة تكامله مع ModelRendering.
