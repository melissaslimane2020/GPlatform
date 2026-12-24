# VerifyAndroidApplicationIntegration.cmake — المواصفة الهندسية النهائية للتحقق من تكامل Configuration مع تطبيق Android

> **الملف المستهدف:** `Levels/Level_1_Foundation/Configuration/Tests/VerifyAndroidApplicationIntegration.cmake`  
> **الوثيقة المرافقة:** `VerifyAndroidApplicationIntegration.cmake.README.md`  
> **المالك:** Level 1 — Foundation / Configuration  
> **النطاق:** عقد تكامل المصدر بين Configuration وAndroid Application Template  
> **نوع الوثيقة:** مواصفة معيارية (Normative Specification) تصف ما يجب أن يحققه الملف عند اكتماله.  
> **قاعدة الإثبات:** نجاح هذا الفحص الساكن لا يثبت وحده نجاح Gradle packaging أو JNI runtime أو Android Keystore على جهاز فعلي.

---

## 1. الغرض والمسؤولية

يجب أن يكون `VerifyAndroidApplicationIntegration.cmake` اختبار عقد تكامل ساكن (Static Integration Contract Test) موثوقاً يتحقق من أن تطبيق Android المُصدّر من GPlatform يحتوي على نقاط الربط الضرورية لنظام Configuration، وأن تسلسل التهيئة الأصلي لا يسمح بإنشاء Runtime قبل تجهيز مزود حماية الأسرار المعتمد على Android Keystore.

هذا الملف ليس:
- بديلاً عن بناء Android Gradle أو NDK.
- بديلاً عن اختبارات Android Instrumentation.
- اختباراً مباشراً لتشفير AES-GCM أو سلامة Android Keystore.
- اختباراً شاملاً لسلامة JNI أو صلاحية جميع مؤشرات JNI.
- اختباراً لنجاح تشغيل التطبيق أو حفظ Configuration فعلياً على جهاز.
- مكاناً لتنفيذ منطق الحماية أو تهيئة Android runtime.
- مبرراً لادعاء أن Android مدعوم تشغيلياً لمجرد نجاح فحص النصوص.

يجب أن يجيب الاختبار عن سؤال محدد: **هل يحتوي Android Application Template ومصدر Native Host على عقود التكامل المصدرية الضرورية، وهل ترتيب التهيئة المعلن متوافق مع متطلبات Configuration؟**

يجب أن تكون النتيجة حتمية، مستقلة عن الجهاز، قابلة للتشغيل من CTest على بيئة البناء المضيفة، ذات رسائل فشل دقيقة، ودون تعديل ملفات المشروع أو البيئة.

## 2. موقع الملكية والحدود المعمارية

الموضع الرسمي للاختبار:

```text
Levels/Level_1_Foundation/Configuration/Tests/
  VerifyAndroidApplicationIntegration.cmake
  VerifyAndroidBridgeParity.cmake
  CMakeLists.txt
  TEST_MATRIX.md
```

الملفات الخارجية التي يشير إليها عقد التكامل تقع ضمن ملكياتها الأصلية، ولا تنتقل ملكيتها إلى Configuration بسبب فحصها:

- Android Application Template مملوك لمنظومة Android في Level 2.
- `ConfigurationSecretBridge.java` هو جسر Java/Android Keystore.
- `AndroidSecretProtector.cpp` هو محول الحماية الأصلي الذي يملك حدود JNI.
- `GameActivityHost.cpp` يملك تسلسل تهيئة التطبيق وبدء Runtime.
- `app/build.gradle.kts` يملك إعدادات تطبيق Android ومهام Gradle والتغليف.
- اختبارات `app/src/androidTest` تملك إثبات السلوك على Android device/emulator.

دور هذا الملف هو التحقق من عقد الربط بين هذه المكونات، لا إعادة تنفيذها ولا نسخ منطقها. يجب أن يظل الاختبار في Level 1 لأن العقد الذي يحميه هو شرط أمان وتكامل خاص باستهلاك Configuration على Android.

يجب ألا ينشئ الاختبار اعتماداً دائرياً بين Level 1 وLevel 2، وألا ينقل ملفات Android أو يغيّر ملكيتها أو يفرض على Android Template تضمين منطق داخلي تابع للاختبارات.

## 3. المبدأ الحاكم: طبقات إثبات مستقلة

يجب تقسيم إثبات التكامل إلى طبقات لا يجوز دمج نتائجها أو تسميتها باسم واحد مضلل:

| الطبقة | ما تثبته | ما لا تثبته |
|---|---|---|
| Static source contract | وجود المصادر المطلوبة، موضع Java Bridge، وعقود ترتيب التهيئة والفشل | بناء APK أو تشغيل JNI |
| Bridge parity | تطابق النسخة المرجعية والنسخة المعبأة في Template وفق اختبار التماثل | أن Gradle أدرج المصدر فعلياً في APK |
| Gradle packaging/build | نجاح Gradle في تجميع التطبيق وإثبات إدراج Java classes المطلوبة | أن التطبيق يعمل على جهاز أو أن Keystore نجح |
| Android Instrumentation | سلوك Java Bridge مع Android Keystore الحقيقي على جهاز أو محاكي | سلامة دورة JNI الأصلية ما لم تُستدعَ صراحة |
| Native JNI round-trip | نجاح انتقال السر من واجهة Configuration الأصلية إلى Java bridge والعودة عبر JNI | سلامة كل تكاملات التطبيق الأخرى |
| Application/device smoke | بدء التطبيق وتهيئة Configuration واستخدامه ضمن سيناريو جهاز حقيقي | تغطية كل الأجهزة والإصدارات والسياسات |

يجب أن يعرض كل مستوى نتيجة مستقلة مثل `PASS` أو `FAIL` أو `BLOCKED` أو `NOT RUN` وفق آلية التقرير التي تملكه. لا يجوز تحويل `NOT RUN` إلى `PASS`، ولا اعتبار غياب Android SDK نجاحاً.

## 4. مصادر الحقيقة ومسارات الملفات

يجب أن يحدد الاختبار مساراته انطلاقاً من:

```cmake
CMAKE_CURRENT_LIST_DIR
```

ولا يجوز افتراض أن مجلد العمل الحالي هو جذر المستودع. يجب أن تعمل الاستدعاءات من:
- جذر بناء GPlatform.
- مجلد بناء منفصل (out-of-source build).
- تشغيل مباشر عبر `cmake -P`.
- CTest من مجلد البناء.
- مسار مصدر يحتوي على مسافات.
- مسارات Windows وLinux وmacOS المضيفة، مع احترام دعم CMake الفعلي.

يجب أن يكون جذر Android Template محدداً من المسار النسبي المعروف انطلاقاً من مجلد الاختبار، مع تطبيع المسار والتحقق من وجوده. لا يجوز بناء المسار من `CMAKE_SOURCE_DIR` أو `PROJECT_SOURCE_DIR` على افتراض أن المشروع المستدعي هو GPlatform، لأن `cmake -P` قد يعمل دون مشروع CMake نشط.

المصادر الأساسية التي يجب أن يحددها العقد بوضوح:

1. `app/build.gradle.kts` — إعداد Gradle الفعلي.
2. `app/src/main/java/com/gplatform/configuration/ConfigurationSecretBridge.java` — جسر Java الذي يجب أن يكون ضمن التطبيق.
3. `app/src/main/cpp/GameActivityHost.cpp` — نقطة تهيئة JNI قبل إنشاء Runtime.
4. `app/src/main/cpp/CMakeLists.txt` — تعريف بناء Native Host ومصادره واعتماداته.
5. `app/src/main/AndroidManifest.xml` — هوية التطبيق وخصائص النشاط/التطبيق ذات الصلة بالعقد، إذا كان الاختبار يقرر التحقق منها.
6. مصدر Configuration المرجعي في Level 1، ويجري اختبار تطابقه مع نسخة Template بواسطة `VerifyAndroidBridgeParity.cmake` لا بتكرار المقارنة هنا.

يجب ألا تصبح قائمة الملفات المطلوبة ثابتة بلا تفسير. كل ملف مطلوب يجب أن يرتبط بعقد واضح؛ وكل ملف غير مطلوب لا ينبغي فرضه لمجرد وجوده في الشجرة.

## 5. العقود المصدرية الإلزامية

### 5.1 وجود ملفات التكامل

يجب التحقق من وجود كل ملف لازم قبل قراءته. عند غياب ملف:
- يصدر `FATAL_ERROR` يذكر اسم العقد والملف والمسار الكامل.
- يتوقف الاختبار قبل أي `file(READ)` لذلك الملف.
- لا يستخدم مسار بديل صامتاً ولا يبحث عن نسخة عشوائية في المستودع.
- لا ينشئ ملفات أو مجلدات لتعويض النقص.

يجب التحقق من أن المسارات المطلوبة ملفات فعلية وليست مجلدات تحمل الأسماء نفسها. وعند استخدام `REAL_PATH` يجب التعامل بوضوح مع المسارات غير الموجودة، وعدم السماح لملف متوقع أن يحل إلى مسار خارج جذر المستودع بسبب symlink غير مقصود.

### 5.2 موضع Java Bridge ضمن Android source set

يجب أن يكون `ConfigurationSecretBridge.java` جزءاً من مصدر التطبيق الفعلي، لا مجرد ملف موجود في شجرة المصدر المرجعية.

الحد الأدنى لعقد المصدر هو وجوده تحت:

```text
app/src/main/java/com/gplatform/configuration/
```

ويجب أن يتطابق مسار الحزمة مع تصريح Java:

```java
package com.gplatform.configuration;
```

يجب عدم الاكتفاء بالعثور على اسم الملف في مكان آخر، أو في `src/test` أو `src/androidTest`، لأن ذلك لا يجعله جزءاً من التطبيق الذي يعمل في الإنتاج.

إذا خصص Android Gradle Plugin إعدادات `sourceSets` في المستقبل، فلا ينبغي رفض كل تخصيص بصورة عمياء؛ فقد يكون التخصيص صحيحاً ويضم المصدر صراحة. المطلوب هو إثبات أن مصدر Java الفعلي يظل ضمن variant/source set الذي يدخل التطبيق النهائي. ولأن تحليل Kotlin DSL بتعبيرات CMake وحدها غير موثوق، يجب أن يكون إثبات source-set الفعلي مسؤولية Gradle verification task أو اختبار packaging مستقل، مع بقاء هذا الملف مسؤولاً عن عقد المصدر الساكن.

### 5.3 تهيئة JNI قبل إنشاء Runtime

يجب أن يتحقق الاختبار من ترتيب واضح لا لبس فيه:
1. الحصول على `android_app` وActivity وJavaVM وJNIEnv بصورة صالحة.
2. إرفاق thread بـ JVM عند الحاجة، مع فصل thread فقط إذا كان الاختبار/المسار هو من قام بإرفاقه.
3. تهيئة Android Configuration Secret Protector وربط Application Context وجسر Java.
4. التأكد من أن نتيجة التهيئة تُعامل كشرط قبل السماح بإنشاء Runtime.
5. إنشاء Runtime بعد نجاح شرط التهيئة فقط.

لا يكفي وجود استدعاء التهيئة ووجود استدعاء إنشاء Runtime في الملف؛ يجب أن يثبت العقد أن مسار التنفيذ الذي ينشئ Runtime لا يمكنه تجاوز نتيجة التهيئة. يجب ألا يعتمد الفحص على ترتيب نصي سطحي إذا كان يمكن نقل أحد الاستدعاءين إلى دالة مساعدة أو مسار تحكم آخر.

إذا كان التحقق الساكن لا يستطيع إثبات تدفق التحكم كاملاً، فيجب أن يصرح بذلك في رسالة النجاح والوثيقة، ويُستكمل الإثبات باختبار Native/Instrumentation مخصص. لا يجوز وصف مقارنة موضعي النص بأنها تحليل تدفق تحكم كامل.

### 5.4 Fail-Closed عند فشل الحماية

إذا فشلت تهيئة Android Keystore bridge، يجب ألا يُنشأ Runtime في حالة تسمح بقراءة أو كتابة أسرار Configuration دون مزود حماية صالح.

يجب أن يثبت العقد:
- فشل التهيئة لا يتحول إلى نجاح افتراضي.
- لا يوجد fallback إلى تخزين نص صريح أو مفتاح ثابت مضمّن.
- لا يتم تعطيل حماية الأسرار بصمت.
- تظهر حالة فشل تشخيصية لا تحتوي على السر أو محتوى إعدادات حساس.
- لا يُسمح باستعمال واجهة Configuration السرية قبل نجاح التهيئة.
- يجب تنظيف موارد JNI التي تم إنشاؤها جزئياً عند الفشل.

ينبغي أن تكون رسالة الخطأ ثابتة ودلالية، لكن لا ينبغي أن يعتمد الاختبار على جملة إنجليزية طويلة قابلة لإعادة الصياغة إذا كان من الممكن التحقق من ثابت خطأ أو رمز حالة أو عقد صريح أكثر استقراراً.

### 5.5 عقد Java Bridge

يجب أن يكون وجود الجسر وتكامله متوافقين مع واجهة الحماية التي يتوقعها Native Protector. تشمل العناصر التي يجب الحفاظ عليها:
- اسم الحزمة والصنف وطرق Java العامة المطلوبة.
- توقيعات JNI الدقيقة، بما فيها نوع Context وأنواع byte arrays ومعامل alias عند فك التشفير.
- عدم السماح بتمرير alias اعتباطي من المستدعي.
- استخدام Android Keystore كمخزن للمفاتيح.
- استخدام AES/GCM/NoPadding مع IV عشوائي ومتطلبات مصادقة مناسبة.
- إبقاء قراءة الإصدارات التاريخية المدعومة منفصلة عن مفتاح الكتابة الحالي.
- مسح مخازن plaintext المؤقتة حيثما أمكن، وعدم الاحتفاظ بنسخ غير لازمة.
- فشل فك التشفير عند العبث أو فقدان المفتاح أو عدم توافق النسخة.

لا يعيد هذا الملف اختبار الخوارزمية أو التشفير. تلك مسؤولية اختبارات Java Instrumentation واختبارات Configuration الأمنية.

## 6. ما يجب أن يفعله فحص CMake بالتحديد

يجب أن ينفذ الاختبار المراحل التالية بترتيب حتمي:

### المرحلة A — تهيئة الفحص

- التحقق من إصدار CMake الأدنى الذي يتطلبه الملف.
- تعريف أسماء محلية واضحة للمتغيرات والمسارات.
- عدم تغيير سياسات CMake العامة أو خيارات البناء.
- عدم تسريب متغيرات داخلية إلى نطاقات غير لازمة.
- عدم استخدام أوامر بناء أو تشغيل خارجية غير مطلوبة لهذا المستوى.

### المرحلة B — حل المسارات والتحقق منها

- اشتقاق المسارات من `CMAKE_CURRENT_LIST_DIR`.
- تطبيع المسارات وفحص الملفات المطلوبة.
- إظهار المسار الذي فشل تحديده.
- تجنب الاعتماد على مجلد العمل الحالي.
- عدم اتباع مسارات غير موثوقة إلى خارج المستودع.

### المرحلة C — قراءة المصادر

- قراءة الملفات بعد التحقق من وجودها.
- التحقق من أن القراءة نجحت وأن الملف غير فارغ عند اشتراط ذلك.
- استخدام متغيرات محلية مسبوقة باسم مميز مثل `_android_...`.
- عدم طباعة محتويات الملفات كاملة في سجل CTest.
- عدم طباعة أي أسرار أو بيانات مستخدم أو محتوى ملفات إعدادات.

### المرحلة D — التحقق من العقود

يجب أن تكون قواعد التحقق محددة وقابلة للصيانة، وأن تتحقق على الأقل من:
- المسارات الصحيحة للملفات.
- الحزمة/الصنف Java المتوقعين.
- موضع Java Bridge ضمن `src/main/java`.
- عدم وجود إعداد Gradle معروف يستبعد المصدر من التطبيق دون تضمين صريح بديل.
- وجود نقطة التهيئة الأصلية المطلوبة.
- وقوع التهيئة قبل إنشاء Runtime في مسار بدء التطبيق.
- ربط نتيجة التهيئة بمسار الفشل المغلق.
- عدم وجود fallback معروف يتيح تشغيل Configuration secrets دون حماية.
- عدم وجود تناقض واضح بين توقيع Java الذي يستدعيه Native Protector والعقد المتوقع.

يجب اختيار تحقق أكثر استقراراً من مطابقة تعليق أو رسالة log وحدها. يمكن استعمال markers/identifiers ذات معنى في الكود، أو اختبار بنيوي مستقل، أو تقرير صادر عن Gradle عند الحاجة.

### المرحلة E — إعلان النتيجة

يجب أن تكون رسالة النجاح دقيقة، مثلاً:

```text
Android Configuration static source contract passed.
This result does not prove APK packaging, JNI execution, or device Keystore behavior.
```

ويجب أن تتضمن رسائل الفشل:
- اسم العقد الذي لم يتحقق.
- الملف المسؤول.
- سبب الفشل.
- الإجراء المتوقع لإصلاحه عند الإمكان.

لا يجوز إصدار رسالة نجاح قبل اكتمال كل assertions التابعة لهذا الاختبار.

## 7. التعامل مع Gradle وAndroid variants

يجب ألا يتحول اختبار CMake الساكن إلى بديل جزئي وغير موثوق لـ Gradle. مسؤوليات Gradle المستقلة تشمل:
- التأكد من إدراج Java Bridge في variants المستهدفة.
- التأكد من أن Debug وRelease وأي Profile variant لا تستبعد الجسر عن غير قصد.
- التحقق من عدم وجود duplicate class أو source collision.
- بناء APK/AAB وفق variant المطلوب.
- فحص محتويات APK النهائية للتأكد من وجود class المطلوبة.
- التحقق من عدم تسرب إعدادات debug إلى Release.
- التحقق من إعدادات minSdk وSDK/NDK وABI وفق manifest وسياسة Android Platform.

يجب أن يبقى تشغيل Gradle اختيارياً خارج CTest الساكن عندما لا تكون Java/Android SDK متاحة على المضيف. عند تشغيله، يجب أن تكون النتيجة مسجلة كاختبار مستقل باسم واضح، مع الاحتفاظ برمز الخروج والسجل والـ variant والـ ABI المستخدمين.

لا يجوز أن يعلن اختبار CMake الحالي أن APK قد بُني أو أن Java class دخلت APK إذا لم يشغل Gradle أو يفحص الحزمة الفعلية.

## 8. العلاقة مع اختبارات Android Instrumentation وJNI

توجد طبقة Android Instrumentation مستقلة في Android Application Template. يجب أن تتولى هذه الطبقة التحقق من سلوك Android Keystore الحقيقي على جهاز أو محاكي، بما في ذلك:
- حماية سر وإعادته دون تغيير.
- تنظيف مخزن plaintext الممرر إلى دالة الحماية.
- فك تشفير envelope تاريخي مدعوم بعد تدوير مفتاح الكتابة.
- رفض ciphertext المعدل أو غير الصحيح.
- رفض alias غير معروف أو مفتاح تاريخي مفقود.
- الفشل المغلق عند حذف المفتاح المطلوب.
- تنظيف aliases الاختبارية قبل الاختبار وبعده.
- عدم لمس aliases الإنتاج أو حذف مفاتيح المستخدم.

كما يجب إضافة اختبار JNI أصلي متكامل يثبت:
1. بدء التطبيق وتهيئة Application Context.
2. نجاح `InitializeAndroidSecretProtector` عبر المسار الفعلي.
3. استدعاء ProtectSecret من واجهة Configuration الأصلية.
4. استدعاء UnprotectSecret واستعادة القيمة الأصلية.
5. رفض العبث بالبيانات أو فقدان المفتاح.
6. التعامل مع فشل Java exception دون ترك حالة JNI معلقة.
7. تشغيل الاستدعاء من thread أصلي مناسب والتحقق من attach/detach.
8. إغلاق الجسر وتحرير Global References بصورة سليمة.
9. عدم ظهور plaintext أو ciphertext أو مفاتيح أو بيانات حساسة في logs.

اختبار Java المباشر لا يثبت هذه النقاط الخاصة بـ JNI. ويجب عدم احتسابها تغطية مكتملة حتى ينفذ اختبار Native Instrumentation فعلياً.

## 9. التكامل مع CTest وملكية سجل الاختبارات

يجب تسجيل الاختبار من:

```text
Levels/Level_1_Foundation/Configuration/Tests/CMakeLists.txt
```

باستخدام اسم ثابت وفريد، وأمر CMake Script Mode واضح. يجب أن يظل الاختبار ضمن تصنيف Static Contract/Integration في:

```text
Levels/Level_1_Foundation/Configuration/Tests/TEST_MATRIX.md
```

يجب أن تتطابق ثلاثة أشياء:
1. مصدر الاختبار الموجود في المستودع.
2. تسجيل CTest الذي يشغله.
3. تصنيفه وحدود الإثبات في TEST_MATRIX.

لا يجوز أن يحسب هذا الاختبار كـ Unit Test أو Android Device Test. ولا يجوز احتساب اختبارات Android Instrumentation الموجودة في Level 2 كاختبارات CTest إلا إذا تم تشغيلها فعلياً وتوثيقها في طبقتها الأصلية.

يجب الحفاظ على أسماء الاختبارات القائمة ما لم يوجد سبب موثق لتغييرها، لأن تقارير CTest وأدوات المطور قد تعتمد عليها.

## 10. التوافق مع المضيف وأوضاع التشغيل

يجب أن يكون فحص المصدر الساكن قابلاً للتشغيل على أنظمة المضيف التي يدعمها CMake دون الحاجة إلى جهاز Android أو Android SDK. وهو يفحص ملفات المستودع فقط.

يجب أن يراعي:
- CMake 3.20 أو الحد الأدنى المعتمد فعلياً في المشروع.
- Windows path separators والمسارات التي تحتوي مسافات.
- اختلاف حساسية حالة الأحرف بين أنظمة الملفات.
- تشغيل CTest من build directory منفصل.
- غياب Android SDK أو NDK.
- عدم وجود Gradle في PATH.
- عدم وجود جهاز أو محاكي متصل.

غياب أداة تشغيل Android لا ينبغي أن يفشل Static Source Contract إذا كانت جميع المصادر متاحة، لكنه يمنع إعلان نجاح طبقة Gradle/Device. يجب تسجيل هذه الطبقات على أنها `NOT RUN` أو `BLOCKED` في تقاريرها الخاصة.

## 11. الأمان والخصوصية

يجب أن يلتزم هذا الاختبار بالمبادئ التالية:
- لا يقرأ ملفات أسرار المستخدم أو إعداداته الفعلية.
- لا يشغّل التطبيق ولا ينفذ عمليات Keystore.
- لا ينشئ مفاتيح أو aliases.
- لا يغير ملفات Template.
- لا يحذف ملفات أو مفاتيح.
- لا يكتب إلى مجلدات Android SDK أو المستخدم.
- لا يطبع محتوى Java/C++ كاملاً عند الفشل.
- لا يضع أسراراً في command-line arguments أو متغيرات بيئة.
- لا يعتبر fallback إلى plaintext مقبولاً.
- لا يقبل تجاهل فشل JNI أو إخفاء الاستثناءات كنجاح.
- لا يخلط بين عدم توفر الجهاز وبين نجاح التحقق.

إذا احتاج الاختبار مستقبلاً إلى تشغيل أداة خارجية، فيجب أن تكون الأداة والمسار والوسائط محددة، وأن يكون التشغيل opt-in، وأن يُحصر العمل في مجلد مؤقت معروف، مع التحقق من رمز الخروج وعدم تسجيل بيانات حساسة.

## 12. جودة رسائل الفشل والتشخيص

يجب أن تكون الرسائل قابلة للاستخدام في CI وعلى جهاز المطور. أمثلة على الفئات الدلالية:

| الفئة | مثال على معنى الرسالة |
|---|---|
| Missing source | ملف Java Bridge أو Native Host غير موجود |
| Wrong source location | الجسر موجود خارج source set الخاص بالتطبيق |
| Package mismatch | تصريح Java package لا يطابق مسار الحزمة |
| Gradle source-set ambiguity | تخصيص sourceSets يحتاج إلى إثبات Gradle صريح |
| JNI ordering | إنشاء Runtime يسبق تهيئة مزود الأسرار |
| Fail-open path | فشل تهيئة الحماية لا يمنع الوصول إلى Runtime |
| Contract drift | توقيع Java أو اسم الصنف لا يتوافق مع Native Protector |
| Unsupported proof claim | محاولة اعتبار static check إثباتاً لتشغيل الجهاز |

يجب ألا تعتمد رسائل الفشل على قيم متغيرة مثل مسار مستخدم محلي أو رقم سطر ثابت إذا كان ذلك يضعف استقرار المقارنة. يمكن إظهار المسار الفعلي لأنه مفيد للتشخيص، مع إبقاء اسم العقد ثابتاً.

## 13. حالات الاختبار المطلوبة للملف نفسه

يجب أن يخضع ملف CMake إلى اختبارات إيجابية وسلبية. يمكن إنشاء fixtures مؤقتة أو نسخ مصغرة من المصادر في مجلد بناء مؤقت، دون تعديل ملفات المستودع.

### 13.1 حالات النجاح

- جميع الملفات المطلوبة موجودة.
- Java Bridge موجود في المسار الصحيح.
- package declaration مطابق.
- ترتيب التهيئة صحيح في مسار بدء التطبيق.
- فشل تهيئة الحماية يؤدي إلى مسار fail-closed.
- لا توجد تخصيصات source set تستبعد bridge.
- يمكن تشغيل الفحص من مجلد عمل مختلف.
- يمكن تشغيله مع مسارات مصدر تحتوي على مسافات.

### 13.2 حالات الفشل

- حذف Gradle build file.
- حذف Java Bridge.
- حذف Native Host.
- نقل Java Bridge إلى `src/test` أو `src/androidTest`.
- تغيير package declaration.
- حذف استدعاء تهيئة الجسر.
- وضع إنشاء Runtime قبل التهيئة.
- فصل نتيجة التهيئة عن قرار إنشاء Runtime.
- إضافة مسار fallback غير آمن بعد فشل التهيئة.
- تغيير توقيع Java أو اسم الصنف دون تحديث العقد.
- إدخال source-set override يستبعد bridge.
- استخدام symlink يقود إلى ملف خارج شجرة Android Template.
- جعل أحد الملفات المطلوبة مجلداً بدلاً من ملف.
- جعل ملف مطلوب فارغاً عندما يتطلب العقد محتوى.
- إدخال نصوص أو مسارات تحتوي على مسافات وأحرف خاصة.

### 13.3 خصائص الجودة

- يجب ألا ينتج عن أي حالة فشل نجاح كاذب.
- يجب ألا يؤدي اختلاف whitespace أو التعليقات غير المؤثرة إلى فشل غير مبرر.
- يجب ألا يقبل وجود النص داخل تعليق على أنه تنفيذ فعلي للعقد.
- يجب أن تكون الاختبارات حتمية ولا تعتمد على الشبكة أو الوقت أو حالة الجهاز.
- يجب أن تكون fixtures معزولة وتُنظف حتى عند فشل الاختبار.
- يجب ألا تختبر fixtures قواعداً لا يستطيع الملف نفسه إثباتها.

## 14. حدود التحليل النصي

يجب التعامل مع CMake كأداة تحقق ساكن محدودة، لا كمحلل كامل للغة Kotlin DSL أو C++ أو Java.

لذلك:
- لا ينبغي اعتبار `string(FIND)` وحده إثباتاً لتدفق التنفيذ.
- لا ينبغي اعتبار Regex على `build.gradle.kts` إثباتاً كاملاً لإعدادات Android Gradle Plugin.
- لا ينبغي اعتبار وجود اسم class في ملف المصدر إثباتاً لوجوده في APK.
- لا ينبغي اعتبار وجود `initializeConfigurationSecretBridge` إثباتاً لنجاح JNI.
- لا ينبغي اعتبار رسالة log إثباتاً لسلوك fail-closed.
- لا ينبغي اعتبار وجود `ConfigurationSecretBridge.java` إثباتاً لنجاح Android Keystore.

عندما يتطلب العقد تحليلاً دلالياً لا يستطيع CMake تقديمه بثقة، يجب نقل الإثبات إلى الاختبار المناسب (Gradle task أو compiler أو Instrumentation أو Native test) بدلاً من توسيع Regex هش وإعطائه سلطة لا يملكها.

## 15. الأداء وقابلية الصيانة

يجب أن يبقى هذا الاختبار سريعاً ومحدوداً:
- قراءة عدد صغير ومحدد من ملفات المصدر.
- لا recursive glob على كامل المستودع دون ضرورة.
- لا تنزيل dependencies.
- لا بناء NDK.
- لا تشغيل emulator.
- لا تنفيذ Gradle daemon.
- لا كتابة تقارير ضخمة أو نسخ المصادر إلى مجلدات عشوائية.

يجب تنظيم قواعد الفحص في وظائف CMake صغيرة إذا زاد عددها، مع أسماء واضحة ومعاملات صريحة ورسائل موحدة. يجب تجنب المتغيرات العامة غير الضرورية، وتجنب الاعتماد على ترتيب تنفيذ غير معلن بين اختبارات CTest.

عند تغيير مسار Android Template أو اسم Java Bridge أو طريقة تهيئة Native Host، يجب تحديث العقد والاختبارات ذات الصلة في التغيير نفسه.

## 16. مصفوفة المسؤوليات

| المسؤولية | المالك الصحيح |
|---|---|
| فحص وجود ملفات المصدر ومساراتها | VerifyAndroidApplicationIntegration.cmake |
| عقد التهيئة المصدرية وترتيب بدء Runtime | VerifyAndroidApplicationIntegration.cmake |
| تطابق النسخة المرجعية ونسخة Template | VerifyAndroidBridgeParity.cmake |
| تنفيذ حماية وفك حماية Android Keystore | ConfigurationSecretBridge.java |
| JNI lifecycle وربط Application Context | AndroidSecretProtector.cpp |
| ترتيب بدء تطبيق Android | GameActivityHost.cpp |
| إعداد variants ومهام packaging | app/build.gradle.kts |
| بناء التطبيق والتحقق من محتويات APK | Gradle/Android packaging verification |
| اختبار Keystore على جهاز أو محاكي | Android Instrumentation |
| دورة Native Configuration عبر JNI | Native Android Instrumentation |
| تصنيف وتسجيل اختبارات Configuration | Tests/CMakeLists.txt وTEST_MATRIX.md |

يجب ألا تتكرر المسؤولية نفسها في أكثر من طبقة دون سبب. يمكن للطبقات أن تتحقق من عقد مشترك من زوايا مختلفة، لكن يجب أن تظل لكل نتيجة دلالة محددة.

## 17. معايير القبول النهائية

لا يعتبر هذا الملف ناضجاً هندسياً حتى تتحقق جميع المعايير التالية:

- [ ] يحدد المسارات بصورة مستقلة عن مجلد العمل.
- [ ] يتحقق من كل ملف مطلوب قبل قراءته.
- [ ] يرفض المسارات المفقودة أو غير الصحيحة برسائل واضحة.
- [ ] يثبت أن Java Bridge في مصدر التطبيق الرئيسي.
- [ ] يثبت تطابق package/path.
- [ ] يثبت عقد التهيئة قبل إنشاء Runtime، مع توثيق حدود التحليل الساكن.
- [ ] يثبت أن فشل التهيئة لا يسمح بتجاوز حماية الأسرار.
- [ ] لا يعتمد على التعليقات أو رسائل log وحدها كدليل على السلوك.
- [ ] لا يرفض تخصيص Gradle صحيحاً إذا أثبت إدراج المصدر صراحة.
- [ ] لا يدعي نجاح APK أو JNI أو Keystore دون تشغيل الاختبار المختص.
- [ ] يعمل من CTest ومن CMake Script Mode.
- [ ] لا يحتاج Android SDK أو جهازاً لفحص المصدر الساكن.
- [ ] يملك حالات نجاح وفشل تغطي العقود الأساسية.
- [ ] يظل سريعاً وحتمياً ولا يغير ملفات المستودع.
- [ ] يسجل في TEST_MATRIX بتصنيف Static Contract/Integration.
- [ ] تتوافق رسائل النجاح مع مستوى الإثبات الحقيقي.
- [ ] لا توجد تبعية مكررة أو ملكية متعارضة مع Level 2.
- [ ] تبقى اختبارات Gradle وInstrumentation وJNI مستقلة وموثقة.

## 18. ما لا يجوز اعتباره إنجازاً

لا يجوز إعلان اكتمال Android Configuration Integration لمجرد:
- نجاح هذا الملف وحده.
- وجود Java Bridge في الشجرة.
- تطابق ملفي Java.
- نجاح CTest على Windows أو Linux.
- نجاح تجميع C++ دون تشغيل Android.
- نجاح Java Instrumentation دون اختبار JNI الأصلي.
- بناء APK دون اختبار تشغيل وحماية الأسرار.

الاكتمال يتطلب أدلة منفصلة من المصدر والبناء والتغليف والجهاز ودورة JNI الأصلية. يجب أن تسجل تقارير GPlatform كل طبقة بما نفذته فعلاً، وألا تدمج حالات `PASS` و`NOT RUN` و`BLOCKED`.

## 19. المراجع الداخلية

- [Configuration module](../README.md)
- [Configuration CMake](../CMakeLists.txt)
- [Configuration Tests CMake](CMakeLists.txt)
- [Configuration Test Matrix](TEST_MATRIX.md)
- [Android Bridge Parity](VerifyAndroidBridgeParity.cmake)
- [Android Secret Protector header](../include/GPlatform/Configuration/ConfigurationAndroidSecretProtector.hpp)
- [Android Secret Protector implementation](../src/Platform/Android/AndroidSecretProtector.cpp)
- [Canonical Android Java Bridge](../src/Platform/Android/java/com/gplatform/configuration/ConfigurationSecretBridge.java)
- [Android Application Template](../../../Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Templates/AndroidApplicationTemplate/)
- [Android native application host](../../../Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Templates/AndroidApplicationTemplate/app/src/main/cpp/GameActivityHost.cpp)
- [Android Java bridge in application template](../../../Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Templates/AndroidApplicationTemplate/app/src/main/java/com/gplatform/configuration/ConfigurationSecretBridge.java)
- [Android instrumented Keystore tests](../../../Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Templates/AndroidApplicationTemplate/app/src/androidTest/java/com/gplatform/configuration/ConfigurationSecretBridgeInstrumentedTest.java)

---

**الخلاصة المعيارية:** يجب أن يظل `VerifyAndroidApplicationIntegration.cmake` حارساً سريعاً ودقيقاً لعقد المصدر والتسلسل المعماري الأولي لتكامل Configuration مع Android. قوته لا تأتي من ادعاء اختبار كل شيء، بل من التحقق الصارم مما يستطيع إثباته، ومنع النجاح الكاذب، وإحالة كل إثبات تشغيلي إلى طبقة الاختبار التي تملك القدرة الحقيقية على تنفيذه.
