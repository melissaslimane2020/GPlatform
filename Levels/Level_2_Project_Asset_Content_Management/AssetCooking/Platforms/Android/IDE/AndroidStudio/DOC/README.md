# وثائق تكامل Android Studio مع GPlatform

هذا المجلد هو المرجع الهندسي لتكامل Android Studio مع منصة تصدير ألعاب Android في GPlatform.

## ترتيب القراءة

1. [00 - الدليل الرئيسي: إدخال Android Studio وتحويله إلى بيئة إنتاج احترافية](00_Android_Studio_Integration_and_Production_Guide.md)
2. [01 - المعمارية وحدود المسؤوليات والتفاعل بين المستويات](01_Architecture_and_Level_Integration.md)
3. [02 - تثبيت الأدوات وإدارة SDK وNDK وJDK وCMake وGradle](02_Toolchain_Installation_and_Version_Governance.md)
4. [03 - فتح المشاريع ومزامنة Gradle والبناء والتصدير](03_Project_Import_Sync_Build_and_Export.md)
5. [04 - التصحيح والتنميط وتحليل الأعطال والأداء](04_Debugging_Profiling_and_Diagnostics.md)
6. [05 - ربط GameActivity وNative Runtime والرسوميات](05_GameActivity_Native_Runtime_and_Rendering.md)
7. [06 - معايير الإنتاج والأمان والتوافق والنشر](06_Production_Quality_Security_and_Release.md)
8. [07 - خطة التنفيذ والقبول والتحقق](07_Implementation_Roadmap_and_Acceptance.md)
9. [08 - دليل Android SDK: التكامل والإنتاج وإدارة الحزم والتفاعل مع مستويات GPlatform](08_Android_SDK_Integration_and_Production_Guide.md)
10. [09 - دليل Android NDK: بناء C/C++ وABI والتكامل الإنتاجي مع مستويات GPlatform](09_Android_NDK_Integration_and_Production_Guide.md)
11. [10 - دليل CMake: إعداد وبناء مكونات Android الأصلية والتكامل الإنتاجي مع مستويات GPlatform](10_CMake_Android_Native_Build_Integration_and_Production_Guide.md)
12. [11 - دليل Gradle: إدارة مشروع Android واعتمادياته وبنائه والتكامل الإنتاجي مع مستويات GPlatform](11_Gradle_Android_Project_Build_and_Production_Integration_Guide.md)
13. [12 - دليل Android Gradle Plugin: ربط Gradle بأدوات Android والتكامل الإنتاجي مع مستويات GPlatform](12_Android_Gradle_Plugin_Integration_and_Production_Guide.md)
14. [13 - دليل JDK: تشغيل Gradle وAGP وأدوات Java والتكامل الإنتاجي مع مستويات GPlatform](13_JDK_Android_Build_Runtime_and_Production_Integration_Guide.md)
15. [14 - دليل Android SDK Build Tools: معالجة الموارد والتعبئة والمحاذاة والتوقيع والتحقق الإنتاجي](14_Android_SDK_Build_Tools_Packaging_Signing_and_Validation_Production_Guide.md)
16. [15 - دليل LLDB: تصحيح أخطاء C/C++ الأصلي وإدارة الرموز والتكامل الإنتاجي مع GPlatform](15_LLDB_Native_Cpp_Debugging_Integration_and_Production_Guide.md)
17. [16 - دليل ADB: تثبيت ألعاب Android وتشغيلها والتواصل مع الأجهزة والتكامل الإنتاجي](16_ADB_Android_Device_Deployment_Communication_and_Production_Integration_Guide.md)
18. [17 - دليل Android Emulator: إنشاء الأجهزة الافتراضية وإدارة AVD والاختبار الإنتاجي والتكامل مع مستويات GPlatform](17_Android_Emulator_Integration_and_Production_Testing_Guide.md)
19. [18 - دليل Android GameActivity: ربط دورة حياة Android بمحرك GPlatform الأصلي والتكامل الإنتاجي مع المستويات](18_Android_GameActivity_Native_Runtime_Integration_and_Production_Guide.md)
20. [19 - دليل Vulkan SDK وأدوات Shader: بناء SPIR-V والتحقق والتكامل الإنتاجي مع Level 2 وLevel 5](19_Vulkan_SDK_and_Android_Shader_Toolchain_Production_Guide.md)
21. [20 - دليل Android GPU Inspector: تحليل أداء GPU والإطارات واكتشاف اختناقات الرسوميات والتكامل الإنتاجي مع GPlatform](20_Android_GPU_Inspector_Profiling_and_Production_Integration_Guide.md)
22. [21 - دليل Vulkan Validation Layers: اكتشاف أخطاء Vulkan والتحقق من التزامن والموارد والتكامل الإنتاجي مع Android وGPlatform](21_Vulkan_Validation_Layers_Android_Production_Integration_Guide.md)
23. [22 - دليل Android Studio Profiler: تحليل CPU والذاكرة والطاقة وربط القياسات بأداء ألعاب GPlatform](22_Android_Studio_Profiler_CPU_Memory_Power_Production_Guide.md)
24. [23 - دليل أدوات ضغط الخامات لنظام Android: ASTC وETC2 وEAC وKTX2 وتجهيز الأصول لوحدات GPU والتكامل الإنتاجي مع GPlatform](23_Android_Texture_Compression_Tools_Production_Integration_Guide.md)
25. [24 - دليل Shader Compiler على Android: ترجمة وتجهيز Shader لكل واجهة رسومية والتحقق والتكامل الإنتاجي مع GPlatform](24_Android_Shader_Compiler_Production_Integration_Guide.md)
26. [25 - دليل Google Play Asset Delivery: توزيع أصول الألعاب عبر install-time وfast-follow وon-demand والتكامل الإنتاجي مع GPlatform](25_Google_Play_Asset_Delivery_Android_Production_Integration_Guide.md)
27. [26 - تقرير جرد فجوات تكامل Android Studio ومعايير القبول والأدلة الفعلية](26_Android_Studio_Integration_Gap_Report.md)
28. [27 - دليل Runtime لعبة Android المكتمل: المعمارية والتنفيذ والتكامل الإنتاجي](27_Android_Game_Runtime_Architecture_Implementation_and_Production_Guide.md)
29. [28 - دليل Renderer ثلاثي الأبعاد مكتمل على Android: Vulkan/GLES وGPU Resources وRender Graph والتكامل الإنتاجي](28_Android_Complete_3D_Renderer_Architecture_Implementation_and_Production_Guide.md)
30. [29 - معمارية واجهة تصدير Android مستقلة في Level 10: التنفيذ والتكامل ومعايير الإنتاج](29_Level_10_Android_Game_Export_UI_Architecture_and_Production_Guide.md)

31. [30 - دليل AndroidHost: معمارية مضيف Android Runtime والتنفيذ والتكامل الإنتاجي مع GPlatform](30_AndroidHost_Runtime_Architecture_Implementation_and_Production_Guide.md)

32. [31 - دليل Templates/NativeGameTemplate: معمارية قالب اللعبة الأصلية والتنفيذ والتكامل الإنتاجي مع Android](31_Native_Game_Template_Architecture_Implementation_and_Production_Guide.md)

33. [32 - دليل Android Runtime Platform Adapters: AndroidApplication وAndroidInput وAndroidLifecycle وAndroidServices وAndroidStorage وAndroidWindow](32_Android_Runtime_Platform_Adapters_Application_Input_Lifecycle_Services_Storage_Window_Production_Guide.md)

## مبدأ أساسي

Android Studio هو IDE لتطوير وفحص وبناء وتصحيح تطبيق Android. ليس محرك ألعاب، ولا يستبدل GPlatform Runtime أو Renderer أو Asset Cooker أو Exporter. Gradle هو منسق البناء العام، وAndroid Gradle Plugin (AGP) يضيف قواعد Android والـ variants ومعالجة Manifest والموارد والتعبئة والتوقيع. CMake/NDK يبنيان المكونات native، بينما Android Studio يوفر واجهة احترافية لهذه الأنظمة.

JDK توفر JVM وأدوات Java لتشغيل Gradle وAGP على جهاز البناء، وهي منفصلة عن Android Runtime (ART) على الهاتف وعن Java APIs التي يتيحها Android SDK. يجب توحيد JDK runtime وJava toolchains عبر Level 2 وفق Toolchain Lock.

Android SDK مجموعة حزم مستقلة لواجهات Android وأدوات البناء والأجهزة. Android NDK مجموعة أدوات ومكتبات لبناء كود C/C++ الأصلي لكل ABI. يجب اكتشاف الأدوات والتحقق من توافقها عبر Level 2 Toolchain، مع إبقاء تثبيتها خارج المستودع وفصلها عن Android Studio.

هذه الوثائق تصف المعمارية المطلوبة وخطة الوصول إلى الإنتاج. وجود الوثائق أو فتح مشروع في Android Studio أو نجاح Gradle Sync لا يعني أن تصدير ألعاب GPlatform أصبح مكتملاً. يتطلب إثبات الإنتاج بناء APK/AAB والتحقق منه وتثبيت لعبة فعلية وتشغيلها على أجهزة Android ممثلة.