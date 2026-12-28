# GPlatform CMake Audit

**تاريخ التدقيق الأصلي:** 2026-12-21  
**المستودع:** https://github.com/melissaslimane2020/GPlatform  
**الفرع:** main  
**HEAD في التدقيق الأصلي:** 6fa59ab715a88e95e02c033391d992ab58adddfd  
**Tree SHA الأصلي:** 684e9d41627f36e30715fa51f74d3ee3e48e8caa  
**إعادة التحقق:** 2026-12-22  
**HEAD المعاد فحصه:** 1300e95cb2bfed3289a05e165d089f6c7016f79a

> هذا تدقيق ساكن لملفات المصدر والبناء الموجودة في Git. لا يدّعي نجاح configure أو build أو install أو CTest أو بناء Android فعلي. هذه النتائج تحتاج تشغيلًا بأدوات البناء والمنصات المدعومة.

> **تنبيه حالة مهم:** الأرقام وقائمة المشاكل وخطة الإصلاح في الأقسام 1–14 تصف snapshot تاريخيًا عند HEAD الأصلي أعلاه. تمت إعادة فحص الحالة على HEAD المعاد فحصه في 2026-12-22؛ راجع القسم 15 قبل اعتبار أي صف من الجداول مشكلة حالية. لم يُنفّذ بناء Windows/MSVC أو Android NDK فعلي ضمن هذه الإعادة.

## 1. الملخص التنفيذي

يمتلك GPlatform منظومة CMake كبيرة نسبيًا وليست مجرد ملف بناء مركزي صغير. في شجرة Git الحالية غير المبتورة توجد **134 وثيقة/ملفًا متعلقًا بإعداد البناء**:

| النوع | العدد |
|---|---:|
| CMakeLists.txt | 109 |
| ملفات .cmake | 11 |
| قوالب .cmake.in | 12 |
| vcpkg.json وvcpkg-configuration.json | 2 |
| **الإجمالي** | **134** |

الشجرة الكاملة تضم 2,216 مدخلًا، منها 1,411 ملفًا متتبعًا. ملف CMake الرئيسي يبلغ 933 سطرًا ويحتوي على 44 استدعاء add_subdirectory، و59 تعريف add_executable، و4 تعريفات add_library، و63 تسجيل add_test، و6 استدعاءات enable_testing، و10 تعريفات option. هذه أرقام الملف الجذري وحده، ولا تمثل مجموع أهداف واختبارات المستودع.

**الموجود فعليًا:**
- CMake 3.25 كحد أدنى في نقطة الدخول الرئيسية وC++20 كعقد لغوي.
- منع البناء داخل مجلد المصدر.
- مدقق آلي لبنية المستودع وملكية الأنظمة يُشغّل أثناء configure.
- vcpkg manifest mode مع baseline مثبت.
- مسارات منفصلة لبناء Windows وAndroid native وAudio-only.
- أهداف STATIC وOBJECT وINTERFACE، وتطبيقات واختبارات.
- أنظمة install/export وملفات package config.
- اختبارات CTest واختبارات Python لعقود Android exporter.
- ملكية CMake محلية لعدد كبير من الأنظمة تحت Levels.

**المشاكل الأهم:**
1. مدقق بنية المستودع يرفض مسارات include القديمة، لكن ثلاثة ملفات CMake ما زالت تشير إلى مسار PROJECT_SOURCE_DIR/include. هذا تناقض مباشر مع فحص يُنفّذ قبل إنشاء أهداف المنتج.
2. الهدف GPlatformWorldResourceOwnershipTests معرّف في CMake الجذري ومرة أخرى في CMake الخاص بـ MemoryResources. عند تفعيل الاختبارات ينتج تعريف مكرر للهدف.
3. واجهة GPlatformRuntime العامة ترتبط بأهداف لا يظهر أنها ضمن export set الخاص بالحزمة، ومنها GPlatformDependencyExtraction وGPlatformCommandScheduling.
4. ملف GPlatformRuntimeConfig.cmake.in لا يستدعي find_dependency لـ nlohmann_json رغم أن LocalizationRuntime يربطه PUBLIC.
5. سياسة MSVC runtime تُضبط بعد إضافة CommandHistoryStore، أي بعد إنشاء هدف مبكر قد لا يرث نفس إعداد CRT الذي ترثه الأهداف اللاحقة.
6. خيارات الاختبار متفرقة ومكررة، وبعض الأنظمة تفعّل اختبارات افتراضيًا حتى لو كان خيار الاختبارات العام OFF.
7. الملف الجذري ما زال يعرّف عشرات أهداف الاختبار الخاصة بالأنظمة، ما يضعف ملكية CMake المحلية.
8. مخطط Android native لا يضيف LocalizationRuntime حاليًا.

**الخلاصة:** البنية الأساسية موجودة، لكن هناك تناقضات فعلية في مسارات include وملكية الاختبارات وإغلاق تبعيات الحزمة. الأولوية ليست إعادة كتابة CMake، بل إصلاح هذه التناقضات ثم إثبات configure/build/package consumption.

## 2. ما هو CMake وما دوره في GPlatform؟

CMake نظام لوصف وبناء المشاريع. لا يقوم عادة بترجمة C++ بنفسه، بل يقرأ ملفات البناء، ويحل خيارات المشروع والتبعيات، وينشئ graph للأهداف والعلاقات بينها، ثم يولّد ملفات بناء لمولّد مثل Visual Studio أو Ninja أو Make.

يؤدي CMake في GPlatform ست وظائف:
1. **اختيار المنصة:** Windows Studio/Player، Android NDK native، أو Audio-only.
2. **حل التبعيات:** مكتبات vcpkg ومكتبات نظام Windows وAndroid.
3. **تكوين الأهداف:** مكتبات static/object/interface، تطبيقات، واختبارات.
4. **فرض الملكية:** التأكد من أن ملفات الأنظمة والواجهات العامة تبقى تحت Level المالك.
5. **الاختبارات:** تسجيل الاختبارات عبر CTest، بما فيها اختبارات C++ وPython واختبارات الحزم.
6. **التثبيت والتوزيع:** تثبيت المكتبات والرؤوس العامة وإنشاء ملفات CMake package/export.

### 2.1 المفاهيم المستخدمة

| المفهوم | وظيفته | استخدامه |
|---|---|---|
| cmake_minimum_required | الحد الأدنى وسياسات CMake | الجذر يطلب 3.25 |
| project | تعريف المشروع واللغات والإصدار | GPlatform 0.1.0 |
| option | خيار cache من نوع Boolean | أوضاع البناء والاختبارات |
| set CACHE | إعداد قابل للتخصيص | sanitizer وإعدادات Android |
| add_subdirectory | إدخال نظام فرعي إلى graph | تجميع الأنظمة |
| add_library | إنشاء مكتبة | STATIC وOBJECT وINTERFACE |
| add_executable | إنشاء تطبيق أو اختبار | Studio وCooker والاختبارات |
| target_include_directories | تحديد مسارات الرؤوس | BUILD_INTERFACE وINSTALL_INTERFACE |
| target_link_libraries | تعريف تبعيات الأهداف | PUBLIC وPRIVATE وINTERFACE |
| target_compile_features | إعلان ميزات اللغة | C++20 |
| add_test وenable_testing | تفعيل وتسجيل اختبارات CTest | الجذر والأنظمة |
| install وinstall(EXPORT) | تثبيت المنتجات وتصدير الأهداف | Runtime والحزم |
| find_package | اكتشاف حزمة خارجية | Assimp وThreads وnlohmann-json وPython |
| execute_process | تنفيذ عملية أثناء configure | تشغيل VerifyRepositoryLayout |
| file وstring(JSON) | قراءة ملفات وفحص JSON | Android toolchain lock |

الهدف Target هو الوحدة الأساسية في CMake. ينبغي أن يمتلك الهدف مصادره ومسارات include وتعريفات الترجمة وتبعيات الربط وسياسة التثبيت الخاصة به. لذلك من الأفضل أن يعرّف كل نظام هدفه واختباراته داخل CMake الخاص به، لا أن يعتمد على الملف الجذري لمعرفة تفاصيله الداخلية.

## 3. جرد ملفات CMake

### 3.1 إحصاء الشجرة الحالية

| العنصر | العدد |
|---|---:|
| عناصر Git في الشجرة recursive | 2,216 |
| الملفات المتتبعة | 1,411 |
| CMakeLists.txt | 109 |
| ملفات .cmake | 11 |
| قوالب .cmake.in | 12 |
| ملفات vcpkg | 2 |
| ملفات CMake/build metadata | **134** |
| أسطر CMakeLists.txt الجذري | **933** |
| add_subdirectory في الجذر | 44 |
| add_executable في الجذر | 59 |
| add_library في الجذر | 4 |
| add_test في الجذر | 63 |
| enable_testing في الجذر | 6 |
| option في الجذر | 10 |

### 3.2 الملفات المحورية

| المسار | المسؤولية |
|---|---|
| CMakeLists.txt | نقطة الدخول وخيارات المنصة والتجميع العام |
| cmake/VerifyRepositoryLayout.cmake | فحص allowlist وبنية Levels والمسارات القديمة |
| cmake/VerifyDomainPublicInterfaceOwnership.cmake | فحص ملكية الواجهات العامة وملفات استضافة Studio |
| cmake/VerifyTestOwnership.cmake | فحوص جزئية لملكية الاختبارات |
| cmake/GPlatformRuntimeConfig.cmake.in | إعداد حزمة GPlatformRuntime عند التثبيت |
| vcpkg.json | تعريف التبعيات |
| vcpkg-configuration.json | تثبيت baseline لمستودع vcpkg |
| Levels/Level_6_Game_Runtime_and_Execution/RuntimeBuild/CMakeLists.txt | تجميع Runtime وربط الأنظمة وتثبيت الحزمة |
| Levels/Level_2_Project_Asset_Content_Management/AssetCooking/CMakeLists.txt | Cooker واختبارات Android exporter وتثبيت أدوات التصدير |
| Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/BuildSystem/CMake/GPlatformAndroidNative/CMakeLists.txt | مخطط Android NDK native |
| Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Templates/AndroidApplicationTemplate/app/src/main/cpp/CMakeLists.txt | المكتبة native للمشروع Android المولّد |
| Levels/Level_6_Game_Runtime_and_Execution/LocalizationRuntime/CMakeLists.txt | هدف Localization Runtime |
| Levels/Level_10_Studio_Interface_and_User_Experience/LocalizationEditor/CMakeLists.txt | عقد مراجعة الترجمات داخل Studio |

### 3.3 كيف يتكون graph البناء؟

هناك ثلاث طبقات رئيسية:
- **Root coordinator:** يختار المنصة والأوضاع ويربط الأجزاء العليا.
- **Level aggregators:** مثل Level 1 Foundation وLevel 7 Audio، وتجمع الأنظمة التابعة لها.
- **System CMake:** يعرّف الهدف ومصادره واختباراته وتبعياته.

وجود CMakeLists داخل مجلد نظام لا يعني تلقائيًا أن النظام يدخل في البناء الرئيسي. يجب تتبع add_subdirectory المباشر وغير المباشر. كذلك لا يكفي عد استدعاءات الجذر لمعرفة graph كامل.

## 4. تحليل CMakeLists.txt الجذري

### 4.1 تسلسل التهيئة

الملف الجذري ينفذ تقريبًا التسلسل التالي:
1. يطلب CMake 3.25.
2. يقرأ GPLATFORM_ANDROID_NATIVE_BUILD قبل project، ويضبط Android STL على c++_shared.
3. يفعّل CMP0091 لاختيار MSVC runtime الحديث.
4. يعرّف المشروع GPlatform بإصدار 0.1.0 ولغة C++.
5. يمنع in-source build.
6. يشغّل VerifyRepositoryLayout.cmake عبر execute_process.
7. إذا كان Android native mode مفعّلًا، يتحقق من ANDROID، يضيف مخطط Android، ثم ينفذ return.
8. يضيف CommandHistoryStore مبكرًا.
9. يحدد C++20.
10. يعرّف خيارات البناء والاختبارات.
11. يفرض 64-bit toolchain.
12. يعالج Audio-only mode ويخرج مبكرًا.
13. يرفض بناء التطبيق الرئيسي خارج Windows.
14. يحدد MSVC runtime وsanitizer.
15. يضيف أنظمة Foundation وAudio وEngineRuntime وScenes وRendering وAssets وStudio وCommands.
16. يربط أهداف الأنظمة في GPlatformRuntime.
17. يعرّف مجموعة كبيرة من اختبارات الأنظمة في الجذر.

### 4.2 أوضاع البناء

| الوضع | الخيار | السلوك المعلن | الملاحظة |
|---|---|---|---|
| Windows desktop | الافتراضي | Studio/Player وRuntime والأدوات | يحتاج Windows وMSVC |
| Android native | GPLATFORM_ANDROID_NATIVE_BUILD=ON | يبني مخطط native فقط ويخرج قبل أهداف Windows | يتطلب NDK الرسمي والإصدارات المقفلة |
| Audio-only | GPLATFORM_AUDIO_ONLY_BUILD=ON | يبني مكتبة Level 7 دون Studio/Renderer/Runtime الرئيسي | يستخدم وجهات تثبيت ثابتة |
| اختبارات GPlatform | GPLATFORM_BUILD_TESTS=ON | يفعّل اختبارات الجذر والأنظمة | توجد أهداف مكررة وخيارات مستقلة |
| Engine tests | ENGINE_BUILD_TESTS | يفعّل اختبارات EngineRuntime | خيار منفصل |
| Engine examples | ENGINE_BUILD_EXAMPLES | يبني أمثلة المحرك | مستقل عن التطبيق |
| Address sanitizer | GPLATFORM_SANITIZER=ADDRESS | يضيف MSVC ASan إلى قائمة أهداف | القائمة يدوية وقد لا تشمل أهدافًا جديدة |
| Warnings as errors | GPLATFORM_ENABLE_WARNINGS_AS_ERRORS=ON | يضيف /WX إلى أهداف محددة | غير موحد لكل الأهداف |
| Stress tests | GPLATFORM_BUILD_STRESS_TESTS | خيار معلن | استخدامه ليس موحدًا في graph الاختبارات |

### 4.3 سياسة المنصات

المشروع ليس حاليًا محرك Desktop متعدد المنصات. لديه واجهات بناء مختلفة:
- Windows Studio/Player.
- Android native game modules.
- Audio-only مستقل.
- بعض المكتبات التي يمكن بناؤها standalone ضمن قيودها الخاصة.

هذا التقسيم مقبول معماريًا، لكن يجب توثيقه عبر CMakePresets واضحة واختبارات تهيئة لكل وضع.

### 4.4 تضخم مسؤوليات الجذر

وجود 59 executable و63 add_test في الملف الجذري يعني أن الجذر ما زال يعرف تفاصيل اختبارات أنظمة كثيرة. هذا لا يعني بالضرورة تكرار ملفات المصدر، لكنه يمثل تسربًا لملكية build metadata.

ينبغي أن يحتفظ الجذر بخيارات المنصة العامة والسياسات وفحوص المستودع وتجميع المنتجات العليا واختبارات التكامل الحقيقية. وينبغي أن يمتلك كل نظام هدف تنفيذه واختباراته وتسجيل CTest وlabels وtimeouts والتبعيات المباشرة وقواعد التثبيت.

## 5. تحليل مستويات المشروع

### 5.1 Level 1: Foundation

الـ aggregator ينشئ هدف interface للتجميع، ثم يضيف JobSystem وEventBus وMemoryResources وConfiguration وLoggingDiagnostics وTracingProfiling وDependencyGraph.

**نقاط جيدة:**
- لكل نظام CMake خاص به.
- JobSystem يكتشف Threads ويعلن C++20.
- Configuration يملك package config وexport وversion file واختبارات.
- MemoryResources يملك حزمة EngineMemory مستقلة وخيارات sanitizer.
- DependencyGraph/Subsystems يفصل Core عن Lifecycle ويملك tests وexamples وinstall/export.

**مشاكل:**
- GPLATFORM_SUBSYSTEMS_BUILD_TESTS افتراضيًا ON، بشكل مستقل عن GPLATFORM_BUILD_TESTS.
- أسماء الأهداف وEXPORT_NAME ليست موحدة.
- GPlatformWorldResourceOwnershipTests معرّف في الجذر ومرة أخرى داخل MemoryResources.
- GPLATFORM_MEMORY_SANITIZER منفصل عن GPLATFORM_SANITIZER وقد ينتج عنهما سياسات مختلفة.

### 5.2 Level 2: Project and Asset Content Management

الأنظمة ذات ملفات CMake تشمل AssetCooking وAssetImportPipeline وAssetReferenceResolution وAssetRegistry وAsyncMediaProcessing وDependencyExtraction وMediaMetadataExtraction وProjectManagement وResourceManagementPipeline.

AssetCooking مسؤول عن Cooker وملفات exporter واختبارات Python وتثبيت أدوات التصدير والـ schemas وtoolchain locks.

**نقاط جيدة:**
- اختبارات Python تسجل عند توفر Python 3.10+.
- توجد اختبارات عقود لمصدّر Android.
- ملفات schemas وtoolchain lock مثبتة ضمن التثبيت.
- DependencyExtraction وAssetImportPipeline يكتشفان Assimp وnlohmann-json.

**مشاكل:**
- اختبار Python لا يثبت أن NDK native target أو Gradle أو APK/AAB يعمل.
- Android native graph لا يضيف LocalizationRuntime.
- RuntimeBuild ينسق عددًا من أهداف Level 2.
- بعض مكتبات Level 2 مرتبطة PUBLIC بالـ Runtime دون ظهور قواعد export/install مقابلة لها.

### 5.3 Level 3: 3D World and Scenes

توجد وحدات ECSWorld وScene/World Persistence وStreaming وSynchronization وScene Transition وTransactional Save وScheduler.

الجذر وRuntimeBuild كلاهما يشاركان في تجميع أجزاء Level 3. يجب أن تحمل target dependencies العلاقة الفعلية، لا أن يعتمد النظام على ترتيب add_subdirectory فقط.

المطلوب:
- كل نظام يعلن تبعياته المباشرة.
- الاختبارات داخل مالك النظام، عدا اختبارات التكامل الصريحة.
- كل public header يخرج عبر target interface واحد.
- تجنب ربط Runtime بكل شيء دون تمييز بين public وprivate.

### 5.4 Level 4: 3D Content Creation and Editing

تشمل ملفات CMake: MeshEditing وGeometryCore وPrimitiveFactory وMeshSerialization وMeshOperations وGeometryUndoRedo.

الجذر يضيف الأنظمة بترتيب محدد، لكن يجب أن تكون dependencies في target_link_libraries هي مصدر الحقيقة. ترتيب إضافة المجلدات ليس بديلًا عن إعلان التبعية.

### 5.5 Level 5: Rendering

الأنظمة: Direct3D11RenderCore وDirect3D12Backend وModelRendering وRenderQuality وRuntimeRenderer وViewport3D وVulkanBackend.

**نقاط جيدة:**
- D3D11 وD3D12 منفصلان.
- توجد اختبارات renderer.
- Android Vulkan target يضبط page-size linker alignment على 16 KiB.
- توجد إمكانية Android trace instrumentation.
- Android renderer منفصل عن Windows host.

**مشاكل:**
- Direct3D12Backend يحتوي على مسار PROJECT_SOURCE_DIR/include المحظور.
- إعدادات التحذيرات وcompile flags متكررة.
- VulkanBackend يستدعي project وinclude(CTest) من داخل مخطط Android الأب، ويجب التحقق من ذلك داخل configure حقيقي.
- لا توجد CMakePresets.json في الشجرة الحالية.

### 5.6 Level 6: Runtime and Execution

تشمل RuntimeBuild وRuntimeExecution وRuntimeDiagnostics وRuntimePluginArchitecture وEngineRuntime وAndroidGameRuntime وLocalizationRuntime.

RuntimeBuild ينشئ GPlatformRuntime، ويعرّف gplatform_configure_runtime_object، ويضيف أنظمة من Levels 2 و3 و5 و8 و10 و11، ثم يجمع public includes وlink dependencies وinstall/export.

**نقاط جيدة:**
- Runtime مكتبة قابلة للتثبيت.
- بعض الأنظمة تستخدم object libraries وتضيف نواتجها إلى Runtime.
- EngineRuntime لديه support package وCoreEngineRuntime.
- AndroidGameRuntime لا يدعي وجود shared runtime كامل غير منفذ.
- LocalizationRuntime منفصل ومربوط بالـ Runtime.

**مشاكل:**
- RuntimeBuild أصبح مجمّعًا مركزيًا كبيرًا.
- بعض public dependencies لا تظهر ضمن export set.
- Runtime package config لا يكتشف nlohmann-json.
- LocalizationRuntime وLocalizationEditor لا يحددان EXPORT_NAME مطابقًا لأسماء alias.
- LocalizationRuntime غير موجود في Android native graph.
- قوائم public includes وinstall headers يدوية ويمكن أن تنحرف عن واجهات الأنظمة.

### 5.7 Level 7: Audio

يضيف AudioAutomation وAudioDSP وVoiceManagement وAudioDeviceRecovery وAudioQualityDiagnostics وEngine وWorkstation اختياريًا.

Workstation مستبعد في Audio-only. لكن فرع Audio-only في الجذر يستخدم وجهات ثابتة lib وinclude بدل GNUInstallDirs، وهذا يقلل قابلية النقل واتساق install prefix.

### 5.8 Level 8: Video Editing

تشمل AudioVideoSynchronization وColorCorrection وColorGrading وKeyframesAndTemporalAutomation وMediaFoundationDecoder وTimelineClips وTimelineOfflineRenderer وTimelinePlaybackRuntime وVideoComposition.

بعضها يضاف من الجذر وبعضها من RuntimeBuild. هذا التوزيع يجعل معرفة مسار التجميع الكامل أصعب، ويحتاج إلى خريطة ملكية وتبعيات موحدة.

### 5.9 Level 9: Screen Recording

لديه Level CMake entry ووحدات FrameTiming وMP4Validation. يجب أن توثق حدود المنصة والاختبارات مثل بقية المستويات.

### 5.10 Levels 10 و11

Level 10 يشمل ApplicationComposition وAudioEditorWindow وContentBrowser وEditorUI وLocalizationEditor وSceneChangeHistory وTheme systems وWindowsEditorHost وWorldEditorWindow.

WindowsEditorHost ينشئ تطبيق Studio ويضيف EditorUI وApplicationComposition. EditorUI مكتبة static وترتبط الآن بـ LocalizationEditor.

Level 11 يشمل CommandDependencyGraph وCommandHistoryStore وCommandPermissionSystem وCommandScheduling وConditionalCommandExecution وEntityTargetResolution وTransactionalCommandExecution.

**مشاكل:**
- EditorUI وCommandScheduling ما زالا يستخدمان مسار include الجذري المحظور.
- CommandScheduling يكرر المسار في include directories واختباره.
- CommandHistoryStore يضاف قبل تهيئة MSVC runtime العامة.
- الجذر وRuntimeBuild كلاهما يشاركان في إضافة وحدات Level 11، ويجب تحديد مسار تجميع موحد.

## 6. التبعيات وإدارة toolchains

### 6.1 vcpkg

vcpkg.json يعلن Assimp وminiaudio وstb وnlohmann-json وOpenSSL.

vcpkg-configuration.json يستخدم builtin registry مع baseline:

**db20020a4860fff83f4345c0f67f24eba553b7d7**

هذه نقطة جيدة لأنها تثبت نسخة registry بدل ترك حل التبعيات عائمًا.

### 6.2 آليات اكتشاف التبعيات

الأنماط الموجودة:
- find_package(Threads REQUIRED)
- find_package(assimp CONFIG REQUIRED)
- find_package(nlohmann_json CONFIG REQUIRED)
- find_package(Python3 3.10 COMPONENTS Interpreter QUIET)
- find_path لـ stb_image.h
- find_library لمكتبات Android Vulkan وAndroid وEGL وGLESv3

يفضل استخدام imported targets بدل include/library paths الخام لأنها تحمل معلومات include والتعريفات والتبعيات العابرة.

### 6.3 مشاكل التبعيات

- GPlatformRuntimeConfig لا يستدعي find_dependency(nlohmann_json CONFIG REQUIRED)، رغم أن LocalizationRuntime يعلن التبعية PUBLIC.
- Assimp يتم اكتشافه في أكثر من وحدة. هذا ليس خطأ بذاته، لكن يجب توحيد target الذي يتم الربط به.
- بعض المكتبات النظامية تستخدم أسماء ربط خام. هذا طبيعي لمكتبات Windows SDK، لكن يجب حصرها داخل وحدات المنصة.
- لا توجد features واضحة في vcpkg manifest لتفريق Audio-only وAndroid native وWindows editor.
- baseline يثبت registry، لكن ينبغي حفظ قائمة الإصدارات الفعلية التي تم حلها ضمن أدلة build/release.

## 7. Android CMake

### 7.1 مدخل Android

يتم اختيار Android native قبل فحوص Windows. يضيف الجذر:

**Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/BuildSystem/CMake/GPlatformAndroidNative**

ثم ينفذ return كي لا يدخل Windows Studio في graph الخاص بـ NDK.

### 7.2 فحوص native graph

ملف Android native يتحقق من:
- ANDROID مفعّل.
- CMAKE_ANDROID_NDK موجود.
- toolchain النشط هو الرسمي من NDK.
- ANDROID_STL وCMAKE_ANDROID_STL_TYPE يساويان c++_shared.
- إصدار NDK يطابق lock.
- إصدار CMake يطابق lock.
- compiler هو NDK Clang.
- ABI ضمن arm64-v8a أو x86_64.
- POSITION_INDEPENDENT_CODE مفعّل قبل إنشاء المكتبات الثابتة.

ثم يضيف JobSystem وAudio وVulkanBackend وAndroidGameRuntime، وينشئ Android AssetProvider وواجهة GPlatformAndroidNative.

هذه عقدة بناء حقيقية ومحددة، وليست مجرد فحص لوجود Android SDK.

### 7.3 مشروع Android المولّد

CMake الخاص بالتطبيق المولّد:
- يفرض NDK toolchain.
- يكتشف GameActivity Prefab وGPlatformConfiguration.
- ينشئ gplatform_android_game كمكتبة SHARED.
- يربط GameActivity وConfiguration وandroid وlog.

هذا مشروع consumer منفصل عن native graph الخاص بالمحرك. يجب اختبار أن exporter يمرر الحزم والأهداف وABI وإصدارات toolchain المطلوبة إليه.

### 7.4 فجوات Android

- LocalizationRuntime غير مضاف إلى GPlatformAndroidNative.
- native graph لا يمثل engine runtime shared library مكتملة، وملفه نفسه يوضح أن adapter جلسة المحرك لم يكتمل.
- Android build يتطلب CMake/NDK بإصدارات مقفلة، بينما الحد الأدنى للجذر 3.25. يجب أن يضمن exporter اختيار النسخة الخاصة بـ Android.
- اختبارات Python لا تثبت نجاح Gradle أو NDK أو APK/AAB أو جهاز فعلي.
- يجب بناء ABIين المدعومين بالإصدارات المقفلة.
- مطلوب اختبار package-consumer يثبت أن مشروع Android المولّد يستطيع حل كل imported targets والمكتبات native.

## 8. الاختبارات وCTest

### 8.1 الموجود

الجذر يسجل 63 اختبارًا مباشرة، وتضيف ملفات الأنظمة اختبارات أخرى. أمثلة:
- JobSystem unit/integration/concurrency.
- MemoryResources unit/integration/recovery/security.
- DependencyGraph وSubsystems.
- Configuration وinstalled-package consumer.
- Android exporter Python contracts.
- Android shader/toolchain/symbols/build/diagnostics contracts.
- D3D11/D3D12 renderer.
- Localization runtime وStudio review.
- EngineRuntime lifecycle وplugin وconcurrency وstress وrecovery.

توجد كذلك مشاريع package-consumer وسكربتات CMake. وهذه مهمة لأن نجاح بناء المكتبة داخل المستودع لا يثبت أن المستهلك يستطيع استخدامها بعد التثبيت.

### 8.2 تشتت خيارات الاختبار

الجذر يعرّف GPLATFORM_BUILD_TESTS مرتين، ويستدعي enable_testing ست مرات. التكرار لا ينشئ سياسة اختبار مستقلة، لكنه يجعل التحكم في الاختبارات غير واضح.

هناك أيضًا ENGINE_BUILD_TESTS وGPLATFORM_AUDIO_BUILD_TESTS وGPLATFORM_CONFIGURATION_BUILD_TESTS وGPLATFORM_SUBSYSTEMS_BUILD_TESTS وBUILD_TESTING وخيارات tests/fuzzers/benchmarks/examples خاصة بالأنظمة.

بعض خيارات الأنظمة تبدأ ON افتراضيًا، ومنها GPLATFORM_SUBSYSTEMS_BUILD_TESTS. لذلك GPLATFORM_BUILD_TESTS=OFF لا يضمن أن كل الاختبارات غير مبنية.

### 8.3 تكرار هدف اختبار

الهدف **GPlatformWorldResourceOwnershipTests** موجود في:
- CMakeLists.txt الجذري.
- Levels/Level_1_Foundation/MemoryResources/CMakeLists.txt.

كلا التعريفين مشروط بخيار الاختبارات العام. كما أن تعريف MemoryResources مشروط بوجود ملفات تكامل Level 3 وEventBus الموجودة في الشجرة المدققة. هذا تكرار هدف مؤكد من المصدر.

المعالجة الأفضل: يبقى الاختبار مع MemoryResources لأنه مصدره تحت ذلك النظام، وتُنشأ اختبارات تكامل منفصلة فقط إذا كان هناك سيناريو عابر للأنظمة يستحق مالكًا مستقلًا.

### 8.4 حدود VerifyTestOwnership

السكريبت الحالي يتحقق من:
- عدم وجود tests/Core في جذر المستودع.
- عدم وجود إشارات CMake إلى tests/Core.
- عدم تكرار token لمصدر C++ داخل CMake الجذري.

لكنه لا يثبت أن كل test target يعلن داخل مالك النظام، ولا عدم تكرار أسماء targets بين CMake files المتداخلة، ولا أن كل مصدر C++ يُبنى مرة واحدة عبر كل graph. اسم TestOwnershipContracts يوحي بضمان أوسع من الفحوص الموجودة حاليًا.

## 9. التثبيت والتصدير Packaging

### 9.1 الموجود

توجد حزم أو قواعد package للأنظمة التالية:
- GPlatformRuntime
- GPlatformConfiguration
- EngineMemory
- GPlatformSubsystems
- DependencyGraph-related package metadata
- EngineRuntime
- أنظمة أخرى ذات install/export محلي

النمط السليم عمومًا: تعريف target، تحديد BUILD/INSTALL interfaces، تثبيت target ضمن export set، تثبيت public headers، إنشاء package config وversion file، تثبيت exported targets، ثم اختبار consumer مستقل حيثما توفر.

### 9.2 مشكلة إغلاق Runtime export

RuntimeBuild يعلن GPlatformRuntime ويربطه PUBLIC بعدة أهداف. من الأمثلة:
- GPlatformDependencyExtraction
- GPlatformCommandScheduling

ملف DependencyExtraction الذي تمت مراجعته لا يثبت الهدف ضمن GPlatformRuntimeTargets. وملف CommandScheduling لا يثبت هدف interface ضمن ذلك export set.

عندما تكون مكتبة static لها تبعيات PUBLIC، تصبح تلك التبعيات جزءًا من عقد المستهلك. يجب أن تكون كل تبعية ضمن export set نفسه، أو حزمة منفصلة يتم اكتشافها بـ find_dependency، أو PRIVATE بعد إثبات أن المستهلك لا يحتاجها وأن إغلاق الربط صحيح.

يجب فحص كل تبعيات PUBLIC في Runtime، وليس هذين المثالين فقط.

### 9.3 nlohmann-json مفقود من package config

LocalizationRuntime يربط nlohmann_json::nlohmann_json على أنه PUBLIC. لكن GPlatformRuntimeConfig.cmake.in يكتشف Assimp وThreads فقط.

قد يفشل consumer خارجي عند تحميل exported targets بسبب عدم وجود imported target الخاص بـ nlohmann-json. يجب إضافة find_dependency المناسب قبل تحميل GPlatformRuntimeTargets، أو تغيير الواجهة فقط إذا ثبت أن التبعية ليست مطلوبة للمستهلك.

### 9.4 عدم تطابق EXPORT_NAME

LocalizationRuntime يعرف alias باسم GPlatform::LocalizationRuntime، لكنه لا يضبط EXPORT_NAME على LocalizationRuntime. وينطبق الأمر نفسه على LocalizationEditor.

اسم ALIAS في build tree ليس بالضرورة اسم imported target بعد التثبيت. يجب ضبط EXPORT_NAME صراحةً واختبار الأسماء من مشروع consumer مستقل.

### 9.5 مخاطر تثبيت الرؤوس

RuntimeBuild يثبت رؤوسًا من مسارات Level متعددة إلى include prefix مشترك. هذا ممكن، لكنه يدوي ويعرّض النظام إلى:
- Header جديد يُستخدم داخل المستودع ولا يثبت.
- Header قديم يبقى مثبتًا بعد النقل.
- تعارض مسارات التثبيت بين الأنظمة.
- Header عام يعتمد على Header غير مثبت.

يجب مقارنة public include directories مع ملفات التثبيت الفعلية وبناء consumer باستخدام install prefix فقط.

## 10. فحوص بنية المستودع وملكية الواجهات

### 10.1 VerifyRepositoryLayout

يقدم فحوصًا مفيدة:
- allowlist لمجلدات الجذر.
- allowlist دقيق لملفات الجذر.
- ملفات المنتج تحت Levels مرقمة.
- منع تكرار اسم النظام الفوري عبر أكثر من Level.
- منع عودة مجلدات الجذر القديمة مثل src وinclude وtests/Core وConfig.
- رفض tokens لمسارات قديمة داخل CMake metadata.

ويتم تشغيله أثناء configure. لذلك المخالفة تؤثر في التهيئة مباشرة.

### 10.2 تناقض فعلي في مسارات include القديمة

السكريبت يرفض token:

**PROJECT_SOURCE_DIR/include**

لكن المسار موجود في ملفات CMake التالية:
- Levels/Level_10_Studio_Interface_and_User_Experience/EditorUI/CMakeLists.txt
- Levels/Level_11_Control_Commands_and_Automation/CommandScheduling/CMakeLists.txt
- Levels/Level_5_Rendering_and_3D_Engine/Direct3D12Backend/CMakeLists.txt

السكريبت يجري scan لهذه الملفات ولا يستثنيها. وبما أن الجذر يشغّل VerifyRepositoryLayout قبل إضافة أهداف المنتج، فهذا تناقض مباشر بين guard وbuild metadata.

**المعالجة:** إزالة مسارات include الجذرية واستبدالها بمسارات النظام المالك أو ربط target يعلن واجهته العامة. لا تعِد إنشاء include في الجذر لإسكات الفحص.

### 10.3 عنصر قديم في allowlist

VerifyRepositoryLayout ما زال يسمح بالملف ARCHITECTURE_BASELINE_2026-12-21.md، لكن الملف غير موجود في Git tree عند HEAD المدقق. لا يثبت هذا وحده فشل configure لأن السكريبت يفحص الملفات غير المسموح بها ولا يشترط وجود كل ملف مسموح، لكنه يجعل عقد الحوكمة قديمًا. يجب تحديث السكريبت وREPOSITORY_ROOT_ALLOWLIST.md معًا.

### 10.4 حدود فحوص الملكية

الفحوص الحالية لا تثبت بشكل كامل:
- أن كل public header يمر عبر target مالك واحد فقط.
- أن كل تبعية PUBLIC قابلة للتصدير أو الاكتشاف.
- أن لكل test target مالكًا واحدًا.
- أن كل مصدر يُترجم مرة واحدة في كل graph.
- أن إغلاق include dependencies مثبت بالكامل.
- أن كل build mode موثق ينجح في configure.

تحتاج هذه الضمانات إلى checks أقوى أو manifest ملكية مولد يمكن التحقق منه.

## 11. سجل المشاكل حسب الأولوية

- **P0:** يمنع configure/generate أو مسار بناء رئيسيًا.
- **P1:** يكسر package consumption أو عقد منصة/Runtime.
- **P2:** مشكلة معمارية أو صيانة أو قابلية إعادة الإنتاج.
- **P3:** تنظيف وتوثيق.

| الأولوية | المسار | المشكلة المثبتة | الأثر | اتجاه الإصلاح |
|---|---|---|---|---|
| P0 | VerifyRepositoryLayout + EditorUI وCommandScheduling وDirect3D12Backend | وجود PROJECT_SOURCE_DIR/include رغم أن الفاحص يمنعه | فشل configure قبل إنشاء أهداف المنتج | إزالة المسارات وربط الواجهات عبر targets المالكة |
| P0 | CMake الجذر + MemoryResources | تكرار GPlatformWorldResourceOwnershipTests | فشل تهيئة الاختبارات بسبب تكرار target | إبقاء التعريف لدى مالك الاختبار |
| P1 | RuntimeBuild + DependencyExtraction وCommandScheduling | تبعيات Runtime العامة غير ظاهرة ضمن export set | حزمة Runtime قد تحتوي target references غير محلولة | إغلاق PUBLIC dependency/export graph بالكامل |
| P1 | GPlatformRuntimeConfig.cmake.in | غياب find_dependency(nlohmann_json) | فشل consumer في حل تبعية LocalizationRuntime | اكتشاف كل التبعيات الخارجية العامة قبل تحميل targets |
| P1 | CMake الجذر | إضافة CommandHistoryStore قبل تعيين MSVC runtime | احتمال اختلاف CRT عن الأهداف اللاحقة | تعيين CRT قبل إنشاء أي target |
| P1 | Android native + LocalizationRuntime | Android graph لا يضيف LocalizationRuntime | Android game build لا يحصل على هدف الترجمة | إضافة الهدف واختبار dependency/toolchain |
| P1 | LocalizationRuntime وLocalizationEditor | aliases دون EXPORT_NAME مطابق | اسم target بعد التثبيت يختلف عن build tree | تحديد EXPORT_NAME واختبار consumer |
| P2 | CMake الجذر | GPLATFORM_BUILD_TESTS معرف مرتين | سياسة cache مربكة | تعريفه مرة واحدة |
| P2 | CMake الجذر | enable_testing مستدعى ست مرات | تكرار غير ضروري | تفعيل CTest في نقطة واضحة واحدة |
| P2 | الجذر والأنظمة | خيارات اختبار كثيرة وبعضها افتراضي ON | test-off لا يعني تعطيل جميع الاختبارات | سياسة عامة وخيارات استثناء موثقة |
| P2 | CMake الجذر | 59 executable و63 test registration في ملف واحد | الجذر يملك تفاصيل أنظمة كثيرة | نقل اختبارات الأنظمة إلى CMake المالك |
| P2 | VerifyTestOwnership.cmake | لا يفحص duplicate target names عبر nested CMake | قد تمر أهداف اختبار متكررة دون كشف | توسيع فحص الملكية |
| P2 | Audio-only branch | وجهات install ثابتة lib/include | اختلاف سلوك install prefix | استخدام GNUInstallDirs |
| P2 | المشروع | لا يوجد CMakePresets.json | إعادة بناء الإعدادات يدويًا | إضافة presets لويندوز وAndroid وAudio-only والاختبارات |
| P2 | RuntimeBuild | قوائم include/install يدوية كبيرة | احتمال drift بين الواجهات والتثبيت | تقوية ملكية targets وفحوص install closure |
| P2 | project() في وحدات فرعية | إعادة تعريف سياق project داخل بعض subdirectories | تغيّر متغيرات project-scoped | توثيق standalone modules واستخدام متغيرات root صريحة |
| P3 | VerifyRepositoryLayout + allowlist docs | يسمح باسم ملف محذوف | توثيق الحوكمة قديم | مزامنة القائمتين |
| P3 | compile policies | تكرار flags بين الملفات | اختلاف التحذيرات وCRT وsanitizer | واجهات policy targets/functions مشتركة |

## 12. ما هو مفقود أو غير مثبت؟

### 12.1 فجوات تنظيم البناء

- CMakePresets.json يصف كل أوضاع البناء المدعومة.
- سجل مركزي واضح للخيارات وتأثيرها على targets.
- تقرير target graph يوضح التبعيات المباشرة والعابرة.
- فحص شامل لأسماء targets ومصادر C++ المكررة.
- سياسة compile موحدة للغة والتحذيرات وUnicode وCRT وsanitizer.
- سياسة install/export موحدة للمكتبات العامة.
- تقرير dependencies resolved versions لأدلة البناء والإصدار.
- اختبار consumer نظيف لحزمة GPlatformRuntime بعد إضافة Localization.

### 12.2 أدلة البناء غير المتوفرة

لا توجد هنا نتائج تشغيل فعلية لـ:
- Windows Visual Studio 2022 configure/build.
- Windows مع GPLATFORM_BUILD_TESTS=ON.
- Audio-only configure/build/install/consumer.
- Runtime install ثم consumer مستقل.
- Android arm64-v8a native build.
- Android x86_64 native build.
- Generated Android project build.
- Localization runtime وreview tests.
- ASan build.
- Warnings-as-errors build.
- clean build من مجلد فارغ خارج المستودع.

لم يتم تشغيل GitHub Actions أو أي Workflow.

## 13. خطة الإصلاح المقترحة

### المرحلة 0: استعادة configure سليم

1. إزالة كل مسارات include الجذرية القديمة من EditorUI وCommandScheduling وDirect3D12Backend وأي ملف آخر يظهره scan كامل.
2. استبدالها بواجهات targets المالكة أو مسارات include داخل Level المالك.
3. إزالة تعريف GPlatformWorldResourceOwnershipTests المكرر.
4. تقديم تعيين MSVC CRT قبل أول target خاص بويندوز.
5. تشغيل configure مع الاختبارات OFF ثم ON.

**بوابة الخروج:** نجاح configure فعلي في بيئة Windows مدعومة في الحالتين. تعديل المصدر وحده لا يثبت اجتياز البوابة.

### المرحلة 1: إغلاق حزم التثبيت

1. جرد كل PUBLIC/INTERFACE dependency لـ GPlatformRuntime.
2. لكل تبعية: ضمها إلى export set، أو تثبيتها كحزمة مستقلة مع find_dependency، أو جعلها PRIVATE بعد إثبات صحة ذلك.
3. إضافة اكتشاف nlohmann-json في package config.
4. ضبط EXPORT_NAME لـ LocalizationRuntime وLocalizationEditor.
5. إنشاء consumer مستقل يستخدم install prefix فقط ويشمل رؤوس Localization ويربط الأهداف.

**بوابة الخروج:** consumer يهيئ ويربط دون source-tree paths أو targets غير معلنة.

### المرحلة 2: توحيد الخيارات والاختبارات

1. حذف تعريف GPLATFORM_BUILD_TESTS المكرر.
2. وضع سياسة CTest في موضع واحد.
3. تحديد هل اختبارات الأنظمة OFF افتراضيًا أم مستقلة صراحة.
4. تحديد معنى GPLATFORM_BUILD_TESTS=OFF بشكل لا لبس فيه.
5. نقل اختبارات الأنظمة إلى CMake الخاص بها.
6. إبقاء اختبارات الجذر للتكامل العابر فقط.
7. توسيع VerifyTestOwnership ليكتشف أسماء targets المكررة.

**بوابة الخروج:** تكوين OFF وON ينتج inventory اختبارات متوقعًا بلا duplicate targets.

### المرحلة 3: presets للمنصات

إضافة presets مستقلة ومجلدات build منفصلة:
- Windows desktop tests OFF.
- Windows desktop tests ON.
- Windows desktop ASan.
- Audio-only.
- Android native arm64-v8a.
- Android native x86_64.
- Generated Android consumer.

يجب ألا تتضمن presets مسارات SDK خاصة بجهاز أو أسرارًا. تمرر مسارات toolchain عبر environment/cache variables.

**بوابة الخروج:** يستطيع المطور تشغيل كل وضع مدعوم بأمر preset موثق.

### المرحلة 4: تنظيف ملكية targets

1. تعريف implementation targets داخل الأنظمة المالكة.
2. إبقاء Level aggregators لتجميع أنظمتها.
3. حصر RuntimeBuild في منتج Runtime وإغلاق تبعياته.
4. عدم جعل الجذر يترجم مصادر اختبارات الأنظمة الداخلية.
5. إزالة include directories اليدوية عندما ينشر target المرتبط الواجهة المطلوبة.
6. استخدام target dependencies بدل الاعتماد على ترتيب add_subdirectory.
7. إدخال Localization إلى Android graph عند دعم استخدامه هناك.

**بوابة الخروج:** يمكن تتبع كل target عام إلى مالكه وتبعياته واختباراته وقواعد تثبيته.

### المرحلة 5: التحقق الفعلي

تنفيذ configure/build/install/CTest في مجلدات نظيفة:
- Windows full product.
- Windows tests.
- Runtime install/consumer.
- Audio-only install/consumer.
- Android arm64 native.
- Android x86_64 native.
- Generated Android project.
- Localization runtime/review.

لا يلزم تشغيل GitHub Actions لهذه الفحوص المحلية. تشغيل workflows يظل بيد المستخدم.

## 14. أوامر مفيدة للتحقق المحلي

الأوامر التالية أمثلة للعملية المطلوبة وليست دليلًا على أن النسخة الحالية اجتازتها. شغّلها من بيئة أدوات مناسبة، واجعل build directory خارج المستودع.

### Windows desktop configure

~~~powershell
cmake -S . -B ..\GPlatform-build\windows -G "Visual Studio 17 2022" -A x64 -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" -DGPLATFORM_BUILD_TESTS=OFF
~~~

### Windows tests configure

~~~powershell
cmake -S . -B ..\GPlatform-build\windows-tests -G "Visual Studio 17 2022" -A x64 -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" -DGPLATFORM_BUILD_TESTS=ON
~~~

### Build وCTest

~~~powershell
cmake --build ..\GPlatform-build\windows-tests --config Debug --parallel
ctest --test-dir ..\GPlatform-build\windows-tests -C Debug --output-on-failure
~~~

### Audio-only

~~~powershell
cmake -S . -B ..\GPlatform-build\audio -G "Visual Studio 17 2022" -A x64 -DGPLATFORM_AUDIO_ONLY_BUILD=ON
cmake --build ..\GPlatform-build\audio --config Release --parallel
cmake --install ..\GPlatform-build\audio --config Release --prefix ..\GPlatform-build\audio-install
~~~

### Android native

يجب أن تشير المسارات إلى NDK وCMake المثبتين بالإصدارات المقفلة. لا تضع SDK/NDK داخل Git.

~~~powershell
cmake -S . -B ..\GPlatform-build\android-arm64 -DCMAKE_TOOLCHAIN_FILE="$env:ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 -DANDROID_STL=c++_shared -DGPLATFORM_ANDROID_NATIVE_BUILD=ON
cmake --build ..\GPlatform-build\android-arm64 --parallel
~~~

ينبغي إصلاح مشكلات P0 قبل اعتبار هذه الأوامر مسارات بناء متحققة.

## 15. التقييم النهائي

يمتلك GPlatform بنية CMake حقيقية: أنظمة تحت Levels، Runtime aggregate، مخطط Android native منفصل، Audio-only، حزم install/export، ومجموعة اختبارات واسعة.

المشكلة الأساسية ليست غياب CMake، بل **عدم التطابق بين قواعد الملكية التي تحاول فحوص البناء فرضها وبين بعض تعريفات targets وinclude/export الحالية**.

الأولوية العملية:
1. إصلاح مسارات include القديمة التي تخالف VerifyRepositoryLayout.
2. إزالة تكرار GPlatformWorldResourceOwnershipTests.
3. إغلاق PUBLIC dependency/export graph لـ GPlatformRuntime.
4. إصلاح package config لتبعيات Localization وتوحيد EXPORT_NAME.
5. نقل إعداد CRT إلى ما قبل إنشاء الأهداف.
6. توحيد سياسة الاختبارات.
7. إضافة presets وتشغيل مصفوفة بناء حقيقية.

هذا الملف baseline لتدقيق CMake ومعالجة مشكلاته. وهو يميز بين ما تثبته الملفات في Git، وما لم يظهر في graph، وما يحتاج تشغيل أدوات البناء لإثباته. لا يعتبر هذا التقرير ادعاءً بأن المشروع يهيئ أو يبني بنجاح حاليًا.


## 15. إعادة التحقق من الحالة الحالية — 2026-12-22

**مرجع هذه الإعادة:** `main` عند `1300e95cb2bfed3289a05e165d089f6c7016f79a`. هذه إعادة تحقق ساكنة، وليست شهادة بناء للمنصات الأصلية.

### 15.1 إحصاءات الشجرة الحالية

| العنصر | العدد عند HEAD المعاد فحصه |
|---|---:|
| عناصر Git في الشجرة recursive | 2,677 |
| الملفات المتتبعة (blobs) | 1,680 |
| CMakeLists.txt | 173 |
| ملفات .cmake | 17 |
| قوالب .cmake.in | 14 |
| ملفات vcpkg | 2 |
| **إجمالي ملفات إعداد البناء** | **206** |
| أسطر CMakeLists.txt الجذري | 348 |
| add_subdirectory في الجذر | 94 |
| add_library في الجذر | 2 |
| add_executable في الجذر | 0 |
| add_test في الجذر | 3 |
| enable_testing في الجذر | 6 |
| option في الجذر | 10 |
| ملفات workflows | 2، وكلاهما workflow_dispatch فقط |
| CMakePresets.json | غير موجود |

الأرقام في الأقسام 1 و3 هي أرقام التدقيق التاريخي، ولا يجوز استخدامها لوصف الشجرة الحالية.

### 15.2 حالات البنود التاريخية

| البند في التدقيق الأصلي | نتيجة إعادة الفحص |
|---|---|
| مسارات `PROJECT_SOURCE_DIR/include` المحظورة | لم تظهر نتائج في البحث الحالي عن هذا النمط داخل ملفات المشروع؛ يبقى الفاحص نفسه محتفظًا بنص النمط للتحقق منه. |
| تكرار `GPlatformWorldResourceOwnershipTests` | لم يظهر التعريف في CMake الجذري أو CMake الخاص بـ MemoryResources اللذين تمت مراجعتهما؛ صف التكرار التاريخي غير مثبت في هذين المصدرين الحاليين. |
| CRT بعد CommandHistoryStore | تم ضبط `CMAKE_MSVC_RUNTIME_LIBRARY` قبل إضافة CommandHistoryStore في الجذر. |
| غياب `find_dependency(nlohmann_json)` | موجود في `cmake/GPlatformRuntimeConfig.cmake.in`. |
| غياب LocalizationRuntime من Android native graph | المخطط الحالي يضيف LocalizationRuntime ويربطه في `GPlatformAndroidNative`. |
| عدم تطابق LocalizationRuntime/LocalizationEditor EXPORT_NAME | عولج في commit `9f17f42c49707d21593c284964ba089b60a59b64`. |
| عدم تثبيت LocalizationEditor | الهدف وقواعد تثبيت رؤوسه موجودة بالفعل؛ تم تصحيح EXPORT_NAME وعلاقة الاعتماد المثبتة في commit نفسه. |
| غياب DependencyExtraction وCommandScheduling من Runtime export | تمت إضافتهما إلى Runtime export set في المصدر الحالي قبل هذه الإعادة. |

### 15.3 إصلاحات Runtime package التي تم تنفيذها ورفعها

تمت معالجة إغلاق التبعيات على دفعات مباشرة على `main`:

1. `0791459c2882af3d1a02ea6f226490d297c9f067` — فصل Diagnostics عن Runtime export المكرر، وجعل Engine/Runtime يكتشفان الحزم المالكة قبل استيراد targets.
2. `15559f8eae0c7876c48666d739a3c0156f60f145` — نقل Audio وEvents إلى حزمتيهما المالكتين، ومنع تصدير targets مكررة داخل Runtime.
3. `c5c8716a46a2d27f1fafdb7f558dd112d7ab8958` — إغلاق تصدير أهداف TimelinePlaybackRuntime وMediaFoundationDecoder وVideoComposition وتثبيت رؤوسها، وإعادة تثبيت واجهة EventBus المتوافقة داخل حزمة Events.
4. `f82dad307c334e2d8e7ee95b3de70f1c94a7bb9d` — تصدير ConditionalCommandExecution وتصحيح تبعيات TracingProfiling إلى Diagnostics وEvents وEngineMemory.
5. `f003879e861fc3d464665c4aa1e1fdd92277232a` — تثبيت 13 جذرًا إضافيًا من رؤوس Runtime العامة كانت تظهر في BUILD_INTERFACE ولا تصل إلى install prefix.
6. `9f17f42c49707d21593c284964ba089b60a59b64` — توحيد أسماء تصدير LocalizationRuntime وLocalizationEditor مع aliases العامة.
7. `1300e95cb2bfed3289a05e165d089f6c7016f79a` — إزالة اعتماد Level 5 Viewport3D المباشر على Level 6 Runtime، واستهلاك عقدة الكاميرا من Level 3 مباشرة.

كما أزيل اعتماد Level 5 Viewport3D المباشر على Level 6 Runtime: مصدر D3D11Viewport يستخدم `Runtime::CameraComponent` و`SelectPrimaryCamera` المعرّفين inline في عقد Level 3 SystemScheduler، لذلك أصبح يستهلك include path الخاص بـ Level 3 مباشرة ولا يربط مكتبة Level 6. هذا يحافظ على اتجاه الاعتماد من Level 6 إلى خدمات Level 3/5، لا العكس.

### 15.4 فحوص package/header التي نُفذت

- تم تدقيق 28 جذر include معلنًا مباشرة على `GPlatformRuntime`، إضافة إلى جذر Level 3 SystemScheduler الذي يضيفه CMake المالك: 29 جذرًا إجمالًا؛ 27 منها تحتوي headers، وجميعها مثبتة، والجذران الآخران فارغان من headers.
- تم تحويل SystemScheduler إلى هدف header-only مستقل `GPlatform::WorldSystemScheduler` وربطه علنًا بـRuntime وتصديره ضمن `GPlatformRuntimeTargets`؛ قاعدة تثبيت رأسه موجودة بالفعل في RuntimeBuild.
- لم يظهر تكرار لمسارات الملفات النسبية بين جذور التثبيت الـ34 التي جرى فحصها في RuntimeBuild وTimelineClips.
- تم تنفيذ fixture منفصل باستخدام CMake 3.31.6 وGNU C++ 14.2.0 يحاكي تثبيت واستهلاك EngineMemory وDiagnostics وEvents وAudio وEngine وRuntime، إضافة إلى أهداف Level 8 وTracingProfiling وConditionalCommandExecution وLocalization وWorldSystemScheduler. نجح configure/install لمخطط fixture وبناء وتشغيل consumer (exit status 0).
- أضيف اختبار CTest فعلي `GPlatform.RuntimePackageConsumer` في `RuntimeBuild/tests/Packaging`: يثبت build الحالي إلى prefix مؤقت، ثم يهيئ ويبني مستهلكًا خارجيًا يربط Runtime وLocalizationEditor وTimelinePlaybackRuntime وConditionalCommandExecution وWorldSystemScheduler ويضمّن رؤوسًا من عدة مستويات. الاختبار مفعّل على Windows عند `GPLATFORM_BUILD_TESTS`، لكنه NOT RUN في بيئة التنفيذ الحالية.
- تم تنفيذ إعادة إنتاج CMake صغيرة لهدف exported يعتمد على INTERFACE target غير مدرج في أي export set؛ فشل generate كما هو متوقع. بعد إدراج أهداف Level 8 في export set ضمن fixture الموسع، نجح التثبيت والاستهلاك.
- هذه fixtures تتحقق من دلالات CMake package/export، ولا تثبت أن ملفات C++ الفعلية في GPlatform تُترجم أو ترتبط على Windows.

### 15.5 ما زال غير مثبت أو مفتوحًا

1. **لا يوجد CMakePresets.json** لتوحيد Windows tests OFF/ON وAudio-only وAndroid ABI configurations.
2. `VerifyTestOwnership.cmake` يفحص المسار الجذري المتقاعد وتكرار تسجيل ملفات C++، لكنه لا يثبت وحده ملكية كل CTest عبر الأنظمة؛ قواعد CMake نفسها ترفض تعريف target مكررًا. يلزم تدقيق أوسع لملكية الاختبارات والتسجيل الفعلي.
3. توجد ستة مواضع `enable_testing()` في الجذر؛ يلزم مراجعة الفروع التي تنفذها وتوحيد سياسة تفعيل CTest بدل افتراض أن التكرار ضار بذاته.
4. Android native graph ما زال يعرّف `GPlatformAndroidNative` كـ INTERFACE ولا ينتج `libgplatform_runtime.so`. `AndroidGameRuntime` يوفّر عقودًا وواجهات فقط ولا يحتوي تنفيذًا ملموسًا لـ`GpAndroidRuntimeApiV1` أو `IAndroidGameSession`. كما أن `GameRuntime::LoadProject` يتطلب مسار مشروع على نظام الملفات، ولا يوجد materializer ينسخ مستندات المشروع وأصول `assets.dependencies` من حزمة Android إلى cache صالح. `AndroidVulkanRendererHostAdapter::RenderFrame` ينفذ surface clear فقط ولا يرسم مشهد اللعبة. لذلك يصرّح Android exporter بأن `playableRuntimeReady` يساوي false؛ لا يجوز إنشاء `.so` شكلي أو ادعاء جلسة قابلة للعب قبل تنفيذ هذه الوصلات الحقيقية.
5. لم يتم تشغيل configure/build/install/CTest الفعلي لمشروع GPlatform على Windows/MSVC، ولم يتم بناء Android NDK. لا تُعد fixtures المعزولة بديلًا عن هذه الاختبارات.
6. لم تُشغّل GitHub Actions؛ ملفات workflow الحالية كانت manual-dispatch فقط، وتشغيلها يظل بيد المستخدم.

**الحالة:** تحسّن إغلاق CMake package/export بصورة ملموسة، لكن منظومة البناء لم تحصل بعد على تحقق أصلي كامل. لا يُعلن اكتمال CMake أو Runtime package قبل نجاح configure/build/install/consumer/CTest في البيئات المدعومة.


## 16. Revalidation addendum — 2026-12-29 (Phase 7 baseline)

- Re-read remote `main` at `1ef9e004eeeda46b05aaed068c075145d86f4c1d` before this addendum. Historical counts and issue tables above are not current-main measurements.
- Phase 6's Engine installed-consumer path is implemented and registered, but its actual install/consumer run remains unverified. Full Windows/MSVC, Android NDK, audio-only, Failure Recovery, and Security execution remain open gates.
- The root project registers `GPlatform.Phase7RegressionGuards` when `GPLATFORM_BUILD_TESTS=ON`. It checks test-inventory drift, unverified status integrity, required evidence documents, and manual-only workflow declarations.
- This addendum documents source-level implementation only. The guard itself was not run; no configure/build/CTest or workflow execution is claimed.
- For current phase status, use the Phase 6/7 reports and the latest dated section of `.gplatform-agent/04_EXECUTION_LEDGER.md`.
