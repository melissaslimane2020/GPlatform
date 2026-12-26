# المواصفة الهندسية لملف CMakeLists.txt — SkeletonCooker

> **نوع الوثيقة:** مواصفة تصميم وتنفيذ لملف بناء CMake  
> **المالك المعماري:** Level 2 — Project / Asset / Content Management  
> **النطاق:** `AssetCooking/3D/SkeletonCooker`  
> **الملف الموثّق:** `CMakeLists.txt`  
> **مرجع المراجعة:** `main` عند الالتزام `be23870ceaf3e658d9686040219ff8aab2672ca9`

---

## 1. الغرض من هذه الوثيقة

تحدد هذه الوثيقة ما يجب أن يحققه ملف CMake الخاص بـ **SkeletonCooker** باعتباره جزءاً من نظام بناء GPlatform، وليس مجرد شرح حرفي للأوامر الموجودة فيه. وهي تصف المسؤوليات، وحدود الملكية، وعلاقات الاعتماد، وتكوين الهدف، ودمجه في المكتبة runtime، ونشر الواجهة العامة ومخطط البيانات، والتكامل مع الاختبارات.

الهدف هو أن يكون الملف صغيراً، حتمياً، قابلاً للصيانة، ومتوافقاً مع بنية المشروع، وألا يتحول إلى مكان لإدارة مسؤوليات AssetCooking كاملة أو تكرار إعدادات الجذر.

هذه الوثيقة مواصفة للملف وليست ادعاءً بأن جميع متطلبات البناء أو الاختبارات قد نُفذت أو تم التحقق منها على كل منصة.

## 2. المكانة المعمارية وحدود المسؤولية

يقع SkeletonCooker داخل:

```text
Levels/
└── Level_2_Project_Asset_Content_Management/
    └── AssetCooking/
        └── 3D/
            └── SkeletonCooker/
                ├── CMakeLists.txt
                ├── include/
                ├── src/
                ├── schema/
                └── tests/
```

Level 2 هو المالك المسؤول عن تحويل بيانات الأصول المستوردة إلى artifacts مطبوخة قابلة للاستهلاك. وداخل هذا المستوى، يتولى SkeletonCooker إنتاج تمثيل skeleton محايد عن renderer انطلاقاً من عقد الاستيراد الوسيط CIR.

يجب أن يقتصر ملف CMake هذا على تسجيل وبناء مكوّن SkeletonCooker ودمجه ونشر مخرجاته. ولا يجوز له أن يصبح مالكاً لأي من المسؤوليات التالية:

- استيراد ملفات النماذج أو فك صيغها المصدرية؛ هذه مسؤولية AssetImportPipeline.
- تعريف أو امتلاك نموذج CIR؛ يستهلك SkeletonCooker عقده العام فقط.
- تشغيل animation أو حساب pose أثناء runtime.
- تنفيذ GPU skinning أو إنشاء موارد خاصة بـ Direct3D أو Vulkan أو OpenGL.
- امتلاك دورة حياة GPlatformRuntime أو إعادة تعريف هدفها.
- إدارة كل اختبارات AssetCooking أو أدوات التصدير العامة.

يجب أن تبقى الحدود واضحة: **AssetImportPipeline ينتج CIR، وSkeletonCooker يحوّله إلى SkeletonArtifact، والأنظمة اللاحقة تستهلك artifact دون ربطه بواجهة renderer بعينها.**

## 3. الدور الدقيق لملف CMakeLists.txt

يجب أن يحقق الملف هذه المسؤوليات بالترتيب المنطقي:

1. تعريف هدف بناء داخلي مستقل خاص بتنفيذ SkeletonCooker.
2. إدراج ملفات التنفيذ المملوكة للمكوّن فقط.
3. تطبيق إعدادات runtime المشتركة المعتمدة في المشروع.
4. توفير مسارات التضمين اللازمة للبناء دون تسريب اعتماديات التنفيذ إلى المستهلكين.
5. ربط مكتبة JSON التي يحتاجها التنفيذ على مستوى الهدف وبنطاق خاص.
6. دمج object files في هدف GPlatformRuntime المعتمد بدلاً من إنشاء runtime موازٍ.
7. إعلان مسار التضمين العام للمكوّن عبر واجهة هدف runtime وفق نمط المشروع.
8. تثبيت الترويسات العامة ومخطط artifact ذي الإصدار إلى وجهات مستقرة ضمن حزمة GPlatform.

لا ينبغي أن يتولى هذا الملف إنشاء executable مستقل للمطبخ، أو تسجيل اختبارات المكوّن مباشرة، أو تعريف خيارات بناء عامة جديدة، أو إعادة ضبط إعدادات المترجم على نحو يخالف إعدادات الجذر.

## 4. هدف التنفيذ الداخلي

يجب أن يكون للمكوّن هدف object library باسم واضح وثابت:

```cmake
add_library(GPlatformSkeletonCookerObjects OBJECT
    src/SkeletonCooker.cpp
)
```

### لماذا Object Library؟

لأن SkeletonCooker وحدة تنفيذ داخل GPlatformRuntime وليست مكتبة runtime مستقلة ذات دورة حياة أو ABI منفصل. يتيح object library:

- تجميع تنفيذ المكوّن في هدف واضح يمكن تتبع مصادره وإعداداته.
- تطبيق خصائص البناء على هذا التنفيذ بصورة مستقلة.
- إدراج الملفات الناتجة في المكتبة runtime المالكة دون إنشاء نسخة ثانية من runtime.
- الحفاظ على حدود الملكية: SkeletonCooker يملك التنفيذ، بينما GPlatformRuntime يظل هدف التجميع النهائي.

يجب إدراج مصادر التنفيذ الفعلية المملوكة للمكوّن فقط. لا تدرج ملفات AssetImportPipeline أو ملفات الاختبارات أو أدوات CLI في هذا الهدف. وعند إضافة ملف تنفيذ جديد، يجب أن يكون إدراجه مبرراً بملكية SkeletonCooker وأن يكون ضرورياً فعلاً للبناء.

## 5. إعدادات البناء المشتركة

يجب أن يستدعي الهدف:

```cmake
gplatform_configure_runtime_object(GPlatformSkeletonCookerObjects)
```

هذه الوظيفة هي نقطة تطبيق سياسة إعداد object targets الخاصة بالمشروع. ويجب الاعتماد عليها بدلاً من نسخ إعدادات التحذيرات أو معيار C++ أو خصائص المنصة يدوياً في هذا الملف.

المتطلبات:

- احترام معيار C++ وإعدادات المترجم المركزية.
- احترام سياسة التحذيرات، بما فيها warnings-as-errors عند تفعيلها مركزياً.
- احترام إعدادات runtime library وخصائص المنصة التي تديرها البنية العليا.
- تجنب التباين غير المقصود بين SkeletonCooker وMaterialCooker وLODCooker.
- عدم فرض إعدادات Debug أو Release أو منصة بعينها محلياً دون عقد معماري موثق.

إذا احتاج SkeletonCooker لاحقاً إلى إعداد خاص، فيجب أن يكون ضرورياً ومحدود النطاق ومبرراً، وألا يعيد تعريف سياسة عامة موجودة في الجذر أو في دالة الإعداد المشتركة.

## 6. مسارات التضمين والاعتماد على CIR

يحتاج التنفيذ إلى مصدرين من الترويسات:

### 6.1 ترويسات SkeletonCooker المحلية

```cmake
target_include_directories(GPlatformSkeletonCookerObjects PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
```

هذا المسار يمكّن ملف التنفيذ من تضمين الواجهة العامة للمكوّن عبر المسار المنطقي:

```cpp
#include "GPlatform/Project/SkeletonCooking/SkeletonCooker.hpp"
```

### 6.2 واجهة AssetImportPipeline

يجب توفير مسار الترويسات العامة لـ AssetImportPipeline الذي يحتوي عقد CIR الذي يستهلكه SkeletonCooker:

```cmake
"${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetImportPipeline/include"
```

يجب أن يكون هذا الاعتماد خاصاً بهدف التنفيذ ما لم يثبت عقد عام آخر ضرورة نشره إلى المستهلكين. لا يجوز أن يؤدي احتياج SkeletonCooker إلى CIR إلى إجبار كل مستهلك لـ GPlatformRuntime على تضمين تفاصيل AssetImportPipeline بصورة عابرة.

قواعد مهمة:

- استخدم متغيرات CMake القياسية للمسارات؛ لا تستخدم مسارات مطلقة مرتبطة بجهاز المطور.
- لا تضف مجلدات عامة واسعة مثل جذر المستودع إلى include path.
- لا تكرر مسار CIR في عدة مواضع دون حاجة.
- لا تنشئ نسخة محلية من ترويسات CIR ولا تنسخ تعريفاتها إلى SkeletonCooker.
- يجب أن يظل اتجاه الاعتماد من AssetCooking إلى عقد الاستيراد المملوك لـ Level 2، لا العكس.

## 7. اعتماد JSON

يحتاج تنفيذ SkeletonCooker إلى `nlohmann_json` لتحويل SkeletonArtifact إلى JSON وقراءته منه. يجب أن يكون العثور على الحزمة صريحاً:

```cmake
find_package(nlohmann_json CONFIG REQUIRED)
```

ثم ربطها بهدف التنفيذ بنطاق خاص:

```cmake
target_link_libraries(GPlatformSkeletonCookerObjects PRIVATE
    nlohmann_json::nlohmann_json
)
```

المتطلبات:

- استخدام target المستورد الرسمي `nlohmann_json::nlohmann_json` بدلاً من تضمين مسار يدوي أو اسم مكتبة غير موحد.
- جعل الاعتماد PRIVATE لأنه تفصيل تنفيذ لا ينبغي أن يصبح تلقائياً جزءاً من واجهة SkeletonCooker العامة.
- عدم تثبيت إصدار مختلف محلياً عن سياسة إدارة التبعيات المركزية.
- عدم إضافة مكتبة JSON أخرى أو آلية serialization بديلة دون قرار معماري واضح.
- يجب أن يتطابق ما يعلنه CMake مع الاعتماد الحقيقي في ملفات التنفيذ والواجهة العامة.

إذا أصبحت الترويسات العامة نفسها تعتمد على nlohmann_json في المستقبل، فيجب إعادة تقييم نطاق الاعتماد وفق متطلبات المستهلكين والتصدير، لا تحويله إلى PUBLIC بصورة آلية.

## 8. الدمج في GPlatformRuntime

يجب أن تُدمج ملفات object الناتجة في هدف runtime المركزي:

```cmake
target_sources(GPlatformRuntime PRIVATE
    $<TARGET_OBJECTS:GPlatformSkeletonCookerObjects>
)
```

هذا الدمج هو جزء أساسي من عقد المكوّن، ويجب ألا يستبدل بأي من الأنماط التالية:

- إنشاء مكتبة runtime ثانية خاصة بـ SkeletonCooker.
- ربط GPlatformRuntime بمكتبة منفصلة تعيد تجميع نفس التنفيذ.
- نسخ ملفات المصدر إلى CMakeLists.txt آخر.
- بناء executable مستقل بوصفه بديلاً عن الدمج.
- استخدام متغيرات عامة أو تجميع يدوي للملفات خارج نظام أهداف CMake.

يجب أن يكون GPlatformRuntime معرفاً قبل دخول مجلد SkeletonCooker. ويتولى CMakeLists.txt الأعلى في AssetCooking ترتيب إضافة الوحدات بعد التأكد من وجود GPlatformRuntime. لا ينبغي لهذا الملف أن يعيد إنشاء الهدف أو يغير مالكه.

## 9. نشر واجهة التضمين العامة

يجب إتاحة ترويسات SkeletonCooker للمستهلكين من خلال هدف runtime:

```cmake
target_include_directories(GPlatformRuntime PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
)
```

الغرض هو تمكين مستهلكي GPlatformRuntime في شجرة البناء من استخدام الواجهة العامة دون معرفة تفاصيل موقع ملفات التنفيذ.

ضوابط الواجهة:

- لا تنشر مسار AssetImportPipeline الخاص لمجرد أن التنفيذ يحتاجه.
- لا تجعل مجلد `src` أو `tests` مسار تضمين عاماً.
- لا تكشف تبعيات JSON الداخلية ما لم تتطلب الواجهة العامة ذلك فعلياً.
- حافظ على تطابق مسار التضمين مع البنية الفعلية تحت `include/GPlatform/`.
- يجب أن تتكامل واجهة البناء مع قواعد install/export العامة التي يملكها نظام الحزمة؛ لا تفترض أن BUILD_INTERFACE وحده يثبت صحة الاستهلاك بعد التثبيت.

أي تعديل على include roots يجب أن يراجع مع الترويسات العامة والمستهلكين وقواعد التثبيت في AssetCooking وGPlatformRuntime.

## 10. تثبيت الترويسات العامة

يجب تثبيت شجرة الترويسات العامة من:

```text
SkeletonCooker/include/GPlatform/
```

إلى مساحة التثبيت العامة:

```text
<CMAKE_INSTALL_INCLUDEDIR>/GPlatform
```

باستخدام نمط تثبيت المجلد المعتمد في الوحدات النظيرة. ويجب أن تكون النتيجة قابلة للاستهلاك من حزمة GPlatform المثبتة، دون الحاجة إلى مسارات مصدر المستودع.

المتطلبات:

- تثبيت الترويسات العامة فقط، لا ملفات المصدر أو الاختبارات.
- الحفاظ على بنية المجلدات النسبية بعد `GPlatform/`.
- عدم تسطيح أسماء الترويسات أو تغيير مساراتها أثناء التثبيت.
- تجنب تثبيت ملفات داخلية غير مقصودة ضمن الواجهة العامة.
- التحقق من أن قواعد export/package الأعلى توفر include directory المثبت للمستهلكين.

## 11. تثبيت JSON Schema

يجب تثبيت مخطط artifact الرسمي ذي الإصدار:

```text
schema/gplatform-skeleton-artifact.v1.schema.json
```

إلى:

```text
<CMAKE_INSTALL_DATADIR>/GPlatform/SkeletonCooking/schema
```

ويجب أن يكون هذا المخطط جزءاً من توزيع GPlatform، لا ملفاً متاحاً فقط داخل شجرة المصدر.

المخطط هو العقد الرسمي لشكل JSON، ويجب أن يبقى متزامناً مع:

- اسم format الثابت `GPlatform.SkeletonArtifact`.
- رقم `schemaVersion` المعلن.
- بنية joints وحقول parentIndex وinverseBindMatrix.
- بنية vertexInfluences ذات أربعة joint indices وأربعة weights.
- القيود البنيوية التي يمكن تمثيلها في JSON Schema.

أما القيود العابرة للسجلات التي لا يكفي JSON Schema وحده لإثباتها، مثل صلاحية مراجع joints أو خلو التسلسل الهرمي من الدورات أو تطبيع مجموع الأوزان، فيجب أن تظل مضمونة بواسطة validator في التنفيذ. لا يجوز اعتبار تثبيت schema بديلاً عن التحقق البرمجي.

لا تستبدل schema الإصدار الأول بصمت عند تغيير عقد غير متوافق؛ يجب إنشاء إصدار جديد وفق سياسة versioning، مع إبقاء الملفات القديمة متاحة حسب سياسة التوافق.

## 12. مكان الاختبارات ومسؤولية تسجيلها

اختبارات SkeletonCooker مملوكة لمجموعة اختبارات AssetCooking المركزية، ويجب تسجيلها في:

```text
Levels/Level_2_Project_Asset_Content_Management/AssetCooking/tests/CMakeLists.txt
```

ولا ينبغي أن يضيف ملف CMakeLists.txt المحلي executable للاختبارات أو يستدعي `enable_testing()` أو يضع شروط `GPLATFORM_BUILD_TESTS` مستقلة. يملك المستوى الأعلى قرار تفعيل الاختبارات وربطها بـ CTest.

يجب أن يغطي الاختبار المسجل على الأقل:

- تحويل CIR hierarchy إلى joints مع ترتيب ثابت ومحدد.
- اشتقاق parentIndex من أقرب ancestor يمثل bone، مع تجاوز عقد المشهد غير العظمية.
- الحفاظ على inverse-bind matrices دون تبديل ترتيب عناصرها.
- الحفاظ على joint indices وweights لكل vertex.
- قبول الأوزان الصفرية للـ vertices غير المرتبطة بالهيكل وفق العقد.
- رفض المراجع غير الصالحة للأوزان الموجبة.
- رفض الأوزان السالبة أو غير المحدودة أو غير المطَبّعة ضمن السماحية المعتمدة.
- رفض أسماء bones الفارغة أو المكررة أو التي لا تحل إلى عقدة واحدة بشكل غير ملتبس.
- رفض hierarchy غير صالح أو دوري.
- رفض parent links الذاتية أو الدائرية أو الخارجة عن المجال.
- رفض مصفوفات inverse-bind التي تحتوي قيماً غير منتهية.
- التحقق من رفض schema versions غير المدعومة.
- اختبار Serialize/Deserialize ذهاباً وإياباً وحالات JSON المشوهة.
- التحقق من أن الاختبارات مسجلة فعلياً ضمن CTest ولا تكتفي بوجود ملف المصدر.

لا ينبغي أن يضيف ملف بناء المكوّن اختبارات غير مملوكة له أو يعيد تسجيل اختبار مضاف في موضع آخر.

## 13. علاقته بوحدات AssetCooking المجاورة

يتبع SkeletonCooker نمطاً متقارباً مع:

- `3D/MaterialCooker`
- `3D/LODCooker`

هذا الاتساق مطلوب في إنشاء object library، واستدعاء `gplatform_configure_runtime_object`، وتحديد include paths الخاصة، والعثور على nlohmann_json، ودمج object files في GPlatformRuntime، وإعلان public include root وتثبيت الترويسات.

لكن لا يعني التشابه نسخ كل سطر آلياً. فـ SkeletonCooker لديه schema خاص به ويجب أن يثبت إلى مسار SkeletonCooking المحدد، كما أن عقده الخاص بالهيكل العظمي والتأثيرات vertex influences مختلف عن عقود المواد أو مستويات التفاصيل.

يجب ألا يؤدي أي توحيد مستقبلي إلى خلط ملفات schema أو مسارات التثبيت أو ملكية الاختبارات بين الوحدات الثلاث.

## 14. ما يجب ألا يوجد في هذا الملف

يجب أن يظل CMakeLists.txt ملف بناء فقط. لذلك يجب ألا يحتوي على:

- منطق قراءة أو كتابة JSON؛ هذا في C++.
- تعريفات SkeletonArtifact أو SkeletonJoint؛ هذه في الترويسات العامة.
- قواعد التحقق من bones أو weights؛ هذه في التنفيذ والاختبارات.
- بيانات schema مضمّنة داخل CMake؛ المخطط ملف مستقل.
- أوامر نسخ يدوية لمخرجات runtime أو ملفات المصدر.
- مسارات محلية خاصة بمطور أو CI runner.
- اعتماديات renderer أو GPU أو animation runtime غير لازمة لبناء cooker.
- تعريف أهداف عامة مكررة موجودة في الجذر أو AssetCooking.
- أوامر تشغّل GitHub Actions أو أي workflow.
- إعدادات خاصة بالاختبارات خارج نقطة تسجيل الاختبارات المالكة.

## 15. معايير القبول

يعد الملف مستوفياً لمواصفته عندما تتحقق جميع النقاط التالية:

| المجال | معيار القبول |
|---|---|
| ملكية الهدف | هدف object library مستقل باسم SkeletonCooker واضح |
| مصادر التنفيذ | إدراج مصادر التنفيذ المملوكة للمكوّن فقط |
| سياسة البناء | تطبيق إعدادات runtime المشتركة |
| CIR | تضمين مسار AssetImportPipeline ضمن نطاق التنفيذ الخاص |
| JSON | العثور على nlohmann_json CONFIG REQUIRED وربطه PRIVATE |
| الدمج | إدراج object files في GPlatformRuntime مرة واحدة |
| الواجهة | نشر include root العام للمكوّن عبر GPlatformRuntime |
| الترويسات | تثبيت شجرة include/GPlatform دون تسطيح |
| Schema | تثبيت schema الإصدار الصحيح إلى SkeletonCooking/schema |
| الاختبارات | بقاء تسجيل الاختبارات في AssetCooking/tests |
| التبعيات | عدم تسريب تفاصيل التنفيذ إلى المستهلكين بلا مبرر |
| التوافق | احترام سياسة CMake والحزم والتبعيات المركزية |
| المنصات | عدم إدخال افتراضات منصة غير لازمة |
| النظافة | عدم وجود أهداف أو مسارات أو إعدادات مكررة أو غير مستخدمة |

## 16. استراتيجية التحقق من البناء

ينبغي التحقق من الملف ضمن شجرة البناء الفعلية، وليس باستنتاج صحة CMake من القراءة وحدها.

### فحوص التهيئة

- التأكد من أن AssetCooking يضاف بعد تعريف GPlatformRuntime.
- التأكد من أن هدف SkeletonCooker ينشأ مرة واحدة فقط.
- التأكد من أن nlohmann_json CONFIG package متاحة من نظام التبعيات المعتمد.
- التأكد من أن جميع مسارات التضمين تشير إلى مجلدات موجودة.
- التأكد من عدم ظهور اعتماد دائري بين AssetCooking وAssetImportPipeline.

### فحوص البناء والربط

- بناء GPlatformSkeletonCookerObjects.
- بناء GPlatformRuntime والتأكد من احتواءه على object files الخاصة بالمكوّن مرة واحدة.
- التحقق من عدم ظهور رموز مكررة أو تعريفات متعارضة.
- فحص إعدادات التحذيرات وخصائص C++ عبر الأداة المشتركة.

### فحوص التثبيت والاستهلاك

- تنفيذ install إلى prefix نظيف.
- التأكد من وجود الترويسات العامة في include directory.
- التأكد من وجود schema في data directory المحدد.
- إنشاء consumer خارجي صغير يستخدم واجهة SkeletonCooker من الحزمة المثبتة دون include paths إلى شجرة المصدر.
- التحقق من إغلاق الاعتماديات العابرة في package config/export.

### فحوص الاختبارات

- تفعيل `GPLATFORM_BUILD_TESTS` وفق سياسة المشروع.
- التأكد من تسجيل `GPlatform.AssetCooking.SkeletonCooker` في CTest.
- تشغيل الاختبار المسجل والتحقق من exit status الفعلي.
- عدم اعتبار ظهور اسم الاختبار في CMake دليلاً على نجاح تنفيذه.

يجب توثيق المنصة والمترجم وإصدار CMake والأوامر ونتائجها. إذا لم تتوفر بيئة Windows/MSVC المعتمدة، تسجل اختبارات تلك البيئة على أنها **NOT RUN** ولا يدعى نجاحها.

## 17. التغييرات المستقبلية

عند تعديل هذا الملف، راجع دائماً:

1. CMakeLists.txt الأعلى في AssetCooking وترتيب إضافة الوحدات.
2. عقد GPlatformRuntime وخصائص object targets المشتركة.
3. ترويسات SkeletonCooker العامة ومسارات تضمينها.
4. CIR public headers التي يعتمد عليها التنفيذ.
5. سياسة dependency management الخاصة بـ nlohmann_json.
6. JSON Schema وإصدار artifact.
7. AssetCooking/tests/CMakeLists.txt وملكية الاختبارات.
8. قواعد install/export الخاصة بحزمة GPlatform.
9. وحدتي MaterialCooker وLODCooker لضمان الاتساق دون نسخ غير مدروس.

أي تغيير في اسم الهدف أو نطاق التبعيات أو مسارات التثبيت يجب أن يصاحبه فحص المستهلكين والحزمة المثبتة والاختبارات.

## 18. ملاحظة حول الحالة والتحقق

هذه الوثيقة تحدد الحالة الهندسية المستهدفة للملف. قراءة المصدر أو وجود أوامر CMake لا تثبت وحدها نجاح configure أو compile أو install أو CTest. يجب الإبلاغ عن كل فحص وفق دليل تنفيذه الفعلي، مع الفصل بين **Implemented** و**Tested** و**Verified** و**Not run**.

---

**المبدأ الحاكم:** يجب أن يبني هذا الملف SkeletonCooker بوصفه وحدة Level 2 صغيرة ومملوكة بوضوح، تستهلك CIR، وتنتج تنفيذها ضمن GPlatformRuntime، وتنشر واجهتها ومخطط artifact بصورة قابلة للتثبيت، مع إبقاء الاختبارات وسياسة البناء العامة تحت ملكية AssetCooking والجذر.
