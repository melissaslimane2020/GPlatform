# المواصفة الهندسية المرجعية لملف `D3D12InstancedDrawExecutor.hpp`

> **نوع الوثيقة:** مواصفة هندسية للحالة المستهدفة (Target-State Contract).
>
> **الملف الموثق:** `Levels/Level_5_Rendering_and_3D_Engine/Instancing/include/GPlatform/Renderer/D3D12InstancedDrawExecutor.hpp`
>
> **النطاق:** العقد العام لمحوّل Instanced Drawing على Direct3D 12: المسؤوليات، واجهة C++، الملكية، الموارد، التزامن، تسجيل أوامر الرسم، الأخطاء، التكامل، البناء والاختبارات.
>
> تصف هذه الوثيقة ما يجب أن يضمنه الرأس العام في المنتج النهائي. لا تجعل تفاصيل التنفيذ الحالي معياراً للصحة، ولا تعتبر وجود تصريح دالة أو نجاح الترجمة دليلاً على أن مسار الرسم متكامل أو آمن وقت التشغيل.

## 1. الغرض والهوية

يجب أن يكون `D3D12InstancedDrawExecutor.hpp` الواجهة العامة الضيقة لمحوّل تنفيذ دفعات الرسم متعددة النسخ على Direct3D 12. يعلن هذا الرأس العمليات التي يحتاجها المستهلك لإنشاء مخزن تحويلات النسخ وتحديثه وتسجيل أوامر الرسم المفهرس متعدد النسخ، مع إبقاء خوارزمية بناء الدفعات مستقلة عن API الرسوميات.

هذا الرأس عقد تكامل بين ثلاثة ملاك واضحين:

1. **InstancedDrawBuilder:** يملك تحويل Render Items إلى `InstancedDrawBatch` ومجموعات حتمية ونطاقات نسخ.
2. **D3D12Backend:** يملك الجهاز والطابور وموارد D3D12 ومقابضها وذاكرة الموارد وخيط التنفيذ وجيل الجهاز والتقاعد والتزامن مع GPU.
3. **المستدعي الأعلى:** يملك اختيار PSO وRoot Signature وMesh/Index Buffer وDescriptor Heaps وMaterial bindings وسياق تسجيل الإطار.

أما هذا المحوّل فيملك فقط سياسة تحويل عقد الدفعة المحايد إلى موارد/أوامر D3D12، ولا ينبغي أن يتحول إلى Renderer مستقل أو مدير موارد بديل.

## 2. الموقع المعماري واتجاه الاعتماد

يقع النظام ضمن Level 5 — Rendering and 3D Engine، في وحدة `Instancing`. اتجاه البيانات المقصود:

```text
Scene / Render extraction
        |
        v
RenderItemBatch + InstancedDrawMetadata
        |
        v
InstancedDrawBuilder (CPU, backend-neutral)
        |
        v
InstancedDrawBatch
        |
        v
D3D12InstancedDrawExecutor
        |                  \
        v                   \\ BindGroup callback
D3D12Backend                المستدعي / Mesh / Pipeline / Material
        |
        v
D3D12 resources + command recording
```

يجب أن يظل الاعتماد من المحوّل إلى `InstancedDrawBuilder.hpp` و`D3D12Backend.hpp` فقط بقدر ما تتطلبه الواجهة. لا يجوز أن يعتمد الرأس على Level 6 أو Scene/ECS أو واجهات Studio أو تحميل الأصول أو أن يعيد تعريف أنواعها.

يجب ألا يضيف الرأس تبعية D3D12 إلى الهدف المحايد `GPlatformInstancing`. يُستهلك عبر الهدف المنفصل `GPlatformD3D12Instancing`، الذي يربط النواة المحايدة ومالك Backend. وتبقى واجهات D3D12 محصورة في هدف Windows المؤهل.

## 3. نطاق المسؤولية وما هو خارجها

### 3.1 ما يجب أن يعلنه الرأس

- الصنف النهائي `D3D12InstancedDrawExecutor` داخل `GPlatform::Renderer`.
- نوع callback واضح لربط حالة المجموعة.
- عملية إنشاء Instance Buffer.
- عملية تحديث Instance Buffer.
- عملية تسجيل Draw لكل مجموعة في Command List يمرره المستدعي.

### 3.2 ما لا ينبغي أن يعلنه أو يملكه

- جهاز D3D12 أو Command Queue أو Fence أو Command Allocator.
- إنشاء Command List أو إغلاقه أو إرساله أو تقديم الإطار.
- Swap Chain أو Present أو إدارة النافذة.
- Mesh أو Material أو Shader أو PSO registries.
- تحميل الأصول أو استخراج Render Items.
- خوارزمية التجميع أو إعادة ترتيب عناصر الدفعة.
- نظام موارد أو Handle registry موازٍ لـD3D12Backend.
- ذاكرة CPU/GPU دائمة أو Cache مخفي دون عقد عمر افتراضي صريح.

أي توسيع لهذه الحدود يحتاج قراراً معمارياً مستقلاً، وتحديثاً متزامناً للواجهة والتنفيذ والاختبارات وCMake والوثائق.

## 4. واجهة C++ العامة المطلوبة

يجب أن تحافظ الواجهة على الشكل المفاهيمي التالي، مع السماح بتطوير أنواع نتائج أقوى إذا اعتمد المشروع ذلك دون كسر المستهلكين:

```cpp
namespace GPlatform::Renderer
{
    class D3D12InstancedDrawExecutor final
    {
    public:
        using BindGroup =
            std::function<bool(const InstancedDrawGroup&)>;

        [[nodiscard]] static bool CreateInstanceBuffer(
            D3D12Backend& backend,
            std::span<const InstanceTransform> instances,
            BackendResourceHandle* output) noexcept;

        [[nodiscard]] static bool UpdateInstanceBuffer(
            D3D12Backend& backend,
            std::span<const InstanceTransform> instances,
            BackendResourceHandle buffer) noexcept;

        [[nodiscard]] static bool Draw(
            D3D12Backend& backend,
            ID3D12GraphicsCommandList* commandList,
            const InstancedDrawBatch& batch,
            BackendResourceHandle instanceBuffer,
            const BindGroup& bindGroup) noexcept;
    };
}
```

هذه العمليات static عديمة الحالة؛ يجب ألا تحتفظ بموارد أو callback أو مؤشر Command List بعد انتهاء الاستدعاء. يجب أن تظل أنواع البيانات المشتركة معرفة في مواضع ملكيتها، وألا تُنسخ داخل هذا الرأس.

### 4.1 الاعتمادات والتضمينات

- تضمين `InstancedDrawBuilder.hpp` للحصول على `InstanceTransform` و`InstancedDrawGroup` و`InstancedDrawBatch`.
- تضمين `D3D12Backend.hpp` للحصول على Backend وResource Handle وواجهات D3D12.
- تضمين `<functional>` من أجل callback.
- تضمين `<span>` من أجل view غير مالك لمصفوفة Instances.

يجب أن يكون الرأس self-contained وقابلاً للتضمين منفرداً من مستهلك يربط الهدف الصحيح. لا يعتمد على ترتيب تضمين سابق، ولا يضيف using-directives إلى المجال العام، ولا يسرّب تعريفات داخلية غير لازمة.

## 5. عقد البيانات المشتركة

### 5.1 InstanceTransform

يعتمد المحوّل على سجل `InstanceTransform` المعرّف في Builder. يجب أن يظل السجل:

- ثابت الحجم: 64 بايت.
- بمحاذاة 16 بايت.
- مكوناً من 16 قيمة float تمثل World Matrix.
- متطابق التخطيط بين CPU وGPU وكل Backend الذي يستهلك stream المشترك.

لا يجوز للمحوّل إعادة ترتيب المصفوفة أو إجراء transpose أو تغيير convention بصمت. يجب أن تكون اتفاقية row/column-major واتجاه ضرب المصفوفة متفقاً عليها مع Input Layout وVertex Shader. وإذا تطلب Shader تمثيلاً مختلفاً، فيجب أن يكون التحويل في حد واضح وموثق، لا اختلافاً خاصاً خفياً في محول D3D12.

### 5.2 InstancedDrawBatch وInstancedDrawGroup

- `batch.instanceBuffer` هو stream المتصل الذي تُقاس عليه جميع نطاقات النسخ.
- `group.firstInstance` هو فهرس أول سجل ضمن هذا stream.
- `group.instanceCount` هو عدد السجلات التي تستهلكها المجموعة.
- `group.firstIndex` هو أول Index في نطاق Mesh.
- `group.indexCount` هو عدد الفهارس المرسومة لكل نسخة.
- مفاتيح Pipeline وMesh وMaterial تحدد حالة المجموعة التي يترجمها callback.
- `worldId` و`frame` و`journalCursor` بيانات تتبع مصدر/إطار؛ لا يعيد المحوّل تفسيرها.

يجب الحفاظ على هذه الدلالات كما هي، وعدم إعادة ترتيب المجموعات أو تعديل النطاقات أو دمج مجموعات مختلفة الحالة.

## 6. BindGroup — حدود مسؤولية الحالة الرسومية

يستقبل callback مرجعاً ثابتاً إلى `InstancedDrawGroup` ويجب أن يجهز حالة الرسم اللازمة لهذه المجموعة قبل أن يسجل المحوّل أمر Draw.

بحسب عقد المستدعي، قد تشمل الحالة:

- Graphics PSO الصحيح.
- Root Signature المتوافقة مع PSO.
- Mesh vertex streams مع الحفاظ على slot المحجوز لبيانات Instances.
- Index Buffer وDXGI_FORMAT والإزاحة.
- Descriptor Heaps وDescriptor Tables وRoot Descriptors.
- Material textures وsamplers وconstants.
- Root Constants أو موارد خاصة بالمجموعة.

يجب أن تكون دلالة نتيجة callback صريحة:

- `true`: اكتمل إعداد الحالة ويمكن للمحوّل تسجيل أمر المجموعة.
- `false`: تعذر إعداد المجموعة ويجب إيقاف الدفعة.
- الاستثناء: يجب احتواؤه داخل حد `noexcept` وإرجاع فشل، لا السماح له بالخروج.

لا يحتفظ المحوّل بالـcallback بعد عودة `Draw`. ويجب ألا يغلق callback قائمة الأوامر أو يرسلها أو يقدم الإطار أو يتلف موارد ستستخدمها الأوامر المسجلة.

الأفضل أن يقتصر callback على Bind State. وإذا سمح له بتسجيل أوامر إضافية، فيجب توثيق ترتيبها وتأثيراتها صراحةً، لأن ذلك يغير دلالة `Draw` ويصعب التحقق من صحة Command List.

## 7. إنشاء مخزن Instances

يجب أن تحقق `CreateInstanceBuffer` عقداً ذرياً من منظور المستدعي:

1. إذا كان مؤشر `output` غير فارغ، تتم تهيئته فوراً إلى Handle غير صالح قبل أي فشل محتمل.
2. رفض مؤشر إخراج فارغ.
3. التحقق من `backend.IsReady()` ومن خيط التنفيذ الذي يفرضه Backend.
4. رفض span فارغ وفق سياسة الوحدة، ما لم يعتمد عقد صريح لمخزن صفري الحجم.
5. فحص overflow قبل حساب `instances.size() * sizeof(InstanceTransform)`.
6. التحقق من قابلية الحجم للتمثيل في حدود `BackendBufferDesc` وأحجام D3D12 ذات 32 بت عند إنشاء Vertex Buffer View.
7. إنشاء المورد من خلال `D3D12Backend::CreateBuffer` لا عبر إنشاء Heap أو سجل موازٍ داخل المحوّل.
8. نشر Handle للمستدعي فقط بعد نجاح الإنشاء الكامل.

يجب أن يكون المورد قابلاً للاستخدام كـVertex Buffer، وأن يتوافق نوع Heap وCPU access وResource State مع عقد `D3D12Backend`. لا يجوز افتراض أن كل Buffer هو Upload Heap أو أن كل Buffer قابل للـMap دون فحص نتيجة Backend وعقده.

عند الفشل يجب أن يبقى Handle الإخراج غير صالح، وألا يبقى مورد جزئي غير قابل للوصول. يجب أن تظل ملكية المورد لدى Backend، ويكون تحريره من خلال `RetireResource` وفق Fence وليس بتحرير COM يدوياً من المحوّل.

## 8. تحديث مخزن Instances

يجب أن تتحقق `UpdateInstanceBuffer` من:

- Backend جاهز وعلى خيط التنفيذ الصحيح.
- Handle غير فارغ وصالح ومن جيل الجهاز الحالي.
- أن المورد Buffer معروف للـBackend وليس Texture أو Descriptor Heap.
- أن المورد لم يُتقاعد ولم يُستبدل بعد فقدان الجهاز.
- وجود ذاكرة mapped صالحة وفق سياسة المورد.
- أن السعة الفعلية لا تقل عن الحجم المطلوب.
- سلامة الحسابات قبل الضرب والتحويل.
- عدم كتابة أي بايت خارج السعة أو خارج span المصدر.

يجب نسخ عدد البايتات المطلوب فقط. لا يعني نجاح النسخ أن استخدام GPU للمحتوى الجديد آمن تلقائياً.

### 8.1 سلامة CPU/GPU synchronization

هذه مسؤولية قبول حرجة. إذا كان GPU لا يزال يقرأ نفس النطاق من إطار سابق، فلا يجوز للـCPU الكتابة فوقه. يجب أن يضمن النظام الأعلى واحداً من الآتي:

- Buffer مستقل لكل إطار قيد التنفيذ.
- Ring/Upload allocation مع نطاقات لا تتداخل حتى اكتمال Fence.
- انتظار Fence الخاص بآخر استخدام للنطاق قبل الكتابة.
- تخصيص مورد جديد وتبديل المرجع بعد تأمين عمر المورد السابق.

يجب توثيق من يملك قرار الانتظار ومن يحدد آخر Fence يستخدم المورد. لا يجوز فرض `WaitIdle` لكل تحديث؛ فهذا يحول مسار instancing إلى توقف CPU/GPU ويقضي على التوازي. وإذا لم يتوفر نطاق آمن، فيجب أن تفشل العملية أو يرفضها منسق الإطار بدلاً من إعلان نجاح غير آمن.

لا يجوز تحديث الذاكرة من خيط عامل بالتوازي مع عمليات Backend إذا كان Backend يفرض Render Thread واحداً. يجب أن تتبع كل عمليات الإنشاء والتحديث والرسم سياسة الخيط المعلنة من المالك.

## 9. عقد Draw وتسجيل الأوامر

يجب أن تسجل `Draw` أوامر الرسم في `ID3D12GraphicsCommandList` يمرره المستدعي. ولا تقوم بإنشاء أو إغلاق أو إرسال Command List، ولا تنفذ Present أو WaitIdle.

قبل تسجيل أول Draw يجب التحقق من:

- Backend جاهز وعلى خيط التسجيل المعتمد.
- Command List غير فارغ وينتمي إلى جهاز D3D12 نفسه الذي يملكه Backend.
- Instance Buffer صالح ومن Backend وجيل الجهاز الحاليين.
- callback صالح وغير فارغ.
- batch غير فارغ من البيانات والمجموعات وفق سياسة الدالة.
- حجم المورد يكفي stream المطلوب.
- `GetGPUVirtualAddress()` غير صفري.
- `SizeInBytes` قابل للتمثيل في `UINT` دون اقتطاع.
- `StrideInBytes == sizeof(InstanceTransform)`.
- كل مجموعة تملك `indexCount > 0` و`instanceCount > 0`.
- نطاق النسخ صالح دون جمع قد يفيض:
  `firstInstance <= total` و`instanceCount <= total - firstInstance`.
- قيم الفهارس ومداها صالحة وفق Mesh/Index Buffer الذي يربطه المستدعي.
- لا توجد قيم أو نطاقات تتجاوز الحدود العددية لواجهات D3D12.

يجب التحقق من جميع المجموعات قبل بدء تسجيل الأوامر قدر الإمكان. هذا يمنع اكتشاف خطأ في المجموعة الأخيرة بعد تسجيل عدة مجموعات سابقة. لا يمكن دائماً التراجع عن Command List بعد تسجيل جزئي؛ لذلك يجب أن يحدد العقد بوضوح أنه عند فشل callback أو تحقق متأخر بعد بدء التسجيل، يتعين على المستدعي إسقاط Command List أو إعادة بنائها وعدم إرسالها.

### 9.1 Vertex Buffer View

يجب بناء `D3D12_VERTEX_BUFFER_VIEW` من المورد الذي يملكه Backend:

- `BufferLocation`: عنوان GPU الافتراضي للمورد.
- `SizeInBytes`: الحجم الفعلي المسموح عرضه بعد التحقق من الحد.
- `StrideInBytes`: `sizeof(InstanceTransform)`.

يجب أن يطابق Input Slot المستخدم في `IASetVertexBuffers` عقد Input Layout وPSO وShader. إذا كان slot 1 هو slot المحجوز للنسخ، فيجب أن يكون ذلك عقداً مشتركاً مع المستدعي والـMesh binder والاختبارات، لا رقماً عرضياً.

### 9.2 دلالات DrawIndexedInstanced

يجب أن يحافظ المحوّل على المعاني التالية عند تسجيل كل مجموعة:

```cpp
DrawIndexedInstanced(
    group.indexCount,
    group.instanceCount,
    group.firstIndex,
    baseVertexLocation,
    group.firstInstance);
```

- `IndexCountPerInstance` يساوي `group.indexCount`.
- `InstanceCount` يساوي `group.instanceCount`.
- `StartIndexLocation` يساوي `group.firstIndex`.
- `BaseVertexLocation` يجب أن يكون جزءاً من عقد Mesh؛ إذا كان صفراً دائماً في الإصدار الحالي فيجب التصريح بهذا القيد.
- `StartInstanceLocation` يساوي `group.firstInstance`.

لا يجوز إعادة تفسير `firstIndex` كعدد رؤوس، ولا إهمال `firstInstance`، ولا إضافة إزاحة مرتين (مرة إلى GPU address ومرة إلى StartInstanceLocation). يجب اختيار نموذج واحد واضح: Buffer View يبدأ من بداية stream مع تمرير firstInstance، أو view بإزاحة المجموعة مع StartInstanceLocation صفر؛ ولا يجوز خلط النموذجين.

## 10. Resource State وHeap policy

يجب أن يتبع المحوّل قواعد D3D12 الفعلية ونوع المورد الذي أنشأه Backend:

- Upload Heap resource يبقى في حالات الموارد المسموح بها لهذا النوع، ولا يجرى له انتقال عشوائي إلى حالة Vertex/Constant.
- Default Heap resource يحتاج انتقالاً صحيحاً إلى الحالة التي يقرأ منها Input Assembler قبل الاستخدام، على أن ينسق ذلك مع متتبع Resource State المالك.
- لا يجوز للمحوّل تخمين الحالة السابقة أو تسجيل Barrier دون معرفة موثوقة بها.
- لا يجوز أن يغير حالة مورد مشترك بطريقة تتعارض مع RenderGraph أو Backend أو مستهلك آخر.
- لا يجوز تنفيذ Barrier أو Flush أو Submit لمجرد أن هذا الملف مسؤول عن Draw.

إذا احتاج التصميم إلى Buffer سياسة حالته أو Heap usage غير ممثلة في `BackendBufferDesc`، فيجب توسيع عقد Backend المالك أولاً ثم استهلاك التوسعة هنا؛ لا تُخفَ هذه الحاجة داخل cast أو افتراض خاص.

## 11. الملكية ودورة الحياة وجيل الجهاز

`BackendResourceHandle` هو هوية منطقية غير مالكة. المحوّل لا يمتلك المورد الأصلي ولا يحرر COM interface.

- Backend هو المالك الوحيد لسجلات الموارد وواجهات COM.
- المستدعي يحتفظ بالـHandle وفق عمر الإطار/المورد، وليس بمؤشر COM مستعار بعد انتهاء نطاق صلاحيته.
- يجب رفض Handle القديم بعد `RecoverDevice` أو تغير `DeviceGeneration()`.
- يجب عدم استخدام المورد بعد `RetireResource`.
- يجب تأجيل تحرير المورد حتى اكتمال آخر GPU work يستخدمه.
- يجب على المستدعي تنسيق عمر Instance Buffer مع كل Command List مسجل يشير إليه.

لا يحتفظ المحوّل بمؤشر المورد أو GPU address عبر الاستدعاءات. كل استدعاء يعيد الحصول على المورد والتحقق من صلاحية الجيل. لا يجوز إضافة cache داخلي لمؤشرات الموارد ما لم يملك آلية invalidation مرتبطة بجيل الجهاز والتقاعد.

## 12. الخيوط وReentrancy

يجب أن يلتزم الرأس بعقد Backend المعلن:

- عمليات إنشاء/تحديث/Draw التي تقرأ سجلات Backend أو تسجل أوامر D3D12 تنفذ على Render Thread المعتمد.
- لا يدعي الصنف thread safety أو multi-threaded command recording.
- callback ينفذ تزامنياً ضمن استدعاء Draw.
- يجب أن يكون callback آمناً بالنسبة إلى إعادة الدخول؛ ولا يجوز له استدعاء نفس executor بطريقة تؤدي إلى فساد حالة Command List.
- لا يحتفظ executor بأي state بين الاستدعاءات، ولذلك لا ينشئ قفلاً أو singleton.
- إذا أضيف دعم command recording متعدد الخيوط مستقبلاً، يجب أن يحدد لكل Command List وAllocator مالكاً مستقلاً، وأن يراجع عقد Backend قبل إزالة فحص الخيط.

## 13. الأخطاء والتشخيص

الواجهة الحالية ذات نتيجة `bool` يجب أن تميز على الأقل بين النجاح والفشل دون إخفاء الفشل. ويجب أن تكون أسباب الفشل قابلة للتشخيص عبر نظام Diagnostics المعتمد أو عبر نتيجة أغنى إذا تم اعتمادها في تغيير API مستقل.

الأسباب التي يجب أن تكون قابلة للتمييز تشمل:

- Backend غير مهيأ أو Device Removed.
- استدعاء من خيط غير مسموح.
- Handle غير صالح أو قديم أو متقاعد أو من Backend آخر.
- Buffer أصغر من البيانات المطلوبة أو غير قابل للـMap.
- overflow في الحجم أو الإزاحة أو قيمة D3D12.
- Command List فارغ أو غير متوافق مع الجهاز.
- دفعة فارغة أو مجموعة غير صالحة.
- callback رفض إعداد الحالة أو رمى استثناء.
- فشل إنشاء المورد أو الحصول على عنوان GPU.

لا يجوز:
- تجاهل نتيجة `CreateBuffer` أو callback.
- ابتلاع الاستثناء ثم إرجاع نجاح.
- اعتبار `memcpy` الناجح دليلاً على سلامة GPU synchronization.
- إصدار Draw بعد فشل BindGroup.
- تسجيل رسائل تشخيص حساسة أو غير محدودة لكل Instance.

يجب أن يظل `noexcept` صحيحاً فعلياً: كل استدعاء يمكن أن يرمي استثناءً، وخصوصاً `std::function`، يجب أن يكون داخل حد احتواء مناسب. ويجب عدم استخدام تخصيصات غير مضبوطة أو عمليات قد ترمي خارج هذا الحد.

## 14. الأداء وقابلية التوسع

يجب أن يحقق المحوّل الهدف الأساسي من Instancing: تقليل عدد أوامر Draw وتكرار إعداد الحالة، دون خلق مزامنة CPU/GPU غير ضرورية.

متطلبات الأداء:

- لا تنشئ Buffer جديداً لكل مجموعة؛ الدفعة تستخدم stream مشتركاً ونطاقات.
- لا تنفذ `WaitIdle` لكل تحديث أو Draw.
- لا تعِد نسخ بيانات batch أو إعادة ترتيبها في Draw.
- لا تنفذ بحثاً عن Mesh/Material/PSO؛ callback/الأنظمة المالكة توفر الموارد.
- لا تخصص ذاكرة heap مؤقتة لكل مجموعة في المسار الحار.
- لا تسجل أوامر لا تتطلبها الدفعة.
- تحافظ على ترتيب المجموعات الذي أنتجه Builder، ما لم يوجد عقد sorting منفصل وصريح.

أي تحسين مثل persistent mapping أو upload ring أو per-frame buffers أو indirect draws يجب أن يبقى ضمن عقد واضح مع Backend وإدارة الإطار، مع اختبارات لسلامة العمر والتزامن، لا أن يضيف حالة مخفية داخل واجهة executor.

## 15. توافق الواجهة وABI

هذا رأس عام يستهلكه أكثر من هدف؛ لذلك يجب:

- الحفاظ على namespace والمسارات العامة وأنواع المعاملات المتفق عليها.
- عدم إضافة أعضاء بيانات إلى صنف static عديم الحالة بلا مبرر.
- عدم كشف تفاصيل تنفيذية أو أنواع داخلية من ملفات المصدر.
- استخدام `[[nodiscard]]` للعمليات التي يمكن أن تفشل.
- استخدام `noexcept` فقط عندما يكون التنفيذ قادراً على احتواء كل الاستثناءات.
- تجنب تحويلات عددية صامتة أو افتراضات منصة غير موثقة.
- عدم إضافة overloads متشابهة تجعل اختيار الدالة غامضاً.
- توثيق أي تغيير في BindGroup أو ترتيب معاملات Draw أو نوع Handle وتحديث كل المستهلكين في نفس التغيير.

إذا أصبح `bool` غير كافٍ لتشخيص الأخطاء، يمكن اعتماد Result type مخصص بعد مراجعة سياسة الأخطاء المشتركة، مع إبقاء ترقية API متسقة بين التنفيذ والمستهلكين والاختبارات.

## 16. التكامل مع CMake

يجب أن يبقى هذا الرأس جزءاً من واجهة الهدف:

- `GPlatformD3D12Instancing`
- Alias: `GPlatform::D3D12Instancing`

ويجب أن يظل المصدر التنفيذي `Backends/D3D12InstancedDrawExecutor.cpp` ضمن الهدف نفسه، مع ربطه بـ`GPlatformInstancing` ومالك واجهة `GPlatformRenderingBackend` وفق اعتماد المشروع.

لا يجوز إضافة `D3D12Backend.hpp` إلى الهدف المحايد أو ربط `d3d12` به. يجب أن يكون شرط المنصة متوافقاً مع دعم Windows ووجود SDK وهدف Backend. يجب أن تبقى خيارات التحذير مخصصة للهدف ومشروطة بالمترجم، وألا تنتقل إلى مستهلكين لا يملكونها.

## 17. الاختبارات المطلوبة

وجود اختبار Builder CPU لا يثبت صحة محوّل D3D12. يجب أن تكون هناك تغطية مخصصة للمحوّل ضمن ملكية Instancing/Backend، مع فصل واضح بين الاختبارات التي يمكن تشغيلها بلا GPU والاختبارات التي تتطلب D3D12 device أو WARP.

### 17.1 اختبارات واجهة/بناء

- تضمين الرأس منفرداً في translation unit.
- التحقق من أن أنواع الواجهة متاحة عبر الهدف الصحيح.
- التحقق من عدم تسرب D3D12 headers إلى `GPlatformInstancing`.
- التحقق من بناء الهدف على Windows وتوقفه بصورة صحيحة على المنصات غير المدعومة.

### 17.2 اختبارات إنشاء/تحديث المورد

- output null وoutput صالح مع span فارغ.
- فشل Backend غير الجاهز أو استدعاء خيط غير صحيح.
- إنشاء Buffer بحجم صحيح ومقبض صالح.
- فشل الإنشاء مع بقاء output غير صالح.
- رفض overflow والحجم غير القابل للتمثيل.
- رفض Handle غير صالح/قديم/متقاعد/من جيل جهاز سابق.
- رفض مورد غير Buffer أو غير قابل للـMap.
- رفض السعة غير الكافية دون كتابة خارج الحدود.
- التحقق من تحديث عدد البايتات الصحيح فقط.
- اختبار سياسة التزامن عند استخدام Buffer من إطار GPU سابق.

### 17.3 اختبارات Draw

- رفض Command List أو Handle أو callback غير صالح.
- رفض batch فارغ أو groups فارغة حسب العقد.
- رفض مجموعة ذات indexCount أو instanceCount يساوي صفراً.
- رفض نطاق firstInstance خارج stream.
- التحقق من عدم overflow في النطاقات والأحجام.
- التحقق من Slot وStride وBufferLocation وSizeInBytes.
- التحقق من تمرير firstIndex وfirstInstance وinstanceCount دون تغيير.
- التحقق من أن callback يستدعى مرة واحدة لكل مجموعة وبترتيب Builder.
- توقف التسجيل عند callback=false أو exception.
- التحقق من أن الفشل بعد التسجيل الجزئي لا يؤدي إلى إرسال Command List.
- اختبار أكثر من مجموعة مع اختلاف Pipeline/Mesh/Material.
- اختبار فقدان الجهاز وتغير DeviceGeneration.
- اختبار عمر المورد حتى اكتمال Fence ثم التقاعد.

### 17.4 اختبار GPU/Integration

يجب أن يثبت اختبار WARP أو جهاز حقيقي أن Instance Buffer يرتبط كـVertex Stream، وأن Input Layout/Shader يقرأ مصفوفة التحويل كما هو متفق، وأن كل مجموعة تنتج العدد والمواقع المتوقعة من النسخ. يجب التمييز بين WARP validation وقياس أداء GPU حقيقي؛ WARP ليس Benchmark ممثلاً لأداء بطاقة فعلية.

تسجل الاختبارات في CMake باسم واضح وLabels دقيقة، ولا تسجل اختبارات Hardware كاختبارات CPU عادية. الاختبارات التي لم تنفذ يجب أن تظل Not run، ولا يجوز الاستدلال على نجاحها من وجود المصدر.

## 18. معايير القبول النهائية

لا يعد الرأس مستوفياً للعقد إلا عند تحقق جميع النقاط التالية:

1. واجهة عامة صغيرة ومكتفية ذاتياً، لا تعتمد على ترتيب تضمين خارجي.
2. لا تملك موارد D3D12 ولا تنشئ Backend أو Fence أو Command List خاصاً.
3. تتعامل مع Handle كهوية غير مالكة وتتحقق من الجيل والعمر.
4. تحمي جميع حسابات الحجم والنطاق قبل التحويل إلى أنواع D3D12.
5. توثق بوضوح اتفاقية InstanceTransform وInput Layout وShader.
6. تحافظ على دلالات firstIndex وfirstInstance وinstanceCount.
7. تحدد بوضوح slot الخاص ببيانات Instances وعقد BaseVertexLocation.
8. تفرض سلامة تزامن CPU/GPU دون WaitIdle لكل إطار.
9. تتحقق من كل المجموعات قبل التسجيل قدر الإمكان وتوثق الفشل الجزئي.
10. تحتوي الاستثناءات داخل عمليات noexcept.
11. تفصل النواة المحايدة عن تبعيات D3D12 في CMake.
12. تمتلك اختبارات محول حقيقية، بما فيها حالات الفشل والعمر والتزامن.
13. تتكامل مع مستهلك فعلي في مسار Renderer، لا أن تظل واجهة معزولة.
14. لا تدعي صحة بصرية أو أداءً أو جاهزية إنتاجية دون اختبار تنفيذي موثق.

## 19. الملفات والعقود المرتبطة

| الملف | سبب الارتباط |
|---|---|
| `Instancing/include/GPlatform/Renderer/InstancedDrawBuilder.hpp` | تعريف InstanceTransform وGroup وBatch. |
| `Instancing/InstancedDrawBuilder.cpp` | قواعد التجميع والتحقق والحتمية ونطاقات النسخ. |
| `Instancing/Backends/D3D12InstancedDrawExecutor.cpp` | التنفيذ الفعلي للعقد الذي يعلنه هذا الرأس. |
| `Instancing/CMakeLists.txt` | تسجيل الهدف المحايد وهدف D3D12 المنفصل. |
| `Instancing/tests/InstancedDrawBuilderTests.cpp` | اختبارات النواة المحايدة؛ لا تغني عن اختبارات المحوّل. |
| `Direct3D12Backend/include/GPlatform/Renderer/D3D12Backend.hpp` | مالك الموارد والجيل والخيط وعمليات الوصول والتقاعد. |
| `Direct3D12Backend/include/GPlatform/Renderer/IRenderBackend.hpp` | تعريف BackendResourceHandle وBackendBufferDesc والعقد المشترك. |
| `Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md` | حوكمة الملكية واتجاه الاعتماد بين المستويات. |
| `Levels/TEST_OWNERSHIP.md` | موضع الاختبارات وتصنيفها. |

## 20. خلاصة العقد

يجب أن يكون `D3D12InstancedDrawExecutor.hpp` عقداً عاماً محدوداً يربط بيانات Instances المحايدة بقدرات D3D12 دون ازدواجية ملكية أو حالة مخفية. يعلن إنشاء وتحديث مخزن التحويلات وتسجيل Draw؛ أما Backend فيملك الموارد والتزامن والعمر، وBuilder يملك الدفعة ونطاقاتها، والمستدعي يملك حالة Pipeline وMesh وMaterial.

النجاح الحقيقي هو أن تكون كل عملية محددة من حيث المدخلات والحدود والخيط والملكية والفشل، وأن تكون دلالات GPU مطابقة لعقد Builder وShader، وأن تثبت اختبارات D3D12 الفعلية التكامل. لا يكفي وجود التصريحات أو نجاح الترجمة أو وجود اختبار CPU لإثبات ذلك.
