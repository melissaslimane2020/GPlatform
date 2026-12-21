> **تنبيه حالة:** هذا المستند يحتوي على جرد وتحليل تاريخيين لمرحلة سابقة. اعتمد ملحق حسم الملكية في نهاية المستند و`Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md` بوصفهما المرجع الأحدث؛ لا تُعامل المسارات الخارجية أو التعارضات القديمة كحالة حالية.

# FBI.MD
# تقرير الفحص الجنائي للهوية المعمارية ومحتويات GPlatform خارج Levels/

> **تصنيف التقرير:** تدقيق جنائي هندسي ساكن (Static Repository Forensic Audit)  
> **المستودع:** https://github.com/melissaslimane2020/GPlatform  
> **الفرع المفحوص:** `main`  
> **معرّف الالتزام المثبت (HEAD):** `47ed002e9d73c6f0f535074f0ff1e228566812ef`  
> **تاريخ الالتزام:** 2026-12-21 02:33:59 UTC  
> **شجرة Git المثبتة:** `a15e149d8aa78862dc33a811ed049dc85f510a26`  
> **حالة التوقيع:** GitHub يعرض الالتزام على أنه غير موقّع (unsigned).  
> **نطاق الفحص:** جميع العناصر المتتبعة في Git tree عند الالتزام أعلاه، مع فحص انتقائي لملفات البناء والواجهات والتنفيذ والوثائق ذات الصلة.

---

## 1. الخلاصة التنفيذية

**النتيجة الجنائية:** توجد أدلة قوية ومباشرة على أن `Levels/` ليس حالياً الحد الوحيد الذي يحتوي على واجهات وتنفيذات تشغيلية للمشروع. توجد مجموعة مستقلة خارج هذا المسار، أهمها `include/GPlatform/` و`src/` و`tests/Core/` و`Config/Profiles/`. بعض هذه العناصر بنية دعم مشروعة، لكن مجموعة الواجهات والتنفيذات القديمة/الموازية خارج `Levels/` تتداخل وظيفياً مع أنظمة أصبحت لها ملكية معلنة داخل المستويات.

لا يثبت مجرد وجود ملفات خارج `Levels/` أنها كلها أنظمة مكررة. لكن الأدلة التالية تثبت وجود **ازدواج في حدود الملكية والواجهات**، وتثبت أن طبقة البناء ما زالت تربط التطبيق بهذه المسارات الخارجية:

1. يحتوي `include/GPlatform/` على واجهات تنفيذية فعلية، لا مجرد ملفات تصدير أو توافق رقيقة: `GameRuntime` و`FrameExecutionPipeline` و`InputSystem` وإدارة العوالم والمراجع.
2. يحتوي `src/Platform/Windows/WinMain.cpp` على نقطة دخول تطبيق ضخمة (180,295 بايت) تستورد هذه الواجهات الخارجية، وتستورد في الوقت نفسه واجهات من طبقات المشروع.
3. يضيف جذر البناء `src/` مباشرة عبر `add_subdirectory(src)`، ما يجعل هذا المسار جزءاً من مخطط البناء الفعلي، لا مجرد أرشيف غير مستخدم.
4. يوجد تداخل وظيفي ظاهر بين واجهات `include/GPlatform/Runtime` وبين الملكية المعلنة في Level 6، وبين واجهات `include/GPlatform/Scene` وبين مسؤوليات Level 3.
5. توجد نسخة ثانية من ملفات تعريف الإعدادات في `Config/Profiles/` إلى جانب النسخ الموجودة في `Levels/Level_1_Foundation/Configuration/Profiles/`. بصمات Git blob مختلفة، لذلك لا يجوز وصفها بأنها نسخ متطابقة بايتياً؛ لكنها ازدواج في موقع المصدر والملكية ويجب تحديد النسخة المرجعية.
6. توجد مراجع بناء إلى ملفات مصدر واختبار لا تظهر في شجرة Git المثبتة. هذه مشكلة اتساق مستقلة، وتمنع اعتبار مسارات البناء الخارجية موثوقة دون مطابقة كل مرجع مع ملف موجود.

**الحكم:** الهوية البرمجية موزعة بين نموذج المستويات وبين بنية جذرية أقدم/موازية ما زالت متصلة بالبناء. هذه ليست مجرد مشكلة تنظيم مجلدات؛ إنها مشكلة ملكية مصدر الحقيقة (Source of Truth)، وعقود عامة، وحدود اعتماد، وقابلية إعادة بناء.

## 2. سلسلة الحيازة ومنهج الإثبات

اعتمد الفحص على GitHub Git Tree API للفرع `main` عند الالتزام المحدد أعلاه، مع التحقق من أن الاستجابة الكاملة للشجرة لم تكن مقتطعة (`truncated=false`).

- الالتزام: https://github.com/melissaslimane2020/GPlatform/commit/47ed002e9d73c6f0f535074f0ff1e228566812ef
- شجرة المستودع عند الالتزام: https://github.com/melissaslimane2020/GPlatform/tree/47ed002e9d73c6f0f535074f0ff1e228566812ef
- شجرة `Levels/`: https://github.com/melissaslimane2020/GPlatform/tree/47ed002e9d73c6f0f535074f0ff1e228566812ef/Levels
- جذر البناء: https://github.com/melissaslimane2020/GPlatform/blob/47ed002e9d73c6f0f535074f0ff1e228566812ef/CMakeLists.txt
- بناء Runtime: https://github.com/melissaslimane2020/GPlatform/blob/47ed002e9d73c6f0f535074f0ff1e228566812ef/src/CMakeLists.txt
- نقطة دخول Windows: https://github.com/melissaslimane2020/GPlatform/blob/47ed002e9d73c6f0f535074f0ff1e228566812ef/src/Platform/Windows/WinMain.cpp

**حدود الإثبات:** هذا تدقيق ساكن لشجرة Git ومحتوى الملفات المشار إليها. لم يتم تشغيل CMake أو الاختبارات، ولم يتم تشغيل أي GitHub Actions أو Workflow. لذلك لا يدّعي التقرير نجاح أو فشل بناء جرى تنفيذه؛ بل يثبت التناقضات من مراجع الملفات وشجرة Git نفسها.

## 3. إحصاء شجرة المستودع

| المؤشر | النتيجة |
|---|---:|
| إجمالي عناصر Git Tree | 2,152 |
| الملفات المتتبعة داخل `Levels/` | 1,324 |
| الملفات المتتبعة خارج `Levels/` | 43 |
| مجلدات المستوى العليا داخل `Levels/` | 11 |
| مجلدات المكونات المباشرة تحت المستويات | 88، منها 3 مجلدات بنيوية (`include` و`src` و`tests`) |
| ملفات C++ العامة خارج `Levels/` | 10 headers |
| ملفات C++ تنفيذية خارج `Levels/` | ملف Windows entry point واحد |
| ملفات اختبارات خارج `Levels/` | 18 |
| ملفات إعدادات خارج `Levels/` | 4 |

المستويات الإحدى عشرة الموجودة فعلياً في الشجرة:

- `Level_1_Foundation`
- `Level_2_Project_Asset_Content_Management`
- `Level_3_3D_World_and_Scenes`
- `Level_4_3D_Content_Creation_and_Editing`
- `Level_5_Rendering_and_3D_Engine`
- `Level_6_Game_Runtime_and_Execution`
- `Level_7_Audio_Engine_and_Audio_Workstation`
- `Level_8_Video_Editing_Studio`
- `Level_9_Screen_Recording_and_Content_Creation`
- `Level_10_Studio_Interface_and_User_Experience`
- `Level_11_Control_Commands_and_Automation`

## 4. الجرد الكامل للملفات المتتبعة خارج Levels/

هذه قائمة الملفات الـ43 الموجودة خارج المسار الرسمي، كما ظهرت في شجرة Git المثبتة. لا تعني هذه القائمة أن كل ملف منها غير مشروع؛ التصنيف الهندسي لكل مجموعة يأتي بعدها.

### 4.1 ملفات الجذر والبناء والتهيئة

- `.gitattributes`
- `.gitignore`
- `CMakeLists.txt`
- `README.md`
- `vcpkg-configuration.json`
- `vcpkg.json`
- `cmake/GPlatformRuntimeConfig.cmake.in`
- `Config/Profiles/Development.cfg`
- `Config/Profiles/Editor.cfg`
- `Config/Profiles/Player.cfg`
- `Config/Profiles/Production.cfg`

### 4.2 ملفات GitHub Workflows (جرد فقط، لم يتم تشغيلها)

- `.github/workflows/android-platform-readiness.yml`
- `.github/workflows/manual-windows-build.yml`

### 4.3 واجهات C++ العامة خارج Levels/

- `Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/include/GPlatform/Input/InputSystem.hpp`
- `Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include/GPlatform/Project/AssetReference.hpp`
- `Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/include/GPlatform/Runtime/FixedTimestepLoop.hpp`
- `Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/include/GPlatform/Runtime/FrameExecutionPipeline.hpp`
- `Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/include/GPlatform/Runtime/Internal/GameRuntime.hpp`
- `Levels/Level_3_3D_World_and_Scenes/WorldRuntimeManagement/include/GPlatform/Scene/MultiWorldManager.hpp`
- `Levels/Level_3_3D_World_and_Scenes/WorldRuntimeManagement/include/GPlatform/Scene/WorldLifecycleManager.hpp`
- `Levels/Level_3_3D_World_and_Scenes/WorldRuntimeManagement/include/GPlatform/Scene/WorldPartitioningSystem.hpp`
- `Levels/Level_3_3D_World_and_Scenes/WorldRuntimeManagement/include/GPlatform/Scene/WorldRuntimeIsolation.hpp`
- `Levels/Level_3_3D_World_and_Scenes/WorldRuntimeManagement/include/GPlatform/Scene/WorldTimeManagement.hpp`

### 4.4 ملفات التنفيذ والبناء خارج Levels/

- `src/CMakeLists.txt`
- `src/Platform/Windows/WinMain.cpp`

### 4.5 ملفات الاختبارات خارج Levels/

- `tests/Core/AtomicConfigurationPersistenceTests.cpp`
- `tests/Core/ConfigurationLayerStackTests.cpp`
- `tests/Core/ConfigurationProfilesTests.cpp`
- `tests/Core/ConfigurationSecurityTests.cpp`
- `tests/Core/ConfigurationTestingFrameworkTests.cpp`
- `tests/Core/ConfigurationValidationTests.cpp`
- `tests/Core/CoreSystemsTests.cpp`
- `tests/Core/EditTransactionTests.cpp`
- `tests/Core/FrameExecutionPipelineTests.cpp`
- `tests/Core/MultiWorldManagerTests.cpp`
- `tests/Core/RuntimeApiTests.cpp`
- `tests/Core/RuntimeFaultRecoveryTests.cpp`
- `tests/Core/RuntimeSystemsTests.cpp`
- `tests/Core/SerializationBenchmarkStressTests.cpp`
- `tests/Core/StateMachineTests.cpp`
- `tests/Core/StressSanitizerTests.cpp`
- `tests/Core/WorldIntegrationStressTests.cpp`
- `tests/Core/WorldLifecycleTests.cpp`

### 4.6 المجلدات الخارجية

- `.github/` و`.github/workflows/`
- `Config/` و`Config/Profiles/`
- `cmake/`
- `include/` و`include/GPlatform/` ومجلدات `Input/` و`Project/` و`Runtime/` و`Scene/`
- `src/` و`src/Platform/` و`src/Platform/Windows/`
- `tests/` و`tests/Core/`

## 5. الأدلة الجنائية على الازدواج أو تضارب الملكية

### الدليل A — وجود Runtime عام خارج مالكه المعماري

**المسارات:**
- خارج Levels: `Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/include/GPlatform/Runtime/Internal/GameRuntime.hpp`
- خارج Levels: `Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/include/GPlatform/Runtime/FrameExecutionPipeline.hpp`
- داخل Levels: `Levels/Level_6_Game_Runtime_and_Execution/EngineRuntime/`
- داخل Levels: `Levels/Level_6_Game_Runtime_and_Execution/GameSessionController/`

**المشاهدة المثبتة:**
- `GameRuntime.hpp` يعرف الصنف `GPlatform::Runtime::GameRuntime` ويحتوي منطق دورة حياة وحالات وبدء وإيقاف وتحميل مشهد وتنفيذ إطار.
- `FrameExecutionPipeline.hpp` يعرف `FrameExecutionPipeline` وينفذ مراحل الإطار ويتعامل مع الإدخال والتحديث والتشخيص.
- وثيقة EngineRuntime داخل Level 6 تصف محرك التشغيل بأنه القلب التنفيذي الموحد.
- وثيقة GameSessionController داخل Level 6 تنص صراحة على أن المتحكم ينسق Runtime ولا يحل محله، وأنه لا ينبغي إنشاء محركات موازية.

**التقييم:** تضارب ملكية عالي الخطورة. لا يمكن ترك `GameRuntime` الخارجي باعتباره مالكاً مستقلاً لدورة التشغيل بالتوازي مع EngineRuntime وGameSessionController. يجب تحديد العقد النهائي: هل هذه الواجهات واجهات توافق/SDK فقط، أم تنفيذ قديم، أم جزء فعلي من Runtime؟ الشجرة الحالية لا تقدم فصلاً واضحاً يثبت ذلك.

روابط الإثبات:
- https://github.com/melissaslimane2020/GPlatform/blob/main/Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/include/GPlatform/Runtime/Internal/GameRuntime.hpp
- https://github.com/melissaslimane2020/GPlatform/blob/main/Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/include/GPlatform/Runtime/FrameExecutionPipeline.hpp
- https://github.com/melissaslimane2020/GPlatform/blob/47ed002e9d73c6f0f535074f0ff1e228566812ef/Levels/Level_6_Game_Runtime_and_Execution/EngineRuntime/README.md
- https://github.com/melissaslimane2020/GPlatform/blob/47ed002e9d73c6f0f535074f0ff1e228566812ef/Levels/Level_6_Game_Runtime_and_Execution/GameSessionController/README.md

### الدليل B — طبقة Scene/World موازية خارج Level 3

**المسارات الخارجية:**
- `Levels/Level_3_3D_World_and_Scenes/WorldRuntimeManagement/include/GPlatform/Scene/MultiWorldManager.hpp`
- `Levels/Level_3_3D_World_and_Scenes/WorldRuntimeManagement/include/GPlatform/Scene/WorldLifecycleManager.hpp`
- `Levels/Level_3_3D_World_and_Scenes/WorldRuntimeManagement/include/GPlatform/Scene/WorldPartitioningSystem.hpp`
- `Levels/Level_3_3D_World_and_Scenes/WorldRuntimeManagement/include/GPlatform/Scene/WorldRuntimeIsolation.hpp`
- `Levels/Level_3_3D_World_and_Scenes/WorldRuntimeManagement/include/GPlatform/Scene/WorldTimeManagement.hpp`

**المسارات الرسمية ذات الصلة:**
- `Levels/Level_3_3D_World_and_Scenes/ECSWorld/`
- `Levels/Level_3_3D_World_and_Scenes/SceneManager/`
- `Levels/Level_3_3D_World_and_Scenes/SystemScheduler/`
- `Levels/Level_3_3D_World_and_Scenes/WorldStreaming/`
- `Levels/Level_3_3D_World_and_Scenes/WorldStateSynchronization/`
- `Levels/Level_3_3D_World_and_Scenes/WorldPersistence/`
- `Levels/Level_3_3D_World_and_Scenes/SceneRuntimeSynchronization/`

**المشاهدة المثبتة:**
- `WorldLifecycleManager.hpp` يعرّف دورة حياة العالم وحالاته وتهيئته وتشغيله وإيقافه والتخلص منه.
- `WorldPartitioningSystem.hpp` يعرّف نظام تقسيم العالم ومناطقه واستعلاماتها.
- `WorldRuntimeIsolation.hpp` يدير تسجيل العالم وتهيئته وإيقافه وعزله.
- `MultiWorldManager.hpp` يملك سجلاً للعوالم وإدارة تنشيطها وحالتها.
- `WorldTimeManagement.hpp` يدير ساعة/زمن كل عالم ويعتمد مباشرة على `MultiWorldManager`.

**التقييم:** تداخل وظيفي مرتفع مع نطاق Level 3. هذا دليل على وجود طبقة World/Scene مستقلة خارج مستويات الملكية، لكنه لا يكفي وحده للقول إن كل صنف له نسخة مطابقة داخل Level 3. المطلوب فحص عقد-بعقد وتحديد ما إذا كان التنفيذ الخارجي هو التنفيذ الفعلي أم نموذجاً قديماً. وجود خمس واجهات مترابطة في مسار عام خارج المالك الرسمي غير مقبول دون قرار معماري موثق.

روابط الإثبات:
- https://github.com/melissaslimane2020/GPlatform/blob/main/Levels/Level_3_3D_World_and_Scenes/WorldRuntimeManagement/include/GPlatform/Scene/MultiWorldManager.hpp
- https://github.com/melissaslimane2020/GPlatform/blob/main/Levels/Level_3_3D_World_and_Scenes/WorldRuntimeManagement/include/GPlatform/Scene/WorldLifecycleManager.hpp
- https://github.com/melissaslimane2020/GPlatform/blob/main/Levels/Level_3_3D_World_and_Scenes/WorldRuntimeManagement/include/GPlatform/Scene/WorldPartitioningSystem.hpp
- https://github.com/melissaslimane2020/GPlatform/blob/main/Levels/Level_3_3D_World_and_Scenes/WorldRuntimeManagement/include/GPlatform/Scene/WorldRuntimeIsolation.hpp
- https://github.com/melissaslimane2020/GPlatform/blob/main/Levels/Level_3_3D_World_and_Scenes/WorldRuntimeManagement/include/GPlatform/Scene/WorldTimeManagement.hpp

### الدليل C — Input وAssetReference خارج الملكية الرسمية

**المسارات الخارجية:**
- `Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/include/GPlatform/Input/InputSystem.hpp`
- `Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include/GPlatform/Project/AssetReference.hpp`

**المسارات الرسمية ذات الصلة:**
- أنظمة الإدخال التابعة لتكامل Runtime/Studio داخل المستويات.
- `Levels/Level_2_Project_Asset_Content_Management/AssetReferenceResolution/`
- `Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/`
- `Levels/Level_6_Game_Runtime_and_Execution/`

**المشاهدة المثبتة:**
- `InputSystem.hpp` يعرّف نظام إدخال فعلياً بحالات وأجهزة وربط أفعال.
- `AssetReference.hpp` يعرّف `ProjectId` و`RegistryNamespace` و`AssetType` و`AssetReference`، أي عقد هوية مرجع أصل.

**التقييم:** هذه ليست مجرد ملفات ترويسة محايدة؛ إنها تعريفات مجال عامة. يجب أن تكون ملكيتها محددة في Level واحد، أو أن تُعلن صراحة كعقود عامة تملكها Foundation مع منع أي تعريف منافس داخل المستويات. لا يثبت الفحص الحالي وجود نسخة بايتية مطابقة داخل Levels، لكنه يثبت أن واجهات مجال أساسية تعيش خارج شجرة الأنظمة.

### الدليل D — التطبيق الفعلي يستهلك المسارات الخارجية

**المسار:** `src/Platform/Windows/WinMain.cpp`

يحتوي الملف على 180,295 بايت، ويستورد مباشرة:
- `GPlatform/Input/InputSystem.hpp`
- `GPlatform/Runtime/GameRuntime.hpp`
- `GPlatform/Project/AssetRegistry.hpp`
- `GPlatform/Project/AssetPipeline.hpp`
- `GPlatform/Project/ProjectManager.hpp`
- `GPlatform/Scene/SceneManager.hpp`
- إلى جانب `GPlatform/Core/EngineRuntime.hpp` وعدد كبير من واجهات Editor/Audio/Timeline.

**التقييم:** هذا يثبت أن المسارات الخارجية ليست مخلفات غير مستخدمة فحسب. نقطة دخول التطبيق تربط واجهات عامة من النموذج الخارجي مع أنظمة متخصصة. حجم الملف الكبير وتعدد مسؤولياته يرفعان مخاطر الاقتران الشديد، لكنه لا يثبت وحده وجود خطأ وظيفي. يجب تفكيك نقطة الدخول إلى طبقة تركيب/Composition Root صغيرة، مع اعتمادها على واجهات الأنظمة المالكة داخل Levels.

الدليل: https://github.com/melissaslimane2020/GPlatform/blob/47ed002e9d73c6f0f535074f0ff1e228566812ef/src/Platform/Windows/WinMain.cpp

### الدليل E — CMake يجعل البنية الخارجية جزءاً من البناء

**المسارات:**
- `CMakeLists.txt`
- `src/CMakeLists.txt`

**المشاهدة المثبتة:**
- ملف CMake الجذري يستدعي `add_subdirectory(src)`.
- `src/CMakeLists.txt` ينشئ مكتبة `GPlatformRuntime` ويضم مصادر من مجلد `src`، ومصادر أخرى مباشرة من مستويات مختلفة.
- جذر البناء يضيف عدداً كبيراً من أنظمة Levels بشكل مستقل، ثم يربطها مع `GPlatformRuntime`.

**التقييم:** البنية الحالية ليست مجرد مستويات مستقلة يتم تجميعها عبر طبقة ربط نظيفة؛ هناك هدف Runtime مركزي خارج Levels يخلط مصادر داخلية من عدة مستويات ويقدم نفسه كهدف جامع. قد يكون هذا مقبولاً كهدف تجميعي فقط، لكن يجب ألا يمتلك منطق الأنظمة أو واجهاتها الموازية. حالياً وجود `GameRuntime.hpp` وواجهات Scene العامة يجعل الحد بين التجميع والملكية غير واضح.

روابط الإثبات:
- https://github.com/melissaslimane2020/GPlatform/blob/47ed002e9d73c6f0f535074f0ff1e228566812ef/CMakeLists.txt
- https://github.com/melissaslimane2020/GPlatform/blob/47ed002e9d73c6f0f535074f0ff1e228566812ef/src/CMakeLists.txt

### الدليل F — تكرار موضع ملفات إعدادات البيئة

**المسارات:**
- `Config/Profiles/Development.cfg`
- `Config/Profiles/Editor.cfg`
- `Config/Profiles/Player.cfg`
- `Config/Profiles/Production.cfg`

وبالمقابل:
- `Levels/Level_1_Foundation/Configuration/Profiles/Development.cfg`
- `Levels/Level_1_Foundation/Configuration/Profiles/Editor.cfg`
- `Levels/Level_1_Foundation/Configuration/Profiles/Player.cfg`
- `Levels/Level_1_Foundation/Configuration/Profiles/Production.cfg`

**المشاهدة المثبتة:** توجد مجموعتان من ملفات Profiles بأسماء متطابقة. بصمات Git blob لكل زوج مختلفة، ما يثبت أنها ليست نسخاً متطابقة بايتياً في الالتزام المفحوص.

**التقييم:** ازدواج مصدر إعدادات، وليس دليلاً على تطابق المحتوى. CMake الجذري ينسخ `Config/Profiles` إلى مجلد البناء. يجب تحديد هل هذه الملفات هي ملفات توزيع/تهيئة افتراضية مملوكة للجذر، أم أن Level 1 هو المالك ويجب أن يصدّرها/يثبتها. لا يجوز أن توجد مجموعتان قابلتان للتعديل بلا قاعدة مزامنة ونسخة مرجعية.

روابط الإثبات:
- https://github.com/melissaslimane2020/GPlatform/tree/47ed002e9d73c6f0f535074f0ff1e228566812ef/Config/Profiles
- https://github.com/melissaslimane2020/GPlatform/tree/47ed002e9d73c6f0f535074f0ff1e228566812ef/Levels/Level_1_Foundation/Configuration/Profiles

## 6. تناقضات بناء مثبتة في المسارات الخارجية

أثناء مطابقة مراجع CMake مع شجرة Git، ظهرت مراجع إلى ملفات لا وجود لها في الشجرة عند الالتزام المثبت.

### 6.1 مراجع في src/CMakeLists.txt

يعلن `src/CMakeLists.txt` مصادر نسبية مثل:
- `Core/AtomicConfigurationStore.cpp`
- `Core/Configuration.cpp`
- `Core/ConfigurationSecurity.cpp`
- `Scene/SceneManager.cpp`

لكن شجرة Git لا تحتوي على `src/Core/` أو `src/Scene/`، ولا تحتوي على هذه الملفات تحت `src/`. بعض المسؤوليات المقابلة موجودة ضمن أنظمة Level 1/2/3، ما يرجح أن ملف البناء الخارجي يحمل بقايا مسارات تنفيذ قديمة أو أن ملفات التنفيذ لم تُنقل/تُسجل.

### 6.2 مراجع في CMakeLists.txt الجذري

توجد كذلك مراجع إلى ملفات غير موجودة في الشجرة، ومن أمثلتها:
- `src/TransformSystem.cpp`
- `src/Scene/SceneManager.cpp`
- `src/Core/Logger.cpp`
- `tests/Core/ScenePickingTests.cpp`
- `tests/Core/SceneIntegrationStressTests.cpp`

**الأثر:** هذه ليست ملاحظة شكلية. أي ملف مصدر مدرج مباشرة في هدف CMake ولا يوجد في شجرة Git يمكن أن يمنع توليد مشروع البناء أو بناء الهدف المعني. لم يتم تشغيل CMake في هذا التحقيق، لذلك الحكم هنا هو **تعارض مرجع-إلى-ملف مثبت ساكناً**، وليس تقرير نتيجة تشغيل.

**الإجراء المطلوب:** مطابقة جميع عناصر `add_library` و`add_executable` و`target_sources` مع ملفات Git الموجودة، ثم إزالة المراجع الميتة أو استبدالها بمسارات الملكية الرسمية. لا تنشئ ملفات فارغة لإسكات CMake.

## 7. تصنيف كل ما هو خارج Levels/

| المجموعة | التصنيف | الحكم |
|---|---|---|
| `CMakeLists.txt` و`src/CMakeLists.txt` | بنية بناء | مشروعة كطبقة تنسيق، لكنها حالياً تحمل مراجع ومزج ملكية يحتاجان إلى تنظيف |
| `cmake/GPlatformRuntimeConfig.cmake.in` | حزمة/تصدير CMake | بنية دعم مشروعة إذا كانت تصدّر هدفاً عاماً واحداً بعقد مستقر |
| `vcpkg.json` و`vcpkg-configuration.json` | إدارة اعتماديات | بنية جذرية مشروعة |
| `.gitattributes` و`.gitignore` | إعدادات مستودع | مشروعة |
| `.github/workflows/*` | أتمتة CI | ملفات إعداد، ليست أنظمة Runtime؛ لم يتم تشغيلها |
| `README.md` | هوية المنتج/نظرة عامة | موضع جذري مشروع، بشرط ألا يناقض العقود الفعلية |
| `Config/Profiles/*` | إعدادات تشغيل | ازدواج ملكية مع Level 1 يحتاج حسم مصدر الحقيقة |
| `include/GPlatform/Runtime/*` | واجهات Runtime | تضارب ملكية عالي الخطورة مع Level 6 |
| `include/GPlatform/Scene/*` | واجهات World/Scene | تداخل وظيفي مرتفع مع Level 3 |
| `include/GPlatform/Input/*` | واجهة Input | واجهة مجال خارج مالكها الرسمي؛ يلزم قرار ملكية |
| `include/GPlatform/Project/*` | عقد Asset Reference | واجهة مجال خارج Level 2؛ يلزم تحديد مالك |
| `src/Platform/Windows/WinMain.cpp` | نقطة دخول/Composition Root | تنفيذ فعلي خارج Levels، شديد الاقتران ويستهلك الواجهات الخارجية |
| `tests/Core/*` | اختبارات تكامل/اختبارات قديمة | وجودها خارج Levels ليس خطأ تلقائياً، لكن يجب تصنيفها: اختبارات منتج عامة أم اختبارات لأنظمة محددة؟ |

## 8. ما الذي لا ينبغي نقله إلى Levels؟

ليس الهدف نقل كل ملف إلى `Levels/`. هذه الملفات من الطبيعي أن تبقى في الجذر:

- `CMakeLists.txt` الجذري بوصفه نقطة تركيب للمشروع.
- `vcpkg.json` و`vcpkg-configuration.json`.
- `.gitignore` و`.gitattributes`.
- `.github/workflows/` كتعريفات CI (مع الالتزام بأن المستخدم وحده يشغّلها).
- `README.md` العام.
- قوالب CMake العامة الخاصة بتثبيت/استهلاك الحزمة، إذا لم تحتوِ منطق نظام.

أما ملفات الواجهات والتنفيذ المتخصصة، فيجب أن تكون ملكيتها داخل المستوى المعماري المناسب أو أن تكون طبقة عامة رسمية موثقة بوضوح. لا يجوز أن تكون هناك ملكية خفية في `include/` و`src/` بجانب ملكية معلنة في `Levels/`.

## 9. خطة معالجة جذرية مرتبة بالأولوية

### P0 — تجميد ازدواج الملكية قبل إضافة أنظمة جديدة
1. إعلان `Levels/` مصدر الحقيقة الوحيد للأنظمة المتخصصة.
2. إنشاء جدول ملكية رسمي لكل API وصنف عام خارج Levels.
3. منع إضافة أي تنفيذ جديد إلى `include/GPlatform` أو `src` باستثناء طبقة تركيب التطبيق/التوافق الموثقة.

### P1 — حسم Runtime وWorld/Scene
1. تحديد المالك النهائي لدورة حياة المحرك في Level 6.
2. تحديد ما إذا كان `GameRuntime` سيصبح Facade توافق رقيقاً أم سيُزال بعد ترحيل المستهلكين.
3. نقل/توحيد منطق `FrameExecutionPipeline` مع عقد Runtime الرسمي، دون نسختين من ترتيب الإطار.
4. حسم ملكية `WorldLifecycleManager` و`MultiWorldManager` و`WorldPartitioningSystem` و`WorldRuntimeIsolation` و`WorldTimeManagement` مع أنظمة Level 3.
5. جعل WinMain نقطة تركيب فقط، لا مالكاً لسير العمل أو حالة الأنظمة.

### P1 — إصلاح سلامة CMake
1. إجراء فحص آلي لكل مسار مصدر/اختبار يذكره CMake.
2. حذف المراجع إلى الملفات غير الموجودة أو استبدالها بمسارات الأنظمة الموجودة فعلياً.
3. جعل `src/CMakeLists.txt` يربط أهداف Levels ولا يعيد تجميع مصادرها في مكتبة مركزية إلا عند وجود سبب تقني موثق.
4. فصل أهداف Runtime/Editor/Player/Tests بحيث لا تتسرب واجهات قديمة إلى المستهلكين.

### P2 — إعدادات واختبارات
1. اعتماد ملفات Profiles في Level 1 مصدراً وحيداً أو توثيق أن الجذر هو مالك ملفات التوزيع، مع آلية توليد/نسخ واحدة.
2. تصنيف `tests/Core` إلى اختبارات تكامل عليا أو اختبارات أنظمة، ونقل الاختبارات المتخصصة بجوار النظام المالك عند ملاءمة ذلك.
3. منع اختبار واحد من إعادة تعريف عقد أو سلوك نظام خارج ملكيته.

### P2 — توثيق الحوكمة
1. إضافة خريطة ملكية APIs (API Ownership Map).
2. إضافة قاعدة تحقق تمنع إضافة ملفات تنفيذ لأنظمة داخل `include/` أو `src/` خارج المالك المعماري دون استثناء موثق.
3. إضافة فحص CI للمسارات الميتة وتكرار ملفات الإعدادات وتعارض أسماء الأنظمة.

## 10. مصفوفة القرار النهائية

| المسار الخارجي | القرار المقترح |
|---|---|
| `Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/include/GPlatform/Runtime/Internal/GameRuntime.hpp` | ترحيل/Facade توافق مؤقتة ثم إزالة التنفيذ الموازي |
| `Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/include/GPlatform/Runtime/FrameExecutionPipeline.hpp` | توحيد عقد التنفيذ مع Level 6 |
| `Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/include/GPlatform/Runtime/FixedTimestepLoop.hpp` | تحديد مالكه وربطه بعقد زمن Runtime الرسمي |
| `include/GPlatform/Scene/*.hpp` | مراجعة كل صنف مقابل Level 3 وتحديد مالك واحد |
| `Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/include/GPlatform/Input/InputSystem.hpp` | إعلان مالك رسمي ونقل/توحيد العقد |
| `Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include/GPlatform/Project/AssetReference.hpp` | ربط ملكية AssetReference بـ Level 2 أو Foundation وفق قرار موثق |
| `src/Platform/Windows/WinMain.cpp` | إبقاؤه كنقطة دخول رقيقة بعد تفكيك التركيب |
| `src/CMakeLists.txt` | إبقاؤه فقط إذا كان يركّب أهداف Levels ولا يملك مصادر موازية |
| `tests/Core/*` | تصنيفها ونقل الاختبارات المتخصصة، والإبقاء على اختبارات التكامل العليا |
| `Config/Profiles/*` | توحيد المصدر مع Level 1 أو توليد إحدى النسختين من الأخرى |
| ملفات الجذر وملفات الاعتماديات | إبقاؤها في الجذر |

## 11. النتيجة النهائية

**هل يمتلك GPlatform هوية برمجية ثابتة حالياً؟**

وفق الأدلة في الالتزام المفحوص: **لا، ليس بصورة مكتملة ومنضبطة.**

المستودع يملك خريطة تنظيمية معلنة داخل `Levels/`، لكنه يحتفظ أيضاً بواجهات وتنفيذات خارجها، ويستمر البناء في استهلاكها. كما أن بعض مراجع CMake لا تطابق ملفات موجودة في Git tree. بالتالي لا توجد حتى الآن حدود ملكية نظيفة يمكن من خلالها القول إن كل نظام له مالك واحد ومصدر حقيقة واحد.

**أقوى دليلين حاسمين:**
1. `Levels/Level_6_Game_Runtime_and_Execution/RuntimeExecution/include/GPlatform/Runtime/Internal/GameRuntime.hpp` وواجهات `include/GPlatform/Scene/` تحتوي منطقاً فعلياً خارج مستويات الملكية، بينما Level 6 وLevel 3 يعلنان مسؤوليات مقابلة داخل المسار الرسمي.
2. `CMakeLists.txt` يستدعي `add_subdirectory(src)`، و`src/CMakeLists.txt` ينشئ `GPlatformRuntime` من مصادر خارج Levels ومصادر مأخوذة من مستويات متعددة. أي أن البنية الخارجية متصلة بمسار بناء المنتج.

**القرار الهندسي:** لا ينبغي إضافة أنظمة جديدة قبل اعتماد خريطة ملكية واحدة، وإزالة/تحويل التنفيذات الموازية، وتصحيح مراجع البناء. يجب أن تكون `Levels/` مالك الأنظمة، بينما يقتصر الجذر على إدارة المستودع والبناء والتبعيات ونقطة تركيب التطبيق والاختبارات العابرة للمستويات.

---

## 12. سجل حدود هذا التقرير

- لا يصدر هذا التقرير حكماً قانونياً أو ادعاءً بأن جهة إنفاذ قانون راجعت المستودع؛ تسمية FBI.MD هي اسم ملف/أسلوب تدقيق جنائي هندسي فقط.
- لا يصف كل ملف خارج Levels بأنه تكرار؛ فهناك ملفات جذرية مشروعة.
- لا يدّعي أن كل واجهة خارجية لها نسخة مطابقة داخل Levels؛ تم التفريق بين التداخل الوظيفي والازدواج المثبت.
- لم تُشغّل اختبارات أو CMake أو Workflows.
- النتيجة مرتبطة بالالتزام `47ed002e9d73c6f0f535074f0ff1e228566812ef`؛ أي تغيير لاحق في `main` يتطلب إعادة الفحص.

---

## ملحق حسم الملكية — 2026-12-21

**هذا الملحق هو المرجع الأحدث لملكية العقود.** المقاطع أعلاه التي تتحدث عن واجهات جذرية تحت `include/GPlatform/` أو تصف تعارض الملكية قبل هذا التاريخ هي أدلة تاريخية على حالة سابقة، وليست وصفاً للشجرة الحالية أو قرارات ملكية نافذة.

تم اعتماد العقد المعياري في `Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md`، وتحديث READMEs للأنظمة والمستويات المالكة. الخلاصة التنفيذية:

- **Level 6** هو المالك الوحيد لـ EngineRuntime ودورة تنفيذ اللعبة. `Engine::EngineRuntime` يملك دورة حياة الأنظمة؛ `GameRuntime` هو واجهة مضيف اللعبة؛ `GameSessionController` يملك جلسة لعب معزولة؛ `FrameExecutionPipeline` يملك ترتيب مراحل الإطار. هذه مسؤوليات متتابعة ومختلفة وليست أربع واجهات لنفس العقد.
- **Level 3** هو المالك الوحيد لعقود World وScene. يملك ECSWorld نموذج World، ويملك SceneManager تنسيق Scene؛ لا ينقل امتلاك نسخة تشغيلية من Scene إلى Level 6 ملكية نوع Scene أو World.
- **Level 2 AssetRegistry** هو المالك الوحيد لـ `AssetReference` و`AssetType` و`ProjectId` و`RegistryNamespace`. AssetReferenceResolution مستهلك لهذه الأنواع ومالك لخوارزمية الحل وإعادة الربط فقط.
- **Level 6 RuntimeExecution** هو المالك الوحيد لـ `InputSystem` وحالة الإدخال وربط الأفعال. مضيف المنصة يملك نافذة النظام ورسائلها ويرسل الأحداث إلى هذا العقد.
- أزيلت النسخ السبعة المتطابقة من واجهات/مصادر TaskGraph وRealTimeTaskScheduler وThreadPool من Level 1 JobSystem؛ النسخ الوحيدة المتبقية ضمن Level 6 EngineRuntime/StandaloneEngine. Level 1 JobSystem يبقى مالك GPlatformJobSystem وRuntimeTaskCoordinator.
- أزيلت إحالة Level 1 Foundation إلى مجلد CoreEngineRuntime غير الموجود، وأزيل اسم الهدف الخاطئ `GPlatform::Level1::CoreEngineRuntime`. جرى ربط CoreEngineRuntime بمكتبة Engine support المملوكة لـ Level 6 وإضافتهما إلى بناء الجذر بالترتيب الصحيح.
- نُقلت وحدة تنفيذ `Engine::RuntimeObservability` من شجرة RuntimeDiagnostics إلى `EngineRuntime/CoreEngineRuntime/Observability/` حيث يملكها عقد EngineRuntime ويُبنى مصدرها ضمن هدفه.

لا تُستخدم الأقسام التاريخية أعلاه لإعادة إنشاء واجهات جذرية أو نسخ موازية. عند أي تعارض، يُقدّم عقد الملكية الجديد وREADME النظام المالك.

### تحديث تنفيذ نقل الواجهات — الحالة الحالية على main

تمت مطابقة الشجرة الحالية بعد قرارات الملكية، والنتيجة أن عقود Runtime وWorld/Scene وAssetReference وInputSystem موجودة بالفعل في مسارات المالكين المعتمدين، لذلك لم تُنشأ نسخ جديدة ولم يُجرَ نقل صوري لملفات موجودة في مواقعها الصحيحة:

- Level 6: `RuntimeExecution` يملك `GameRuntime` و`FrameExecutionPipeline` و`FixedTimestepLoop` و`InputSystem`؛ و`GameSessionController` و`EngineRuntime/CoreEngineRuntime` يملكان عقودهما المنفصلة.
- Level 3: `ECSWorld` يملك `World.hpp`، و`SceneManager` يملك `Scene.hpp`، وتعيش إدارة العوالم في `WorldRuntimeManagement`.
- Level 2: `AssetRegistry` يملك `AssetReference.hpp`، ويستهلكه `AssetReferenceResolution` دون إعادة تعريفه.
- لا توجد ملفات ترويسة C/C++ متتبعة خارج `Levels/` في شجرة Git الحالية، ولا توجد شجرة جذرية `include/`.
- أزيلت 67 إحالة CMake في الجذر إلى `${PROJECT_SOURCE_DIR}/include`، وأزيلت إحالات مماثلة من `Level_5.../RuntimeRenderer/CMakeLists.txt` بما فيها هدف `GPlatformPlayer`. تستمد الأهداف الآن واجهاتها من مسارات المالكين أو من أهداف تعتمد عليها.
- أضيف `cmake/VerifyDomainPublicInterfaceOwnership.cmake` وربط باختبار CTest `GPlatform.DomainPublicInterfaceOwnership` للتحقق من وجود العقود في مواضعها، وعدم وجود ترويسات خارج Levels، وعدم استهلاك مسار الجذر القديم من ملفات البناء.

هذا التحديث لا يغيّر حقيقة أن الأقسام السابقة توثق لقطة تاريخية عند الالتزام المذكور في صدر التقرير؛ بل يثبت ما تغيّر بعد تلك اللقطة. لم يُشغّل CMake Configure/Build/CTest في بيئة المستودع خلال هذا التحديث، ولم يتم تشغيل أي GitHub Actions أو Workflow.

