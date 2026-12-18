# خطة تنفيذ تكامل Android Studio ومعايير القبول

## المرحلة 0: جرد الوضع الحالي

- اقرأ AndroidPlatform/Exporter/BuildSystem/Toolchain templates.
- حدد القالب NativeActivity الحالي واعتماديته.
- افحص CMake root وWindows-only dependencies.
- حدد العقود الفعلية في Level 2/5/6/7/10.
- أخرج gap report دون الادعاء بأن IDE integration جاهز.

**القبول:** inventory موثق، ومسؤولية كل مكون واضحة.

## المرحلة 1: Toolchain contract

- حدد Android Studio supported range.
- حدد SDK/NDK/CMake/JDK/AGP/Gradle compatibility set.
- نفذ discovery/validation.
- أضف رسائل actionable وunit tests.

**القبول:** اكتشاف missing/incompatible tools بدقة دون تعديل الجهاز بصمت.

## المرحلة 2: Android project template

- استكمل Gradle Wrapper scripts والملفات اللازمة.
- استبدل NativeActivity prototype بـ GameActivity وفق النسخة المعتمدة.
- اضبط CMake/NDK/ABI configuration.
- أضف Manifest placeholders وassets layout.
- افصل Debug/Release signing.

**القبول:** مشروع نظيف يفتح ويزامن في Android Studio ويبنى من CLI.

## المرحلة 3: Runtime integration

- اربط GameActivity بـ Level 6.
- اربط lifecycle/input/surface.
- اربط native libraries المنشورة من runtime.
- أضف host smoke tests.

**القبول:** Activity تبدأ وتوقف وتستأنف وتستقبل input دون ازدواج game loop أو crash.

## المرحلة 4: Rendering integration

- ابن Vulkan Android backend.
- أضف GLES fallback وفق capability selection.
- اربط shader pipeline.
- اختبر surface recreation وdevice loss.

**القبول:** frame ثلاثي الأبعاد فعلي على أجهزة مدعومة مع تقرير backend.

## المرحلة 5: Asset and package pipeline

- اربط AssetCooking وdependency closure.
- عبئ assets/shaders/runtime per ABI.
- نفذ APK/AAB validation.
- أضف 16 KB ELF checks.

**القبول:** لعبة حقيقية ومشهد وأصولها تصل إلى الحزمة وتعمل.

## المرحلة 6: Android Studio workflow in Level 10

- أضف toolchain readiness panel.
- أضف إعدادات export profile.
- أضف Generate/Build/Open in Android Studio actions.
- أضف progress, logs, cancellation عند دعمها.
- أظهر artifact path وverification report.

**القبول:** كل زر ينفذ عملية حقيقية، ولا تظهر حالة نجاح قبل تحقق artifact.

## المرحلة 7: Debug/Profile/Device matrix

- فعّل native debug symbols.
- اختبر Logcat وC++ debugger.
- أضف Emulator smoke tests.
- اختبر أجهزة فعلية متعددة.
- قس الأداء والحرارة والذاكرة والصوت.

**القبول:** تقارير قابلة لإعادة الإنتاج مع معلومات الجهاز والبناء.

## شروط قبول شاملة

- فتح ومزامنة المشروع في Android Studio دون تعديل يدوي.
- بناء Debug وRelease عبر Gradle Wrapper.
- نجاح build على جميع ABIs المعلنة.
- تشغيل لعبة 3D فعلية من GPlatform على هاتف Android.
- سلامة lifecycle/input/storage/audio/rendering.
- فحوص APK/AAB/signature/manifest/ELF.
- عدم وجود أسرار أو SDK binaries أو مسارات شخصية في Git.
- توثيق كامل لإصدارات الأدوات.
- اختبارات لم يتم تنفيذها تسجل NOT RUN ولا تتحول إلى PASS.

## ملاحظة الحالة

هذا الملف يحدد خطة قبول. لا تعتبر أي مرحلة مكتملة لمجرد وجود مجلدها أو ملف README. يلزم ربط التنفيذ واختباره وتوثيق الأدلة الفعلية لكل معيار.
