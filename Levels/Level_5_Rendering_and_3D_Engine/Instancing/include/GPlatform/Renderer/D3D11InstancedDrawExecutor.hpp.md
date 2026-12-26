# المواصفة الهندسية المرجعية لواجهة `D3D11InstancedDrawExecutor.hpp`

> **نوع الوثيقة:** مواصفة هندسية للحالة المستهدفة (Target-State Engineering Specification).
>
> **الملف الموثق:** `Levels/Level_5_Rendering_and_3D_Engine/Instancing/include/GPlatform/Renderer/D3D11InstancedDrawExecutor.hpp`
>
> **التنفيذ المقابل:** `Levels/Level_5_Rendering_and_3D_Engine/Instancing/Backends/D3D11InstancedDrawExecutor.cpp`
>
> **العقد المشترك:** `GPlatform/Renderer/InstancedDrawBuilder.hpp`
>
> **المالك:** Level 5 — Rendering and 3D Engine / Instancing.
>
> **قاعدة التفسير:** تحدد هذه الوثيقة ما يجب أن تمثله الواجهة العامة وما يجب أن تضمنه تعاقدياً. وهي لا تعتبر وجود تصريح C++ دليلاً على اكتمال التنفيذ أو نجاح التكامل أو اجتياز الاختبارات.

---

## 1. الغاية والمسؤولية الأساسية

يجب أن يكون `D3D11InstancedDrawExecutor.hpp` الواجهة العامة الوحيدة والمباشرة لمحول تنفيذ الرسم متعدد النسخ (Instanced Drawing) على Direct3D 11 داخل وحدة Instancing.

تعلن الواجهة عقداً ثابتاً بين بيانات الرسم المحايدة عن Graphics API التي ينتجها `InstancedDrawBuilder` وبين تنفيذ D3D11 الذي ينشئ/يحدّث مخزن بيانات المثيلات، ويربطه كـ Vertex Stream، ثم يصدر أوامر `DrawIndexedInstanced`.

المطلوب من الملف هو **تعريف حدود الاستخدام والملكية والأنواع والفشل**، لا تنفيذ عمليات GPU داخله. لذلك يجب أن يبقى ملف Header:

- صغيراً ومركزاً على API العام.
- مستقلاً في تعريف كل نوع يحتاجه المستهلك.
- واضحاً بشأن مؤشرات D3D11 غير المالكة وملكية COM.
- صريحاً بشأن متطلبات السياق والخيط وحالة Input Assembler.
- متوافقاً مع C++20 والعقد المشترك للـ Instancing.
- خالياً من تفاصيل التنفيذ والاعتماد على ملفات داخلية غير لازمة.
- قابلاً للاستهلاك من تطبيقات المحرك دون كشف تفاصيل التنفيذ الخاص.

لا ينبغي أن يتحول إلى مدير موارد شامل أو واجهة بديلة عن Renderer أو Backend.

## 2. الموضع المعماري وتدفق البيانات

يقع المحول عند الحد بين CPU-side batching وDirect3D 11:

1. تنتج طبقة SceneRendering دفعة عناصر الرسم الخاصة بالإطار.
2. يجهز مستهلك الموارد `InstancedDrawMetadata` المطابق لكل عنصر، بما يشمل مفاتيح Pipeline وMesh وMaterial ونطاق الفهارس.
3. ينشئ `InstancedDrawBuilder` كائن `InstancedDrawBatch` محايداً عن واجهة الرسوميات.
4. يختار Runtime/Renderer محول D3D11 عند استخدام هذا الـ Backend.
5. ينشئ المستهلك instance buffer أو يعيد استخدام مخزن ذي سعة مناسبة.
6. يرفع المحول سجلات `InstanceTransform` إلى مورد D3D11.
7. يربط callback حالة كل مجموعة: Pipeline/Shader state، وMesh vertex/index buffers، وInput Layout، وMaterial resources.
8. يربط المحول instance stream في Input Assembler ثم ينفذ `DrawIndexedInstanced`.
9. تستمر طبقة Renderer الأعلى في إدارة بقية مراحل الإطار والتقديم.

يجب أن يكون اتجاه الاعتماد من D3D11 adapter إلى العقد المحايد، لا العكس. لا يجوز أن تجعل هذه الواجهة `InstancedDrawBuilder` يعتمد على D3D11، ولا أن تستدعي World أو ECS أو SceneManager.

## 3. حدود الملكية

### 3.1 ما تملكه الواجهة

- الإعلان عن نوع callback موحد لربط حالة مجموعة الرسم.
- الإعلان عن عملية إنشاء instance vertex buffer.
- الإعلان عن عملية تحديث مورد instance buffer موجود.
- الإعلان عن عملية تنفيذ دفعة instanced draw.
- تحديد أنواع المعاملات وعقود النجاح والفشل.
- توثيق شروط صحة المورد والدفعة والسياق.
- تحديد أن المحول لا يملك الجهاز أو السياق اللذين يستقبلهما كمؤشرات خام.
- توضيح أن `ComPtr` هو مسار ملكية COM لمورد الخرج في عملية الإنشاء.

### 3.2 ما لا تملكه الواجهة

لا تعلن أو تنفذ مسؤوليات:

- إنشاء `ID3D11Device` أو `ID3D11DeviceContext` أو Swap Chain.
- إنشاء/اختيار Shader أو Input Layout أو Pipeline state.
- تحميل Mesh أو Material أو Texture أو Shader bytecode.
- إدارة Asset registry أو GPU resource cache عام.
- إدارة Render Pass أو ترتيب الشفافية أو culling أو LOD.
- إنشاء Index Buffer أو Mesh Vertex Buffers.
- مزامنة كل Renderer أو فرض قفل عالمي على سياق D3D11.
- استعادة الجهاز بعد Device Removed/Reset؛ تلك مسؤولية دورة حياة Backend الأعلى.
- إدارة تقديم الإطار أو إدارة Window.
- الاحتفاظ بنسخ من بيانات الدفعة بين الاستدعاءات دون عقد صريح منفصل.

أي توسع من هذا النوع يجب أن يبقى في مالكه المعماري الصحيح.

## 4. التبعيات والاعتمادات في Header

يجب أن تكون التبعيات العامة محدودة ومبررة:

- `GPlatform/Renderer/InstancedDrawBuilder.hpp` لتعريف `InstanceTransform` و`InstancedDrawGroup` و`InstancedDrawBatch`.
- `d3d11.h` لتعريف واجهات D3D11 وأنواعها.
- `wrl/client.h` لاستخدام `Microsoft::WRL::ComPtr` في عقد ملكية المورد الناتج.
- `<functional>` لتعريف `std::function`.
- `<span>` لتمرير نطاقات غير مالكة من سجلات المثيلات.

يجب ألا يضم Header ملفات تنفيذية أو Windows headers عامة لا يحتاجها العقد، وألا يضيف اعتماداً على D3D12 أو Vulkan أو OpenGL ES أو طبقات أعلى من Level 5.

يجب الحفاظ على `#pragma once` أو آلية include guard متسقة مع معايير المشروع، وعلى namespace `GPlatform::Renderer`.

يجب أن يظل الملف قابلاً للتضمين منفرداً في وحدة ترجمة C++20 ضمن إعداد D3D11 المدعوم. وأي نوع مستخدم في توقيع API يجب أن يكون معرفاً بالكامل أو معلناً بالطريقة الصحيحة التي تسمح بها قواعد C++.

## 5. العقد العام المقترح

يجب أن تظل الواجهة متمحورة حول الصنف النهائي:

```cpp
class D3D11InstancedDrawExecutor final
```

وأن توفر ثلاث عمليات عامة متمايزة:

| العملية | الغرض | النتيجة |
|---|---|---|
| `CreateInstanceBuffer` | إنشاء Vertex Buffer ديناميكي وتهيئته بالبيانات الأولية | نجاح/فشل مع `ComPtr<ID3D11Buffer>` |
| `UpdateInstanceBuffer` | استبدال بيانات المثيلات داخل مورد موجود | نجاح/فشل |
| `Draw` | ربط stream وتنفيذ كل مجموعات الدفعة | نجاح/فشل |

يجب ألا تخلط الواجهة بين إنشاء المورد وتحديثه وتنفيذ الرسم؛ فلكل عملية متطلبات مختلفة للملكية والسياق وحالة GPU.

### 5.1 BindGroup

يجب أن يكون نوع callback واضحاً:

```cpp
using BindGroup = std::function<bool(const InstancedDrawGroup&)>;
```

يمثل callback عقداً مع المستهلك: يستقبل مجموعة متجانسة ويجهز جميع حالات الرسم التي لا يملكها المحول.

يجب أن يربط callback، عند نجاحه:

- Pipeline/Shader state المناسب للمجموعة.
- Mesh vertex buffers وجميع input slots الخاصة بالـ mesh.
- Index Buffer وتنسيقه وإزاحته.
- Input Layout متوافقاً مع Shader input signature.
- Material resources وsamplers وconstant buffers أو الموارد المطلوبة.
- أي rasterizer/blend/depth state لازمة لعقد Render Pass الحالي.

لا يجوز أن يتولى callback ربط instance stream في slot المحجوز للمحول أو تغيير بيانات الدفعة أو إصدار Draw بدلاً من المحول. يجب توثيق slot المحجوز (حالياً slot 1) بوصفه جزءاً من ABI بين callback والمحول.

يجب أن تكون دلالة `true` هي أن كل حالة المجموعة المطلوبة أصبحت مربوطة وصالحة لإصدار الأمر التالي، وأن `false` تعني عدم جواز إصدار draw لهذه المجموعة.

يمكن أن يرمي `std::function` استثناءً حتى لو كانت واجهة المحول `noexcept`. لذلك يجب أن ينص العقد صراحة على أن المحول يمسك استثناءات callback عند حد التنفيذ ويحولها إلى فشل، أو أن يغير API إلى سياسة أخطاء typed لا تتعارض مع `noexcept`. لا يجوز السماح باستثناء بالعبور عبر دالة معلنة `noexcept`.

## 6. عقد إنشاء المورد — CreateInstanceBuffer

يجب أن تقبل العملية:

- `ID3D11Device*` غير فارغ وصالح طوال الاستدعاء.
- `std::span<const InstanceTransform>` غير فارغ، وبياناته قابلة للقراءة طوال الاستدعاء.
- مؤشر خرج غير فارغ إلى `Microsoft::WRL::ComPtr<ID3D11Buffer>`.

### 6.1 خصائص المورد

يجب أن يكون المورد الناتج صالحاً لاستخدامه كـ per-instance vertex stream وقابلاً للتحديث من CPU وفق نموذج D3D11 الديناميكي:

- `Usage = D3D11_USAGE_DYNAMIC`.
- `BindFlags` تحتوي `D3D11_BIND_VERTEX_BUFFER`.
- `CPUAccessFlags` تحتوي `D3D11_CPU_ACCESS_WRITE`.
- `ByteWidth` لا يقل عن عدد السجلات مضروباً في `sizeof(InstanceTransform)`.
- لا تضبط MiscFlags أو StructureByteStride دون ضرورة يفرضها عقد آخر.
- لا تستخدم مورد staging أو default resource في مسار Map المباشر.

يجب التحقق من الحجم قبل تحويله إلى `UINT`، مع حماية عملية الضرب من overflow. يجب أن يكون حجم البيانات قابلاً للتمثيل ضمن حدود D3D11، وألا يسمح بتحويل اقتطاعي أو التفاف عددي.

### 6.2 تهيئة البيانات الأولية

ينبغي ألا يعاد مورد فارغ شكلياً بينما يعتقد المستهلك أن البيانات الأولية رُفعت بنجاح. يجب أن يكون المورد المنشأ محتوياً على نسخة مطابقة من جميع سجلات الإدخال قبل نشره في output.

لأن توقيع الإنشاء لا يستقبل Context، يجب أن تكون سياسة رفع البيانات الأولية صريحة: إما الحصول على Immediate Context من الجهاز وفق قواعد D3D11 الموثقة، أو إعادة تصميم التوقيع ليأخذ Context صراحة. لا يجوز أن يبقى اختيار السياق سلوكاً ضمنياً غير موثق.

إذا استُخدم Immediate Context داخلياً، فيجب توثيق أن الاستدعاء ينفذ على خيط يملك حق استخدام ذلك السياق، وأنه لا يجوز التوازي غير المنسق معه. يجب ألا يدعي العقد أن الحصول على Immediate Context يجعل العملية thread-safe تلقائياً.

### 6.3 ضمان النتيجة عند الفشل

يجب بناء المورد في `ComPtr` محلي مؤقت، والتحقق من نجاح الإنشاء والرفع الأولي، ثم نقل الملكية إلى output في نهاية العملية فقط.

يجب تحديد سياسة output عند الفشل بشكل ثابت؛ والأفضل ألا يتلقى المستدعي مورداً جزئياً. لا يجوز نشر المورد قبل نجاح كل الخطوات اللازمة.

## 7. عقد التحديث — UpdateInstanceBuffer

يجب أن تقبل العملية:

- سياق `ID3D11DeviceContext*` صالحاً ومتوافقاً مع الجهاز الذي أنشأ المورد.
- span غير فارغ من `InstanceTransform`.
- مورد `ID3D11Buffer*` صالحاً وغير فارغ.

### 7.1 صلاحية المورد

قبل Map يجب التحقق من وصف المورد:

- Dynamic usage.
- CPU write access.
- Vertex buffer bind flag.
- سعة `ByteWidth` كافية للبيانات الجديدة.
- عدم وجود حجم مطلوب يتجاوز حدود `UINT` أو حدود المورد.

يجب ألا تحاول العملية تغيير حجم مورد موجود. إذا لم تعد سعته كافية، يفشل التحديث ويقرر مالك المورد إنشاء مورداً أكبر أو استبداله وفق سياسة السعة لديه.

### 7.2 Map/Unmap

عند استبدال كامل محتوى المورد، يجب استخدام `D3D11_MAP_WRITE_DISCARD` على مورد Dynamic مناسب. ويجب:

1. التحقق من كل المعاملات والأحجام قبل Map.
2. تنفيذ Map على السياق الصحيح.
3. التحقق من HRESULT ومن صلاحية `mapped.pData`.
4. نسخ عدد البايتات المطلوب فقط.
5. تنفيذ Unmap حتماً بعد نجاح Map، حتى عند وجود مسارات خروج مبكرة لاحقة.
6. عدم الاحتفاظ بالمؤشر المعاد من Map بعد Unmap.
7. عدم استخدام البيانات المرسلة بعد انتهاء الاستدعاء.

يجب تصميم نطاق RAII داخلي في ملف التنفيذ أو مسار cleanup مكافئ لضمان Unmap بعد نجاح Map. لا ينبغي أن يكشف Header نوع guard داخلياً.

### 7.3 دلالة Context

يجب ألا يكون معنى context=null غامضاً. الخيار المفضل في العقد طويل الأجل هو اشتراط Context غير فارغ في `UpdateInstanceBuffer`؛ وإذا احتاج النظام إلى Immediate Context فيجب أن يحصل عليه مالك الجهاز/Backend ويقدمه صراحة. وإذا حافظ المشروع على سلوك fallback الحالي، فيجب توثيق أنه يستخدم Immediate Context، وما يترتب عليه من thread-affinity والتزامن، وعدم اعتباره مساراً آمناً تلقائياً.

يجب أن يكون نوع السياق متوافقاً مع الجهاز المرتبط بالمورد. لا يكفي أن يكون المؤشر غير فارغ.

## 8. عقد الرسم — Draw

يجب أن تستقبل العملية:

- `ID3D11DeviceContext*` صالحاً.
- `const InstancedDrawBatch&` مكتملة.
- `ID3D11Buffer*` مطابقاً للبيانات التي تم رفعها.
- `const BindGroup&` صالحاً وغير فارغ.

### 8.1 التحقق قبل إصدار الأوامر

قبل إصدار أول draw يجب التحقق من:

- صلاحية context وbuffer وcallback.
- وجود بيانات instances ومجموعات متوافقة؛ وتحديد سلوك الدفعة الفارغة صراحة (يفضل نجاحاً بلا أوامر GPU إذا كانت empty batch حالة صحيحة).
- سعة المورد لا تقل عن `instanceBuffer.size() * sizeof(InstanceTransform)`.
- المورد Dynamic ومهيأ كـ Vertex Buffer.
- كل مجموعة لها `indexCount > 0` و`instanceCount > 0`.
- `firstInstance` و`instanceCount` يقعان بالكامل ضمن عدد سجلات الدفعة.
- عدم حدوث overflow في حساب الحدود أو أحجام البايتات.
- توافق الجهاز الذي أنشأ المورد مع الجهاز المرتبط بالسياق.

ينبغي إجراء التحقق البنيوي الكامل للدفعة قبل أول draw قدر الإمكان. لأن D3D11 immediate context ينفذ أوامر متتابعة ولا يوفر rollback لمجموعة أوامر سبق إصدارها، يجب عدم اكتشاف خطأ نطاق في المجموعة الأخيرة بعد تنفيذ المجموعات السابقة إذا كان يمكن اكتشافه مسبقاً.

### 8.2 ترتيب تنفيذ المجموعة

لكل `InstancedDrawGroup` صالح:

1. استدعاء `BindGroup(group)`.
2. إذا أعاد callback false، يتوقف التنفيذ ويعاد الفشل، ولا يصدر draw لهذه المجموعة.
3. ربط instance buffer في Input Assembler slot المتفق عليه.
4. استخدام stride يساوي `sizeof(InstanceTransform)` وoffset موثقاً.
5. إصدار `DrawIndexedInstanced` بالمعاملات التالية:

| D3D11 argument | مصدر القيمة |
|---|---|
| `IndexCountPerInstance` | `group.indexCount` |
| `InstanceCount` | `group.instanceCount` |
| `StartIndexLocation` | `group.firstIndex` |
| `BaseVertexLocation` | القيمة التي يحددها عقد Mesh؛ غالباً صفر إذا كانت الفهارس معرفة على أساس المورد |
| `StartInstanceLocation` | `group.firstInstance` |

يجب ألا يعيد المحول تفسير `firstIndex` كإزاحة بايتية. ربط Index Buffer وتنسيقه مسؤولية callback/مالك Mesh.

### 8.3 Input Layout وInstance stream ABI

يجب أن يتفق Input Layout مع تخطيط `InstanceTransform`:

- أربع سمات `float4` تمثل مصفوفة العالم.
- جميع السمات per-instance.
- `InputSlot = 1` وفق العقد الحالي.
- `InputSlotClass = D3D11_INPUT_PER_INSTANCE_DATA`.
- `InstanceDataStepRate = 1`.
- offsets تمثل مواضع المتجهات الأربع داخل سجل التحويل، وفق تعريف `InstanceTransform` الفعلي.
- stride يساوي الحجم الكامل للسجل، وليس حجم عمود واحد.

يجب أن يتفق Shader input signature مع Semantic names/indices وتفسير المصفوفة. يجب عدم افتراض أن تطابق أربعة float4 يثبت صحة convention الصفوف/الأعمدة أو اتجاه الضرب. يجب تثبيت ذلك باختبار تكامل يرسم بيانات معلومة أو يتحقق من تحويلات معروفة.

لا يجوز أن يغير callback slot 1 بعد أن يربطه المحول، وإلا قد يصبح draw غير صحيح. يجب أن تكون ملكية هذا slot واضحة ومعلنة.

## 9. الملكية ودورة حياة COM

يجب أن يميز Header بوضوح بين:

- `ID3D11Device*` و`ID3D11DeviceContext*` و`ID3D11Buffer*`: مؤشرات غير مالكة، ولا تنتقل ملكيتها إلى المحول.
- `ComPtr<ID3D11Buffer>* output`: وجهة لاستلام مرجع COM مملوك من المستدعي بعد نجاح الإنشاء.
- `std::span<const InstanceTransform>`: view غير مالك؛ لا يحتفظ به المحول بعد رجوع الدالة.
- `BindGroup`: كائن callable يمرر بالمرجع، ولا يجوز الاحتفاظ به بعد رجوع `Draw`.

يجب أن يكون للمورد مالك طويل العمر واضح في Renderer/Backend resource owner. لا ينبغي أن يحتفظ هذا Header بمخزن عالمي أو singleton أو cache ضمني.

يجب أن يبقى المورد حياً طوال استخدامه في أوامر GPU. تحرير آخر مرجع COM لا يجوز أن يحدث قبل أن تصبح دورة استخدامه آمنة وفق قواعد D3D11 وإدارة الإطار في المالك الأعلى.

## 10. Threading وDevice Context Affinity

يجب توثيق أن الواجهة لا تمنح thread-safety تلقائياً.

- Immediate Context ليس مساراً عاماً متعدد الخيوط دون تنسيق.
- Deferred Context له قواعد تسجيل أوامر مختلفة، ويجب ألا يخلط العقد الحالي بين immediate وdeferred دون تصريح.
- لا يجوز تنفيذ Map أو IA binding أو Draw على السياق نفسه بالتوازي غير المنسق.
- يجب أن يكون إنشاء/تحديث المورد متوافقاً مع device/context الذي يستخدمه.
- callback ينفذ على خيط استدعاء `Draw`، ويجب أن يلتزم بقواعد الخيط الخاصة بالسياق وبالموارد التي يربطها.
- يجب ألا يحتفظ callback بمراجع إلى بيانات مؤقتة من المجموعة بعد رجوعه.
- يجب ألا يستدعي callback إعادة دخول إلى نفس executor بطريقة تسبب تعديل حالة السياق أثناء التنفيذ، إلا إذا صُمم ذلك واختبر صراحة.

إذا كان المحرك يملك Render Thread واحداً، فيجب أن يذكر ذلك عقد المستهلك أو Backend، لا أن يعتمد على افتراض غير معلن داخل Header.

## 11. سياسة الأخطاء و`noexcept`

التواقيع العامة الحالية معلنة `noexcept` وتعيد `bool`. يجب أن تكون هذه السياسة متسقة مع التنفيذ:

- `true`: العملية أكملت كل ما تعد به دلالتها.
- `false`: فشل التحقق أو فشل D3D11 أو فشل callback أو تعذر إكمال العملية.
- لا يجوز إرجاع true بعد فشل جزئي أو بعد تخطي مجموعة دون توثيق سياسة تخطي مستقلة.
- يجب التقاط الاستثناءات التي يمكن أن تصدر عن `std::function` أو أي كود مستخدم داخل حدود `noexcept`.
- يجب عدم ترك Map مفتوحاً أو مورد COM جزئي منشور عند الفشل.
- يجب ألا يؤدي الفشل إلى استثناء يخرج من دالة `noexcept` وينهي العملية عبر `std::terminate`.

لأن `bool` لا يقدم تفاصيل سبب الفشل، يجب توفير تشخيص مناسب في طبقة أعلى أو إضافة نوع نتيجة typed في مراجعة API مستقلة ومدروسة. لا ينبغي إضافة logging عالمي أو استثناءات عامة إلى Header لمجرد تعويض محدودية bool.

الأسباب التي ينبغي أن تكون قابلة للتمييز تشخيصياً تشمل: invalid argument، resource too small، wrong resource usage، map failure، callback failure، incompatible device/context، malformed group range، وdevice removed/reset.

## 12. حالة D3D11 التي يغيرها Draw

يجب توثيق الآثار الجانبية على Immediate/Deferred Context. عملية الرسم تغير على الأقل حالة Input Assembler المتعلقة بـ:

- Vertex Buffer slot 1.
- وقد تتغير أيضاً حالات أخرى نتيجة callback، مثل Pipeline state وMesh buffers وIndex Buffer وInput Layout وMaterial bindings.

لا ينبغي أن يدعي المحول حفظ واستعادة كل حالة D3D11 تلقائياً ما لم ينفذ ذلك صراحة وبكلفة واختبارات مناسبة. السياسة المفضلة لمحرك Renderer هي أن callback والمحول يعملان ضمن command/state ownership واضح، وأن المرحلة التالية تعيد ربط الحالات التي تحتاجها بدلاً من الاعتماد على حالة سابقة غير مضمونة.

يجب تحديد ما إذا كان slot 1 يبقى مربوطاً بعد `Draw` أم يتم فصله. يجب ألا يكون ذلك سلوكاً عرضياً؛ القرار جزء من عقد state management في Renderer.

## 13. حدود التوافق مع InstancedDrawBuilder

يجب أن يستهلك المحول الأنواع المشتركة دون نسخ تعريفاتها أو إنشاء بدائل D3D11 خاصة بها.

### 13.1 InstanceTransform

- سجل مصفوفة العالم حجمه 64 بايت ومحاذاته 16 بايت وفق العقد المشترك الحالي.
- يحتوي على 16 قيمة float.
- لا يضيف المحول padding أو حقولاً خاصة.
- يجب أن يطابق stride وInput Layout تخطيط النوع الفعلي.
- أي تغيير في التخطيط يتطلب تحديثاً منسقاً للـ builder وكل Backends والـ shaders والاختبارات.

### 13.2 InstancedDrawGroup

يجب الحفاظ على معنى مفاتيح pipeline/mesh/material ونطاقات الفهارس والمثيلات. مفاتيح المجموعة معرفات يستهلكها callback، وليست مؤشرات موارد D3D11.

### 13.3 InstancedDrawBatch

يجب استخدام `instanceBuffer` الذي أنتجه Builder بوصفه مصدر الحقيقة لبيانات الرفع. ويجب أن يطابق `sourceItemIndices` نفس ترتيب سجلات المثيلات. لا يجوز للمحول إعادة تجميع العناصر أو تغيير provenance أو إعادة ترتيب المجموعات.

## 14. التوافق مع بقية Backends

يجب أن يتشارك D3D11 adapter مع D3D12 وGLES وغيرهما في الدلالة المحايدة للبيانات، مع إبقاء تفاصيل API داخل كل Backend.

- D3D11: Dynamic Vertex Buffer وMap/Unmap وIA slot و`DrawIndexedInstanced`.
- D3D12: مورد Upload/Backend resource handle وتسجيل الأمر على Command List.
- GLES 3: رفع بيانات المصفوفة إلى attributes مع divisor يساوي 1 ثم `glDrawElementsInstanced`.
- Vulkan: مورد/ذاكرة وCommand Buffer وdraw indexed مع first instance وفق عقده.

لا يجوز أن تفرض هذه الواجهة أنواع D3D11 على Builder أو على الواجهات المحايدة. كما لا يجوز نسخ سياسة مورد D3D12 أو GLES إلى D3D11 دون مراعاة نموذج الموارد الخاص بكل API.

## 15. CMake والتوزيع

يجب أن تبقى الواجهة ضمن include root العام لوحدة Instancing، وأن ينشرها هدف `GPlatformD3D11Instancing` عبر include directory المعتمد.

يجب أن تظل تبعية D3D11 محصورة في الهدف الخاص بالـ Backend:

- `GPlatformInstancing` يبقى backend-neutral.
- `GPlatformD3D11Instancing` يربط `GPlatformInstancing` و`GPlatformD3D11RenderCore` و`d3d11`.
- لا يجوز إضافة `d3d11` إلى الهدف المشترك لمجرد أن Header المحول يتضمن `d3d11.h`.
- يجب أن تبقى إضافة الهدف محمية بشرط المنصة المناسب.
- يجب أن تتطابق التصريحات العامة مع ملف التنفيذ المسجل فعلياً في CMake.

يجب فحص المستهلكين قبل أي تغيير في التوقيعات أو أسماء الأنواع أو ترتيب المعاملات. لا يجوز تغيير ABI/API من دون تحديث التنفيذ والاختبارات وCMake والمستندات التابعة.

## 16. متطلبات الاختبار والقبول

يجب أن تتجاوز الاختبارات فحص أن Header قابل للتضمين. يلزم بناء مصفوفة تحقق تشمل:

### 16.1 اختبارات عقد الواجهة

- تضمين Header منفرداً في translation unit.
- التحقق من توقيعات الدوال وأنها static كما هو مقصود.
- التحقق من أن الصنف final.
- التحقق من نوع callback وقابلية تمرير callable صحيح.
- التحقق من أن الواجهة لا تتطلب تضمين تفاصيل تنفيذ غير لازمة.

### 16.2 اختبارات إنشاء المورد

- device صالح ومدخل غير فارغ ينتجان Buffer صالحاً.
- رفض device=null وoutput=null وspan الفارغ.
- رفض عدد سجلات يؤدي إلى تجاوز ByteWidth.
- التحقق من Usage وBindFlags وCPUAccessFlags والحجم.
- فشل الإنشاء لا ينشر مورداً جزئياً.
- التحقق من أن البيانات الأولية المرفوعة تطابق المصدر.

### 16.3 اختبارات التحديث

- تحديث مورد Dynamic صالح داخل سعته.
- رفض المورد غير Dynamic.
- رفض المورد الذي لا يملك CPU write access.
- رفض مورد لا يملك Vertex Buffer bind flag.
- رفض سعة غير كافية دون كتابة خارج الحدود.
- التحقق من Map failure ومن عدم تنفيذ Unmap عند فشل Map.
- التحقق من Unmap دائماً بعد Map ناجح.
- التحقق من رفض context غير صالح أو غير متوافق.

### 16.4 اختبارات الرسم

- دفعة ذات مجموعة واحدة تنفذ callback ثم draw واحداً.
- دفعة ذات مجموعات متعددة تنفذ كل مجموعة مرة واحدة وبالترتيب المحدد.
- تمرير indexCount وinstanceCount وfirstIndex وfirstInstance بالقيم الصحيحة.
- التحقق من ربط slot 1 والـ stride والـ offset.
- callback يعيد false: لا يصدر draw للمجموعة الفاشلة ويعاد false.
- callback يرمي استثناء: لا يعبر الاستثناء واجهة noexcept.
- رفض group range خارج instanceBuffer قبل إصدار الأوامر.
- رفض buffer صغير أو ذي Usage/BindFlags غير مناسبة.
- empty batch تتبع السياسة المعلنة دون أوامر GPU غير صالحة.
- اختبار توافق Shader/Input Layout مع مصفوفة world فعلية.

### 16.5 اختبارات الضغط ودورة الحياة

- أحجام صغيرة وكبيرة ضمن حدود D3D11.
- تحديثات متكررة لنفس المورد.
- إعادة إنشاء المورد عند تجاوز السعة بواسطة المالك.
- اختبار استخدام المورد عبر إطارات متتابعة.
- اختبار device removed/reset على مستوى Backend owner.
- اختبار خيط التنفيذ والتزامن على السياق المستخدم.
- فحص debug layer بحثاً عن أخطاء D3D11 وخرق قواعد Map/Unmap/IA.

يجب تشغيل الاختبارات على بيئة Windows/MSVC/D3D11 فعلية للاعتماد النهائي. اختبار Builder المحايد لا يثبت صحة هذا المحول، كما أن نجاح الترجمة وحده لا يثبت صحة Input Layout أو السلوك الرسومي.

## 17. متطلبات الأداء

يجب أن تسمح الواجهة بمسار فعال للرسم المتكرر:

- لا تنسخ مصفوفة instances داخل Header أو callback دون حاجة.
- لا تنشئ Buffer جديداً لكل مجموعة؛ مورد واحد يمكن أن يحمل كامل stream للدفعة إذا وافق العقد.
- لا تخصص ذاكرة CPU إضافية في مسار Draw بلا سبب.
- لا تنفذ GetDesc أو استعلامات غير ضرورية لكل مجموعة إذا أمكن التحقق مرة واحدة قبل الحلقة.
- لا تعِد Map/Unmap لكل مجموعة؛ الرفع يتم للدفعة ثم تستخدم المجموعات offsets الخاصة بها.
- لا تتجاوز حدود السعة أو تتنازل عن التحقق بهدف تقليل الكلفة.
- يجب أن تكون سياسة نمو buffer وإعادة استخدامه عند المالك، لا داخل Header.

يجب قياس الأداء في Benchmark حقيقي على جهاز مستهدف، مع فصل تكلفة CPU batching عن Map/Unmap وعن إصدار أوامر الرسم وعن GPU execution. لا يجوز وضع أرقام أداء متوقعة في العقد دون قياس.

## 18. متطلبات التوثيق داخل Header

يجب أن توضح التعليقات العامة بإيجاز:

- أن المحول ينفذ مجموعات `InstancedDrawBuilder` على D3D11 context قائم.
- أن `BindGroup` مسؤول عن ربط Pipeline وMesh وIndex Buffer وInput Layout وMaterial.
- أن slot 1 مخصص لبيانات المثيلات وفق العقد الحالي.
- أن Input Layout يتضمن أربعة `float4` per-instance مع step rate يساوي 1.
- أن مؤشرات D3D11 غير مالكة.
- أن الدوال لا ترمي استثناءات وفق `noexcept`، وأن الفشل ينعكس في bool.
- قواعد thread/context affinity اللازمة لتجنب الاستخدام غير الآمن.

يجب أن تبقى التفاصيل الطويلة في هذه الوثيقة وREADME الخاص بالتنفيذ، لا أن تتحول الواجهة إلى عشرات الصفحات من التعليقات التي تصعب صيانتها.

## 19. معايير القبول النهائية

لا يعد Header مكتملاً هندسياً إلا عند تحقق جميع النقاط التالية:

- [ ] يعرض API ضيقاً ومفهوماً للإنشاء والتحديث والرسم.
- [ ] كل الأنواع العامة مكتملة التعريف ومتوافقة مع C++20.
- [ ] لا توجد تبعية عكسية من العقد المحايد إلى D3D11.
- [ ] ملكية COM والمؤشرات الخام والـ spans والـ callback موثقة.
- [ ] slot الخاص ببيانات المثيلات وتخطيطها موحدان مع التنفيذ والـ shader.
- [ ] دلالات جميع معاملات `DrawIndexedInstanced` محددة بلا التباس.
- [ ] سياسة Context null وthread affinity صريحة وغير مضللة.
- [ ] `noexcept` متسق مع التقاط استثناءات callback وكل المسارات المحتملة.
- [ ] الفشل لا ينتج مورداً جزئياً أو حالة نجاح كاذبة.
- [ ] التنفيذ المسجل في CMake يطابق التصريحات العامة.
- [ ] توجد اختبارات عقد واختبارات D3D11 فعلية تغطي النجاح والفشل والحدود.
- [ ] تم التحقق من التكامل على Windows/D3D11، أو تم التصريح بوضوح بأن التحقق غير منفذ.

## 20. الملفات والعقود المرتبطة

يجب مراجعة هذه الملفات مع أي تغيير في الواجهة:

| الملف | سبب الارتباط |
|---|---|
| `Instancing/include/GPlatform/Renderer/InstancedDrawBuilder.hpp` | تعريف أنواع البيانات المشتركة |
| `Instancing/InstancedDrawBuilder.cpp` | إنتاج المجموعات ونطاقات المثيلات |
| `Instancing/Backends/D3D11InstancedDrawExecutor.cpp` | التنفيذ الفعلي لكل تصريح عام |
| `Instancing/Backends/D3D11InstancedDrawExecutor.cpp.README.md` | مواصفة تنفيذ محول D3D11 |
| `Instancing/include/GPlatform/Renderer/D3D12InstancedDrawExecutor.hpp` | مقارنة حدود API مع Backend آخر |
| `Instancing/Backends/D3D12InstancedDrawExecutor.cpp` | دلالات التنفيذ المقابل |
| `Instancing/include/GPlatform/Renderer/GLESInstancedDrawExecutor.hpp` | مقارنة عقد واجهة GLES |
| `Instancing/Backends/GLESInstancedDrawExecutor.cpp` | التحقق من تكافؤ دلالات instancing |
| `Instancing/CMakeLists.txt` | تسجيل الهدف والتبعيات والمنصة |
| `Instancing/tests/InstancedDrawBuilderTests.cpp` | اختبارات العقد المحايد، وليست بديلاً عن اختبارات D3D11 |

كما يجب احترام ملكية Level 5 وعقود المستودع العامة، وعدم إدخال اعتماد على مستويات أعلى أو تغيير سياسات workflows.

---

## 21. خلاصة العقد

يجب أن يبقى `D3D11InstancedDrawExecutor.hpp` واجهة D3D11 صغيرة وصريحة، تفصل بين بيانات instancing المحايدة وبين تفاصيل تنفيذ GPU. يضمن العقد أن إنشاء المورد وتحديثه والرسم به عمليات واضحة من حيث الملكية والسعة والسياق والخيط والفشل، وأن callback يجهز حالة المجموعة دون أن يستولي على مسؤولية stream المثيلات أو إصدار draw.

النجاح الحقيقي ليس في وجود التصريحات أو نجاح الترجمة فقط؛ بل في أن يكون كل استدعاء آمناً ضمن دورة حياة D3D11، وأن تتطابق بيانات المثيلات مع Input Layout والـ Shader، وأن تصدر أوامر indexed-instanced الصحيحة، وأن تكون حالات الفشل قابلة للاكتشاف والاختبار، وأن يظل Backend معزولاً عن العقد المشترك لبقية المحرك.
