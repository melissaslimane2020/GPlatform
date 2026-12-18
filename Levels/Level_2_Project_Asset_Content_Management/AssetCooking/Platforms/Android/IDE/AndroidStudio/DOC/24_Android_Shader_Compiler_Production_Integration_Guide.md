# دليل Shader Compiler على Android: الترجمة والتجهيز والتكامل الإنتاجي مع GPlatform

## 1. الهدف والنطاق

يحدد هذا الدليل تصميم منظومة Shader Compiler التي تحول مصادر الرسوميات إلى artifacts صحيحة ومهيأة لكل واجهة رسومية مستهدفة في Android، وتربطها بنظام الأصول والبناء والتصدير والـ Renderer.

لا يقتصر المقصود على تشغيل أداة ترجمة واحدة. المنظومة الإنتاجية تشمل: اكتشاف المصادر والاعتماديات، تحديد اللغة والـ target، توليد variants، تشغيل compiler مضبوط الإصدار، التحقق من الناتج، استخراج reflection، تحسين artifacts، بناء cache، إنشاء manifest، التعبئة، التحميل وقت التشغيل، التشخيص والاختبارات.

**المبدأ الحاكم:** Level 2 مسؤول عن تشغيل أدوات البناء وإنتاج artifacts والتحقق منها وتعبئتها. Level 5 مسؤول عن معنى الـ Shader وعقود الـ pipeline واختيار variant وإنشاء shader modules وpipelines. Level 6 مسؤول عن lifecycle وsurface/context events. Level 10 يعرض حالة المنظومة وتشخيصاتها. لا يجوز أن يتحول Level 2 إلى Renderer أو أن يضطر Level 5 إلى اكتشاف compiler paths وتشغيل أدوات التطوير.

هذا الدليل يصف التصميم وخطة الوصول إلى الإنتاج، ولا يعني أن Compiler Pipeline قد نُفذت برمجياً بمجرد إضافة الوثيقة.

## 2. التمييز بين Shader Compiler وGraphics API

كل واجهة رسومية لها مدخلات Shader وعقد تشغيل مختلفان. لا توجد صيغة ناتج واحدة تصلح تلقائياً لكل Backend.

| الهدف | مدخل شائع | ناتج البناء | ما يستهلكه Runtime |
|---|---|---|---|
| Vulkan | Vulkan GLSL أو HLSL | SPIR-V module | VkShaderModule ثم Graphics/Compute Pipeline |
| OpenGL ES | GLSL ES | GLSL ES source | glShaderSource ثم glCompileShader وglLinkProgram |
| Direct3D 12 | HLSL | DXIL/DXBC وفق profile | D3D pipeline |
| Metal | MSL أو لغة مشتركة عبر تحويل موثق | Metal library | Metal pipeline |

يجب التمييز بين:
- **Source:** النص الأصلي القابل للتحرير.
- **Intermediate representation:** تمثيل وسيط مثل SPIR-V.
- **Shader module:** كائن API ينشأ وقت التشغيل من artifact.
- **Program/Pipeline:** مراحل Shader وموارد وحالة رسومية مرتبطة.
- **Driver machine code:** تمثيل داخلي قد ينتجه برنامج تشغيل GPU عند إنشاء pipeline أو compile/link.

ترجمة المصدر إلى SPIR-V لا تعني أن GPU machine code النهائي قد أُنتج لكل جهاز. قد ينفذ driver أعمال ترجمة أو specialization إضافية عند إنشاء pipeline. لذلك يجب قياس pipeline creation وwarm-up على الجهاز أيضاً.

## 3. المعمارية داخل GPlatform

| المكون | المسؤولية |
|---|---|
| Level 2 / AssetCooking | اكتشاف المصادر، dependency graph، variants، compilation، validation، reflection، optimization، manifest وcache |
| Level 2 / Toolchain Resolver | اكتشاف compiler/validator/optimizer والتحقق من الإصدار والمسار وhost platform وintegrity |
| Level 2 / Android Exporter | تعبئة artifacts الصحيحة وربطها بـ build configuration |
| Level 2 / Build Orchestrator | ترتيب المهام والإلغاء والتقارير وإعادة البناء |
| Level 5 / Shader System | Shader assets وstages وresource contracts وvariants وreflection schema |
| Level 5 / Vulkan Backend | استهلاك SPIR-V وإنشاء shader modules وpipelines وإدارة specialization/cache |
| Level 5 / OpenGL ES Backend | تحميل GLSL ES وcompile/link وإدارة program cache |
| Level 6 / Android Runtime | lifecycle وsurface/context notifications |
| Level 10 / UI | إعدادات backend ونتائج compiler وdiagnostics وvariant counts وtoolchain state |
| Gradle/AGP/CMake/NDK | بناء Android native app وتنسيق المهام وربط Runtime |

### 3.1 عقد الملكية

- Level 2 لا يقرر صحة descriptor binding أو vertex layout دلالياً من تلقاء نفسه؛ يستند إلى schema يملكه Level 5.
- Level 5 لا يشغل glslc أو DXC ولا يختار نسخة عشوائية من PATH.
- Gradle لا يصبح المصدر الوحيد لقواعد Shader الخاصة بالمحرك.
- Android Studio ليس compiler service على الهاتف.
- Runtime لا يعتمد على وجود Android Studio أو Vulkan SDK أو glslc على جهاز المستخدم.

## 4. اختيار استراتيجية لغة Shader

### 4.1 GLSL وHLSL وGLSL ES

**GLSL:** مناسب لمسار Vulkan عبر shaderc/glslc أو glslang، لكن Vulkan GLSL ليس مطابقاً لـ GLSL ES. يجب تثبيت version وprofile وextensions وtarget environment.

**HLSL:** يمكن استخدام DXC لإنتاج SPIR-V عند ضبط خيارات SPIR-V المناسبة. يجب توحيد resource binding model وsemantics وentry points وshader profile، وعدم افتراض أن كل HLSL صالح لكل Vulkan target.

**GLSL ES:** مسار OpenGL ES يحتاج نسخة متوافقة مع Context وGPU capabilities. يمرر المصدر عادة إلى driver للترجمة والربط وقت التشغيل. لا تحول GLSL ES إلى SPIR-V ثم تتوقع أن OpenGL ES سيستهلكه مباشرة.

### 4.2 استراتيجية تعدد Backends

1. مصادر منفصلة لكل Backend: تحكم واضح بالتوافق مقابل صيانة أكثر من implementation.
2. لغة مشتركة مع Transpilers/compilers متعددة: تقلل التكرار لكنها تضيف مخاطر اختلاف semantics.
3. طبقة توليد مشتركة مع ملفات Backend-specific: مشاركة المواد والـ metadata وفصل التفاصيل غير القابلة للتوحيد.

يجب اختيار النمط بعد فحص Shader System الفعلي في Level 5. لا تفرض تحويل GLSL آلياً بين Vulkan وGLES دون corpus اختبارات يثبت صحة النتائج البصرية والدلالية.

## 5. الأدوات وأدوارها

| الأداة | الاستخدام | موضع التنفيذ |
|---|---|---|
| shaderc / glslc | ترجمة GLSL إلى SPIR-V | Host build/AssetCooking |
| libshaderc | ترجمة GLSL إلى SPIR-V وقت التشغيل عند الحاجة | Android Runtime اختياري |
| glslang | GLSL front-end/reference compiler | Host build |
| SPIRV-Tools / spirv-val | التحقق من SPIR-V وفق target environment | Host validation |
| spirv-opt | تحسين SPIR-V وفق passes مثبتة | Host optimization |
| spirv-dis / spirv-as | disassembly/assembly للفحص والاختبارات | Host tools |
| SPIRV-Reflect أو بديل معتمد | استخراج descriptors وpush constants وstage interfaces | Host metadata |
| DXC | ترجمة HLSL إلى SPIR-V عند اعتماد HLSL | Host build |
| Android Gradle Plugin shader support | مسار AOT مدمج في Android Gradle عند دعمه | Android build |
| OpenGL ES driver compiler | compile/link لـ GLSL ES | Runtime |
| Vulkan driver | pipeline creation وقد ينفذ ترجمة خاصة بالجهاز | Runtime |

لا تثبت كل الأدوات لمجرد وجودها في SDK. حدد الحد الأدنى المطلوب، وثبت إصداراته، وسجل الترخيص والمصدر والـ hashes عند توافرها.

## 6. Toolchain Lock وCompiler Resolver

يجب أن يكون اختيار compiler صريحاً في Toolchain Lock، لا نتيجة ترتيب PATH. سجل لكل أداة:
- tool ID والاسم والإصدار الدقيق أو revision.
- مصدر التوزيع وlicense.
- host OS وarchitecture.
- executable path بعد resolution.
- version command وexpected output.
- checksum/signature metadata إن توفرت.
- target profiles التي اختبرت معها.
- هل الأداة required أم optional.

### 6.1 سلوك Resolver

1. يقرأ lock file.
2. يحدد الأدوات المطلوبة للـ Backend المختار.
3. يبحث في NDK/Vulkan SDK/managed tool directories المصرح بها.
4. يتحقق من executable وhost compatibility.
5. يستخرج الإصدار ويقارنه بالـ lock.
6. ينفذ smoke test على shader معروف.
7. يتحقق من exit code ووجود output صالح.
8. يسجل المسار والإصدار والـ hash في report.
9. يرفض mismatch أو binary corruption.
10. لا ينزل أدوات أو يشغل ملفات تنفيذية من مصدر غير موثوق تلقائياً.

تصنيفات الأخطاء: ToolMissing، UnsupportedHost، VersionMismatch، IntegrityFailure، PermissionDenied، SmokeTestFailed، InvalidToolOutput.

### 6.2 أدوات NDK

قد تتضمن بعض توزيعات Android NDK أدوات Shader مثل glslc في مجلد shader-tools. لا تفترض أن كل إصدار NDK يحتوي الأدوات نفسها أو الخيارات نفسها. افحص التوزيعة المثبتة ونسخة الأداة، واستخدم `glslc --help` لتأكيد الخيارات المدعومة. سجل compiler revision، لا عبارة "NDK installed" فقط.

## 7. تنظيم المصادر وShader Metadata

نموذج تنظيمي استرشادي يكيف مع بنية Level 5 ولا يفرض إنشاء المسارات حرفياً:

    Shaders/
      Common/
      Interfaces/
      Vulkan/
        Materials/
        Lighting/
        PostProcessing/
        Compute/
      GLES/
        Materials/
        Lighting/
        PostProcessing/
      Tests/
      Generated/
      Manifests/

- Common: ثوابت أو أجزاء مشتركة يمكن مشاركتها بأمان.
- Interfaces: عقود الموارد وvertex formats وpush constants.
- Vulkan: Vulkan GLSL أو HLSL.
- GLES: GLSL ES.
- Tests: عينات صغيرة لاختبار compiler والـ reflection والنتائج.
- Generated: نواتج مشتقة لا يحررها المطور يدوياً.
- Manifests: بيانات artifacts والـ variants والـ hashes.

يجب أن يحدد كل Shader:
- Shader ID ثابت.
- Stage وentry point.
- لغة المصدر ونسختها.
- Backend وtarget environment.
- include roots المسموحة.
- defines والـ specialization inputs.
- required extensions/features.
- resource interface.
- optimization profile وdebug policy.

لا تستنتج stage من امتداد الملف وحده دون metadata/validation. ارفض المصدر الغامض بدلاً من التخمين.

## 8. إدارة Shader Variants دون انفجار التوليفات

قد تختلف الـ shaders حسب Backend وAPI profile وGPU features وtexture path وmaterial features وlighting/shadow وskinning وMSAA وquality tier وDebug/Release.

لا تنشئ حاصل ضرب كل الاحتمالات عشوائياً. اعتمد policy:
1. ابنِ features المستخدمة فعلياً.
2. استخدم feature sets مركبة بدلاً من defines غير مترابطة.
3. اجمع المتغيرات في permutation groups.
4. احذف variants التي لا تشير إليها materials/scenes.
5. احتفظ بـ fallback variant للميزات الحاسمة.
6. ضع سقفاً للعدد والحجم وزمن البناء.
7. سجل سبب إنشاء كل variant في manifest.

ميّز بين:
- Compile-time define: binary مختلف.
- Specialization constant: قد يخصصه Vulkan عند pipeline creation.
- Runtime uniform: لا يحتاج ترجمة جديدة.
- Device capability: شرط توافق يقرر Runtime.

لا تستخدم compile-time define لكل قيمة material متغيرة؛ ذلك يضخم عدد البرامج والـ pipelines.

## 9. Vulkan: GLSL/HLSL إلى SPIR-V

المسار الافتراضي:

    Shader Source
       -> Include/Define Resolution
       -> glslc (shaderc) أو DXC
       -> SPIR-V
       -> spirv-val
       -> Reflection / Interface Checks
       -> spirv-opt (policy controlled)
       -> spirv-val مرة أخرى
       -> Hash + Manifest
       -> Android Asset Bundle
       -> Runtime VkShaderModule
       -> Graphics/Compute Pipeline

### 9.1 تثبيت target

حدد Vulkan target environment وSPIR-V version وsource language version وentry point وrequired extensions وcompiler flags وoptimization/debug modes. لا تستخدم أحدث target لمجرد أن compiler يدعمه؛ يجب أن يتوافق مع minimum runtime policy والأجهزة المستهدفة.

مثال توضيحي، ويجب التحقق من الخيارات في نسخة glslc المثبتة:

    glslc --target-env=vulkan1.1 -O -o lighting.frag.spv lighting.frag

في build الإنتاجي مرر include roots وdefines وdebug policy وentry point وtarget صراحة، وسجلها في manifest. مرر arguments كقائمة آمنة إلى process API ولا تبنِ shell string من مدخلات المستخدم.

### 9.2 التحقق

كل SPIR-V module يمر عبر:
- فحص magic/header والحجم.
- التحقق من SPIR-V structure.
- spirv-val مع target environment الصحيح.
- reflection extraction.
- مقارنة interfaces بعقد Level 5.
- إعادة validation بعد optimizer.
- فحص required capabilities/extensions.
- التحقق من hash وmanifest قبل التعبئة.

التحقق النحوي لا يضمن إنشاء pipeline ناجحاً على كل جهاز؛ قد تظهر قيود driver أو formats أو limits أو features وقت التشغيل.

## 10. OpenGL ES: مسار GLSL ES

OpenGL ES لا يستهلك SPIR-V مثل Vulkan. المسار التقليدي:

    GLSL ES Source
       -> Version/Profile Selection
       -> Source Validation / Static Checks
       -> Android Asset Packaging
       -> Runtime glCreateShader
       -> glShaderSource
       -> glCompileShader
       -> glGetShaderiv / Info Log
       -> glAttachShader
       -> glLinkProgram
       -> Program Interface Validation
       -> Program Cache (when supported)

### 10.1 اختيار GLSL ES

- افحص EGL/GLES context version وextensions عند إنشاء context.
- لا تفترض أن كل أجهزة Android تدعم نفس GLSL ES profile.
- جهز variant متوافقاً مع minimum GLES baseline.
- افصل extension-specific variants.
- تحقق من precision qualifiers وsampler types وresource limits.
- اجعل fallback صريحاً وقابلاً للاختبار.

### 10.2 Compile/Link

في GLES تكون compile/link غالباً مرتبطة بالـ driver. لا تنفذها في منتصف frame أو أثناء تفاعل المستخدم. نفذ warm-up في loading phase أو عبر worker/context strategy آمنة، مع مراعاة قيود مشاركة OpenGL contexts. اجمع logs مع Shader ID وvariant وdriver fingerprint.

### 10.3 Program binaries

قد يدعم driver program binary formats عبر GL_NUM_PROGRAM_BINARY_FORMATS وواجهات program binary. هذا الدعم ليس مضموناً ولا موحداً:
- اعتبر program binary cache تحسيناً اختيارياً.
- اربطه بـ vendor/renderer/version وGLES version وsource hash وlink inputs.
- تحقق من binary format قبل التحميل.
- عند رفض binary أو تلفه أعد compile من المصدر.
- لا تنقل binary بين GPU vendors أو driver versions دون تحقق.
- لا تعتبر cache driver بديلاً عن shader asset management.

## 11. AOT مقابل Runtime/JIT

### 11.1 AOT هو المسار الافتراضي

ترجمة shaders أثناء بناء الأصول/التطبيق تكشف الأخطاء مبكراً، وتثبت compiler والـ flags، وتسمح بالتحقق والـ reflection قبل التوزيع، وتقلل اعتماد runtime على compiler library. لكنها لا تلغي بالضرورة driver pipeline compilation على الجهاز، لذلك يلزم warm-up وpipeline cache.

### 11.2 متى يستخدم JIT؟

يمكن استخدام libshaderc أو runtime compiler في أدوات التطوير داخل اللعبة أو procedural shaders أو modding sandbox أو preview أو حالات لا يمكن فيها توليد كل variants مسبقاً.

لا تجعله المسار الافتراضي لـ Release دون مبرر مقاس. JIT يزيد حجم التطبيق والتعقيد وزمن التشغيل وسطح الهجوم.

إذا استُخدم:
- ثبت نسخة compiler المضمنة.
- نفذ compilation خارج render-critical thread.
- ضع limits للذاكرة والوقت وعدد includes.
- امنع include path traversal.
- لا تقبل flags اعتباطية من محتوى غير موثوق.
- cache الناتج مع compiler identity وsource hash.
- لا تسمح للمحتوى المعدل بالكتابة خارج cache directory.
- راجع license وحجم المكتبة وABI dependencies.

## 12. Android Studio وGradle وAGP

توثق Android دعماً مدمجاً لترجمة Vulkan shaders في Android Gradle workflows عند وضع الملفات تحت `app/src/main/shaders/`. يمكن ترجمة الملفات إلى SPIR-V وتعبئتها ضمن assets، كما يمكن ضبط glslc arguments عبر shaders DSL في الإصدارات التي تدعم ذلك.

هذا خيار تكامل وليس سبباً لنسخ pipeline إلى Gradle بلا ownership واضح.

### 12.1 اختيار مالك واحد

**AssetCooking owner:** Level 2 ينتج shader bundles وmanifest، وGradle يستهلك outputs الجاهزة. يناسب pipeline مشتركة بين المنصات وcache موحداً.

**Gradle/AGP owner:** Android-specific sources تدخل Android build وتستخدم AGP compilation. يناسب مشروع Android-only محدوداً.

لا تجمع الخيارين على الملفات نفسها دون تحديد الملكية، وإلا قد تحدث ترجمة مزدوجة أو اختلاف flags أو تضارب outputs.

### 12.2 متطلبات Gradle task

- input files وinclude dependencies وcompiler executable وarguments معلنة.
- outputs محددة وثابتة.
- incremental inputs/outputs صحيحة.
- cacheable فقط إذا كانت كل المدخلات معروفة والمخرجات قابلة لإعادة الإنتاج.
- لا تعتمد على Android Studio UI أو environment variables غير موثقة.
- CLI Gradle Wrapper يبني دون IDE.
- افصل Debug/Release والـ backend output roots.
- لا تكتب outputs داخل source directories.
- اربط task dependencies قبل asset packaging.

Android Studio يساعد في تحرير المصدر وعرض Gradle output وLogcat وProfiler، لكنه ليس مصدر الحقيقة الوحيد. يجب أن يعمل build من command line على build agent نظيف.

## 13. CMake وNDK: فصل Host عن Target

Compiler executables مثل glslc وspirv-val وDXC أدوات تعمل على جهاز البناء (Host). مكتبات Runtime مثل libshaderc إن ضُمّنت في التطبيق هي مكتبات Target تُبنى لكل Android ABI.

- Host glslc لا ينسخ إلى APK.
- Host Vulkan SDK libraries لا تربط داخل Android app.
- Android Runtime قد يحتاج SPIR-V assets وVulkan system API فقط.
- إذا ضُمّنت libshaderc، يجب توفير مكتبة متوافقة مع ABI وNDK/STL policy.
- لا تجعل Android target يعتمد على executable Host غير محدد.
- لا تستخدم desktop Vulkan loader عند Android linking.
- افصل build outputs لكل ABI.
- راجع libc++ policy وshared-library dependencies.
- افحص أن Release لا يحتوي compiler binaries أو validation tools غير مقصودة.

## 14. Shader Interface Contract وReflection

نجاح compiler لا يكفي إذا كان shader يتوقع موارد تختلف عن التي ينشئها Renderer.

استخرج وراجع:
- Descriptor sets وbindings.
- Uniform/storage buffers.
- Push constant ranges.
- Sampler/image types.
- Vertex input locations/formats.
- Stage input/output locations.
- Inter-stage interface matching.
- Specialization constants.
- Entry points.
- Required capabilities/extensions.
- Compute workgroup sizes.
- Array sizes/resource counts.
- Layout/alignment metadata عند الحاجة.

### 14.1 مصدر الحقيقة

Level 5 يملك Shader ABI schema أو interface contract versioned. Level 2 يقرأه ويقارن Reflection الناتج به. لا تكرر binding numbers في Gradle وC++ وshader source وmanifest دون مصدر موحد.

### 14.2 حالات الفشل

Missing descriptor، type mismatch، stage interface mismatch، push constant size mismatch، vertex attribute mismatch، unsupported capability، duplicate binding، unexpected resource، ABI schema mismatch. يجب أن تفشل validation قبل التعبئة عند mismatch حرج مع تحديد Shader ID والـ binding/stage المتسبب.

## 15. Optimizer وسياسة التحسين

التحسين مرحلة مستقلة عن الترجمة:
- Debug: احتفظ بـ source mapping وdebug metadata عند الحاجة.
- Development: تحسين معتدل مع diagnostics مفيدة.
- Release: optimization profile ثابت ومختبر.
- Size-optimized: لا يستخدم إلا إذا أثبت القياس عدم الإضرار بالأداء أو الدقة.

سجل optimizer version وpasses وترتيبها. لا تستخدم pass list غير محددة. أعد spirv-val بعد optimization، واختبر correctness بصرياً ووظيفياً، وقارن الحجم وزمن pipeline وGPU performance. لا تخلط SPIR-V optimization مع GPU driver optimization.

## 16. Include Resolution وDependency Graph

يجب أن يعرف النظام كل الملفات التي أثرت في Shader:
- source file.
- recursively included files.
- generated snippets/headers.
- macro definitions.
- compiler binary/version.
- compiler arguments.
- target environment.
- optimization profile.
- interface schema version.
- feature/variant selection.

أمان includes:
- include roots محددة.
- منع absolute paths غير المعتمدة و`..` escape.
- التعامل مع symlinks وفق policy.
- اكتشاف include cycles.
- تسجيل include chain عند الفشل.
- عدم السماح لمصدر غير موثوق بقراءة ملفات Host عشوائية.

إذا تغير include يعاد بناء dependents فقط. وإذا تغير compiler أو target أو shared include أو interface schema تبطل cache للـ artifacts المتأثرة. لا تعتمد على modification time وحده؛ استخدم content hashes.

## 17. Cache وDeterministic Builds

يجب أن يغطي cache key كل مدخل مؤثر:

    cacheKey = Hash(
      sourceContentHash,
      transitiveIncludeHashes,
      compilerIdentityAndVersion,
      compilerArguments,
      targetEnvironment,
      shaderStageAndEntryPoint,
      definesAndSpecializationPolicy,
      interfaceSchemaVersion,
      optimizerIdentityAndPasses,
      buildProfile
    )

قواعد:
- لا تستخدم artifact عند اختلاف compiler revision أو target.
- افحص artifact hash بعد القراءة.
- اكتب إلى temporary file ثم atomic rename.
- امنع concurrent writers على نفس key دون locking.
- افصل Debug عن Release عند اختلاف metadata.
- وفر eviction policy وحداً للحجم.
- cache corruption يؤدي إلى rebuild لا crash.
- لا تخزن absolute developer paths في manifest.

حدد معنى reproducibility: هل المطلوب byte-identical SPIR-V أم semantic equivalence؟ إذا لم تكن الأدوات deterministic bit-for-bit، وثق السبب واستخدم validation وreflection وinput hashes واختبارات correctness كضمانات مكملة.

## 18. Shader Manifest وArtifact Metadata

كل artifact له record يصف هويته ومتطلباته.

| الحقل | الوصف |
|---|---|
| schemaVersion | نسخة manifest schema |
| shaderId | معرف ثابت |
| sourceHash | hash للمصدر |
| dependencyHashes | hashes للـ includes |
| backend | Vulkan أو GLES |
| language/profile | لغة ونسخة المصدر |
| stage/entryPoint | المرحلة ونقطة الدخول |
| compilerId/version/hash | هوية compiler |
| compilerArguments | خيارات الترجمة |
| targetEnvironment | API/SPIR-V/GLES target |
| optimizationProfile | سياسة التحسين |
| variantId | معرف variant |
| requiredCapabilities | متطلبات الجهاز |
| reflection | resource/interface metadata |
| engineShaderAbiVersion | نسخة عقد Level 5 |
| artifactPath/size/hash | وصف الناتج |
| debugMetadata | مرجع التشخيص |
| sourceRevision/buildId | مصدر البناء |
| provenance/license | مصدر الأدوات عند الحاجة |

يجب أن يكون manifest machine-readable ومتحققاً من schema. لا تضع compiler executable paths أو أسرار build agent أو بيانات محلية في metadata النهائي.

## 19. AssetCooking وAndroid Packaging

ترتيب العمل:
1. جمع shader references من materials/scenes/render graph.
2. إزالة المصادر غير المستخدمة إذا سمحت سياسة المشروع.
3. حل include dependencies.
4. إنشاء variant plan.
5. resolve compiler/validator/optimizer.
6. compile.
7. validate.
8. reflect ومقارنة العقد.
9. optimize.
10. re-validate.
11. حساب hashes.
12. إنشاء manifest.
13. تجميع shader bundle.
14. تسليم bundle إلى Android Exporter.
15. تضمين artifacts المطلوبة فقط في APK/AAB أو asset packs.
16. التحقق من محتويات الحزمة النهائية.

لا تعبئ glslc أو DXC أو spirv-val أو Vulkan SDK desktop libraries أو build logs غير المطلوبة. لا تعبئ source code في Release إلا لسبب runtime موثق. يجب أن ينتمي shader bundle وmanifest إلى نفس build ID وRenderer ABI version؛ لا تخلط artifacts قديمة مع native renderer جديد.

## 20. Runtime Loading وVariant Selection في Level 5

يختار Runtime variant بناء على Backend وAPI version وGPU vendor/renderer/driver وextensions/features وlimits/formats وmaterial requirements وquality tier وengine shader ABI version.

**Vulkan:**
- اقرأ SPIR-V وتحقق من الحجم والـ hash.
- تحقق من manifest compatibility.
- أنشئ VkShaderModule.
- أنشئ pipeline مع layouts متوافقة.
- تعامل مع VkResult لكل خطوة.
- سجل shader ID وvariant وpipeline key.
- أعد استخدام pipeline cache الصالح.
- احتفظ بمعلومات تشخيص pipeline creation failures.

**OpenGL ES:**
- تحقق من GLES context/profile.
- اختر GLSL ES variant.
- أنشئ shader objects ونفذ compile.
- افحص compile status وinfo log.
- اربط program وافحص link status.
- تحقق من active uniforms/attributes أو runtime reflection المناسب.
- خزّن program ضمن runtime cache آمن.
- أعد البناء عند تغير context أو رفض driver للـ binary cache.

**Fallback:**
- إذا تعذر Vulkan، تحقق من توفر GLES.
- إذا لم يدعم الجهاز variant متقدماً، اختر variant أقل متطلبات.
- لا تخفض الجودة بصمت إذا تغيرت semantics.
- أبلغ Level 10 بالسبب والـ selected fallback.
- إذا لم يوجد بديل صحيح، أظهر فشلاً صريحاً.

## 21. Pipeline Cache وWarm-up

افصل بين:
1. Compiler artifact cache: مخرجات Host compiler.
2. Shader module lifetime: كائنات runtime المبنية من SPIR-V.
3. Vulkan pipeline cache: بيانات driver/pipeline compilation.
4. GLES program binary cache: بيانات driver عند الدعم.

Vulkan pipeline cache:
- اربطها بـ device/driver identity وpipeline creation inputs.
- تحقق من header/compatibility قبل الاستعمال.
- عند cache rejection أو corruption أسقط cache وأعد البناء.
- لا تفترض قابلية النقل بين أجهزة مختلفة.
- احفظ البيانات atomic.
- لا تثق بملف cache خارجي.
- قس cold start وwarm start منفصلين.

Warm-up:
- حدد pipelines الأساسية للمشهد الأول.
- أنشئها في loading phase أو بجدولة لا تعطل frame.
- لا تنشئ كل permutations الممكنة.
- سجل creation time وcache hit/miss.
- ضع ميزانية زمن وذاكرة.
- اختبر first-use stutter.

## 22. Android Lifecycle وLevel 6

تغير Android Surface أو فقدان Context يؤثر في موارد Renderer، لكنه لا يعني إعادة ترجمة source أو SPIR-V.

- Shader source وSPIR-V artifacts ضمن asset/cache lifetime.
- Vulkan VkDevice/VkPipeline وGLES context/program resources لها runtime lifetime.
- Surface recreation قد تتطلب swapchain/render target recreation.
- تغير device أو backend قد يتطلب إعادة اختيار variant وإنشاء pipeline/program.
- فقدان GLES context قد يبطل GL objects حتى لو بقي source صالحاً.

Level 6 يبلغ Level 5 بأحداث lifecycle/surface/device. Level 5 يدير إعادة إنشاء GPU resources. Level 2 لا يعيد تشغيل compiler بسبب تدوير الشاشة أو استعادة surface.

## 23. الأداء والقياس

سجل مؤشرات منفصلة:
- عدد source shaders والـ variants.
- compile time لكل shader/stage وإجمالي build time.
- validation/reflection/optimization time.
- artifact size.
- cache hit/miss.
- runtime shader load time.
- GLES compile/link time.
- Vulkan pipeline creation time.
- pipeline cache hit rate.
- first-frame/first-use stutter.
- runtime memory.
- fallback count.
- failed shader/pipeline count.

لا تخلط compile time على Host مع GPU execution time. ولا تعتبر انخفاض SPIR-V size دليلاً تلقائياً على تحسن GPU performance. نفذ profiling على أجهزة فعلية ونسخ Release-like مع تسجيل driver/device/build identity.

## 24. Diagnostics وError Taxonomy

كل diagnostic يحمل قدر الإمكان error code ثابتاً وseverity وshader ID وvariant ID وstage وentry point وsource path/hash وinclude chain وcompiler/version وtarget environment وbuild ID وartifact hash وdevice/driver عند runtime وline/column وcompiler excerpt وremediation hint.

تصنيفات مقترحة:
- ShaderSourceMissing
- IncludeResolutionFailed / IncludeCycleDetected
- CompilerNotFound / CompilerVersionMismatch / CompilerExecutionFailed
- ShaderSyntaxError / UnsupportedShaderFeature
- SpirvValidationFailed
- ReflectionMismatch / ShaderAbiMismatch
- OptimizationFailed
- ArtifactHashMismatch
- DeviceCapabilityMismatch
- ShaderModuleCreationFailed / PipelineCreationFailed
- GLESCompileFailed / GLESLinkFailed
- PipelineCacheRejected
- RuntimeFallbackActivated

لا تسجل source code proprietary كاملاً في telemetry. نقّح logs ولا تكشف absolute paths أو environment secrets.

## 25. Security وSupply Chain

- ثبت مصادر الأدوات وإصداراتها.
- تحقق من checksums/signatures عند توفرها.
- راجع licenses وSBOM.
- شغل compiler ضمن build worker بصلاحيات محدودة.
- حدد وقت التنفيذ والذاكرة وحجم المخرجات.
- امنع path traversal في includes.
- لا تمرر shell commands مركبة من user input.
- استخدم process arguments منفصلة.
- امنع compiler flags غير المسموحة.
- افصل cache لكل project/tenant عند وجود محتوى خارجي.
- افحص artifacts قبل التعبئة.
- لا تشحن debug compiler أو validation layer في Release بلا قرار أمني.
- لا تعتمد على shader binaries خارجية دون integrity/compatibility checks.

## 26. الاختبارات المطلوبة

### 26.1 Compiler Tests
- Vertex/Fragment/Compute صالح.
- syntax-invalid.
- include مفقود أو cycle.
- macro/define variants.
- unsupported extension.
- wrong target environment.
- invalid entry point.
- compiler timeout/crash.
- output missing/truncated.
- artifact hash mismatch.

### 26.2 Reflection/ABI Tests
- descriptor binding صحيح وخاطئ.
- binding مفقود أو مكرر.
- push constant size mismatch.
- vertex input mismatch.
- inter-stage mismatch.
- specialization constant mismatch.
- ABI schema mismatch.
- resource limits exceeded.

### 26.3 Cache/Build Tests
- clean/no-op incremental build.
- تغيير include أو compiler أو flag أو target أو optimizer.
- concurrent builds.
- interrupted build.
- corrupt cache.
- reproducibility comparison.
- cache eviction.

### 26.4 Runtime/Device Tests
- Vulkan module load وpipeline creation.
- invalid/corrupt SPIR-V.
- unsupported capability.
- pipeline cache hit/miss/rejection.
- GLES compile/link.
- program binary accepted/rejected.
- surface/context recreation.
- backend unavailable وfallback.
- first-use frame-time regression.
- visual tests للمواد والإضاءة والظلال والشفافية والـ depth/post-processing/compute.
- أجهزة فعلية من GPU vendors مختلفة وAPI levels ضمن سياسة الدعم.

Emulator مفيد للبناء والتشغيل والـ lifecycle والـ smoke tests، لكنه لا يمثل كل GPU drivers ولا يثبت أداء أو توافق الأجهزة الفعلية. سجل model/GPU/driver/API/backend/variant في كل تقرير.

## 27. CI وBuild Reproducibility

يجب أن تنفذ بيئة البناء:
1. checkout للمصدر.
2. قراءة Toolchain Lock.
3. resolve الأدوات والتحقق من الإصدارات.
4. توليد variant plan.
5. compilation.
6. SPIR-V validation.
7. reflection/interface checks.
8. optimization وإعادة validation.
9. manifest/hash validation.
10. package integration checks.
11. حفظ reports/artifacts المطلوبة.
12. نشر pass/fail مع shader IDs الفاشلة.

إذا لم تملك CI بيئة GPU مناسبة، صنف اختبار runtime كـ NOT_RUN أو UNSUPPORTED_ENVIRONMENT، لا كنجاح افتراضي. استخدم agent أو أجهزة مخصصة لاختبارات GPU. يجب أن يعمل CLI وGradle Wrapper دون Android Studio UI.

## 28. التفاعل مع بقية مستويات GPlatform

### Level 2: AssetCooking وAndroid Exporter

**يتأثر بـ:** shader references من materials/scenes، texture formats وsamplers، target backend وdevice profiles، build variants، toolchain lock.

**يؤثر في:** asset build graph، build duration/cache، shader bundle size، Android package contents، export success/failure، reproducibility وdiagnostics.

يجب أن تكون Shader compilation مرحلة رسمية في AssetCooking بعقود input/output وdependency tracking، لا سكربتاً جانبياً غير مرئي.

### Level 5: Rendering and 3D Engine

**يتأثر بـ:** Shader ABI schema، resource layouts، vertex formats، backend feature policy، variant metadata وartifact compatibility.

**يؤثر في:** shader module loading، pipeline creation، material compatibility، render graph passes، GPU performance، fallback وvisual correctness.

Level 5 يملك Shader semantics ويقدم للـ AssetCooking metadata/validation contract.

### Level 6: Game Runtime and Execution

**يتأثر بـ:** shader/pipeline load time، surface/context lifecycle، backend availability، device recreation/loss وfirst-use stalls.

**يؤثر في:** loading screens، frame scheduling، warm-up timing، recovery behavior وrendering readiness.

Level 6 لا يترجم shaders؛ ينسق lifecycle ويبلغ Level 5 بالأحداث.

### Level 7: Audio

لا يعتمد Audio Backend مباشرة على Shader Compiler، لكنه يتأثر بصورة غير مباشرة إذا سببت compilation أو pipeline creation CPU spikes أو frame stalls. لا تنفذ أعمال compilation الثقيلة على audio callback أو real-time thread، وأبق audio scheduling مستقلاً عن build/render tasks.

### Level 10: UI وDeveloper Experience

اعرض compiler/version/status، backend targets، shader/variant counts، compile/validation duration، failed shaders، reflection mismatches، cache hit rate، artifact size، package inclusion، runtime selected variant وfallback reason.

لا تعرض "Shader Compiler Ready" لمجرد العثور على executable. افصل Toolchain Ready وCompilation Passed وArtifacts Packaged وRuntime Pipeline Ready.

### Android Studio / Gradle / AGP / NDK / CMake

- Android Studio: تحرير ومراجعة وتشخيص.
- Gradle/AGP: orchestration وربط outputs بعملية Android build.
- NDK: native toolchain وبعض أدوات shader بحسب الإصدار.
- CMake: بناء native renderer ومكتبات runtime.
- Android SDK Build Tools: تعبئة والتحقق من APK/AAB، لا ترجمة shader semantics.

## 29. واجهات داخلية مقترحة

الأسماء التالية contracts تصميمية وليست ادعاءً بوجود APIs حالياً.

    ShaderBuildRequest
      projectId
      sourceSet
      targetBackend
      targetProfile
      variantPolicy
      toolchainLockId
      buildConfiguration

    ShaderBuildResult
      buildId
      artifacts[]
      manifestPath
      diagnostics[]
      cacheStatistics
      status

    ShaderArtifact
      shaderId
      variantId
      stage
      backend
      targetEnvironment
      artifactPath
      artifactHash
      reflection
      requiredCapabilities

    ShaderRuntimeRequest
      shaderId
      backend
      deviceCapabilities
      engineShaderAbiVersion
      materialFeatures

    ShaderRuntimeResult
      selectedVariant
      moduleOrProgramHandle
      pipelineCompatibility
      diagnostics

قواعد API:
- stable IDs لا file names وحدها.
- typed statuses لا strings حرة.
- لا تمرر compiler executable paths إلى Level 5.
- لا تجعل Level 2 يحتفظ بـ GPU handles.
- لا تجعل Level 5 يقرأ build logs ليحدد interface.
- اربط كل artifact بالـ manifest والـ build ID.
- وفر cancellation وprogress وstructured diagnostics.

## 30. خطة التنفيذ المرحلية

### المرحلة A: Discovery
- فحص Shader System الحالي في Level 5.
- جرد shader source languages/stages.
- تحديد Vulkan/GLES backends الموجودة فعلياً.
- فحص AssetCooking وAndroid Exporter.
- تحديد material/renderer interface contracts.
- جرد أدوات NDK/Vulkan SDK.
- تحديد target devices وAPI baseline.

**القبول:** خريطة source-to-artifact-to-runtime واضحة وتحديد gaps الحقيقية.

### المرحلة B: Toolchain Governance
- اختيار compilers لكل Backend.
- تثبيت versions وhost support.
- إنشاء Toolchain Lock schema.
- تنفيذ Resolver وsmoke tests.
- توثيق licenses/provenance.

**القبول:** build agent نظيف يكتشف الأدوات المحددة ويرفض mismatch.

### المرحلة C: Compiler Pipeline
- dependency graph وvariant planner.
- compile/validate/reflect/optimize.
- manifest وincremental cache.
- deterministic diagnostics.

**القبول:** corpus حقيقي ينتج artifacts صحيحة ومتحققاً منها.

### المرحلة D: Android Packaging
- ربط AssetCooking بـ Android Exporter.
- تضمين artifacts المطلوبة فقط.
- ربط manifest وbuild ID.
- Gradle integration.
- التحقق من APK/AAB contents.

**القبول:** package يحتوي artifacts المتوقعة دون Host tools أو outputs قديمة.

### المرحلة E: Level 5 Runtime
- Vulkan SPIR-V loader.
- GLES source loader.
- interface checks وdevice capability selection.
- pipeline/program cache وwarm-up.
- fallback وdiagnostics.

**القبول:** مشهد فعلي يعمل على Vulkan وعلى GLES fallback حيث يدعمه الجهاز.

### المرحلة F: Device QA وRelease
- أجهزة فعلية من أكثر من GPU vendor.
- visual/performance regression.
- cold/warm pipeline tests.
- surface/context recreation.
- security/license review.
- release package audit.

**القبول:** تقارير تثبت backend والـ variants والـ driver والأداء على أجهزة ممثلة.

## 31. Definition of Done

- [ ] مصدر Shader ومالك كل Backend محددان.
- [ ] Vulkan وGLES لهما output contracts منفصلة.
- [ ] compiler versions مثبتة في Toolchain Lock.
- [ ] Resolver يتحقق من host platform وversion وintegrity.
- [ ] compile arguments وtarget environment صريحة.
- [ ] variant planner يمنع التوليفات غير الضرورية.
- [ ] include dependency graph كامل وآمن.
- [ ] cache key يغطي كل المدخلات المؤثرة.
- [ ] SPIR-V يمر عبر spirv-val للـ target الصحيح.
- [ ] optimizer passes مثبتة ويعاد validation بعدها.
- [ ] Reflection يقارن artifacts بعقد Level 5.
- [ ] manifest يحتوي hashes وcompiler identity وcapabilities.
- [ ] AssetCooking يملك pipeline أو توجد ملكية Gradle صريحة دون ازدواج.
- [ ] CLI build يعمل دون Android Studio UI.
- [ ] APK/AAB لا يحتوي Host compilers أو Vulkan SDK tools.
- [ ] Vulkan Runtime ينشئ shader modules وpipelines بنجاح.
- [ ] GLES Runtime ينفذ compile/link ويتعامل مع logs/cache.
- [ ] cache corruption لا يؤدي إلى crash غير قابل للاسترداد.
- [ ] warm-up يمنع first-use stalls غير المقبولة.
- [ ] Level 6 lifecycle لا يعيد ترجمة artifacts بلا داع.
- [ ] Level 10 يعرض حالة دقيقة لكل مرحلة.
- [ ] اختبارات invalid source/include/ABI/cache موجودة.
- [ ] اختبارات Vulkan وGLES على أجهزة فعلية ممثلة.
- [ ] fallback واضح ولا يخفي عدم التوافق.
- [ ] Release artifacts نظيفة ومراجعة أمنياً.
- [ ] لا يعلن الإنتاج قبل نجاح build/package/runtime/device acceptance.

## 32. المراجع الرسمية والتقنية

- [Android NDK: Vulkan shader compilers on Android](https://developer.android.com/ndk/guides/graphics/shader-compilers)
- [Android game development: Vulkan tools and advanced features](https://developer.android.com/games/develop/vulkan/tools-and-advanced-features)
- [Android game development: Native and proprietary engine support](https://developer.android.com/games/develop/vulkan/native-engine-support)
- [Google Shaderc](https://github.com/google/shaderc)
- [Khronos glslang](https://github.com/KhronosGroup/glslang)
- [Khronos SPIRV-Tools](https://github.com/KhronosGroup/SPIRV-Tools)
- [Microsoft DirectX Shader Compiler](https://github.com/microsoft/DirectXShaderCompiler)
- [Khronos SPIR-V Registry](https://registry.khronos.org/SPIR-V/)
- [OpenGL ES Specifications](https://registry.khronos.org/OpenGL/index_es.php)
- [Android Gradle Plugin DSL reference](https://developer.android.com/build)

توضح وثائق Android أن Vulkan يستهلك SPIR-V modules، بينما OpenGL ES يمرر GLSL source إلى API. كما توثق مسار AOT باستخدام glslc وAndroid Gradle، ومسار runtime عبر libshaderc. راجع الإصدارات الفعلية للأدوات قبل تثبيت baseline؛ خيارات compiler وتوزيع الأدوات قد تتغير.

## 33. الخلاصة

Shader Compiler في GPlatform سلسلة إنتاج تربط مصدر الرسوميات بعقود Renderer وبـ Android packaging وRuntime. المسار الافتراضي هو AOT compilation مضبوط الإصدارات، مع validation وreflection وoptimization وmanifest وcache، ثم اختيار variant في Level 5 وفق قدرات الجهاز الحقيقية.

Vulkan يحتاج SPIR-V modules، أما OpenGL ES فيحتاج GLSL ES متوافقاً مع context/driver، ولا يجوز الخلط بين المسارين. Android Studio وGradle يساعدان في orchestration، لكن يجب أن يبقى AssetCooking مالكاً واضحاً لعملية الإنتاج أو أن تعتمد منظومة AGP صراحة دون ازدواج.

لا تصبح المنظومة إنتاجية إلا عندما تتطابق artifacts مع Shader ABI الخاص بالمحرك، وتنجح عملية التصدير والتعبئة، ويعمل Vulkan وGLES على أجهزة فعلية ضمن مصفوفة الدعم، وتكون حالات الفشل والتراجع قابلة للتشخيص والقياس.

## 34. Implemented GPlatform integration and explicit acceptance boundaries

The current repository implementation adds a Vulkan AOT shader pipeline in Level 2, including locked tool resolution, SPIR-V validation, SPIRV-Cross reflection, a mandatory Level 5 interface contract, content-addressed cache identity, artifact hashes, and timing metadata. Android Exporter validates the backend-specific metadata and packages only the matching artifact type. Vulkan shader build manifests must provide a project-relative Level 5 interface contract; a reflection mismatch fails before the artifact is published.

The Android OpenGL ES path is intentionally separate. Its host-side cooker expands safe includes, validates GLSL ES 3.00 source policy, injects restricted scalar defines, and prepares hashed .glsl source artifacts. Its report status is source-prepared with validationLevel=source-policy-only; it does not claim that a GPU driver compiled or linked the program. The Level 10 Shader Compiler window presents this state distinctly from a validated Vulkan host build and displays compiler version, target, artifact count, cache hits, total duration, and per-stage timings where available.

Level 5 exposes additive Android C ABI operations for SHA-256-verified Vulkan shader-module creation and GLES vertex/fragment compile-link. Both return opaque 64-bit ownership tokens; neither operation creates a Vulkan graphics/compute pipeline or implements material/resource binding. A Vulkan variant selector enforces the Level 5 ABI version and reflected interface hash. It currently fails closed for GLES because GLES driver reflection has not yet been normalized against the same interface contract.

Level 6 now includes `AndroidRuntimeShaderManifest` and `AndroidShaderArtifactLoader`: the former reads and validates the generated runtime JSON through the Level 2 asset provider with bounded parsing and duplicate-key/path checks; the latter resolves a Vulkan artifact against the active Level 5 device/ABI profile, reads the packaged bytes with bounded partial-read handling, and creates an owned Level 5 shader-module token. This closes the manifest-to-shader-module asset-loading boundary. It is not yet invoked by a concrete game-session runtime, and a VkShaderModule is not a graphics pipeline.

Accordingly, the following remain separate production acceptance gates and must not be inferred from host cooking or the new UI: Level 6 runtime manifest parsing and selected-variant asset loading; GLES runtime reflection/ABI verification and GLES variant selection; complete Vulkan pipeline/layout/descriptor integration and scene submission; pipeline/program caches and warm-up; and physical-device visual/performance qualification across representative GPU vendors. Report these as NOT_RUN until the corresponding runtime/device evidence exists.
