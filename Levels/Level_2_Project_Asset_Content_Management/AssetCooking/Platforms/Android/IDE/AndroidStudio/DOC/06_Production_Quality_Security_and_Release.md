# معايير الإنتاج والأمان والتوافق والنشر

## 1. جودة مشروع Android

- مشروع Gradle مستقل وقابل لإعادة البناء.
- لا توجد absolute paths أو أسرار أو binaries SDK في Git.
- كل plugin وdependency مثبت الإصدار.
- manifest least privilege.
- لا توجد ملفات generated build outputs في source template.
- كل ABI معلن يحتوي native libraries الصحيحة.
- لا توجد shaders أو assets مفقودة بصمت.
- جميع errors قابلة للتشخيص.

## 2. الأمان والتوقيع

- Debug keystore منفصل عن release keystore.
- release credentials خارج Git وفي secret manager أو بيئة آمنة.
- لا تكتب passwords في Gradle scripts أو logs.
- افحص applicationId والـ signing certificate قبل النشر.
- افصل صلاحيات اللعبة عن صلاحيات أدوات التطوير.

## 3. Android compatibility

حدد سياسة دعم معلنة:
- minSdk يحدد أقل إصدار Android مدعوم.
- targetSdk يحدد سلوك التوافق ومتطلبات Google Play.
- compileSdk يحدد APIs المتاحة وقت البناء.
- ABI list تحدد معماريات CPU المعبأة.
- renderer capability tiers تحدد الأجهزة الرسومية المدعومة.

يجب مراجعة متطلبات Google Play وقت كل إصدار. لا تعتبر targetSdk ثابتاً إلى الأبد.

## 4. أداء الألعاب

- قياس frame time وليس FPS المتوسط وحده.
- دعم frame pacing عند الحاجة.
- تقليل allocations في hot paths.
- ضغط textures حسب GPU/device capabilities.
- streaming للأصول الكبيرة.
- معالجة memory pressure وthermal throttling.
- تقليل startup time.
- اختبار الصوت المتزامن مع الحمل الرسومي.
- اختبار suspend/resume أثناء اللعب.

## 5. التوافق مع 16 KB memory pages

كل مكتبة native يجب فحصها، بما فيها المكتبات الخارجية. لا يكفي أن يكون NDK حديثاً إذا كانت dependency binary قديمة. أضف فحص ELF alignment إلى Packaging validation، ثم اختبر الناتج على بيئة 16 KB page size.

مرجع: https://developer.android.com/guide/practices/page-sizes

## 6. APK وAAB

- APK يستخدم للتثبيت والاختبار والتوزيع حيث يلزم.
- AAB هو تنسيق النشر المناسب لـ Google Play في مسارات النشر الحديثة.
- تحقق من محتوى الحزمة وABI وmanifest والتوقيع.
- لا تعتبر bundle ملفاً صالحاً للنشر قبل فحوصه.
- سجل artifact hash وbuild ID وtoolchain versions.

## 7. Release gate

يجب منع النشر عند:
- غياب native library.
- عدم تطابق ABI.
- فشل signature validation.
- صلاحيات غير مبررة.
- shaders غير متوافقة.
- فشل smoke test.
- عدم وجود source/symbol mapping المطلوب للتشخيص.
- فشل 16 KB compatibility check.

## 8. مراجع رسمية

- App signing: https://developer.android.com/studio/publish/app-signing
- Android page sizes: https://developer.android.com/guide/practices/page-sizes
- Google Play target API: https://developer.android.com/google/play/requirements/target-sdk
