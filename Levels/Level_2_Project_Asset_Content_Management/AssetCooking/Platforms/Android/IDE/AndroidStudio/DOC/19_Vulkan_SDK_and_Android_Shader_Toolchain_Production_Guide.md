# دليل Vulkan SDK وأدوات Shader على Android: سلسلة تطوير وفحص الرسوميات والتكامل الإنتاجي مع GPlatform

## 1. الغرض والنطاق

يحدد هذا الدليل كيفية إدخال أدوات Vulkan وShader المناسبة إلى سلسلة تطوير وبناء وتصدير ألعاب GPlatform على Android، وكيفية تحويلها من أدوات مطور محلية إلى Pipeline مضبوط وقابل لإعادة الإنتاج والتحقق والتشخيص والنشر.

المقصود ليس تثبيت Vulkan SDK على كل هاتف، ولا تضمين أدوات التطوير داخل اللعبة. المقصود بناء سلسلة أدوات Host-side لإنتاج SPIR-V والتحقق منه وتحسينه وفحصه، مع Runtime Android صغير وآمن يحمّل وحدات Shader المتوافقة مع الجهاز والـ renderer.

يجب أن يجيب التكامل الإنتاجي عن الأسئلة التالية:
- ما لغة المصدر المعتمدة للـ shaders؟
- أي compiler يحولها إلى SPIR-V؟
- أي Vulkan target environment وSPIR-V version نستخدم؟
- كيف نتحقق من صحة الوحدات قبل التعبئة؟
- كيف نضمن توافق shader مع descriptor layouts وpipeline layouts وGPU capabilities؟
- كيف نربط نواتج shader بعملية AssetCooking وإصدارات المحرك؟
- كيف نكتشف فشل shader على جهاز فعلي؟
- كيف نمنع إدخال أدوات التطوير وvalidation layers في Release دون قصد؟
- كيف نختبر Vulkan وOpenGL ES fallback دون الخلط بين مساريهما؟

**المبدأ الحاكم:** أدوات Vulkan SDK وShader هي أدوات بناء وفحص على جهاز التطوير أو build agent. أما Android Runtime فيستخدم Android Vulkan loader وGPU driver وSPIR-V modules المعبأة، ولا يحتاج إلى تثبيت Vulkan SDK على جهاز المستخدم.

## 2. ما المقصود بـ Vulkan SDK وما الذي لا يعنيه؟

Vulkan SDK الذي توزعه LunarG حزمة تطوير Host-side تتضمن بحسب المنصة والإصدار أدوات ومكتبات ومكونات مثل Vulkan headers/loader للمضيف وأدوات Shader وvalidation layers وأدوات تحليل وفحص. مكونات الحزمة الدقيقة تتغير مع الإصدارات، ولذلك يجب أن يكتشفها Toolchain Resolver بدلاً من افتراض أسماء ومسارات ثابتة.

في Android:
- Android NDK يوفر Vulkan headers وواجهة الربط إلى libvulkan.so، كما يوفر shader tools مثل glslc في حزم NDK الحديثة وفق التوزيع.
- Android system يوفر Vulkan loader الخاص به وبرنامج تشغيل GPU الخاص بالجهاز.
- Vulkan SDK على جهاز التطوير يساعد في بناء وفحص shader واستخدام أدوات validation/debugging.
- لا تستبدل Android Vulkan loader بمكتبة loader الخاصة بنظام Windows/Linux من Vulkan SDK.
- لا تعبئ Host tools مثل glslc أو spirv-val أو glslangValidator داخل APK.
- لا تعتبر تثبيت SDK دليلاً على أن جهاز Android يدعم Vulkan أو امتداداً بعينه.

Android يستخدم loader النظام الخاص به، ولا ينبغي شحن LunarG desktop loader إلى تطبيق Android. كما أن headers الأحدث لا تضمن أن الجهاز يملك الميزات التي تصفها؛ يجب اكتشاف capabilities من الجهاز وقت التشغيل.

## 3. خريطة الأدوات واستخدام كل أداة

| الأداة | الاستخدام | المرحلة المعتادة |
|---|---|---|
| Vulkan-Headers | تعريفات API وEnums/Structures | compile |
| glslc / shaderc | GLSL إلى SPIR-V | AssetCooking/build |
| glslangValidator | ترجمة GLSL والتحقق من دلالته | build/validation |
| spirv-val | التحقق من صحة SPIR-V وفق target environment | validation |
| spirv-opt | تحسين SPIR-V وفق passes مضبوطة | optimization |
| SPIRV-Tools disassembler | تحويل SPIR-V إلى تمثيل نصي للفحص | diagnostics |
| SPIRV-Reflect أو ما يكافئه | استخراج descriptors/interfaces/reflection | shader metadata |
| DXC | ترجمة HLSL إلى SPIR-V عند اختيار HLSL | build |
| Vulkan validation layers | فحص استعمال Vulkan API وقت التشغيل | Debug/Test |
| RenderDoc | التقاط وتحليل frame حيث يدعم الجهاز/التعريف | graphics debugging |
| Android GPU Inspector (AGI) | تحليل GPU/frame/system behavior حسب الدعم | profiling |
| Android Studio/LLDB | تصحيح C/C++ ودمج الأدوات في workflow | debugging |

لا تعتمد على كل الأدوات معاً لمجرد أنها متاحة. حدد Shader language واحدة أو مجموعة محدودة ذات contracts واضحة، واجعل كل أداة اختياراً معلناً في Toolchain Lock.

### 3.1 اختيار compiler

- GLSL: shaderc/glslc خيار عملي لسلسلة Android، مع إمكانية استخدام glslang حسب الحاجة.
- HLSL: استخدم DXC بإعدادات SPIR-V صريحة إذا كان HLSL هو المصدر المعتمد.
- لا تحول Shader إلى SPIR-V باستخدام compiler مختلف عشوائياً بين أجهزة المطورين.
- لا تخلط glslang وDXC outputs دون توحيد target environment وdefines وlayout conventions وoptimization policy.
- يجب أن تكون compiler version وarguments جزءاً من shader build identity.

### 3.2 Shaderc مقابل glslang

shaderc يوفّر واجهات C/C++ وأداة glslc ويستخدم glslang كجزء من compiler implementation. وجود glslang لا يعني أن كل خيارات shaderc أو مخرجاته متطابقة في كل إصدار. اختبر الأدوات المختارة على corpus الحقيقي لمشروع GPlatform.

## 4. موقع الأدوات داخل معمارية GPlatform

| الجزء | المسؤولية المتعلقة بالـ Shader/Vulkan |
|---|---|
| Level 2 AssetCooking | بناء Shader artifacts، التحقق منها، وضعها في bundles، hashes وmanifest |
| Level 2 Toolchain Resolver | اكتشاف SDK/NDK/compiler versions وpaths والتحقق من integrity |
| Level 2 Android Exporter | تضمين artifacts الصحيحة وتوليد metadata وGradle/CMake configuration |
| Level 5 Shader System | تعريف shader assets وreflection وvariants وpipeline compatibility |
| Level 5 Vulkan Backend | Vulkan instance/device/queues/descriptors/pipelines/synchronization |
| Level 5 OpenGL ES Backend | GLSL ES compilation/linking ومسار fallback المستقل |
| Level 6 Runtime | lifecycle/surface events وإبلاغ Renderer عند فقد/عودة surface |
| Level 6 Android Host | توفير Android surface والـ runtime services |
| Level 7 Audio | لا يعتمد على Vulkan SDK؛ يتأثر فقط بضغط CPU/GPU والتوقيت العام |
| Level 10 UI | اختيار backend وtoolchain profile وعرض diagnostics ونتائج validation |
| Android NDK/AGP/CMake | بناء native code وربط Android ABI وتعبئة المكتبات |

Level 2 لا يملك semantics الخاصة بـ Vulkan pipeline، وLevel 5 لا ينبغي أن ينفذ تنزيل SDK أو تخمين tool paths. يجب أن يكون هناك contract بينهما: Level 2 ينتج artifact موثقاً، وLevel 5 يستهلكه ويتحقق من توافقه مع renderer/device.

## 5. ما الذي يجب تثبيته؟

### 5.1 الحد الأدنى لتطوير Android Vulkan

- Android Studio (اختياري كواجهة IDE، ليس شرطاً لبناء CLI).
- Android SDK Platform/Build Tools المطلوبة من المشروع.
- Android NDK side-by-side.
- CMake وNinja حسب build system.
- NDK shader-tools أو compiler موحد معتمد.
- Vulkan validation layers عند الحاجة للتصحيح.
- أدوات تحليل مثل AGI/RenderDoc حسب توافق الجهاز.

### 5.2 متى نثبت Vulkan SDK الكامل؟

يكون مفيداً إذا احتاج الفريق إلى أحدث Vulkan headers أو أدوات SPIR-V أو validation/debug utilities أو تطوير متعدد المنصات. لكنه ليس شرطاً لكل Android build إذا كان NDK يوفّر headers وأدوات shader المطلوبة.

لا تثبت Vulkan SDK لمجرد أن التطبيق يستخدم Vulkan. افصل:
1. Android NDK toolchain required.
2. Shader compiler required.
3. SPIR-V validator required.
4. Optional Vulkan SDK package.
5. Optional capture/profiling tools.

هذه الاختيارات يجب أن تكون قابلة للتهيئة لكل build agent دون إدخال مسارات جهاز المطور في ملفات المشروع.

### 5.3 سياسة التثبيت

- ثبت الأدوات خارج Git repository.
- استخدم إصدارات side-by-side إذا كانت الأداة تدعم ذلك.
- لا تعتمد على PATH العام وحده.
- لا تستخدم أحدث إصدار تلقائياً في كل build.
- لا تسمح لنسخة SDK في PATH أن تتغلب بصمت على Toolchain Lock.
- تحقق من version output وbinary hash أو package metadata.
- احتفظ بسجل المصدر والترخيص وإصدار الحزمة.
- وفر offline cache مضبوطاً عند الحاجة.
- لا تضع مفاتيح أو credentials في command line أو logs.

## 6. Toolchain Lock وResolver

يجب أن يسجل Toolchain Lock على الأقل:
- NDK revision.
- CMake/Ninja versions.
- Vulkan SDK version إذا كان مطلوباً.
- glslc أو shaderc version.
- glslang version إذا استُخدم مباشرة.
- SPIRV-Tools version.
- DXC version إذا كان HLSL مستخدماً.
- Vulkan-Headers version إذا لم تكن من NDK.
- shader language version.
- Vulkan target environment.
- SPIR-V target version.
- optimization/validation flags.
- reflection tool version.
- source revision وshader schema version.

### 6.1 Resolver behavior

يجب أن:
1. يقرأ lock file.
2. يحدد الأدوات المطلوبة فقط.
3. يبحث في SDK/NDK roots المعروفة.
4. يتحقق من وجود executable المتوقع.
5. يستخرج version بدقة.
6. يرفض version mismatch.
7. يتحقق من host OS/architecture.
8. يتحقق من binary checksum أو package provenance عند توافرها.
9. يختبر تشغيل الأداة بأمر version/smoke.
10. ينتج structured report.

لا يكتب Resolver في PATH النظام ولا يعدل بيئة المطور بشكل دائم. ولا ينزل أدوات من مصدر غير موثوق تلقائياً. يجب أن يميز بين Missing وUnsupported وVersionMismatch وCorruptInstall وPermissionDenied.

## 7. تصميم Shader source repository

يجب فصل shader source عن generated outputs وعن runtime packaged artifacts.

نمط تنظيمي مقترح، يكيف مع بنية Level 5 الفعلية:

    Shaders/
      Common/
      Vulkan/
        Materials/
        Lighting/
        PostProcessing/
        Compute/
      GLES/
        Materials/
        Lighting/
      Interfaces/
      Tests/
      Generated/
      Manifests/

- Common: تعريفات ومفاهيم مشتركة يمكن توليدها أو تضمينها.
- Vulkan: مصادر Vulkan GLSL أو HLSL.
- GLES: مصادر GLSL ES الخاصة بمسار OpenGL ES.
- Interfaces: عقود descriptor/push constants/vertex inputs.
- Tests: shaders صغيرة لاختبار compiler وreflection وrendering.
- Generated: نواتج مشتقة لا تعد مصدراً يحرره المطور.
- Manifests: بيانات artifact والـ variants والـ hashes.

لا تفترض أن Vulkan GLSL وGLSL ES متطابقان. اختلاف الإصدارات والـ qualifiers وresource binding والـ extensions يعني ضرورة مسارين أو transpilation pipeline موثقة ومختبرة.

## 8. Shader language وABI الخاص بالـ Shader

يجب اعتماد قواعد ثابتة:
- GLSL version/profile أو HLSL language profile.
- entry point name.
- stage: vertex/fragment/compute وغيرها.
- descriptor set/binding conventions.
- push constant ranges.
- vertex input locations/formats.
- specialization constants.
- required extensions/features.
- precision rules.
- coordinate/depth conventions.
- matrix packing/alignment.
- resource naming/reflection policy.

أي تغيير في interface يجب أن يغير shader interface hash ويؤدي إلى إعادة بناء pipeline metadata. لا يكفي أن ينجح compiler إذا أصبح descriptor layout في C++ غير مطابق لمخرجات shader.

## 9. Vulkan target environment وSPIR-V compatibility

يجب ألا تختار أعلى SPIR-V/Vulkan version لمجرد أن compiler يدعمها. اختر baseline مبنياً على أقل الأجهزة المستهدفة وVulkan feature set الفعلي.

حدد صراحة:
- Vulkan API target environment مثل Vulkan 1.0/1.1/1.2/1.3 وفق baseline المشروع.
- SPIR-V version المتوافقة مع ذلك target.
- Extensions المطلوبة.
- Capabilities التي قد يولدها compiler.
- feature requirements المرتبطة بكل shader.
- fallback variant عند غياب capability.

يجب التحقق من كل module وفق target environment نفسه الذي سيستخدمه Runtime. نجاح validation على Vulkan 1.3 لا يثبت صلاحية الوحدة لجهاز يدعم Vulkan 1.0 فقط.

## 10. Ahead-of-Time compilation هو المسار الافتراضي للإنتاج

المسار الموصى به لأغلب ألعاب GPlatform هو:
1. حفظ shader source في repository.
2. AssetCooking يحدد كل shader وdefines وstage.
3. compiler يحول المصدر إلى SPIR-V.
4. spirv-val يتحقق من الناتج.
5. reflection يستخرج interfaces.
6. optimizer يطبق passes المسموحة.
7. validator يعيد التحقق بعد optimization.
8. يتم حساب hashes وmetadata.
9. يتم تعبئة artifacts في cooked asset bundle.
10. Runtime يحمّل SPIR-V ويربطه مع pipeline layouts.

مزايا AOT:
- اكتشاف أخطاء compilation قبل تشغيل اللعبة.
- عدم الحاجة إلى compiler ثقيل داخل APK.
- تقليل startup stalls.
- إمكانية توقيع/تجزئة shader artifacts.
- إعادة إنتاج البناء.
- سهولة ربط الأخطاء بـ source revision.

### 10.1 متى نستخدم Runtime compilation؟

فقط عندما يكون هناك مطلب منتج واضح مثل user-generated shaders أو procedural shader generation أو تعديل shaders وقت التشغيل أو أدوات تحرير مدمجة.

إذا استخدم Runtime compilation:
- اعزل compiler في module واضح.
- تحقق من source length وdefines وincludes.
- ضع timeouts وحدود ذاكرة.
- لا تسمح بتحميل includes من filesystem عشوائي.
- احفظ cache keyed by compiler version/options/device/driver/feature profile.
- لا تثق في shader binary الناتج قبل validation.
- لا تنفذ compilation على render thread.
- تعامل مع فشل compile دون crash.
- لا تشحن compiler runtime إلا إذا كان ضرورياً ومبرراً بالحجم والأمان والصيانة.

لا تجعل Runtime compilation هو الافتراضي لمجرد سهولة prototype.

## 11. مثال glslc في Build Pipeline

أمر توضيحي؛ يجب أن تأتي المسارات والنسخ من Resolver وليس من قيم hardcoded:

    glslc --target-env=vulkan1.1 -O -o output/mesh.vert.spv Shaders/Vulkan/mesh.vert
    spirv-val --target-env vulkan1.1 output/mesh.vert.spv

قد تختلف خيارات الأداة بين الإصدارات. لا تعتمد على -O كبديل عن سياسة optimization مفهومة، ولا تعتبر نجاح glslc بديلاً عن SPIR-V validation أو runtime pipeline creation.

### 11.1 Compile definitions

كل define يغير shader behavior يجب أن يكون ضمن build key:
- feature toggles.
- material feature set.
- platform macros.
- shader stage.
- target environment.
- compiler options.
- include dependency hashes.

لا تولد variant IDs اعتماداً على اسم الملف فقط.

## 12. CMake integration

إذا كان shader compilation جزءاً من native build، فيمكن ربطه بـ CMake custom commands. لكن AssetCooking قد يكون المكان الأنسب إذا كانت shader artifacts جزءاً من asset pipeline المستقلة عن Android.

مثال توضيحي:

    set(SHADER_SOURCE "\${CMAKE_CURRENT_SOURCE_DIR}/Shaders/Vulkan/mesh.vert")
    set(SHADER_OUTPUT "\${CMAKE_CURRENT_BINARY_DIR}/shaders/mesh.vert.spv")

    add_custom_command(
        OUTPUT "\${SHADER_OUTPUT}"
        COMMAND "\${GLSLC_EXECUTABLE}" --target-env=vulkan1.1
                -o "\${SHADER_OUTPUT}" "\${SHADER_SOURCE}"
        DEPENDS "\${SHADER_SOURCE}"
        VERBATIM
        COMMENT "Compiling Vulkan vertex shader"
    )

    add_custom_target(gplatform_shaders DEPENDS "\${SHADER_OUTPUT}")

هذا مثال بنيوي وليس integration جاهزاً. يجب أن يكون GLSLC_EXECUTABLE نتيجة Resolver، وأن تشمل DEPENDS كل include files والـ generated headers والـ compiler config. يجب إنشاء output directory قبل الأمر، وربط target بمسار build الصحيح.

### 12.1 Ninja/Gradle integration

- لا تشغل compiler في كل Gradle configuration phase.
- اجعل tasks incremental وcacheable.
- حدد inputs/outputs بدقة.
- لا تكتب في source tree أثناء build.
- افصل output لكل variant وtarget environment.
- لا تستخدم shared output path بين ABI/variants إذا اختلفت المدخلات.
- اجعل فشل shader task يفشل build مبكراً.
- سجل compiler invocation بشكل redacted وقابل لإعادة التشغيل.

## 13. Shader dependency graph وIncremental builds

يجب بناء dependency graph يتضمن:
- source file.
- transitive include files.
- generated include files.
- compiler executable/version.
- compile options.
- macro definitions.
- target environment.
- optimizer passes.
- reflection schema.
- engine shader interface version.

إذا تغير أي input مؤثر، يعاد بناء artifact. إذا لم يتغير شيء، يستعاد من cache موثوق.

استخدم content-addressed cache مع key محسوب من محتوى inputs وإصدارات الأدوات، وليس timestamps وحدها. افصل cache المحلي عن artifact النهائي، ولا تسمح لنتيجة cache غير موثقة أن تتجاوز validation.

## 14. SPIR-V validation وoptimization

الترتيب المقترح:
1. Compile.
2. Validate.
3. Reflect.
4. Verify engine interface constraints.
5. Optimize with approved passes.
6. Validate again.
7. Reflect again إذا كان optimization قد يغير metadata ذات الصلة.
8. Hash and package.

spirv-val يتحقق من قواعد SPIR-V وفق target environment، لكنه لا يثبت أن shader سيعمل على كل GPU driver أو أن descriptor layout في المحرك صحيح أو أن pipeline سينشأ بنجاح.

spirv-opt يجب أن يستخدم passes محددة ومراجعة. لا تفعّل aggressive passes دون قياس correctness/performance على الأجهزة المستهدفة.

احتفظ بالـ original source والـ intermediate diagnostics والـ final SPIR-V hash لسهولة التحقيق.

## 15. Reflection وEngine Interface Contract

يجب أن يستخرج Shader reflection على الأقل:
- descriptor sets/bindings.
- descriptor types/counts.
- stage visibility.
- push constant ranges.
- vertex input locations/types.
- specialization constants.
- entry points.
- required capabilities/extensions.

Level 5 Shader System يقارن metadata مع:
- DescriptorSetLayout declarations.
- PipelineLayout.
- Vertex input layout.
- Material schema.
- Render pass/dynamic rendering contract.
- Engine shader ABI version.

يجب أن يفشل build أو content validation إذا كان هناك mismatch معروف، بدلاً من تأجيله إلى crash أو black frame وقت التشغيل.

لا تعتمد على أسماء resources وحدها كعقد؛ استخدم bindings وtypes وsizes وstage masks.

## 16. Shader variants وإدارة الانفجار التركيبي

قد ينتج shader variants كثيرة بسبب material features وlighting modes وshadowing وskinning وinstancing وquality tiers وGPU capabilities.

لتقليل الانفجار:
- اجمع features المتوافقة في specialization constants حيث يكون ذلك مناسباً.
- استخدم permutation policy واضحة.
- امنع defines غير المستخدمة.
- اجعل كل variant له use-case معروف.
- أنشئ variant matrix حسب renderer capabilities.
- احذف artifacts غير المستخدمة.
- قس عدد variants وحجمها ووقت compile.
- لا تولد كل combinations نظرياً.

يجب أن تكون هناك ميزانية لعدد variants ووقت compile وحجم shader bundle. عند تجاوزها يصدر تقرير يحدد أكثر features مساهمة.

## 17. GPU capability profiles وRuntime selection

Vulkan support ليس boolean واحداً. يجب أن يستعلم Level 5 عن:
- Vulkan API version.
- physical device properties.
- queue families.
- extensions.
- features.
- limits.
- formats/tiling support.
- memory heaps/types.
- surface capabilities/formats/present modes.
- sample counts.
- shader capabilities المطلوبة.

ثم يختار renderer profile متوافقاً مع shader variants المتاحة.

مثال profile مفاهيمي:
- Vulkan baseline.
- Vulkan advanced features.
- Vulkan compute-enabled.
- GLES fallback.

لا تستخدم اسم GPU أو vendor string وحده لتحديد capability إذا كانت هناك feature queries دقيقة. لا تفعّل extension لمجرد وجود اسمها دون تفعيلها والتحقق من dependencies والـ feature structs المطلوبة.

## 18. العلاقة مع OpenGL ES fallback

Vulkan SPIR-V ليس shader artifact قابلاً للاستخدام مباشرة كـ GLSL ES source في OpenGL ES.

يجب أن يملك GPlatform:
- Vulkan shader source/compiled SPIR-V.
- GLES shader source أو generated GLES output مستقل.
- material/interface contract مشتركاً على مستوى المحرك.
- backend-specific validation.
- parity tests للمخرجات البصرية والوظيفية.

إذا استخدمت transpiler أو shader cross-compiler لتوليد GLSL ES من HLSL أو لغة وسيطة، فيجب أن تكون هذه خطوة موثقة مع tests، ولا تفترض أن كل Vulkan feature لها مقابل في GLES.

Fallback يجب أن يختار مساراً متوافقاً عند runtime، لا أن يحاول تمرير SPIR-V إلى GLES compiler.

## 19. Runtime loading وPipeline creation

Level 5 Runtime:
1. يقرأ shader manifest.
2. يتحقق من artifact version/hash/size.
3. يختار variant حسب capabilities.
4. يقرأ SPIR-V module.
5. ينشئ VkShaderModule.
6. ينشئ/يستعيد pipeline وفق pipeline cache policy.
7. يربط descriptors وvertex input وrender state.
8. يسجل diagnostics عند الفشل.
9. يحرر module/temporary resources وفق lifecycle.

لا تفترض أن vkCreateShaderModule يثبت صحة كل semantic/runtime behavior؛ pipeline creation قد يفشل لاحقاً بسبب interfaces أو device limitations أو render state.

### 19.1 Pipeline cache

- افصل pipeline cache per device/driver compatibility identity.
- لا تعمم cache blob بين GPUs مختلفة دون تحقق.
- تعامل مع cache corruption/version mismatch بإسقاط cache وإعادة البناء.
- اكتب cache atomically.
- لا تجعل cache جزءاً من source control.
- لا تحجب startup بلا حدود في pipeline creation.
- قس pipeline creation stalls وcache hit rate.

### 19.2 Surface recreation

GameActivity/Level 6 قد يرسل surface generation جديدة. Level 5 يعيد إنشاء swapchain وsurface-dependent pipelines/resources حسب backend. Shader module نفسه قد يبقى صالحاً إذا لم يعتمد على surface، لكن pipeline objects المرتبطة بخصائص render target أو formats قد تحتاج إعادة إنشاء.

لا تربط lifetime الخاص بـ shader source أو SPIR-V artifact بعمر Android Surface.

## 20. Validation Layers على Android

Khronos validation layer VK_LAYER_KHRONOS_validation أداة development/test، وليست ميزة أداء أو runtime dependency افتراضية للإصدار النهائي.

طرق الاستخدام تتغير بحسب Android version والجهاز وdebuggable state:
- packaging layer في debug/test APK عند الحاجة.
- external layer loading على أجهزة/إعدادات تسمح بذلك.
- إعدادات GPU debug layers عبر Developer Options/ADB وفق وثائق Android.
- التحقق من أن layer تم تحميلها فعلاً، لا مجرد ضبط setting.

قواعد مهمة:
- استخدم validation في Debug/Test.
- لا تفترض وجود layer على كل جهاز.
- لا تفترض أن إعداد ADB يعمل على production device غير قابل للتصحيح.
- أزل أي packaged debug layer من Release ما لم تكن هناك ضرورة منتج موثقة ومراجعة.
- validation overhead قد يغير timing والأداء.
- اجمع messages واربطها بـ session/build/device.
- لا تحول كل warning آلياً إلى تجاهل؛ صنفها حسب severity وownership.

Android security model يقيد تحميل layers خارجية في non-debuggable production processes على الأجهزة غير المعدلة. لذلك لا تصمم QA pipeline يعتمد على injection غير متاح في إصدار المستخدم.

## 21. Android Emulator: ما الذي يختبره وما الذي لا يثبته؟

Emulator مفيد لاختبار:
- build/launch/package.
- shader asset loading.
- basic Vulkan path إذا كان renderer الافتراضي يدعمه.
- lifecycle/surface recreation.
- crash/logging.
- deterministic functional smoke tests.

لكنه لا يمثل كل GPU drivers أو memory architectures أو thermal/power characteristics أو vendor extensions أو performance behavior.

يجب أن يسجل test report:
- Emulator image/API.
- host GPU/renderer mode.
- guest Vulkan support/version/extensions.
- selected backend.
- shader variant.
- validation layer status.
- test result.

لا تعلن دعم Vulkan على أجهزة Android اعتماداً على نجاح Emulator وحده. أضف أجهزة فعلية من GPU vendors وAPI levels المستهدفة.

## 22. GPU debugging وProfiling

### 22.1 Android GPU Inspector (AGI)

Android GPU Inspector أداة من Google لفحص GPU/frame/system behavior على الأجهزة المدعومة. التوافق يعتمد على Android version وGPU driver وdevice support. يجب التحقق من قائمة الأجهزة المدعومة وإصدار الأداة قبل اعتمادها كشرط QA.

استخدمه لتحليل:
- frame timeline.
- GPU workload.
- render passes أو dynamic rendering حسب capture support.
- bottlenecks بين CPU/GPU.
- memory/bandwidth behavior.
- frame pacing.

### 22.2 RenderDoc

RenderDoc يمكن أن يفيد في التقاط Vulkan frames على الأجهزة المدعومة، لكن دعم Android يختلف باختلاف الجهاز وإصدار النظام والتعريف وطرق التثبيت. لا تجعله dependency runtime.

### 22.3 أدوات القياس

يجب فصل القياسات:
- CPU frame time.
- GPU frame time.
- pipeline creation time.
- shader compile time.
- shader cache hit/miss.
- descriptor update overhead.
- memory allocation.
- thermal throttling.
- power consumption.

لا تقارن Debug+validation build بـ Release build وتستنتج أداء اللعبة. نفذ profiling في build مخصص مضبوط الإعدادات، مع توثيق layer status.

## 23. Shader diagnostics وError taxonomy

صنف الأخطاء إلى:
- ToolchainMissing.
- CompilerVersionMismatch.
- ShaderSyntaxError.
- UnsupportedLanguageFeature.
- IncludeResolutionFailure.
- SPIRVValidationFailure.
- ReflectionMismatch.
- UnsupportedDeviceCapability.
- ShaderArtifactCorrupt.
- ShaderModuleCreationFailure.
- PipelineCreationFailure.
- PipelineCacheRejected.
- BackendUnavailable.
- RuntimeFallbackActivated.

كل خطأ يجب أن يحمل shader ID وstage وvariant ID وsource path أو source hash وcompiler version وtarget environment وdevice profile وbuild ID وdiagnostic excerpt. لا تضع source code سرياً كاملاً في crash telemetry.

## 24. Shader Manifest

يجب أن يرافق كل artifact manifest يتضمن على الأقل:
- stable shader ID.
- source hash.
- include dependency hashes.
- stage/entry point.
- language/profile.
- compiler identity/version.
- compiler options/defines.
- Vulkan target environment.
- SPIR-V version.
- required extensions/capabilities.
- descriptor/reflection metadata.
- engine shader ABI version.
- artifact path/size/hash.
- optimization profile.
- debug source mapping reference.
- build/source revision.

يجب أن يكون manifest versioned وقابلاً للتحقق. عند تغير schema يجب تحديد migration policy.

## 25. AssetCooking وPackaging

Level 2 AssetCooking:
1. يجمع shader sources المطلوبة للمشروع.
2. يحل includes.
3. يحدد variants المطلوبة.
4. يشغل compiler pinned.
5. يشغل validator.
6. يشغل reflection/interface checks.
7. يطبق optimization.
8. يعيد validation.
9. يحسب hashes.
10. ينتج shader bundle وmanifest.
11. يربطها بـ project build ID.
12. يضعها في Android assets وفق packaging rules.

لا تضع glslc أو spirv-val أو Vulkan SDK binaries داخل APK. ضع SPIR-V modules والـ metadata التي يحتاجها Runtime فقط.

لا تحزم shader source في Release إلا إذا كان مطلوباً لأغراض runtime compilation أو modding أو diagnostics وبقرار أمني/حجمي واضح.

## 26. Gradle وAGP وAndroid Studio

Gradle/AGP مسؤولان عن تنسيق Android build، لكن لا ينبغي أن يصبح Gradle هو المكان الوحيد الذي يعرف قواعد shader compilation.

التصميم الأفضل:
- Level 2 AssetCooking يملك shader pipeline العامة.
- Gradle task يستدعي artifact producer أو يستهلك outputs موثقة.
- CMake يبني native renderer ويربط Vulkan.
- Android Studio يعرض ملفات shader ويساعد في التنقل والتصحيح.
- CLI build يعمل دون Android Studio UI.

إذا استخدمت دعم Android Studio المدمج للـ shaders في src/main/shaders، فوثق أنه جزء من Android Gradle build path، وتحقق من ناتج APK. لا تخلط هذا المسار مع AssetCooking custom pipeline دون تحديد مالك واحد للـ outputs؛ وإلا قد يحدث compile مزدوج أو اختلاف compiler options بين CLI وIDE.

## 27. NDK وCMake وVulkan native linking

- استخدم Vulkan headers من NDK المعتمد أو Vulkan-Headers pinned.
- اربط native target بمكتبة Android Vulkan system vulkan وفق NDK/CMake configuration.
- لا تربط desktop Vulkan loader من SDK.
- لا تضع SDK host include/lib paths في Android target.
- افصل Host tools عن Android target libraries.
- تحقق من ABI وsymbol dependencies لكل shared library.
- اختبر Debug/Release وكل ABI معلن.
- لا تفترض أن headers الجديدة تعني دعم API/extension على runtime device.

نمط CMake تصوري:

    find_library(ANDROID_VULKAN_LIBRARY vulkan REQUIRED)
    target_link_libraries(gplatform_renderer PRIVATE \${ANDROID_VULKAN_LIBRARY})

يجب تنفيذ هذا في Android toolchain context فقط، مع التحقق من CMake/NDK version. لا تستخدم find_package(Vulkan) بطريقة قد تلتقط desktop SDK loader/include directories في Android build دون ضبط واضح.

## 28. Vulkan feature negotiation وShader variants

عند إنشاء VkDevice:
- استعلم عن physical device features/extensions.
- استعلم عن required queue families.
- تحقق من formats وlimits.
- فعّل فقط features التي تم التحقق منها.
- استخدم structures المناسبة للـ feature chain وفق API version.
- لا تستخدم extension function قبل تحميل/التحقق من function pointer.
- اختَر shader variant يتوافق مع capabilities المفعلة.

Shader manifest يجب أن يصرح بمتطلبات كل variant. Runtime selector يرفض variant غير متوافق ويبحث عن fallback. إذا لم يوجد variant مناسب، يعرض backend failure واضحاً أو ينتقل إلى GLES إذا كانت اللعبة تسمح بذلك.

## 29. Security وSupply Chain

- ثبت tool versions ومصادرها.
- تحقق من checksums/signatures حيث تتوفر.
- لا تشغل compiler من مسار غير موثوق داخل workspace قابل للتعديل.
- تعامل مع shader source كمدخل غير موثوق إذا كان يأتي من plugins/mods.
- حدد include roots المسموحة ومنع path traversal.
- حدد memory/time limits لعمليات compiler.
- لا تسمح arbitrary compiler flags من مشروع غير موثوق دون policy.
- لا تشحن validation layers أو debug utilities بلا مبرر.
- لا تكشف shader source proprietary في logs.
- افحص licenses الخاصة بالأدوات والمكتبات.
- افصل artifacts الخاصة بالـ debug عن release.
- احفظ SBOM/toolchain manifest للأدوات والاعتماديات المستخدمة.

## 30. الاختبارات وبوابات القبول

### 30.1 Toolchain tests

- Resolver يعثر على النسخ المثبتة.
- mismatch ينتج خطأ صريحاً.
- host OS/architecture صحيح.
- compiler smoke test.
- validator smoke test.
- tool hash/provenance check.
- clean build دون الاعتماد على PATH غير موثق.

### 30.2 Shader compiler tests

- valid vertex/fragment/compute.
- invalid syntax.
- unsupported extension.
- missing include.
- macro permutations.
- deterministic output أو تفسير الفروق إن لم يكن bit-identical.
- SPIR-V validation.
- reflection extraction.
- interface mismatch.
- optimizer regression.

### 30.3 Runtime tests

- module load.
- shader module creation.
- pipeline creation.
- descriptor compatibility.
- missing/corrupt artifact.
- unsupported capability.
- pipeline cache corrupt.
- surface recreation.
- Vulkan unavailable.
- GLES fallback.
- device loss/recovery حيث يمكن.

### 30.4 Device matrix

اختبر على:
- Emulator configurations موثقة.
- أجهزة Vulkan baseline منخفضة.
- أجهزة حديثة من أكثر من GPU vendor.
- أجهزة API levels مختلفة ضمن minSdk/target policy.
- أجهزة بذاكرة محدودة.
- أجهزة تدعم extensions مختلفة.
- أجهزة GLES fallback.

لا تعتبر اختباراً واحداً على جهاز رائد تغطية لكل Android ecosystem.

### 30.5 Visual regression

- scenes ثابتة ولقطات مرجعية.
- tolerance للـ floating point/driver variation.
- texture sampling وcolor space.
- depth/stencil.
- blending.
- shadows/post processing.
- orientation/resize.
- dynamic resolution إذا كان مدعوماً.

لا تجعل pixel-perfect comparison معياراً مطلقاً بين GPUs مختلفة؛ حدد tolerances وفحوصاً دلالية حيث يلزم.

## 31. CI وBuild reproducibility

CI يجب أن:
- يثبت toolchain من lock.
- يتحقق من versions.
- يبني shaders المطلوبة فقط.
- يشغل validator.
- يشغل reflection checks.
- يختبر artifact manifest.
- يحفظ shader debug metadata.
- يربط outputs بالـ source revision.
- يفشل عند mismatch.
- ينتج report قابل للأرشفة.

لا تعتمد على تشغيل Android Emulator Vulkan tests على كل CI host إذا كانت بيئة GPU غير متاحة أو غير مستقرة. صنف الاختبار NOT_RUN أو UNSUPPORTED_ENVIRONMENT بدلاً من تحويله إلى نجاح. استخدم أجهزة/agents مخصصة لاختبارات GPU.

## 32. واجهة Level 10

يجب أن تعرض UI:
- Vulkan backend availability.
- NDK/Vulkan headers source.
- shader compiler/version.
- SPIR-V target.
- validation result.
- shader count/variant count.
- failed shader IDs.
- interface mismatch count.
- shader bundle size.
- toolchain lock status.
- selected runtime GPU profile.
- Vulkan validation layer state.
- GLES fallback reason.
- profiling/capture capability status.

لا تعرض Vulkan SDK Installed على أنه Vulkan Supported. هذه حالتان مختلفتان: أدوات التطوير على المضيف وقدرات GPU على الجهاز.

## 33. خطة التنفيذ

### المرحلة A: Discovery

- فحص Shader System الحالي في Level 5.
- فحص AssetCooking وAndroid exporter.
- تحديد مصدر shader الحالي ولغاته.
- جرد compilers وCMake tasks.
- جرد Vulkan/GLES backends.
- تحديد device baseline وfeature policy.

**قبول:** خريطة source-to-artifact-to-runtime واضحة.

### المرحلة B: Toolchain governance

- تحديد compiler وvalidator.
- اختيار target environment.
- إعداد Toolchain Lock.
- تنفيذ Resolver/report.
- بناء smoke tests.

**قبول:** كل build يستخدم أدوات وإصدارات معروفة.

### المرحلة C: Asset pipeline

- shader dependency graph.
- compile/validate/reflect/optimize.
- manifest/hash.
- incremental cache.
- Android asset packaging.

**قبول:** artifacts قابلة لإعادة البناء والتحقق.

### المرحلة D: Level 5 runtime integration

- shader loader.
- reflection contract.
- device capability profiles.
- variant selection.
- pipeline cache.
- failure/fallback diagnostics.

**قبول:** أول frame صحيح على Vulkan وجميع حالات الفشل قابلة للتشخيص.

### المرحلة E: Android device QA

- validation layers على debug devices.
- Emulator smoke tests.
- أجهزة فعلية متعددة GPU vendors.
- GLES fallback.
- AGI/RenderDoc profiling عند الدعم.

**قبول:** تقارير QA تثبت backend/driver/variant الفعلي.

### المرحلة F: Release hardening

- حذف أدوات التطوير من artifacts.
- توقيع APK/AAB.
- shader bundle integrity.
- performance regression.
- supply chain review.
- release device matrix.

**قبول:** Release نظيف لا يعتمد على validation tools أو host SDK.

## 34. Definition of Done

- [ ] اختيار Shader language/compiler موثق.
- [ ] Toolchain Lock يثبت compiler/validator/optimizer versions.
- [ ] Resolver يكتشف الأدوات ويتحقق من نسخها.
- [ ] Vulkan headers مصدرها NDK أو package pinned.
- [ ] Android build لا يربط desktop Vulkan loader.
- [ ] Shader compilation يعمل ضمن AssetCooking أو build owner واحد محدد.
- [ ] dependency graph يشمل includes وdefines والـ tool versions.
- [ ] كل SPIR-V module يمر عبر spirv-val بالـ target الصحيح.
- [ ] Reflection يطابق Level 5 pipeline interfaces.
- [ ] Optimization passes محددة ويعاد validation بعدها.
- [ ] shader manifest يحتوي hashes وcapabilities وABI metadata.
- [ ] Vulkan/GLES shader paths منفصلة ومتوافقة مع contract مشترك.
- [ ] Runtime يختار variant وفق capabilities الحقيقية.
- [ ] Pipeline cache آمن من corruption/version mismatch.
- [ ] Validation layers محصورة في Debug/Test حسب السياسة.
- [ ] لا تدخل host tools في APK/AAB.
- [ ] Emulator لا يستخدم كدليل وحيد لدعم Vulkan.
- [ ] أجهزة فعلية من GPU vendors مختلفة ضمن QA.
- [ ] Vulkan unavailable يؤدي إلى fallback أو error واضح.
- [ ] Shader diagnostics تربط artifact بالـ source/build/device.
- [ ] Release لا يعتمد على Vulkan SDK أو validation layer كشرط تشغيل.
- [ ] لا يعتبر تثبيت SDK أو نجاح shader compilation وحده دليلاً على اكتمال renderer.

## 35. المراجع الرسمية

- [Android Vulkan native engine support](https://developer.android.com/games/develop/vulkan/native-engine-support)
- [Vulkan shader compilers on Android](https://developer.android.com/ndk/guides/graphics/shader-compilers)
- [Vulkan validation layers on Android](https://developer.android.com/ndk/guides/graphics/validation-layer)
- [Vulkan tools and advanced features for Android games](https://developer.android.com/games/develop/vulkan/tools-and-advanced-features)
- [Android GPU Inspector](https://gpuinspector.dev/)
- [Android Vulkan implementation and loader model](https://source.android.com/docs/core/graphics/implement-vulkan)
- [Khronos Vulkan SDK](https://www.lunarg.com/vulkan-sdk/)
- [Khronos SPIRV-Tools](https://github.com/KhronosGroup/SPIRV-Tools)
- [Khronos glslang](https://github.com/KhronosGroup/glslang)
- [Google shaderc](https://github.com/google/shaderc)
- [DirectX Shader Compiler](https://github.com/microsoft/DirectXShaderCompiler)
- [Vulkan specification](https://registry.khronos.org/vulkan/specs/latest/html/vkspec.html)

يجب مراجعة تعليمات الإصدار الفعلي للأدوات المختارة؛ أسماء الحزم والخيارات والـ target environments وسياسات Android GPU debugging قد تتغير.

## 36. الخلاصة

Vulkan SDK وأدوات Shader لا تحول Android تلقائياً إلى منصة Vulkan ولا تستبدل Renderer. إنها توفر أدوات Host-side لبناء SPIR-V والتحقق منه وفحصه. Android NDK يوفر أساس الربط الأصلي وأدوات shader المناسبة، بينما Android يوفر loader وGPU driver على الجهاز.

في GPlatform، Level 2 يملك toolchain resolution وAssetCooking وpackaging، وLevel 5 يملك shader semantics وVulkan/GLES renderer وpipeline compatibility، وLevel 6 يملك lifecycle/surface events، وLevel 10 يعرض حالة الأدوات والـ artifacts والـ runtime diagnostics.

يصبح هذا العنصر إنتاجياً عندما تكون سلسلة source-to-SPIR-V deterministic ومتحققاً منها، وتكون interfaces متوافقة مع Level 5، وتُختار variants حسب قدرات الجهاز، وتنجح الاختبارات على أجهزة فعلية متنوعة، وتظل أدوات التطوير والتحقق خارج Release runtime.