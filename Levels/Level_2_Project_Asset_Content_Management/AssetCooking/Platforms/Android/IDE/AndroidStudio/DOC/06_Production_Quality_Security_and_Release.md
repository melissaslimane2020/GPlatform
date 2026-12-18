# معايير الإنتاج والأمان والتوافق والنشر

## 1. هدف بوابة الإنتاج

هذه السياسة عقد قبول قابل للفحص لمسار Android Exporter وGradle Build وPackage Verification. لا يكفي نجاح Gradle وحده لإعلان أن APK أو AAB صالح للنشر. يجب أن تنجح فحوص المحتوى، ABI، ELF، التوقيع، شهادة الإصدار، الرموز التشخيصية، ثم smoke test على جهاز ممثل.

يجب أن يظل مشروع Android المولد مستقلاً وقابلاً لإعادة البناء بواسطة Gradle Wrapper دون Android Studio. Android Studio واجهة IDE وليس اعتماداً وقت البناء. يمنع إدراج SDK/NDK/JDK أو absolute paths أو أسرار أو build outputs في source template أو Git. يجب تثبيت إصدارات Gradle وAGP وNDK وCMake وGameActivity وكل plugins/dependencies، ومراجعة lock عند كل ترقية.

## 2. بنية المشروع وLeast Privilege

- Manifest يعلن أقل مجموعة ممكنة من permissions والـ features. لا تضف INTERNET أو RECORD_AUDIO أو CAMERA أو LOCATION أو storage permissions إلا إذا كانت ميزة اللعبة تتطلبها فعلياً.
- صلاحيات أدوات التطوير وADB وProfiler وGPU Inspector لا تنتقل إلى Manifest اللعبة.
- لا تستخدم broad storage access كحل افتراضي. استخدم app-specific storage أو Storage Access Framework عند الحاجة.
- لا توجد generated outputs داخل template. يجب أن تكون ملفات Gradle وManifest وCMake والقوالب المصدرية قابلة للتوليد من جديد.
- كل dependency وplugin له إصدار ثابت، ومصدر موثوق، وسياسة تحديث وفحص تراخيص وثغرات.
- يجب أن تفشل عملية التصدير برسالة واضحة عند فقد shader أو native library أو asset أو اختلاف hash، لا أن تنتج حزمة ناقصة بصمت.
- يجب أن يكون applicationId صالحاً وثابتاً بين runtime manifest وAndroid package metadata.

## 3. التوقيع وإدارة الأسرار

### Debug

- يستخدم Debug keystore منفصلاً عن Release keystore.
- لا يعاد استخدام debug key في أي artifact مخصص للنشر.
- لا تضع keystore أو passwords أو aliases الحساسة في Git أو manifest أو command-line arguments أو تقارير البناء.

### Release

- Release build يتطلب signingPolicy من نوع external. يرفض build gate سياسات debug وunsigned.
- تمرر بيانات الاعتماد عبر بيئة البناء الآمنة/Secret Manager إلى Gradle. لا تكتب القيم السرية في Gradle scripts أو command lines أو logs.
- يجب أن يحتوي Android profile وbuild section في gplatform-export-manifest.json على:
  - expectedSigningCertificateSha256: بصمة SHA-256 للشهادة المعتمدة، 64 خانة hex دون فواصل.
  - signingPolicy: external.
  - sourceRevision: Git commit object ID ثابت بطول 40 أو 64 خانة hex، وليس اسم فرع متحركاً.
- يجب أن تطابق شهادة APK المستخرجة من apksigner أو شهادة AAB المستخرجة من keytool البصمة المثبتة. صلاحية التوقيع وحدها لا تكفي إذا كانت الشهادة غير معتمدة.
- احتفظ بمفتاح الرفع/التوقيع في بيئة محمية مع صلاحيات وصول محدودة، وطبق تدوير المفاتيح وإجراءات الاستعادة وفق سياسة المؤسسة.
- قبل النشر، راجع applicationId وversionCode وversionName وبصمة الشهادة ومصدر البناء. أي اختلاف غير معتمد يمنع النشر.

## 4. سياسة توافق Android

يجب أن تكون القيم التالية جزءاً من Android export profile ومثبتة في تقرير البناء:

| الحقل | المعنى وسياسة التغيير |
|---|---|
| minSdk | أقل API level مدعوم ومختبر فعلياً. لا تخفضه لمجرد نجاح الترجمة. |
| targetSdk | مستوى السلوك ومتطلبات Google Play. يراجع عند كل إصدار وفق سياسة Play الحالية. |
| compileSdk | واجهات Android المتاحة وقت البناء. يرفع مع مراجعة AGP/Build Tools. |
| ABIs | المعماريات التي تحتوي جميع مكتبات runtime/renderer/audio/third-party المطلوبة. |
| Renderer tiers | قدرات Vulkan/GLES وامتدادات GPU والذاكرة التي يدعمها كل مسار. |

لا تعلن ABI لمجرد أن NDK يستطيع توليده. يجب أن تكون كل مكتبة native المطلوبة متاحة له، وأن يجتاز artifact فحوص المحتوى والمحاذاة. يجب أن تتضمن سياسة renderer capability tiers شروط اختيار Vulkan أو OpenGL ES fallback، وقيود formats وtexture compression وshader variants. لا تعتبر وجود backend اسماً في manifest دليلاً على عمله على جهاز.

مراجعة متطلبات Google Play target API تتم وقت كل release، وتوثق بتاريخ المراجعة ورابط السياسة والإصدار المستهدف. لا تعامل targetSdk كرقم دائم.

## 5. الأداء والاستقرار

- تقاس frame-time distributions وp95/p99 وmissed deadlines، وليس متوسط FPS وحده.
- استخدم Android Frame Pacing/Choreographer أو آلية renderer المناسبة لتجنب تقديم إطارات غير متزامنة مع display cadence.
- قلل allocations وlocks وI/O في render/audio hot paths.
- اختر ASTC/ETC2 أو صيغة texture مدعومة وفق GPU capabilities، مع fallback صريح ومختبر.
- نفذ streaming للأصول الكبيرة مع حدود للذاكرة وعمليات الإلغاء والاستئناف.
- استجب لـ onTrimMemory وmemory pressure وthermal status، وخفف الحمل تدريجياً دون إفساد حالة اللعبة.
- قس startup time ووقت أول frame ووقت تحميل المشهد.
- اختبر تزامن الصوت مع حمل GPU/CPU، underruns، focus loss، suspend/resume وإعادة إنشاء surface.
- سجل القياسات مع device model وAndroid API وGPU/driver وABI وrenderer tier وbuild ID.

هذه البنود متطلبات قبول للاختبارات على أجهزة فعلية، وليست ادعاءً بأن مجرد وجود أدوات Profiler يحققها.

## 6. توافق 16 KB memory pages

كل shared native library داخل APK أو AAB يجب فحصها، بما في ذلك مكتبات third-party وملفات renderer/audio/runtime. لا يكفي فحص مكتبة GPlatform الأساسية أو الاعتماد على إصدار NDK.

Build verifier يفحص كل ملف .so داخل APK وAAB ويشترط أن تكون قيمة p_align لكل PT_LOAD segment لا تقل عن 16384 bytes. كما يتحقق من APK zip alignment باستخدام zipalign -P 16. يوقف gate البناء عند وجود مكتبة ناقصة أو ELF غير صالح أو محاذاة أقل من 16 KB.

هذا الفحص البنيوي لا يستبدل اختبار التشغيل على جهاز/بيئة 16 KB page size. يجب تشغيل التطبيق واختبار تحميل كل المكتبات والـ renderer والصوت والـ plugins على بيئة 16 KB فعلية أو موثقة.

المرجع الرسمي: https://developer.android.com/guide/practices/page-sizes

## 7. APK وAAB والتحقق من الحزمة

- APK يستخدم للتثبيت والاختبار والتوزيع المباشر عند الحاجة.
- AAB هو artifact النشر المفضل لمسارات Google Play الحديثة، ولا يعامل كـ APK قابل للتثبيت مباشرة.
- تحقق من سلامة ZIP وجميع entries وعدم وجود ملفات تالفة.
- تحقق من وجود AndroidManifest.xml أو base manifest وGPlatform runtime manifest.
- تحقق من applicationId في runtime manifest ومن ABI payloads وGameActivity host library لكل ABI معلن.
- قارن كل مكتبة native معلنة في nativeLibraries inventory بملفها الفعلي داخل كل ABI في APK/AAB، بالإضافة إلى مكتبة GameActivity host. لا يكفي وجود مكتبة واحدة لكل ABI.
- APK: استخدم aapt2 لفحص applicationId النهائي وقارن قائمة permissions المدمجة في Manifest بقائمة Android permissions المصرح بها في export manifest، مع رفض أي صلاحية إضافية أو مفقودة.
- افحص كل native library داخل الأرشيف لفحوص ELF و16 KB.
- APK: تحقق من التوقيع عبر apksigner ومن zip alignment عبر zipalign.
- AAB: تحقق من توقيع JAR عبر jarsigner، واستخرج شهادة التوقيع عبر keytool.
- في Release: طابق certificate SHA-256 مع expectedSigningCertificateSha256. أي شهادة غير متوقعة تمنع إصدار التقرير كـ verified.
- سجل artifact SHA-256، الحجم، النوع، ABI list، exportId، sourceRevision، build ID، toolchain report، وSHA-256 لأرشيف native symbols.
- يولد build verifier معرف buildId حتمياً من exportId وsourceRevision وartifact SHA-256. يظل publicationReady=false إلى أن يسجل مسار device smoke test نتيجة نجاح فعلية.
- لا تسجل كلمات مرور أو محتويات keystore أو signing secrets في تقارير البناء.

## 8. Release gate

يجب أن يفشل الإصدار عند أي مما يلي:

1. فقدان native library مطلوبة أو عدم تطابق ABI.
2. runtime manifest أو applicationId مفقود/غير متطابق.
3. فشل توقيع APK/AAB أو عدم تطابق شهادة Release مع البصمة المعتمدة.
4. Manifest permissions أو features غير معتمدة.
5. shader أو texture format غير مدعوم أو shader artifact مفقود.
6. فشل ELF 16 KB أو APK zip alignment.
7. غياب native debug symbols المطلوبة أو عدم صلاحية أرشيفها.
8. فشل smoke test على جهاز/محاكي معتمد، بما في ذلك startup وfirst frame وsurface recreation وsuspend/resume.
9. غياب build ID أو source revision أو artifact hash أو toolchain report.

### الحالة البرمجية الحالية للبوابة

في Exporter/python/gplatform_android_build.py، ينفذ المسار الحالي:
- تحقق APK signature بواسطة apksigner واستخراج بصمة شهادة SHA-256.
- تحقق APK Manifest النهائي بواسطة aapt2 من applicationId وقائمة permissions المطابقة تماماً لسياسة least privilege.
- تحقق AAB signature بواسطة jarsigner واستخراج بصمة الشهادة بواسطة keytool.
- اشتراط external signing وcertificate pin في Release.
- اشتراط وجود كل nativeLibraries inventory entry لكل ABI معلن داخل الحزمة.
- فحص كل مكتبات ELF داخل APK وAAB على مستوى PT_LOAD alignment 16 KB.
- فحص APK zip alignment، ABI payloads، runtime manifest، GameActivity host library، وسلامة الأرشيف.
- اشتراط native debug-symbol archive صالح في Release.
- تسجيل buildId وsourceRevision، مع publicationReady=false لأن هذا المسار لا ينفذ device smoke test ولا يدعي نجاحه.

تبقى اختبارات الجهاز الفعلية وقياس الأداء و16 KB runtime smoke test بوابات مستقلة. تقرير artifact لا يدعي أن اللعبة ثبتت أو عرضت مشهداً أو شغلت الصوت على جهاز. يجب أن تظل هذه الحالة ظاهرة في التقرير ولا يجوز تحويلها إلى نجاح افتراضي.

## 9. مراجع رسمية

- Android App Signing: https://developer.android.com/studio/publish/app-signing
- Android 16 KB page sizes: https://developer.android.com/guide/practices/page-sizes
- Google Play target API requirements: https://developer.android.com/google/play/requirements/target-sdk
- Android app manifest permissions: https://developer.android.com/guide/topics/manifest/manifest-intro
- Android app bundle: https://developer.android.com/guide/app-bundle
