# عقد اختبار تجميع Java وتكامل Google AdMob لنظام Android

## 1. الغرض والحدود

تحدد هذه الوثيقة المواصفات الهندسية التي يجب أن يحققها الاختبار `test_android_admob_java_compile.py` بوصفه اختبار تكامل لبناء مشروع Android مولّد من GPlatform ومهيأ لاستخدام Google Mobile Ads (GMA) وGoogle User Messaging Platform (UMP).

هذه الوثيقة تصف الحالة المستهدفة ومعايير القبول، ولا تعتبر كل بند دليلاً على أن التنفيذ الحالي يحققه. يجب إثبات النتائج بتشغيل الاختبار وتسجيل بيئة البناء ومخرجاته.

المسار المرجعي:
`Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Tests/test_android_admob_java_compile.py`

السؤال الذي يجب أن يجيب عنه الاختبار هو: هل يستطيع مُصدّر Android إنتاج مشروع AdMob صالح للبناء، ثم يستطيع Android Gradle Plugin وJava compiler وAndroid packaging pipeline معالجة المشروع وفق إصدارات الأدوات والاعتماديات المثبتة وإنتاج APK قابل للفحص؟

نجاح هذا الاختبار لا يعني أن الإعلانات تعمل على جهاز، ولا يثبت صحة دورة الموافقة الحية، ولا يثبت سلامة جميع مسارات JNI أو Runtime.

## 2. موقعه ضمن معمارية GPlatform

ينتمي الاختبار إلى Level 2 — Project & Asset Content Management، ضمن Asset Cooking / Android Exporter. وهو يختبر التكامل بين مخرجات التصدير وأدوات Android الأصلية، ولا يحل محل اختبارات المستويات الأخرى.

| المكوّن | المسؤولية |
|---|---|
| Android Exporter | التحقق من بيانات التصدير وتوليد مشروع Android وملفاته. |
| Android Toolchain Lock | تثبيت إصدارات Gradle وAGP وJDK وNDK وCMake. |
| Android Application Template | توفير بنية التطبيق وGradle وManifest ومصادر Java. |
| GPlatform AdMob Bridge | ربط التطبيق بواجهات GMA/UMP وعقود GPlatform. |
| هذا الاختبار | التحقق من عبور المشروع المولد مراحل البناء المطلوبة وإنتاج APK. |
| Level 6 Android Ads Runtime | استهلاك أحداث الإعلانات وسياساتها وعقود C ABI. |
| Android instrumentation/device tests | التحقق من السلوك الذي يتطلب Android framework أو Activity أو SDK فعلياً. |

يجب أن تبقى النتائج مستقلة: لا يجوز اعتبار نجاح Level 2 بديلاً عن اختبارات Level 6 أو اختبارات الجهاز.

## 3. النطاق المطلوب إثباته

يجب أن يغطي الاختبار المراحل التالية:

1. إنشاء Fixture واقعي لمشروع GPlatform صالح للتصدير.
2. تفعيل إعداد AdMob صالح وفق عقد التصدير.
3. توليد مشروع Android في مجلد مؤقت معزول.
4. التحقق من وجود Gradle Wrapper المجهز وفق مصدر الأدوات المعتمد.
5. تنفيذ مهام Gradle لدمج Manifest وترجمة Java ومصادر Android الاختبارية وتجميع APK.
6. فحص Manifest المدمج الناتج، لا Manifest المصدر فقط.
7. التحقق من وجود Java bridge في المسار المتوقع.
8. التحقق من إنشاء APK واحد على الأقل وأنه غير فارغ.
9. تقديم تشخيص مفيد عند فشل أي مرحلة.
10. تنظيف الموارد المؤقتة عند النجاح والفشل.

### ما لا يثبته

لا يثبت الاختبار بمفرده: تثبيت APK أو تشغيله، تهيئة GMA وقت التشغيل، جاهزية adapters، نجاح تحديث الموافقة من UMP عبر الشبكة، ظهور نموذج الموافقة الحقيقي، صحة جميع callbacks عبر JNI، تسليم المكافأة إلى مستهلك اللعبة الحقيقي، توافق كل صيغ الإعلانات بصرياً، أو صلاحية Release وتوقيعه ونشره.

هذه نتائج تتطلب طبقات اختبار وأدلة مستقلة.

## 4. شروط التشغيل والبيئة

### التفعيل الاختياري

يجب أن يكون الاختبار مكلفاً وصريحاً؛ لأنه يحتاج Android SDK وGradle وقد ينزّل اعتماديات. يجب ألا تشغّل مجموعة Python السريعة هذا البناء افتراضياً.

متغير التفعيل:

`GPLATFORM_ANDROID_ADMOB_JAVA_COMPILE=1`

عند غياب القيمة أو اختلافها عن `1`، يجب أن تكون النتيجة Skip واضحة مع تعليمات التفعيل، لا نجاحاً مضللاً ولا فشلاً غامضاً.

### Android SDK

يجب قبول `ANDROID_SDK_ROOT` أو `ANDROID_HOME` والتحقق من أن القيمة تشير إلى مجلد موجود. وجود المجلد لا يثبت اكتمال تثبيت compile SDK أو Build Tools أو NDK أو CMake؛ يجب أن يكشف البناء أو فحص مسبق واضح أي حزمة ناقصة.

### JDK وGradle وAGP

يجب أن تتوافق JDK مع إصدار Android Gradle Plugin المثبت في Toolchain Lock، وأن يستخدم الاختبار Gradle Wrapper المولّد وإصداره المثبت، لا إصداراً عشوائياً من PATH. لا يجوز تغيير الإصدارات تلقائياً لتجاوز الفشل؛ تحديثها قرار مستقل يستلزم تحديث القفل والقوالب واختبارات التوافق.

### الشبكة

قد يحتاج التشغيل الأول إلى تنزيل Gradle distribution واعتماديات Maven. يجب التمييز بين فشل اتصال خارجي وفشل توليد أو ترجمة محلية. لا يحتاج اختبار الترجمة إلى حساب AdMob أو مخزون إعلاني حي.

### العزل

يجب إنشاء المشروع ومخرجات البناء داخل مجلد مؤقت فريد، وعدم الكتابة فوق مشروع المستخدم أو تعديل ملفات المصدر الأصلية أو إعادة استخدام مخرجات قديمة.

## 5. إعداد Fixture

يجب استخدام Fixture موحد ومفهوم، والاستفادة من الأدوات المشتركة في `test_android_exporter.py` بدلاً من نسخ منطق التصدير.

ينبغي أن يتضمن Manifest مطابقاً للـ Schema، وبيانات المشروع والمشهد وRuntime وRenderer، وسياسة SDK وToolchain مكتملة، وأصولاً وملفات Native وShader ذات بصمات صحيحة، وتكاملات المستويات المطلوبة، وإعداد Ads صالحاً، وتهيئة UMP والجمهور والخصوصية، ووحدات إعلانية بمعرّفات اختبار منفصلة عن معرّفات الإنتاج، وتهيئة Debug مناسبة.

لا تستخدم مفاتيح إنتاج أو أسراراً أو حسابات شخصية، ولا ترسل طلبات تحميل إعلان حقيقية لمجرد بناء المشروع.

عند إعادة استخدام `AndroidExporterTests`، يجب أن تكون دورة الحياة صريحة: إعداد Fixture، إيقاف Patch الذي يستبدل تنزيل Gradle Wrapper قبل البناء الحقيقي، ثم تنظيف مضمون في `finally`. لا يجوز أن تتسرب حالة Mock إلى عملية البناء.

## 6. عقد Gradle

يجب تنفيذ المهام التي تغطي المراحل المطلوبة:

```text
:app:processDebugMainManifest
:app:compileDebugJavaWithJavac
:app:compileDebugAndroidTestJavaWithJavac
:app:assembleDebug
```

- `processDebugMainManifest`: يثبت أن Manifest Merger أكمل الدمج.
- `compileDebugJavaWithJavac`: يثبت ترجمة مصادر Java الرئيسية، بما فيها AdMob bridge، باستخدام الاعتماديات الفعلية.
- `compileDebugAndroidTestJavaWithJavac`: يثبت ترجمة مصادر Android الاختبارية، ولا يثبت تنفيذها.
- `assembleDebug`: يثبت اكتمال مسار بناء Debug والتعبئة وإنتاج الحزمة.

استخدم خيارات مناسبة لبيئة CI مثل `--no-daemon` و`--console=plain` و`--stacktrace`. يجب تحديد مهلة تنفيذ معقولة، وتحويل تجاوزها إلى فشل واضح لا تعليق غير محدود.

على Windows، استدعِ Wrapper عبر `cmd.exe /d /c` عند الحاجة، مع تمرير الوسائط كقائمة arguments وتجنب shell لصياغة أمر قابل للحقن. وعلى Unix استخدم `gradlew` بعد التحقق من وجوده وصلاحيته.

إذا أضيف تشغيل instrumentation عبر متغير مستقل، فيجب أن يظل اختيارياً ومشروطاً بجهاز أو Emulator متصل ومهيأ. يجب فصل نتيجته عن نتيجة الترجمة والتعبئة وحدهما.

## 7. التحقق من Manifest المدمج

وجود Manifest في المصدر غير كافٍ؛ المطلوب فحص الناتج الذي أنشأه Manifest Merger.

يجب التحقق من وجود مجلد المخرجات، والعثور على ملف `AndroidManifest.xml` مدمج وفق بنية إصدار AGP المثبت، وقراءته بترميز معلوم، والتأكد من بقاء Activity تشغيل اللعبة `com.gplatform.exportedgame.GPlatformGameActivity` وIntent التشغيل `android.intent.action.MAIN`.

ينبغي توسيع التحقق عند تطور العقد ليشمل Metadata اللازمة لـ AdMob، مثل App ID، وأي Permissions أو إعدادات يفرضها SDK أو التطبيق. يجب أن تستند التوقعات إلى عقد التصدير والقالب، لا إلى افتراضات غير موثقة. كما يجب ألا يعتمد اكتشاف المخرجات على مسار intermediates هش غير متوافق مع إصدارات AGP المختلفة.

## 8. التحقق من Java Bridge

يجب التحقق من وجود الملف المولد في مسار الحزمة المتوقع، مثل:

`app/src/main/java/com/example/samplegame/GPlatformAdMobBridge.java`

وجود الملف وحده لا يثبت سلامة محتواه؛ الدليل الأقوى على قابلية الترجمة هو نجاح `compileDebugJavaWithJavac` باستخدام اعتماديات SDK الفعلية.

يجب أن تتكامل هذه النتيجة مع `test_android_admob_bridge_contract.py` الذي يفحص عقوداً مصدرية مستقلة عن SDK، ومنها أنواع Load callbacks، وتوقيع واستدعاءات Reward callback، وحراسة الأحداث بهوية الطلب والجيل، وإبطال الطلبات عند teardown، ورفض عرض الإعلان عبر Activity قديمة، وتوحيد مسارات نتائج UMP وPrivacy Options.

الاختبار الساكن يثبت خصائص نصية محددة، واختبار Gradle يثبت الترجمة ضد واجهات المكتبات الفعلية. لا يغني أحدهما عن الآخر.

## 9. التحقق من APK

بعد نجاح `assembleDebug` يجب فحص مجلد مخرجات Debug، والعثور على APK مطابق للنمط المتوقع، والتأكد من وجود واحد على الأقل وأن حجمه غير صفري، مع تقديم مسار المخرجات عند الحاجة.

وجود APK غير فارغ يثبت إنتاج artifact فقط؛ ولا يثبت أن التطبيق يعمل أو أن جميع المكتبات الأصلية موجودة أو أن التثبيت سينجح على كل جهاز.

يمكن إضافة فحوص أعمق مستقلة لمحتويات APK، مثل DEX وManifest المعبأ والمكتبات الأصلية لكل ABI، ثم اختبارات التثبيت والتشغيل على جهاز. لا ينبغي ادعاء هذه الضمانات ما لم تنفذ فعلياً.

## 10. الأخطاء والتشخيص

عند فشل Gradle يجب إظهار الأمر المنفذ، ومجلد العمل، ورمز الخروج، وstdout وstderr، ومرحلة البناء إن أمكن، ومعلومات البيئة ذات الصلة غير السرية. عند ضخامة السجلات يمكن الاحتفاظ بآخر جزء ذي قيمة تشخيصية.

يجب التمييز بين:
- متطلبات بيئة مفقودة قبل بدء البناء (Skip).
- فشل Fixture أو التصدير.
- فشل تنزيل أداة أو اعتماد خارجي.
- فشل Manifest merger.
- فشل Java compilation.
- فشل Android test source compilation.
- فشل native build أو APK packaging.
- فشل فحص المخرجات بعد اكتمال Gradle.

لا تحول فشلاً حدث بعد بدء البناء إلى Skip لمجرد أن سببه غير معروف. لا تطبع كلمات مرور أو مفاتيح توقيع أو Tokens أو أسراراً من متغيرات البيئة.

## 11. التنظيف وإدارة الموارد

يجب تحرير TemporaryDirectory وملفات Manifest والمشروع المصدّر والسجلات المؤقتة وأي Patch أو Mock مستخدم. يجب تنفيذ التنظيف في `finally` حتى عند فشل التصدير أو انتهاء مهلة Gradle أو فشل فحص APK. لا يجوز حذف أي مسار خارج مجلد الاختبار المؤقت.

إذا أريد الاحتفاظ بمخرجات الفشل، فيجب أن يكون ذلك خياراً صريحاً بمسار معلوم، وألا يؤدي إلى تسريب أسرار.

## 12. طبقات الاختبار المتكاملة

| الطبقة | الاختبار أو الدليل | ما يثبته |
|---|---|---|
| Python Export Contract | `test_android_exporter.py` | صحة عقود التحقق والتوليد وفق اختبارات Python. |
| Java Bridge Static Contract | `test_android_admob_bridge_contract.py` | خصائص مصدرية محددة في Java Bridge دون Android SDK. |
| Android Gradle Integration | هذا الاختبار | Manifest merge وJava compilation وAndroid test compilation وAPK Debug. |
| Level 6 Native Runtime | `GPlatformAndroidAdsRuntimeTests` | منطق Runtime الأصلي وعقد C ABI عبر اختبارات المضيف. |
| Connected Instrumentation | `connectedDebugAndroidTest` | تنفيذ اختبارات Android على جهاز أو Emulator متصل. |
| Live Device / SDK Acceptance | اختبارات جهاز موثقة | سلوك GMA وUMP وActivity وJNI وRuntime في بيئة Android. |

يجب عرض نتيجة كل طبقة بصورة مستقلة؛ لا تجمعها في PASS واحد يوحي بأن جميع الطبقات نجحت.

## 13. التشغيل

### اختبارات Python السريعة

من جذر المستودع:

```powershell
python -m unittest discover -s Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Tests -p "test_*.py" -v
```

يجب أن يبقى اختبار Gradle متخطياً ما لم يتم تفعيله صراحة.

### اختبار تجميع AdMob

```powershell
$env:GPLATFORM_ANDROID_ADMOB_JAVA_COMPILE = "1"
$env:ANDROID_SDK_ROOT = "C:\Android\Sdk"
python -m unittest discover -s Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Tests -p "test_android_admob_java_compile.py" -v
```

يمكن استخدام `ANDROID_HOME` بدلاً من `ANDROID_SDK_ROOT`.

### Android instrumentation اختيارياً

يتطلب هذا المسار جهازاً أو Emulator متصلاً:

```powershell
$env:GPLATFORM_ANDROID_ADMOB_JAVA_COMPILE = "1"
$env:GPLATFORM_ANDROID_ADMOB_INSTRUMENTATION = "1"
$env:ANDROID_SDK_ROOT = "C:\Android\Sdk"
adb devices
python -m unittest discover -s Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Tests -p "test_android_admob_java_compile.py" -v
```

نجاح instrumentation يثبت فقط الاختبارات التي نفذت فعلياً؛ ولا يثبت تلقائياً سلوك SDK الحي أو توفر الإعلانات.

## 14. معايير القبول

- [ ] البناء الثقيل لا يعمل افتراضياً دون تفعيل صريح.
- [ ] يكتشف SDK من متغير بيئة موثق ويتحقق من المسار.
- [ ] يستخدم Fixture صالحاً مشتركاً مع اختبارات Android Exporter.
- [ ] يستخدم إعداد AdMob/UMP صالحاً وخالياً من أسرار الإنتاج.
- [ ] يوقف أي Mock لتجهيز Wrapper قبل البناء الحقيقي.
- [ ] يولد مشروعاً داخل مجلد مؤقت معزول.
- [ ] يستخدم Gradle Wrapper والإصدارات المثبتة.
- [ ] ينفذ Manifest merge وJava compilation وAndroid test compilation وDebug APK assembly.
- [ ] يقدم تشخيصاً مفيداً عند الفشل أو انتهاء المهلة.
- [ ] يفحص Manifest المدمج ويتحقق من Activity وLauncher Intent.
- [ ] يتحقق من وجود Java bridge المولد.
- [ ] يتحقق من وجود APK غير فارغ.
- [ ] ينظف الموارد المؤقتة مهما كانت النتيجة.
- [ ] لا يدعي اختبار SDK الحي أو JNI أو تشغيل اللعبة دون أدلة الطبقة المناسبة.
- [ ] يميز بوضوح بين Skip وPASS وFAIL.
- [ ] يقيد النتائج بإصدارات Toolchain المعلنة.

هذه القائمة مواصفة قبول، وليست تقرير نجاح. يجب إثبات كل بند بالتنفيذ والفحص.

## 15. متطلبات التطوير والصيانة

1. حدّث الاختبار عند تغيير Schema أو Template أو مسارات Java أو مهام Gradle أو بنية مخرجات AGP.
2. حدّث توقعات Manifest وJava Bridge بما يتفق مع العقد الجديد.
3. لا تكرر بيانات مصدر الحقيقة إذا كانت موجودة في Toolchain Lock أو Template أو Export Manifest.
4. لا تعتمد على ترتيب غير مضمون لملفات Manifest أو APK.
5. لا تجعل ترجمة Java تعتمد على حسابات خارجية أو مخزون إعلاني حي.
6. حافظ على أسماء واضحة ورسائل فشل قابلة للصيانة.
7. راعِ Windows وLinux حيث يدعمهما المشروع.
8. اجعل الاختبار حتمياً قدر الإمكان وخالياً من بيانات المستخدم والأسرار.
9. لا تشغّل GitHub Actions ولا تعِد تشغيل أي Workflow تلقائياً بعد توثيق أو تعديل المستودع؛ تشغيل Workflows يبقى بيد مالك المستودع.

## 16. المرجعيات الداخلية

- `Tests/test_android_admob_java_compile.py` — اختبار بناء AdMob المتكامل.
- `Tests/test_android_exporter.py` — Fixture واختبارات عقد التصدير.
- `Tests/test_android_admob_bridge_contract.py` — عقود Java Bridge الساكنة.
- `Tests/README.md` — خريطة طبقات اختبار Android وطريقة تشغيلها.
- `Exporter/python/gplatform_android_exporter.py` — مولّد مشروع Android والتحقق من إعداد Ads.
- `Exporter/python/gplatform_android_toolchain.py` — سياسة الأدوات وإصداراتها.
- `Templates/AndroidApplicationTemplate/` — ملفات التطبيق وGradle وManifest وJava Bridge.
- `Templates/AndroidApplicationTemplate/app/src/main/java/com/gplatform/exportedgame/GPlatformAdMobBridge.java.in` — مصدر قالب جسر الإعلانات.
- اختبارات Level 6 Android Ads Runtime — عقد Runtime الأصلي وC ABI.

يجب تحديث هذه المراجع إذا تغيرت أسماء الملفات أو مساراتها.

## 17. الخلاصة الهندسية

هذا الاختبار بوابة تحقق لبناء مشروع Android مولّد ومهيأ بإعلانات AdMob. قيمته أنه ينقل التحقق من النصوص والقوالب إلى أدوات Android الحقيقية: Manifest Merger وJava compiler وAndroid Gradle Plugin وAPK packaging.

نجاحه يعني أن مسار البناء المحدد اجتاز التحقق على بيئة الأدوات المستخدمة؛ ولا يعني أن الإعلانات أو الموافقة أو JNI أو Runtime تعمل على جهاز حقيقي. الفصل الدقيق بين الأدلة هو أساس موثوقية منظومة الاختبار في GPlatform.

**GPlatform — اختبارات بناء قابلة للتكرار، ونتائج محددة النطاق، وأدلة لا تتجاوز ما تم التحقق منه فعلياً.**
