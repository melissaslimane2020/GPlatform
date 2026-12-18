# تكامل Android SDK Build Tools الإنتاجي في GPlatform

## 1. القرار المعماري

المالك الوحيد لهذا التكامل هو Level 2 Android Exporter / Packaging Pipeline / Artifact Validator.

- Gradle Wrapper وAndroid Gradle Plugin (AGP) هما منسق البناء والتعبئة.
- Android SDK Build Tools توفر الأدوات التنفيذية منخفضة المستوى التي يستدعيها AGP.
- لا ينشئ Level 2 مسار AAPT2 أو D8 أو R8 أو zipalign أو apksigner موازياً لمسار AGP.
- بعد انتهاء Gradle، ينفذ Level 2 فحوصاً مستقلة للـ artifact النهائي، لكنه لا يعيد تعبئته أو تعديله أو توقيعه مرة ثانية.
- تبقى ملكية AssetCooking وRenderer وRuntime وAudio في مستوياتها. لا تحول AAPT2 ملفات اللعبة إلى Android resources.

## 2. مصدر الحقيقة وإصدار Build Tools

القفل الحالي في `Exporter/toolchain/android-toolchain.lock.json` يحدد:

| العنصر | الإصدار |
|---|---:|
| AGP | 9.4.0 |
| Gradle Wrapper | 9.6.0 |
| JDK | 17 |
| compileSdk / targetSdk / minSdk | 36 / 36 / 29 |
| Android SDK Build Tools | 36.0.0 |

قيمة Build Tools ليست تخميناً في التنفيذ الحالي، بل قيمة صريحة في `sdk.buildTools` داخل Toolchain Lock. لا يغيّر Resolver هذه القيمة تلقائياً ولا يختار أحدث مجلد مثبت.

يجب أن يطابق:
1. المسار `<SDK>/build-tools/36.0.0`.
2. قيمة `Pkg.Revision` في `source.properties`.
3. وجود أدوات AAPT2 وzipalign وapksigner الفعلية للمضيف.
4. صلاحية التنفيذ على أنظمة Unix، مع استخدام نقطة الدخول الصحيحة على Windows.

يصدر Resolver مكوناً باسم `android-sdk-build-tools` مع revision الفعلية، والمسارات المحلولة للأدوات، والأدوات المفقودة، ورمز تشخيص مستقل مثل `MissingPackage` أو `RevisionMismatch` أو `MissingExecutable` أو `PermissionDenied`. لا تكفي أسماء الملفات لإعلان الحزمة متوافقة.

## 3. الأدوات ومسؤولياتها

| الأداة | مسؤوليتها | سياسة GPlatform |
|---|---|---|
| AAPT2 | ترجمة وربط Android resources وفحص Manifest المعبأ | AGP يدير compile/link؛ Level 2 يستخدم dump للفحص النهائي |
| D8 | تحويل bytecode إلى DEX | AGP يديرها؛ Level 2 يتحقق من وجود DEX الأساسي |
| R8 | shrinking/optimization/obfuscation عند تفعيلها | لا يُفعّل تعطيل/تفعيل مستقل خارج إعداد variant؛ يجب حفظ mapping عند تشغيله |
| zipalign | محاذاة APK | AGP يجهز APK؛ Level 2 يشغّل check فقط ولا يعيد المحاذاة |
| apksigner | توقيع APK والتحقق منه | AGP يتولى التوقيع؛ Level 2 يتحقق من الشهادة والتوقيع |
| jarsigner/keytool | توقيع/فحص توقيع AAB | AAB يستخدم JAR signing، وليس apksigner |
| bundletool | تحويل AAB إلى APK set واختبار حزمة التوزيع | أداة مستقلة عن Build Tools؛ مسارها يمر عبر إعداد خارجي صريح |

لا يمرر AAB إلى apksigner. ولا يعامل AAB كملف قابل للتثبيت مباشرة.

## 4. حل الأدوات على Windows وmacOS وLinux

Build Tools Resolver يفحص `source.properties` قبل اعتماد المجلد. ثم يحل نقاط الدخول:
- Windows: `aapt2.exe` و`zipalign.exe` وملف apksigner JAR داخل `lib/apksigner.jar`، ويشغله عبر JDK باستخدام `java -jar` بدلاً من الاعتماد على batch shell.
- macOS/Linux: `aapt2` و`zipalign` و`apksigner` مع التحقق من صلاحية التنفيذ.

تظل SDK خارج مستودع Git. لا يثبت Resolver أي حزمة، ولا ينزل Build Tools، ولا يغير PATH أو إعدادات IDE، ولا يكتب `local.properties`، ولا يقرأ أسرار التوقيع.

## 5. تكامل AGP وGradle

المسار الرسمي:

1. Level 2 يولد مشروع Android ويثبت AGP وSDK policy في القالب.
2. Gradle Wrapper يشغل task المطابق للـ variant ونوع artifact.
3. AGP يدير AAPT2 وD8/R8 وpackaging وZIP alignment وsigning وفق إعدادات المشروع.
4. Level 2 يكتشف artifact عبر `output-metadata.json` الذي ينتجه AGP، ويتحقق من نوع artifact واسم variant وABI filters ومسار الملف.
5. يرفض Level 2 غياب metadata أو تعدد المخرجات غير المحسوم. لا يخمن اسم APK/AAB ولا يبحث عشوائياً في مجلدات build.

لا تعتمد آلية جمع المخرجات على أسماء internal tasks أو مسارات AGP الداخلية. أسماء Gradle tasks المستخدمة للبناء هي واجهة CLI المعتادة للمشروع المولد، أما تحديد الملف الناتج فيستند إلى output metadata.

## 6. APK validation

بعد نجاح `assemble` يتحقق Level 2 من:
- ZIP integrity ووجود AndroidManifest.xml.
- applicationId وقائمة permissions الدقيقة باستخدام AAPT2.
- وجود `classes.dex` الأساسي.
- وجود GPlatform runtime manifest.
- وجود GameActivity host وكل المكتبات المعلنة لكل ABI.
- فحص كل ملف `.so` داخل APK، بما فيها مكتبات الطرف الثالث، والتحقق من ELF PT_LOAD alignment لمتطلبات 16 KiB.
- صحة APK signature عبر apksigner.
- تطابق SHA-256 certificate fingerprint مع pin عند Release.
- ZIP alignment عبر `zipalign -c -P 16 -v 4`.

هذه فحوص مستقلة: ZIP alignment لا يثبت ELF 16 KiB compatibility. كما أن التوقيع الصحيح لا يثبت أن التطبيق يعمل.

## 7. AAB validation وbundletool

AAB يوقع عبر مسار Gradle/AGP ويفحص عبر `jarsigner` و`keytool`. بعد التحقق من شهادة AAB، يتطلب مسار AAB في أداة Level 2 إعداد bundletool صريحاً:

- متغير البيئة `GPLATFORM_ANDROID_BUNDLETOOL` يشير إلى bundletool JAR أو executable موثوق.
- متغير `GPLATFORM_ANDROID_BUNDLETOOL_VERSION` يثبت رقم الإصدار المتوقع؛ يتحقق Level 2 من خرج `bundletool version` ويرفض أي اختلاف.
- لا يثبت GPlatform bundletool ولا يخمن إصداره ولا ينزله تلقائياً.
- تنفذ الأداة `bundletool build-apks --mode=universal` لإنتاج APK set.
- يتحقق Level 2 من سلامة ملف `.apks`، ويستخرج `universal.apk`، ثم يعيد فحوص APK البنيوية والتوقيع والمحاذاة وDEX وABI وELF.
- توقيع APK الاختباري الناتج من bundletool ليس بديلاً عن التحقق من شهادة AAB الأصلية، ولا يثبت Google Play App Signing.

إنشاء APK set لا يعني تثبيته. التثبيت وتشغيل اللعبة واختبار المشهد والصوت ودورة الحياة تبقى Device Runtime Gates مستقلة. لا يعلن التقرير `publicationReady=true` بناءً على bundletool وحده.

## 8. DEX وR8 وmapping

يتحقق Artifact Validator من وجود DEX الأساسي في APK وAAB. إعداد القالب الحالي لا يفعّل minification في Release، لذلك لا يدعي وجود R8 mapping file أو نجاح obfuscation.

عند اعتماد R8 مستقبلاً:
- تضاف قواعد keep محددة لواجهات JNI وreflection والتسلسل.
- يجب أن يكون mapping.txt موجوداً لكل Release variant عند تفعيل minification.
- يربط mapping بـ sourceRevision وexportId وversionCode وartifact SHA-256.
- تحفظ الملفات في مخزن تشخيص خاص ولا تنشر للعامة.
- تختبر JNI/reflection بعد التصغير على جهاز فعلي.

لا يجوز إخفاء غياب mapping عندما يكون R8 مفعلاً.

## 9. أمن التوقيع

- Debug signing للتطوير فقط.
- Release يتطلب signingPolicy=external وsourceRevision ثابتاً وبصمة شهادة SHA-256 معتمدة.
- يقرأ مسار البناء أسرار Release من متغيرات البيئة المحمية: `GPLATFORM_ANDROID_KEYSTORE` و`GPLATFORM_ANDROID_KEYSTORE_PASSWORD` و`GPLATFORM_ANDROID_KEY_ALIAS` و`GPLATFORM_ANDROID_KEY_PASSWORD`.
- لا تطبع كلمات المرور أو محتوى keystore أو قيم الأسرار في logs أو build reports.
- لا تدخل keystore أو passwords أو private keys في Git أو المشروع المولد.
- لا يعدل APK بعد توقيعه ولا يعيد توقيعه بعد فحصه.
- يميز التقرير بين upload certificate وGoogle Play app-signing certificate عندما يكون Play App Signing مستخدماً؛ بصمة الشهادة المرصودة لا تثبت وحدها هوية شهادة التوزيع النهائية لدى Google Play.

## 10. تقرير Artifact وProvenance

يحتفظ تقرير Level 2 بـ:
- المصدر وexportId وvariant وGradle task.
- Gradle JVM وToolchain Resolver report.
- نوع artifact ومساره وحجمه وSHA-256.
- DEX files وABI والمكتبات native وELF alignment.
- Manifest policy وAPK/AAB signature وcertificate fingerprint.
- ZIP alignment لـ APK.
- APK set وuniversal APK report عند AAB.
- سجلات Gradle ونتائج الفحوص.

لا تتضمن التقارير أسرار التوقيع. وتبقى `deviceRuntimeTested=false` و`releaseGate.publicationReady=false` إلى أن تسجل بوابة مستقلة تثبيتاً وتشغيلاً ومشهداً مرسوماً واختبارات lifecycle/input/audio وبيئة 16 KiB.

## 11. الاختبارات

اختبارات Level 2 تغطي:
- مطابقة Build Tools revision ووجود ملفات الأدوات التنفيذية.
- كشف revision mismatch وmissing executable.
- اكتشاف APK/AAB من AGP output metadata.
- رفض metadata المفقودة أو الغامضة أو مسارات الخروج من مجلد المخرجات.
- اشتراط bundletool لمسار AAB.
- إنشاء APK set والتحقق من universal APK عبر اختبارات محاكاة.
- DEX presence وAPK/AAB signature وZIP/ELF validation.

تشغيل الاختبارات على بيئة مطور:

```sh
python -m unittest discover -s Tests -p "test_android_*.py" -v
```

ثم على SDK/JDK/NDK مطابق للقفل:

```sh
python gplatform_android_toolchain.py --project-dir <generated-project>
python gplatform_android_build.py --project-dir <generated-project> --variant debug --artifact apk
python gplatform_android_build.py --project-dir <generated-project> --variant release --artifact aab
```

يتطلب AAB أيضاً ضبط `GPLATFORM_ANDROID_BUNDLETOOL`. لا تعتبر الاختبارات الوحدوية بديلاً عن Gradle build حقيقي أو جهاز Android.

## 12. حدود القبول الحالية

التغييرات البرمجية تحقق تكاملاً أقوى في اكتشاف Build Tools، واستخدام AGP output metadata، والتحقق من DEX، وفحص APK، وإنتاج APK set من AAB عبر bundletool المهيأ خارجياً.

لكن لا يجوز وصف منظومة Android كاملة بأنها Production Ready قبل تشغيل الاختبارات على SDK فعلي، وبناء APK/AAB فعليين، والتحقق من التوقيع الحقيقي، وتثبيت APK/APK set، وتشغيل لعبة GPlatform فعلية مع Renderer وRuntime وAudio على الأجهزة المستهدفة. كما أن فحص ELF لا يغني عن اختبار جهاز يستخدم 16 KiB page size.

## 13. المراجع الرسمية

- https://developer.android.com/tools/releases/build-tools
- https://developer.android.com/tools/aapt2
- https://developer.android.com/tools/apksigner
- https://developer.android.com/tools/zipalign
- https://developer.android.com/studio/publish/app-signing
- https://developer.android.com/guide/app-bundle
- https://developer.android.com/tools/bundletool
- https://developer.android.com/guide/practices/page-sizes
- https://developer.android.com/build/building-cmdline
