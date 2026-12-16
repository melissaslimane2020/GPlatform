# الخطة المعمارية الرئيسية لنظام Asset Import Pipeline في GPlatform

**المستوى:** Level 2 — Project & Asset Content Management  
**الوحدة المالكة:** `AssetImportPipeline`  
**الحالة:** تدقيق معماري وخطة تطوير؛ هذه الوثيقة لا تعني أن العناصر المقترحة منفذة.  
**نطاق التدقيق:** المصدر الموجود على `main` وقت إعداد الوثيقة، مع فصل الحقائق المثبتة عن المخاطر والتوصيات.

---

## 1. الملخص التنفيذي

يحوّل **Asset Import Pipeline** ملفات الأصول التي ينشئها الفنانون أو الأدوات الخارجية إلى بيانات يستطيع GPlatform استهلاكها. وهو حلقة الوصل بين الملفات المصدرية (مثل OBJ وFBX وglTF وGLB والصور) وبين تمثيلات المحرك مثل Mesh وMaterial وTexture.

الوحدة الحالية ليست فارغة أو مجرد واجهة شكلية: يوجد API عام وتنفيذ فعلي لعدة مسارات استيراد، كما أنها مدمجة في بناء `GPlatformRuntime`. لكنها حالياً أقرب إلى **مجموعة دوال استيراد متزامنة ومحدودة** منها إلى منصة استيراد أصول متكاملة. ينقصها عقد موحد للمستوردين، ونموذج بيانات وسيط غني، والتحقق الأمني الشامل، والتبعيات الدقيقة، وإعادة الاستيراد الذكية، والتشخيص المنظم، وإدارة المهام والإلغاء، والتغطية الاختبارية الخاصة بها.

**الهدف المقترح:** إنشاء مسار استيراد قابل للتوسعة، آمن مع الملفات غير الموثوقة، قابل لإعادة الإنتاج، قابل للمراقبة والاختبار، متعدد المنصات، ويعمل بالتكامل مع AssetRegistry وResourceManager وDependencyExtraction وAssetCooking من دون تكرار مسؤولياتها.

### الأولويات التنفيذية

| الأولوية | الهدف |
|---|---|
| P0 | إغلاق مخاطر المسارات والذاكرة والملفات غير الموثوقة، وإضافة اختبارات مستقلة |
| P0 | إصلاح حدود البيانات المفقودة في Mesh/Material/Texture قبل توسيع الصيغ |
| P1 | عقد Importer موحد مع تشخيصات ونتائج واضحة |
| P1 | تتبع التبعيات وإعادة الاستيراد والإبطال الصحيح للكاش |
| P1 | نقل العمل الثقيل إلى JobSystem مع إلغاء آمن وحالة تقدم |
| P2 | دعم استيراد PBR والهيكل العظمي والتحريك وMorph Targets دون فقدان معلومات المصدر |
| P2 | دعم المنصات عبر adapters بدلاً من ربط منطق الاستيراد بـWindows |
| P3 | أدوات المحرر، مراقبة الملفات، الاستيراد الدفعي، والتحليلات وتحسين الأداء |

---

## 2. ما الذي يحتويه النظام حالياً؟

### 2.1 الملفات والملكية

المسارات المرصودة في الوحدة:

- `include/GPlatform/Project/AssetPipeline.hpp`: الواجهة العامة وتعريفات البيانات.
- `src/AssetPipeline.cpp`: تنفيذ OBJ وMTL وAssimp والشبكات الأصلية والصور.
- `README.md`: النطاق والملكية وتدفق البيانات.
- `ARCHITECTURE_FILE_MAP.md`: خريطة الملفات وحدود الملكية.
- `CHANGELOG.md`: سجل النقل والتغييرات.

لا تظهر داخل الوحدة، في شجرة المصدر التي تمت مراجعتها، مجلدات مستقلة للاختبارات أو للمستوردات أو للتحقق أو للتشخيص أو لسياسات الاستيراد. هذه فجوة تنظيمية واختبارية مؤكدة في الشجرة الحالية، لكنها لا تثبت وحدها عدم وجود أي اختبار تكاملي خارجي في المستودع.

### 2.2 واجهة البيانات الحالية

تحتوي الواجهة العامة على:

- `MeshVertex`: موضع ثلاثي، متجه عمودي، وإحداثيات UV ثنائية.
- `MaterialDefinition`: الاسم، لون منتشر Diffuse، الشفافية، مسار خريطة Diffuse، صورة مضمنة اختيارياً، ومسار المصدر.
- `MaterialLibrary`: قائمة مواد ومسار المصدر.
- `TextureAsset`: العرض والارتفاع وبيانات RGBA8 ومسار المصدر.
- `MaterialRange`: نطاق فهارس مرتبط باسم مادة.
- `MeshAsset`: الرؤوس والفهارس ونطاقات المواد والمواد ومسار المصدر.
- `AssetPipeline`: تحميل Model وTexture وMaterial بالمعرّف، وبعض دوال الاستيراد الساكنة.

هذه البنية تكفي لعرض نماذج بسيطة، لكنها لا تكفي كتمثيل وسيط شامل لأصول 3D الحديثة.

### 2.3 المسارات المنفذة التي يثبتها الكود

**أ. OBJ**
- قراءة مواضع الرؤوس، normals، وUV.
- قراءة مؤشرات الوجوه الموجبة والسالبة.
- تثليث الوجوه بطريقة fan.
- إنشاء normal تقريبي للوجه عند غياب normal للرأس.
- قراءة أسماء مكتبات MTL واسم المادة النشطة.
- إنشاء نطاقات فهارس حسب المادة.

**ب. MTL**
- قراءة `newmtl` و`Kd` و`d` و`Tr` و`map_Kd`.
- قراءة اللون المنتشر والشفافية ومسار خريطة اللون المنتشر.

**ج. Assimp**
- مسار مشروط بالماكرو `GPLATFORM_HAS_ASSIMP`.
- يستخدم Assimp لقراءة صيغ التبادل التي يدعمها إصدار/بناء المكتبة، بما فيها FBX وglTF وGLB وفق README.
- يطلب تثليث الوجوه وتوليد normals وتحسين ترتيب الرؤوس والتحقق من البنية.
- يقرأ مواضع الرؤوس وnormals وUV0 وبعض خصائص المادة.
- يتعامل مع الصور المضمنة، سواء الخام أو المشفرة، عبر مسار فك الصور.
- يطلب `aiProcess_PreTransformVertices`، ما يجعل الحفاظ على بنية المشهد والتحويلات والهيكل العظمي والتحريك مسألة يجب إعادة تصميمها قبل اعتماد هذا المسار لأصول الشخصيات.

**د. الشبكة الأصلية**
- يستدعي `Modeling::MeshSerializer::Load`.
- يحوّل مواضع الرؤوس وnormals والوجوه إلى MeshAsset.
- يثلّث الوجوه متعددة الأضلاع بطريقة fan.

**هـ. الصور**
- يستخدم Windows Imaging Component (WIC) لإنشاء RGBA8.
- يقيد الأبعاد في المسار المرئي إلى 16384 لكل محور ويضع سقفاً لبعض أحجام الذاكرة المؤقتة قدره 512 MiB.
- يفك الإطار الأول من الصور المتحركة فقط في المسار الحالي؛ لا يوجد في نموذج TextureAsset تمثيل للإطارات أو الطبقات أو mip levels.

### 2.4 التكامل الحالي

- يستقبل AssetPipeline مرجعاً إلى AssetRegistry وResourceManager وجذر المشروع.
- يعتمد على AssetRegistry للعثور على AssetRecord بالمعرّف أو المسار.
- يستخدم ResourceManager لتحميل MeshAsset وTextureAsset وMaterialLibrary.
- يُدرج `AssetPipeline.cpp` ضمن `GPlatformRuntime` في `src/CMakeLists.txt`.
- يربط بناء Runtime مع Assimp، ويعرّف `GPLATFORM_HAS_ASSIMP=1` بعد العثور عليه.
- مسار الصور يعتمد على WIC وواجهات Windows، كما تظهر روابط المكتبات الخاصة بها في إعداد البناء.

**استنتاج:** هناك تكامل حقيقي مع Runtime، لكن الوحدة لا تملك حالياً هدف CMake مستقلاً ظاهراً أو عقد اختبار مستقل في مجلدها. كما أن ربط WIC وWindows داخل التنفيذ يمنع اعتبارها محايدة المنصة.

---

## 3. النواقص والمخاطر المؤكدة من قراءة المصدر

> التصنيف: **مؤكد** يعني أن القيد ظاهر في الملفات التي تمت مراجعتها. **يحتاج اختباراً** يعني أن الأثر يعتمد على سلوك أنظمة أخرى أو على مدخلات/منصات لم تُشغّل أثناء هذا التدقيق.

### 3.1 نموذج البيانات لا يمثل أصولاً حديثة — P0/P1

1. `MeshVertex` لا يحتوي على Tangent/Bitangent أو لون الرأس أو بيانات joints/weights أو أكثر من UV set.
2. لا يوجد تمثيل واضح لـMesh primitives متعددة، أو node hierarchy، أو local transforms، أو scene graph مستورد.
3. `MaterialDefinition` يقتصر عملياً على Diffuse/Opacity/Diffuse Texture؛ لا توجد قنوات PBR معيارية مثل Base Color وMetallic وRoughness وNormal وOcclusion وEmissive.
4. `TextureAsset` يخزن RGBA8 فقط؛ لا يوجد تمثيل لـHDR/float، أو block compression، أو mip chains، أو cubemaps، أو texture arrays، أو color-space metadata.
5. لا يوجد تمثيل للعظام والـSkinning والـAnimation Clips والـMorph Targets والـBlend Shapes.
6. لا توجد بيانات provenance كافية تربط كل نتيجة بإصدار importer وإعداداته ومصدرها وتبعياتها.

**الأثر:** قد يقرأ Assimp ملفاً يحتوي على معلومات أكثر مما تستطيع هياكل GPlatform الحالية حفظه؛ نجاح القراءة لا يعني الحفاظ على دلالات الأصل أو مطابقته بصرياً.

### 3.2 OBJ/MTL — P0/P1

- تثليث fan غير مضمون للأشكال المقعرة أو غير المحدبة؛ قد ينتج مثلثات خاطئة. يجب استخدام triangulator موثوق أو رفض المضلع غير المدعوم برسالة واضحة.
- لا يظهر دعم صريح لـsmoothing groups وobject/group names وvertex colors وfree-form geometry وline/point primitives.
- عند توليد normal، يعتمد الكود على أول ثلاث نقاط للوجه؛ لا توجد معالجة متكاملة للوجوه غير المستوية أو التنعيم عبر الحواف.
- تحليل أسماء المواد والملفات يعتمد على تقسيم السطر بمسافات؛ مسارات الملفات التي تحتوي على مسافات أو خيارات MTL المعقدة قد لا تُفسّر بصورة صحيحة.
- يتم تجاهل بعض حالات فشل قراءة MTL أو غيابها بدلاً من إرجاع تشخيص يوضح هل المادة مفقودة أم اختيارية.
- `ImportMtlLibrary` يعيد فتح الملف ويعيد تحليله لكل مادة؛ هذا يكرر العمل ويمكن تحسينه بتحليل واحد إلى قائمة مواد.

### 3.3 Assimp وفقدان معلومات المشهد — P0/P1

- `aiProcess_PreTransformVertices` يسطّح التحويلات إلى بيانات الرؤوس، وهو غير مناسب كخيار افتراضي إذا كان المطلوب الحفاظ على عقد المشهد والتحريك والـSkinning.
- الكود المرئي لا يحوّل بيانات bones/weights أو animation channels أو morph targets إلى بنى GPlatform.
- قراءة المواد تركز على Diffuse وOpacity وخريطة Diffuse؛ لا يوجد تحويل PBR كامل.
- يقرأ UV channel 0 فقط ولا ينسخ tangents أو vertex colors.
- لا يظهر اختيار واضح لسياسة تحويل المحاور والوحدات واتجاه winding وhandedness وUV origin.
- يجب التأكد من أن كل امتداد glTF مطلوب مدعوم؛ لا يجوز إسقاط امتداد مطلوب بصمت.
- أسماء مسارات الصور الخارجية في ملفات الاستيراد تحتاج إلى resolver آمن ومقيّد بجذر المشروع/حزمة الاستيراد.

### 3.4 أمن الملفات والحدود — P0

- `LoadModel` و`LoadTexture` يبنيان المسار من `projectRoot / relativePath` دون تحقق ظاهر في هذه الوحدة من أن المسار النهائي يبقى داخل الجذر بعد canonicalization وحل symlinks/reparse points.
- مسارات MTL وملفات textures المشار إليها من OBJ/MTL أو Assimp تحتاج إلى سياسة containment موحدة؛ الاعتماد على المسار النسبي وحده لا يمنع traversal أو الروابط الرمزية.
- حدود 512 MiB لبعض الصور المضمنة لا تكفي وحدها: يلزم حد إجمالي لكل مهمة، وحد للرؤوس والفهارس والمواد والعقد والملفات المرجعية، وحد للتعقيد والزمن.
- يلزم فحص overflow قبل كل عملية ضرب/تحويل إلى DWORD أو UINT أو size_t، والتحقق من أن الفهرس والنطاقات لا تتجاوز سعات الحاويات.
- ينبغي رفض الملفات التالفة والامتدادات المضللة والموارد الخارجية غير المصرح بها برسائل آمنة، وعدم السماح بالتحميل من URL أو مسارات شبكة افتراضياً.
- يجب تحديد ما إذا كانت مكتبات فك الصيغ تُشغّل في عملية معزولة عند استقبال ملفات غير موثوقة أو كبيرة جداً.

**ملاحظة:** هذه نقاط مراجعة أمنية مستندة إلى حدود التنفيذ الظاهرة؛ لا تعني أن كل مسار يؤدي حالياً إلى استغلال مثبت. يلزم fuzzing واختبارات adversarial لإثبات قابلية الاستغلال أو نفيها.

### 3.5 دورة الحياة والكاش — P0/P1

- مفاتيح تحميل ResourceManager المستخدمة هنا مبنية على المسارات المطلقة؛ لا يظهر في عقد AssetPipeline مفتاح مبني على hash المصدر وإعدادات importer وإصداره.
- لا توجد واجهة صريحة لـReimport أو Invalidate أو ForceImport أو ImportIfChanged.
- لا توجد نتيجة Import تحمل source hash وsettings hash وimporter version وdependency fingerprint.
- لا توجد سياسة معلنة للتعامل مع تعديل ملف أثناء قراءته أو بين الفحص والاستيراد.
- لا توجد آلية ظاهرة لإبطال Mesh عند تغير MTL أو Texture تابع له.
- لا يظهر في AssetPipeline نفسه تسجيل تبعيات صريحة أو معاملة ذرية تنشر الناتج بعد نجاح التحقق.

**يتطلب اختباراً:** سلوك الكاش الفعلي يعتمد أيضاً على ResourceManager؛ ينبغي فحصه قبل تقرير أن الكاش الحالي لا يبطل الموارد مطلقاً. المؤكد هو أن AssetPipeline لا يعرّف عقد إبطال/إعادة استيراد خاصاً به.

### 3.6 API والتشخيص والأداء — P1

- دوال الاستيراد العامة تعيد غالباً `shared_ptr` فارغاً عند الفشل؛ لا يوجد ErrorCode أو قائمة Diagnostics أو سياق يحدد الملف والسطر والمرحلة.
- لا يوجد Importer Registry أو Capability Discovery أو Probe لتحديد المستورد المناسب.
- لا يوجد ImportRequest/ImportSettings/ImportResult موحد.
- الواجهات متزامنة؛ لا يوجد في API الظاهر تقدم أو إلغاء أو deadline أو ميزانية موارد.
- لا توجد إحصاءات زمنية/ذاكرة/حجم ناتج لكل مستورد.
- لا يوجد فصل بين اكتشاف الصيغة، والتحقق الأولي، والتحليل، والتحويل، والتحقق من الناتج، ونشر الناتج.

### 3.7 قابلية النقل والبناء — P0/P1

- `AssetPipeline.cpp` يضم Windows.h وWIC وWRL مباشرة؛ لا توجد طبقة Decoder abstraction ظاهرة.
- `src/CMakeLists.txt` يربط مكتبات Windows ويستدعي `find_package(assimp CONFIG REQUIRED)`، ثم يعرّف ماكرو Assimp. لذلك شرط الماكرو ليس دليلاً على أن Assimp اختياري في إعداد البناء الحالي.
- لا يوجد هدف مستقل ظاهر باسم AssetImportPipeline؛ التنفيذ مدرج في GPlatformRuntime.
- ينبغي فصل متطلبات Windows عن واجهة الوحدة حتى يمكن إضافة backend لـAndroid/Linux/macOS لاحقاً دون إعادة كتابة المستوردات.

---

## 4. التصميم المستهدف: من دوال استيراد إلى منصة Import متكاملة

### 4.1 خط البيانات المقترح

```text
Source Files / External Package
          |
          v
AssetRegistry (GUID, path, type, source metadata)
          |
          v
Import Request + Import Settings + Resource Budget
          |
          v
Secure Path Resolver + File Snapshot / Hash
          |
          v
Importer Registry -> Probe -> Preflight Validation
          |
          v
Format Importer (OBJ / glTF / FBX / Image / Audio / ...)
          |
          v
Canonical Intermediate Representation (CIR)
          |
          v
Normalization + Semantic Validation
          |
          v
Dependency Discovery + Dependency Graph Update
          |
          v
Derived Artifact Store (content-addressed)
          |
          v
Atomic Publish + Registry Import Record
          |
          +------> Editor Preview / Asset Browser
          |
          +------> AssetCooking (platform-specific cook)
          |
          +------> Runtime Resource Loading
```

**قاعدة فصل أساسية:** Import يقرأ المصدر ويحوّله إلى تمثيل وسيط محايد وقابل للتحقق. Cooking يحوّل هذا التمثيل إلى صيغة تشغيل/منصة محددة. Runtime Loading يحمّل artifact جاهزاً إلى CPU/GPU. لا ينبغي أن يقوم Importer بإنشاء موارد GPU أو تنفيذ منطق خاص بواجهة المحرر.

### 4.2 العقود العامة المقترحة

الأسماء التالية تصميم مقترح وليست ملفات موجودة حالياً:

- `ImportRequest`: AssetId، source path، target profile، settings، سياسة إعادة الاستيراد، وحدود الموارد.
- `ImportContext`: FileSystem sandbox، logger، cancellation token، progress sink، resource budget، dependency collector.
- `IAssetImporter`: `GetDescriptor`، `Probe`، `Validate`، `Import`، `GetDependencies` أو جمعها أثناء القراءة، و`GetCapabilities`.
- `ImporterDescriptor`: اسم الصيغة، امتداداتها، MIME/magic signatures، الأولوية، إصدار importer، والميزات المدعومة.
- `ImportResult`: الحالة، asset ID، artifact IDs، diagnostics، dependencies، hashes، الإحصاءات، ونسخة CIR.
- `ImportDiagnostic`: Severity، stable code، message، source path، line/offset، stage، remediation hint.
- `ImportSettings`: إعدادات التحويل والتطبيع وسياسة الصور والمواد والمحاور والوحدات.
- `ImportLimits`: أقصى حجم ملف، ذاكرة، عدد رؤوس/وجوه/عقد/مواد/صور، عمق التبعيات، ومدة التنفيذ.
- `ImportSession`: lifecycle، progress، cancellation، retry policy، ومخرجات مرحلية.
- `ImporterVersion` و`ImportSchemaVersion`: لتغيير الكاش والتوافق عند تعديل الخوارزميات أو تنسيق CIR.

يجب أن تكون العقود مستقلة عن WIC وAssimp وواجهات Windows؛ المكتبات الخارجية adapters خلف الواجهة.

### 4.3 نموذج البيانات الوسيط (CIR)

يجب أن يحفظ CIR المعلومات التي يحتاجها المحرر وCooking وRuntime، لا مجرد أقل مجموعة يرسمها Renderer اليوم.

**Mesh / Geometry**
- Meshes وPrimitives منفصلة، topology، indices، vertex attributes.
- Position/Normal/Tangent/Bitangent، ألوان الرؤوس، عدة UV sets.
- Material slots، bounds، coordinate system، unit scale، winding.
- LODs وcollision proxies كبيانات مشتقة مع provenance.
- دعم فهرسة 16/32-bit حسب السياسة.

**Scene / Nodes**
- عقد هرمية، أسماء مستقرة، transforms محلية وعالمية محسوبة.
- Instances ومراجع meshes/materials/cameras/lights.
- عدم تسطيح المشهد افتراضياً؛ توفير خيار bake/flatten اختياري ومعلن.

**Materials**
- PBR Metallic-Roughness كحد أساسي.
- BaseColor، Metallic، Roughness، Normal، Occlusion، Emissive، Alpha Mode/Cutoff.
- Texture transforms، sampler state، UV channel، color space.
- دعم extensions مع سجل للميزات غير المدعومة وتحذير/رفض عند required extension.

**Textures**
- Pixel format، channel layout، color space (sRGB/Linear)، dimensions، mip levels، layers/faces.
- بيانات HDR عند الحاجة، compressed formats كـartifact منفصل، metadata للضغط.
- لا تخلط بين بيانات المصدر ونسخة GPU المضغوطة.

**Animation / Characters**
- Skeleton hierarchy، joint names/indices، inverse bind matrices.
- Vertex weights مع normalization والتحقق من عدد المؤثرات.
- Animation clips، samplers، channels، interpolation modes.
- Morph targets/weights وmesh-level mapping.
- عدم الادعاء بدعم الشخصية لمجرد أن ملف GLB قُرئ؛ يجب حفظ هذه البيانات والتحقق من إمكانية تشغيلها.

**Provenance**
- Source hash، importer ID/version، settings hash، CIR schema version، dependency hashes، timestamps كبيانات وصفية لا تدخل في determinism key إلا عند الحاجة.

### 4.4 نموذج التبعيات

تُسجل التبعيات كحواف typed لا كمسارات نصية فقط:

- `Source`: ملف خارجي قرأه المستورد.
- `Hard`: مطلوب لصحة الأصل.
- `Soft`: اختياري ويمكن إظهار بديل.
- `Build`: يؤثر في artifact الناتج.
- `Runtime`: مطلوب عند الاستخدام.
- `EditorOnly`: مطلوب للتحرير فقط.

كل حافة يجب أن تحمل المصدر/السبب/الموضع/الشروط. عند تغير Texture يجب إبطال المواد/الأصول التي تعتمد عليه حسب نوع الحافة، لا إعادة استيراد المشروع كله.

### 4.5 كاش حتمي

مفتاح الاستيراد المقترح:

`ImportKey = Hash(SourceContentHash + ImporterId + ImporterVersion + SettingsHash + CIRSchemaVersion + DependencyFingerprints)`

- استخدم SHA-256 أو خوارزمية hash قوية معرّفة وثابتة في عقد الكاش.
- لا تدخل absolute paths أو machine name أو wall-clock timestamps في المفتاح.
- خزّن النتائج في Content-Addressed Store غير قابل للتعديل.
- اكتب إلى staging ثم تحقق من الحجم والـhash والبنية قبل النشر الذري.
- اجعل cache hit قابلاً للتحقق، وليس مجرد الاعتماد على mtime/size.
- وفر أوامر Verify/Prune/Stats وإمكانية إعادة البناء من المصدر.

---

## 5. تنظيم الملفات المقترح

يضاف تدريجياً بعد اعتماد العقود، ولا تُنشأ ملفات فارغة لمجرد مطابقة الهيكل:

```text
AssetImportPipeline/
  include/GPlatform/Project/AssetImport/
    AssetImportPipeline.hpp
    ImportRequest.hpp
    ImportResult.hpp
    ImportDiagnostic.hpp
    Importer.hpp
    ImporterRegistry.hpp
    ImportContext.hpp
    ImportSettings.hpp
    ImportLimits.hpp
    ImportSession.hpp
    AssetIntermediate.hpp
    AssetDependency.hpp
  src/
    Pipeline/
      AssetImportPipeline.cpp
      ImportScheduler.cpp
      ImportSession.cpp
      ImportTransaction.cpp
    Registry/
      ImporterRegistry.cpp
      ImporterSelection.cpp
    Security/
      SecureAssetPathResolver.cpp
      ImportResourceBudget.cpp
      ImportInputValidator.cpp
    Intermediate/
      MeshIR.cpp
      SceneIR.cpp
      MaterialIR.cpp
      TextureIR.cpp
      AnimationIR.cpp
    Importers/
      Obj/
      Gltf/
      Fbx/
      Image/
      NativeMesh/
      Audio/
    Backends/
      Assimp/
      WIC/
      PlatformImageDecoder/
    Cache/
      ImportCache.cpp
      ImportKey.cpp
      DerivedArtifactStore.cpp
    Diagnostics/
      ImportDiagnostic.cpp
      ImportMetrics.cpp
  tests/
    Unit/
    Format/
    Security/
    Fuzz/
    Integration/
    Fixtures/
  docs/
    ASSET_IMPORT_PIPELINE_MASTER_PLAN_AR.md
    IMPORTER_AUTHORING_GUIDE.md
    INTERMEDIATE_FORMAT_CONTRACT.md
    FORMAT_SUPPORT_MATRIX.md
```

يمكن أن يبقى التنفيذ الحالي في ملف واحد مؤقتاً أثناء المرحلة صفر؛ لا تنقل الملفات إلا عندما يصبح لكل جزء عقد واضح واختبارات تحمي السلوك.

---

## 6. دعم الصيغ: سياسة واقعية قابلة للقياس

لا تُعلن الصيغة مدعومة بمجرد أن مكتبة خارجية تستطيع فتحها. يجب تعريف مستوى الدعم لكل صيغة وميزة.

| الصيغة/الفئة | المطلوب |
|---|---|
| glTF 2.0 / GLB | Meshes, nodes, transforms, PBR, textures, skins, animations, morph targets, extensions policy |
| OBJ / MTL | geometry, indices, groups, smoothing, materials, texture maps, robust triangulation |
| FBX | scene hierarchy, transforms, mesh, materials, skinning, animation حسب إمكانات backend |
| Native GPlatform Mesh | versioned schema, validation, backward compatibility |
| PNG/JPEG/TGA/BMP/TIFF/WebP | decoding, color space, alpha, orientation, limits |
| HDR/EXR/KTX2 | HDR and/or GPU-ready texture paths وفق backend المستهدف |
| Audio | metadata and source import contract مع Audio pipeline، دون تكرار decoder |
| Shader | source import/metadata؛ compilation الفعلي يظل مسؤولية نظام shader/cooking |

لكل صيغة يجب نشر مصفوفة ميزات: Supported / Partial / Unsupported / Rejected. ويجب أن يذكر تقرير الاستيراد الميزات التي تم إسقاطها أو عدم دعمها.

---

## 7. خطة التنفيذ المرحلية

### المرحلة 0 — تثبيت الواقع والعقود (P0)
1. توثيق كل مستهلك حالي لـAssetPipeline وAssetRegistry وResourceManager.
2. إضافة اختبار تكامل يحفظ السلوك الحالي قبل refactor.
3. حصر مكتبات فك الملفات وإصداراتها وإعدادات CMake والمنصات.
4. تعريف ImportLimits وImportDiagnostic وImportResult.
5. تعريف سياسة مسارات آمنة واحدة لجميع الملفات الأساسية والتابعة.
6. تحديد ما هو import وما هو cooking وما هو runtime loading.

**مخرج القبول:** لا يوجد سلوك حالي غير موثق، ويمكن تشخيص فشل الاستيراد برمز خطأ مستقر.

### المرحلة 1 — الأمن والمتانة (P0)
1. canonical path resolver مع منع الخروج من project root/import sandbox، ومعالجة symlinks/reparse points.
2. تطبيق حدود bytes/pixels/vertices/faces/nodes/materials/dependencies/time.
3. فحص overflow والفهارس والنطاقات وNaN/Inf والقيم غير المنطقية.
4. منع URL/network paths افتراضياً وتحديد سياسة embedded/external resources.
5. جعل الفشل ذرياً: لا ينشر artifact جزئياً.
6. إضافة اختبارات malformed inputs وpath traversal وresource exhaustion.

**مخرج القبول:** كل مدخل مرفوض ينتج diagnostic محدداً ولا يترك بيانات نصف مكتملة أو يقرأ خارج sandbox.

### المرحلة 2 — CIR وواجهات Importer (P1)
1. اعتماد CIR للإحداثيات والمشهد والمواد والـtextures.
2. إنشاء IAssetImporter وImporterRegistry وProbe/Capabilities.
3. تحويل OBJ وNative Mesh أولاً إلى CIR.
4. فصل WIC/Assimp خلف adapters.
5. إضافة schema version وmigration policy.
6. اختبار round-trip للخصائص التي يجب الحفاظ عليها.

**مخرج القبول:** يمكن إضافة importer جديد دون تعديل switch مركزي أو كشف مكتبة خارجية في API العام.

### المرحلة 3 — glTF/GLB احترافي (P1/P2)
1. الحفاظ على hierarchy والتحويلات وعدم استخدام PreTransformVertices كخيار افتراضي.
2. استيراد PBR materials وtexture transforms وsamplers.
3. استيراد skins/joints/weights وanimations وmorph targets.
4. معالجة embedded/external buffers والصور بأمان.
5. سياسة extensions: رفض required غير المدعوم، والإبلاغ عن optional.
6. بناء fixtures تشمل شخصيات ومشاهد متعددة المواد والأنيميشن.

**مخرج القبول:** اختبار مرجعي يقارن عدد العقد والـprimitives والمواد والـskins والـclips والـmorph targets مع المصدر.

### المرحلة 4 — التبعيات والكاش وإعادة الاستيراد (P1)
1. جمع التبعيات من ImportContext.
2. حفظ source/dependency hashes وsettings/importer versions.
3. Content-addressed cache.
4. Reimport/Invalidate/ForceImport.
5. عدم نشر الناتج قبل التحقق.
6. اختبار تغيير ملف تابع، تغيير إعدادات، تغيير إصدار importer، وتغيير المصدر أثناء القراءة.

**مخرج القبول:** يعاد استيراد ما تأثر فقط، ويعطي نفس المفتاح ونفس artifact للمداخل المتطابقة وفق عقد determinism.

### المرحلة 5 — المهام والتقدم والإلغاء (P1/P2)
1. جدولة المهام عبر Level 1 JobSystem.
2. ImportSession وحالات واضحة: Queued/Probing/Validating/Importing/Normalizing/Verifying/Publishing/Succeeded/Failed/Cancelled.
3. Cancellation cooperative وآمن عند نقاط محددة.
4. منع سباق مهمتين على AssetId نفسه أو استخدام generation/version transaction.
5. Progress بالأوزان/المراحل لا أرقاماً وهمية.
6. حدود تزامن واستهلاك ذاكرة حسب نوع الأصل.

**مخرج القبول:** إلغاء مهمة لا يفسد الكاش ولا يستبدل نتيجة صحيحة بنتيجة جزئية.

### المرحلة 6 — تعدد المنصات وأدوات المحرر (P2)
1. ImageDecoder interface مع WIC adapter على Windows وبدائل المنصات المستهدفة.
2. إزالة Windows types من public headers.
3. Asset Browser يعرض حالة import، diagnostics، dependencies، preview، reimport.
4. File watcher مع debounce وbatching، دون الاعتماد عليه وحده لإثبات تغير المحتوى.
5. أدوات CLI للتحقق وإعادة الاستيراد والتقارير.

**مخرج القبول:** نفس عقود CIR والاختبارات تعمل على كل منصة مدعومة؛ backend غير المتاح يعلن capability بوضوح.

### المرحلة 7 — التحسين والاعتمادية الإنتاجية (P2/P3)
1. قياس CPU/RAM/IO وزمن كل مرحلة.
2. استيراد دفعي مع back-pressure.
3. streaming للملفات الكبيرة بدلاً من تحميل كل شيء في الذاكرة.
4. تخزين artifacts مضغوطة/مجزأة عند الحاجة.
5. اختبارات fuzz طويلة المدى ومجموعة أصول حقيقية متنوعة.
6. تقارير توافق الصيغ والتراجع عن تغييرات importer.

---

## 8. الاختبارات المطلوبة

### 8.1 Unit Tests
- Importer selection وextension/magic mismatch.
- OBJ index parsing للمؤشرات الموجبة والسالبة وحالات الحدود.
- triangulation للمضلعات المحدبة والمقعرة وغير المستوية.
- MTL parsing والمسارات التي تحتوي مسافات وخيارات الخرائط.
- color-space/alpha/dimensions validation.
- CIR invariants وbounds وfinite values.

### 8.2 Format Regression Tests
- ملفات صحيحة وصغيرة وكبيرة لكل صيغة.
- glTF مع external buffers وembedded images وPBR وskin وanimation وmorph.
- GLB مع chunks ناقصة أو غير مرتبة أو أحجام غير صحيحة.
- ملفات OBJ/MTL بها أكثر من مادة ومكتبة ومسارات نسبية.
- Native mesh لكل إصدار schema مدعوم.

### 8.3 Security / Adversarial Tests
- `../` وabsolute paths وUNC/network paths وsymlink/reparse escape.
- ملفات مبتورة، أعداد ضخمة، integer overflow، recursive references.
- صور ذات أبعاد خادعة وdecompression bombs.
- NaN/Inf، indices خارج الحدود، polygons معقدة.
- external URI وextension غير معروف/مطلوب.
- إيقاف المهمة أثناء كل مرحلة وفشل الكتابة/نفاد القرص.

### 8.4 Integration / Concurrency
- AssetRegistry → Import → CIR → AssetCooking.
- تعديل مصدر أثناء import.
- تعديل Texture تابع لمادة.
- مهمتان متزامنتان لنفس الأصل.
- إلغاء/إعادة المحاولة/إغلاق المشروع أثناء الاستيراد.
- cache hit/miss/invalidation.
- إعادة تشغيل التطبيق واستعادة import records.

### 8.5 Performance
- baseline لكل فئة: MB/s، زمن CPU، peak RAM، artifact size.
- آلاف الأصول الصغيرة وعدد محدود من الأصول العملاقة.
- قياس إعادة الاستيراد الجزئي مقابل full scan.
- لا تقبل تحسينات الأداء إذا خفّضت دقة التحقق أو أمان الحدود.

---

## 9. التكامل مع بقية GPlatform وحدود المسؤولية

| النظام | المسؤولية |
|---|---|
| AssetRegistry | GUID، مسارات المصدر، تصنيف النوع، metadata، الفهرسة |
| AssetImportPipeline | parsing/decoding، validation، normalization، CIR، import dependencies |
| DependencyExtraction | استخراج مراجع المشروع/المحتوى وفق عقده؛ لا يعيد تنفيذ parsers المملوكة للمستوردين |
| AssetCooking | تحويل CIR إلى artifacts موجهة للمنصة والإعدادات |
| ResourceManager | تحميل الموارد وإدارة lifetime/cache runtime وفق عقده |
| JobSystem | جدولة المهام والتنفيذ المتوازي والإلغاء التعاوني |
| Diagnostics/Tracing | سجلات وأحداث وقياسات موحدة |
| Editor/Asset Browser | واجهة المستخدم والمعاينة وعرض الحالة، دون منطق parsing مستقل |

**اتجاه الاعتماد:** AssetImportPipeline في Level 2 يعتمد على Level 1 وخدمات Level 2 ذات العقود العامة. لا يجوز أن يعتمد على Level أعلى أو أن ينسخ نظاماً مملوكاً لوحدة أخرى. يجب أن يكون الرسم البياني للاعتماد داخل Level 2 بلا دورات.

### عقود التكامل

- AssetRegistry يمرر AssetId وسجل المصدر؛ لا تجعل المسار وحده الهوية الدائمة.
- Importer لا يعدّل Registry مباشرة أثناء parsing؛ يعيد نتيجة/معاملة يطبقها منسق pipeline بعد التحقق.
- Cooking يستهلك CIR/derived artifact ولا يعيد تحليل ملفات الفنان.
- ResourceManager لا يصبح مكاناً لتخزين قواعد parsing؛ الكاش الخام والكاش المشتق يجب أن تكون مفاتيحهما واضحة.
- Editor يستهلك ImportResult وDiagnostics عبر API، ولا يقرأ ملفات الأصول بنفسه كمسار بديل.

---

## 10. الملفات/المكونات التي ينبغي إضافتها

هذه قائمة مستهدفة حسب الأولوية، وليست تصريحاً بوجودها حالياً:

| المكوّن المقترح | لماذا نحتاجه؟ | الأولوية |
|---|---|---|
| `ImportResult.hpp` و`ImportDiagnostic.hpp` | فشل قابل للبرمجة ورسائل دقيقة | P0 |
| `ImportLimits.hpp` | حدود موحدة للذاكرة والحجم والتعقيد | P0 |
| `SecureAssetPathResolver.hpp/.cpp` | منع الخروج من sandbox | P0 |
| `AssetImportPipeline.hpp/.cpp` | orchestrator موحد بدل دوال متفرقة | P1 |
| `IAssetImporter.hpp` | عقد إضافة مستوردين | P1 |
| `ImporterRegistry.hpp/.cpp` | اكتشاف الصيغ والقدرات | P1 |
| `AssetIntermediate.hpp` أو تقسيم CIR | تمثيل محايد غني | P1 |
| `AssetDependency.hpp` | تبعيات typed وprovenance | P1 |
| `ImportCache.hpp/.cpp` | كاش حتمي ومبني على المحتوى | P1 |
| `ImportSession.hpp/.cpp` | تقدم وإلغاء وحالات | P1 |
| `ImportTransaction.hpp/.cpp` | نشر ذري واستعادة آمنة | P1 |
| `GltfImporter/` | دعم glTF كامل دون فقدان hierarchy/animation | P1 |
| `ImageDecoder.hpp` وbackends | فك صور متعدد المنصات | P1 |
| `tests/Unit, Format, Security, Fuzz, Integration` | حماية التغييرات ومنع regressions | P0 |
| `FORMAT_SUPPORT_MATRIX.md` | إعلان دقيق للميزات المدعومة | P1 |
| `IMPORTER_AUTHORING_GUIDE.md` | قواعد إضافة importer جديد | P2 |

لا ينبغي إنشاء كل هذه الملفات دفعة واحدة. أنشئ كل عقد مع implementation واختبار واستخدام فعلي، ثم اربطه بالبناء.

---

## 11. معايير القبول النهائية (Definition of Done)

لا يُعد النظام إنتاجياً حتى تتحقق الشروط التالية:

1. كل Importer مسجل وله descriptor وversion وcapability matrix.
2. لا توجد قراءة ملف تابع خارج sandbox أو دون حدود موارد.
3. كل فشل يعيد diagnostic ثابتاً مع المرحلة والملف والسبب.
4. كل نتيجة تحتوي source hash وsettings/importer/schema versions.
5. لا تُنشر نتيجة جزئية؛ النشر ذري ويمكن استعادته.
6. التبعيات موثقة typed ويمكن إبطالها عكسياً.
7. تغيير المصدر أو إعدادات الاستيراد أو إصدار importer يسبب إعادة استيراد صحيحة.
8. CIR يحفظ كل الميزات التي تعلن الوحدة دعمها، وتثبت fixtures ذلك.
9. دعم glTF للشخصيات يشمل hierarchy وskins وanimations وmorph targets إذا أعلن النظام دعمه.
10. لا توجد أنواع Windows في الواجهة العامة، وكل backend معلن حسب المنصة.
11. اختبارات unit/format/security/fuzz/integration موجودة ومربوطة بالبناء.
12. توجد benchmarks وميزانيات ذاكرة/زمن معتمدة للفئات الأساسية.
13. AssetCooking وResourceManager وEditor يستخدمون API واحداً ولا توجد parsers مكررة.
14. الوثائق ومصفوفة الدعم وCHANGELOG تعكس الواقع الفعلي لا الخطط.

---

## 12. المخاطر التي يجب عدم إخفائها

- إضافة دعم شكلي لعدد كبير من الامتدادات دون الحفاظ على بياناتها أسوأ من دعم محدود وصادق.
- تسطيح المشهد قد يكون مقبولاً لأصل static mesh لكنه غير مقبول كافتراض عام للشخصيات والأنيميشن.
- زيادة عدد المستوردات قبل إرساء CIR والأمن والكاش ستضاعف التعقيد والصيانة.
- كاش يعتمد على timestamps فقط قد يعيد استخدام بيانات قديمة؛ يجب أن تكون هوية المحتوى جزءاً من المفتاح.
- الاستيراد المتوازي بلا حدود قد يستهلك الذاكرة ويجمد المحرر؛ يجب وجود back-pressure وresource budgets.
- وجود Assimp لا يضمن تلقائياً صحة كل ميزة أو تطابقها بين إصداراته؛ يجب تثبيت الإصدار واختبار fixtures.
- يجب عدم وضع عمليات GPU أو Renderer داخل import stage؛ ذلك يربط البيانات بالعتاد ويمنع headless import/cooking.

---

## 13. خطة العمل المقترحة بالترتيب

1. **أولاً:** اختبارات regression للـOBJ/MTL/Native Mesh/Image وAssetPipeline الحالي.
2. **ثانياً:** SecurePathResolver وImportLimits وDiagnostics؛ هذه بوابة أمان قبل استقبال محتوى خارجي واسع.
3. **ثالثاً:** CIR وImporter contract، مع ترحيل OBJ وNativeMesh كأول adapters.
4. **رابعاً:** glTF/GLB كامل للـPBR والمشهد والـskins والـanimation والـmorphs.
5. **خامساً:** dependencies + content-addressed cache + transactional reimport.
6. **سادساً:** JobSystem sessions والتقدم والإلغاء.
7. **سابعاً:** backends متعددة المنصات ثم أدوات Asset Browser وCLI.
8. **أخيراً:** الأداء وfuzzing الموسع ودعم صيغ إضافية وفق طلبات المشروع.

لا أنصح بالبدء بإضافة عشرات الصيغ أو كتابة محرر واجهة قبل إنهاء المراحل P0/P1؛ الأولوية هي سلامة البيانات والعقود والأمن والاختبارات.

---

## 14. مراجع تقنية

تُستخدم هذه المراجع لتوجيه التصميم والتحقق من العقود، ولا تعني أن GPlatform يطبقها حالياً:

- [Khronos glTF 2.0 Specification](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html) — بنية المشاهد والمواد والـbuffers والـskins والـanimations والامتدادات.
- [Assimp Documentation](https://assimp-docs.readthedocs.io/) — قدرات مكتبة الاستيراد وخيارات المعالجة.
- [Godot Import Process](https://docs.godotengine.org/en/stable/tutorials/assets_pipeline/import_process.html) — إعادة الاستيراد وملفات إعدادات الاستيراد.
- [Johns Hopkins APL: Asset Pipeline](https://www.jhuapl.edu/sites/default/files/2024-09/35-03-Schreurs-Pipeline.pdf) — أهمية التحقق والاختبار ومراحل تجهيز الأصول.
- [Game Engine Architecture — Resource Dependencies and Build Rules](https://ebooks.karbust.me/Technology/Game%20Engine%20Architecture.pdf) — أثر التبعيات على ترتيب البناء وإعادة المعالجة.
- [Microsoft Windows Imaging Component](https://learn.microsoft.com/en-us/windows/win32/wic/-wic-about-windows-imaging-codec) — مرجع backend فك الصور في Windows.

---

## 15. سجل التدقيق وحدود التحقق

- تمت مراجعة شجرة الوحدة والملفات العامة والتنفيذ وREADME وFile Map وChangelog.
- تمت مراجعة AssetRegistry API/implementation ذات الصلة.
- تمت مراجعة نقاط إدراج AssetPipeline وAssimp ومكتبات Windows في `src/CMakeLists.txt`.
- لم يتم تشغيل build أو unit tests أو fuzzing أو benchmark أو اختبار runtime/visual أثناء إعداد هذه الوثيقة.
- لذلك تصف الوثيقة ما يثبته المصدر وتحدد اختبارات لازمة؛ لا تدعي أن المخاطر المحتملة ثبتت تجريبياً.
- هذه الوثيقة خطة وتدقيق فقط؛ لا تغيّر سلوك التنفيذ ولا تنشئ ملفات تنفيذية أو stubs.

**الخلاصة:** أفضل طريق لجعل AssetImportPipeline احترافياً ليس زيادة عدد الامتدادات أولاً، بل تأسيس CIR غني وعقد importer قابل للتوسعة، مع sandbox وحدود موارد وتشخيصات وتبعيات وكاش حتمي واختبارات أمنية. بعد ذلك يمكن إضافة glTF/FBX والصور والصوت بثقة ومن دون فقد بيانات أو تكرار مسؤوليات الأنظمة الأخرى.
