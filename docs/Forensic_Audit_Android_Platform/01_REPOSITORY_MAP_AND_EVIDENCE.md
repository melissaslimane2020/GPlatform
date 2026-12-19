# 01 — خريطة المستودع والأدلة الفعلية

## 1.1 النطاق والمسارات الجوهرية

المسار الجذري لمنصة Android هو:

`Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/`

ويضم مجموعات ذات طبيعة مختلفة:

| المسار | محتواه الفعلي | الحكم |
|---|---|---|
| `Exporter/python/` | أدوات Python متعددة للتصدير، بناء Gradle، ADB، Native Build، APA، Perfetto، الشيدرز، الرموز والمقارنة البصرية | تنفيذ فعلي كبير |
| `Exporter/schema/` | JSON schemas للـ export/runtime manifest وAPA وshader وtoolchain وvisual comparison وغيرها | عقود بيانات، لا تنفيذ بحد ذاته |
| `Exporter/profiles/` | ملفات تعريف المحاكي وسيناريوهات Android Studio Profiler | إعدادات فعلية |
| `Exporter/toolchain/` | أقفال إصدارات SDK/NDK/Gradle والشيدرز | تثبيت إصدارات؛ لا يضمن توافر الأدوات أو نجاحها |
| `Exporter/native/` | `AndroidAssetProvider.cpp` وواجهة C المقابلة | تنفيذ حقيقي لمزوّد الأصول |
| `Exporter/Tests/` | اختبارات Python لـ ADB والبناء والتصدير وAPA وProfiler وShaders وToolchain وVisual Baseline وVulkan validation | اختبارات عقدية/وحدات؛ ليست دليلاً تلقائياً على تشغيل جهاز |
| `Exporter/Templates/AndroidApplicationTemplate/` | مشروع Gradle/Android template وGameActivity وManifest وGradle scripts | قالب حقيقي، لكنه ليس Runtime لعبة |
| `Exporter/BuildSystem/CMake/GPlatformAndroidNative/` | CMake لبناء الأهداف الأصلية | بناء مكتبات محددة، لا مكتبة runtime متكاملة |
| `Exporter/BuildSystem/GradleScripts/` و`Packaging/` | README فقط في الدلائل الفرعية المذكورة | توثيق/هيكل |
| `Exporter/BuildSystem/AndroidProject/` | README فقط | موثق فقط |
| `Exporter/AndroidManifestGenerator/`, `AssetExporter/`, `GradleProjectGenerator/`, `PackageBuilder/`, `ProjectExporter/` | README فقط في هذه المجلدات المسماة | هيكل موثق؛ التنفيذ الفعلي موزع في Python |
| `Exporter/IDE/AndroidStudio/DOC/` | أدلة تكامل كثيرة | توثيق؛ لا يُعدّ تنفيذ IDE أو runtime |
| `Exporter/Toolchain/AndroidNDK/`, `AndroidSDK/`, `Toolchain/Gradle/` | README/ملفات إعداد محدودة | لا تحتوي SDK أو NDK أو Gradle فعلياً |
| `Exporter/Toolchain/AndroidToolchainConfig.cmake` | ملف إعداد toolchain | تنفيذ إعداد محدود |

## 1.2 ملفات Python الرئيسية

توجد ملفات مصدرية فعلية بأحجام معتبرة:

- `gplatform_android_exporter.py` — 50,730 بايت.
- `gplatform_android_build.py` — 53,252 بايت.
- `gplatform_android_adb.py` — 57,708 بايت.
- `gplatform_android_apa_provider.py` — 35,702 بايت.
- `gplatform_android_emulator.py` — 39,251 بايت.
- `gplatform_android_toolchain.py` — 51,837 بايت.
- `gplatform_android_gpu_profiling.py` — 30,274 بايت.
- `gplatform_android_studio_profiler.py` — 22,464 بايت.
- `gplatform_android_native_build.py` — 14,371 بايت.
- `gplatform_android_shader_pipeline.py` — 23,516 بايت.
- `gplatform_android_gles_shader_pipeline.py` — 17,166 بايت.
- `gplatform_android_vulkan_validation.py` — 25,254 بايت.
- `gplatform_android_symbols.py` — 14,560 بايت.
- `compose_android_export_manifest.py` — 22,162 بايت.
- `compare_android_visual_baseline.py` — 14,842 بايت.

الأحجام تثبت وجود تنفيذ، لا تثبت سلامة كل مسار أو نجاحه في بيئة تشغيل فعلية.

## 1.3 ملفات Level 5 للرسم

- `Levels/Level_5_Rendering_and_3D_Engine/VulkanBackend/AndroidGraphicsBackend.cpp` — 48,085 بايت: تنفيذ Android فعلي يستخدم Vulkan مع مسار GLES احتياطي.
- `.../VulkanBackend/AndroidGraphicsBackendC.cpp` — 6,360 بايت: واجهة C لتكوين backend وإدارة shader module وpresent-clear والتحقق.
- `.../VulkanBackend/include/GPlatform/Renderer/Android/AndroidGraphicsBackend.hpp` — واجهة C++.
- `.../AndroidGraphicsBackendC.h` — واجهة C.
- `.../VulkanBackend/CMakeLists.txt` — تعريف هدف backend.
- `.../VulkanBackend/Android/README.md` — وثائق.
- `Levels/Level_5_Rendering_and_3D_Engine/OpenGLESBackend/README.md` و`OpenGLESBackend/Android/README.md` — وثائق فقط؛ لا يوجد تنفيذ مستقل في هذا المجلد.
- `ShaderPipeline/Android/AndroidShaderVariantSelector.hpp` — كود فعلي لاختيار variant.
- `ShaderPipeline/Android/README.md` — توثيق.

التمييز الحاسم: تنفيذ GLES موجود داخل `VulkanBackend/AndroidGraphicsBackend.cpp`، وليس backend مستقلاً داخل مجلد OpenGLESBackend.

## 1.4 ملفات Level 6 Android Runtime

المجلد `Levels/Level_6_Game_Runtime_and_Execution/AndroidGameRuntime/` يحتوي:
- `CMakeLists.txt` — 1,248 بايت؛ يعرّف `GPlatformAndroidLifecycle` و`GPlatformAndroidHostCoordinator` كأهداف `INTERFACE`.
- `include/GPlatform/Runtime/Android/` — عقود فعلية: `AndroidAssetApiAdapter.hpp`، `AndroidGameSessionApi.h`، `AndroidHostCoordinator.hpp`، `AndroidLifecycleState.hpp`، `AndroidRuntimeShaderManifest.hpp`، `AndroidShaderArtifactLoader.hpp`، `AndroidVulkanRendererHostAdapter.hpp`.
- `Tests/` — اختبارات لعقود Asset API وHost Coordinator وLifecycle وShader Manifest وShader Loader وVulkan Renderer Host Adapter.
- مجلدات `AndroidApplication` و`AndroidInput` و`AndroidLifecycle` و`AndroidServices` و`AndroidStorage` و`AndroidWindow` — ملفات README فقط.
- `AndroidHost/` — README فقط.
- `Templates/NativeGameTemplate/` — README فقط.
- `Tests/DeviceTests/` و`Tests/RuntimeTests/` — README فقط.

لا يحتوي هذا المسار على تنفيذ مستقل لـ `libgplatform_runtime.so`. وتوضح README الخاصة به أن GameActivity host/العقود موجودة، لكن مكتبة اللعبة المطلوبة غير موجودة وأن CMake الحالي لا يبنيها.

## 1.5 Level 10: واجهة الاستوديو

- `AndroidGameExportUI/README.md` — 12,438 بايت، ولا يقابله في ذلك المجلد مصدر C++ أو هدف CMake أو اختبار UI.
- يوجد بدلاً من ذلك تنفيذ أدوات سطح مكتب داخل `EditorUI/src/AndroidExportProcessBridge.cpp`، و`AndroidPerformanceWindow.cpp`، و`AndroidShaderCompilerWindow.cpp` مع headers واختبار محدود للجسر.
- `AndroidPerformanceWindow.cpp` يقدم نافذة Windows/Win32 لتشغيل الأدوات وفتح ملفات APA/Perfetto/metrics والصور. هذا ليس واجهة AndroidGameExportUI ولا يثبت تكامل تصدير كامل داخل الاستوديو.

## 1.6 الصوت

- `Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/src/Audio/AndroidAudioDeviceC.cpp` — واجهة C فعلية لإنشاء/بدء/إيقاف/إيقاف مؤقت/استئناف جهاز Android وقراءة التنسيق وإحصاءات التعافي.
- `Engine/include/GPlatform/Audio/AndroidAudioDevice.hpp` و`AndroidAudioDeviceC.h` — واجهات.
- `Engine/AndroidAudioBackend/README.md` — README فقط داخل مجلد backend.
- بناء Android الأصلي في Level 2 يعلن `GPlatformAndroidAudio` وينتج `libgplatform_audio.so` وفق `gplatform_android_native_build.py`. لكن لا توجد مكتبة runtime تربط الصوت بدورة لعبة فعلية ولا دليل تشغيل صوت على جهاز في خط الأساس.

## 1.7 Workflows والاختبارات

- `.github/workflows/android-platform-readiness.yml` — workflow يدوي فقط عبر `workflow_dispatch`.
- `.github/workflows/manual-windows-build.yml` خارج نطاق Android المباشر.
- اختبارات Python في `Exporter/Tests/test_android_*.py`، واختبار C++ لعقود Level 6، واختبار `VulkanValidationContractTests.cpp`، واختبار `EditorUI/tests/AndroidExportProcessBridgeTests.cpp`.
- لا يثبت وجود الاختبارات أنها شُغلت على هذا الالتزام أو على أجهزة فعلية. كما أن اختبارات C++ للعقود لا تعادل اختبار APK متكاملاً.

## 1.8 الخلاصة الهيكلية

المشروع ليس «مجلد Android فارغاً»: توجد أدوات حقيقية كثيرة. لكنه أيضاً ليس منصة تشغيل مكتملة. أكثر ما هو ناضج هو tooling/contract/export orchestration. أكبر فجوة تنفيذية هي runtime اللعبة الفعلي ومسار الرسم المشهدي end-to-end، مع غياب واجهة تصدير Android مستقلة في Level 10.
