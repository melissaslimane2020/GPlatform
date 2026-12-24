# Tests/CMakeLists.txt — المواصفة الهندسية الشاملة لعقد بناء اختبارات Configuration

> **الملف المستهدف:** `Levels/Level_1_Foundation/Configuration/Tests/CMakeLists.txt`  
> **الوثيقة المرافقة:** `Tests/CMakeLists.txt.README.md`  
> **المالك المعماري:** Level 1 — Foundation / Configuration  
> **نوع الوثيقة:** مواصفة معيارية لما يجب أن يحققه نظام بناء الاختبارات (Normative Test-Build Specification).  
> **قاعدة أساسية:** تصف هذه الوثيقة التصميم النهائي المطلوب، وتفصل بوضوح بين بنية الاختبارات المسجلة حالياً وبين التغطية المستقبلية المطلوبة. وجود مصدر أو هدف أو تسجيل CTest لا يثبت أن الاختبار بُني أو نُفّذ أو نجح.

---

## 1. الغرض والمسؤولية

يجب أن يكون `Tests/CMakeLists.txt` نقطة التجميع المحلية الرسمية لاختبارات Configuration. مسؤوليته تحويل تصنيف الاختبارات وملكيتها وعقود تشغيلها إلى أهداف CMake واختبارات CTest قابلة للبناء والتشغيل والتشخيص.

هذا الملف ليس:
- مكاناً لتنفيذ منطق Configuration أو كتابة اختبارات C++.
- بديلاً عن ملفات CMake الخاصة بالوحدة أو عن سياسة الاختبارات على مستوى المستودع.
- مستودعاً لنسخ مصادر الإنتاج داخل executables الاختبار.
- وسيلة لإحياء واجهات Configuration القديمة المؤرشفة.
- دليلاً بذاته على صحة النظام أو على اجتياز الاختبارات.

ويجب أن يضمن، بصورة قابلة للمراجعة:
1. أن كل اختبار نشط يخص Configuration ويُبنى من مصدر معروف وموجود.
2. أن كل executable اختبار يرتبط بهدف الإنتاج المملوك `GPlatform::Configuration`، أو بهدف دعم اختبارات معلن ومحدود عند وجود سبب معماري مثبت.
3. أن كل اختبار مسجل في CTest باسم ثابت وفريد ودلالي.
4. أن أنواع الاختبارات وسياسات تشغيلها واضحة: Unit وIntegration وCompatibility وSecurity وFailure/Recovery وConcurrency وStress عند توفر مصادرها الفعلية.
5. أن اختبارات الوحدة لا تحتاج أجهزة أو شبكة أو حالة خارجية غير مضبوطة.
6. أن الاختبارات الاختيارية أو المكلفة لا تُفرض على كل بناء عادي.
7. أن إعدادات الاختبار لا تتسرب إلى هدف الإنتاج أو إلى المستهلكين الخارجيين.
8. أن الاختبارات لا تتجاوز الحدود الأمنية أو تتعامل مع أسرار حقيقية.
9. أن الاختبارات المؤرشفة لا تُحسب كتغطية نشطة.
10. أن النتيجة قابلة للتكرار وأن الفشل يعطي تشخيصاً يمكن التصرف بناءً عليه.

## 2. موضع الملف وحدود الملكية

الموضع الرسمي هو:

```text
Levels/
  Level_1_Foundation/
    Configuration/
      CMakeLists.txt
      Tests/
        CMakeLists.txt
        ...
```

يملك Configuration اختبار السلوك الذي يخص عقوده وخدماته الداخلية، مثل التحقق من الإعدادات، حل القيم والطبقات، التخزين، الترحيل، الملفات التعريفية، الحماية، الصلاحيات، الاستعادة والتشخيص.

أما اختبار التفاعل بين Configuration ومكوّن آخر فيجب أن يكون مملوكاً لحد التنسيق الذي يختبر ذلك التفاعل، أو يُسجّل هنا إذا كان العقد الذي يجري التحقق منه عقد تكامل خاصاً بوحدة Configuration نفسها. يجب أن تكون ملكية الاختبار صريحة، وألا تُنشأ نسخة ثانية من الاختبار في مستوى آخر.

لا يجوز لهذا الملف:
- إضافة اختبارات Runtime أو Editor أو Audio أو Project لمجرد أنها تستهلك الإعدادات.
- إضافة مصادر من مجلدات وحدات أخرى إلى executable محلي دون عقد تكامل موثق.
- تعريف مكتبة إنتاج ثانية أو إعادة ترجمة ملفات `src/` داخل الاختبارات.
- إعادة تعريف `GPlatform::Configuration` أو إنشاء alias منافس له.
- الاعتماد على مجلد `tests/Core/` القديم في جذر المستودع.
- إحياء واجهات `GPlatform::Core` القديمة لتشغيل الاختبارات المؤرشفة.

تتبع هذه القواعد ملكية الاختبارات المحددة في `Levels/TEST_OWNERSHIP.md): الاختبار يعيش بجوار النظام الذي يملك السلوك، ويرتبط بهدف ذلك النظام؛ أما السلوك المشترك بين الأنظمة فيُختبر عند حد التنسيق وبروابط صريحة.

## 3. علاقة الملف بنظام البناء الأعلى

يجب أن يُضاف هذا المجلد من ملف بناء Configuration الرئيسي فقط، عبر بوابة صريحة مثل:

```cmake
if(GPLATFORM_CONFIGURATION_BUILD_TESTS OR GPLATFORM_BUILD_TESTS)
    enable_testing()
    add_subdirectory(Tests)
endif()
```

المعنى المعماري:
- `GPLATFORM_CONFIGURATION_BUILD_TESTS` يسمح ببناء اختبارات Configuration بصورة مستقلة عندما تُبنى الوحدة منفردة.
- `GPLATFORM_BUILD_TESTS` هو مفتاح المستودع الموحد عندما تُبنى GPlatform كاملة.
- لا يجوز أن يقوم ملف الاختبارات بتفعيل كل اختبارات المستودع أو تغيير خياراته العامة.
- يجب ألا يُبنى أي executable اختباري عندما تكون بوابة الاختبارات مغلقة.
- يجب أن يبقى بناء مكتبة Configuration واستهلاكها مستقلاً عن وجود الاختبارات.
- يجب ألا يُفسر `BUILD_TESTING` أو أي متغير آخر بصورة متعارضة مع سياسة المستوى الأعلى.

يجب أن يبقى CTest متاحاً من جذر البناء عندما تكون الاختبارات مفعلة، وأن تكون أسماء الاختبارات مميزة على مستوى المستودع كله. إذا احتاج الملف إلى مجالات أسماء، فيُفضل استخدام أسماء مثل `GPlatform.Configuration.Unit.<Name>` و`GPlatform.Configuration.Security.<Name>`، بشرط اعتماد سياسة موحدة وعدم تغيير أسماء الاختبارات القائمة بلا ضرورة تكسر أدوات CI أو تقارير المستخدم.

## 4. نموذج تصنيف الاختبارات

يجب أن يعكس تنظيم المجلدات نوع الإثبات المطلوب، لا مجرد نوع ملف المصدر.

| الفئة | الغرض | خصائص التشغيل |
|---|---|---|
| Unit | إثبات عقد أو سلوك محدود في مكوّن واحد | حتمية، سريعة، مستقلة عن الأجهزة والشبكة |
| Integration | إثبات التفاعل بين خدمات Configuration أو مع حد خارجي محدد | إعداد مضبوط، تبعيات معلنة، تنظيف مضمون |
| Compatibility | إثبات قراءة/ترحيل صيغ قديمة مدعومة حالياً | fixtures ثابتة، نتائج ترحيل قابلة للتحقق |
| Security | إثبات حدود الثقة والحماية والصلاحيات وعدم تسريب البيانات | fail-closed، بيانات اصطناعية، assertions صريحة |
| FailureRecovery | إثبات التعامل مع فشل الكتابة أو الانقطاع أو التلف والاستعادة | fault injection مضبوط، تحقق من الحالة بعد الفشل |
| Concurrency | إثبات سلامة الوصول المتزامن والترتيب ومنع السباقات | تكرار مضبوط، حدود زمنية، عدم الاعتماد على ترتيب غير مضمون |
| Stress/Soak | إثبات الثبات تحت أحمال ممتدة أو أحجام كبيرة | opt-in، موارد وحدود زمنية معلنة |
| PackageConsumer | إثبات أن الحزمة المثبتة قابلة للاستهلاك خارج شجرة المصدر | مشروع مستقل، prefix مؤقت، لا مسارات داخلية |
| Static Contract | إثبات قواعد تكامل مصدرية أو ملكية أو تماثل ملفات | لا يُقدّم على أنه اختبار تشغيل runtime أو جهاز |

لا يجوز تصنيف اختبار على أنه Integration أو Security لمجرد اسم المجلد؛ يجب أن ينفذ assertions على السلوك الذي يصفه التصنيف.

## 5. قاعدة المصدر والهدف والتسجيل

كل اختبار تنفيذي يجب أن يمر بثلاث مراحل متطابقة:

1. تعريف executable واحد بمصدر اختبار واضح.
2. ربط executable بهدف المنتج الصحيح.
3. تسجيل executable في CTest باستخدام `add_test`.

النمط المرجعي:

```cmake
add_executable(GPlatformConfigurationExampleTests
    Unit/ExampleTests.cpp
)
target_link_libraries(GPlatformConfigurationExampleTests
    PRIVATE GPlatform::Configuration
)
add_test(
    NAME GPlatform.Configuration.Unit.Example
    COMMAND GPlatformConfigurationExampleTests
)
```

هذا المثال توضيحي وليس ادعاءً بوجود ملف `ExampleTests.cpp`.

يجب:
- استخدام أسماء أهداف CMake فريدة في المستودع.
- استخدام أسماء CTest فريدة ومستقرة.
- تجنب الاعتماد على اسم executable ضمن PATH؛ يُترك لـ CMake حل مسار الهدف عند استخدامه في `add_test`.
- عدم تسجيل executable غير معرف.
- عدم تعريف executable بلا تسجيل إلا إذا كان أداة اختبار داخلية موثقة.
- عدم تسجيل test script على أنه executable C++.
- عدم إدراج مصدر C++ نفسه في أكثر من هدف اختبار إذا كان ذلك يؤدي إلى نسخ ترجمة غير لازمة أو تضارب في ملكية التنفيذ.
- تجميع الدعم المشترك في test-support target واضح عند الحاجة، وربطه بالمستهلكين بدلاً من نسخ ملفات التنفيذ.
- عدم إضافة مصادر إنتاج Configuration إلى executable اختبار؛ يجب الربط بمكتبة الإنتاج نفسها كي تختبر الاختبارات المنتج الحقيقي.

## 6. اعتماديات الاختبار وحدودها

الاعتماد الأساسي للاختبارات هو `GPlatform::Configuration`. يجب أن يظل هذا الهدف هو مصدر الحقيقة للتنفيذ الذي يجري اختباره.

يجب تصنيف أي اعتماد إضافي وفق الحاجة:
- اعتماد لازم لترجمة الاختبار فقط.
- اعتماد لازم لتشغيل اختبار بعينه.
- اعتماد خاص بمنصة محددة.
- اعتماد خاص بأداة أو fixture.
- اعتماد خارجي اختياري لا يجوز أن يعطل اختبارات الوحدة.

لا يجوز ربط جميع الاختبارات بكل مكتبات GPlatform لمجرد سهولة البناء. الاختبار الذي يحتاج إلى نظام خارجي يجب أن يصرّح بذلك بوضوح ويُربط بالهدف المالك لذلك العقد، مع منع اعتماد دائري من Configuration إلى مستوى أعلى.

يجب ألا تتسرب خيارات compiler أو include directories أو تعريفات macros الخاصة بالاختبارات إلى هدف Configuration أو المستهلكين الخارجيين. تستخدم خصائص `PRIVATE` على أهداف الاختبار، وتُضاف أي متطلبات عامة فقط إذا كانت جزءاً حقيقياً من عقد المنتج.

## 7. سياسة Assertions وعدم تعطيل الاختبارات

يجب أن تبقى assertions فعالة في جميع إعدادات البناء المدعومة، بما فيها Release، إذا كانت مصادر الاختبار تعتمد على `assert`.

يمكن فرض ذلك على أهداف الاختبار المعنية باستخدام خيارات خاصة بكل مترجم، مثل:
- MSVC: `/UNDEBUG`
- GCC/Clang: `-UNDEBUG`

لكن يجب تطبيقها على executable الاختبار فقط، لا على مكتبة الإنتاج أو المستهلكين. والأفضل على المدى الطويل استخدام إطار اختبار يوفر assertions لا تتوقف على `NDEBUG`، إذا اعتمده المشروع فعلياً.

لا يجوز:
- حذف assertions لتجاوز فشل.
- تحويل اختبار فاشل إلى نجاح مشروط ببيئة المطور.
- وضع `WILL_FAIL` لإخفاء خطأ غير متوقع.
- استخدام `DISABLED` كحل دائم دون توثيق سبب ومالك وخطة إعادة تفعيل.
- الاعتماد على `assert` لإجراء side effects ضرورية للاختبار؛ يجب أن تكون خطوات التنفيذ منفصلة عن التحقق.

## 8. عزل البيئة والبيانات

كل اختبار يجب أن ينشئ بياناته المؤقتة داخل مساحة خاصة به، ويفضل ضمن `CMAKE_CURRENT_BINARY_DIR` أو مجلد مؤقت فريد تابع له.

يجب:
- عدم تعديل إعدادات المستخدم الحقيقية أو ملفات المشروع خارج مجلد الاختبار.
- عدم استخدام مجلد `Config` في جذر المستودع كمصدر بيانات.
- عدم الاعتماد على current working directory غير مضمون.
- عدم مشاركة ملف مؤقت بين اختبارات يمكن أن تعمل بالتوازي.
- تنظيف الموارد والملفات والمقابض حتى عند الفشل.
- استخدام أسماء ملفات ومجلدات مؤقتة فريدة عند الاختبارات المتزامنة.
- عدم افتراض أن الاختبارات ستعمل تسلسلياً.
- عدم استخدام أسرار حقيقية أو مفاتيح حسابات أو بيانات شخصية.
- عدم ترك ملفات تالفة أو مفاتيح أو آثار اختبار بعد انتهاء الاختبار، إلا إذا كانت fixture مقصودة داخل binary tree.

عند استخدام متغيرات البيئة أو ملفات إعداد أو مسارات منصة، يجب تعيينها صراحة لكل اختبار وتوثيقها. يجب أن تكون الاختبارات قابلة للتشغيل من أي مجلد بناء خارجي، بما في ذلك المسارات التي تحتوي مسافات.

## 9. متطلبات تغطية Configuration

يجب أن يتطور ملف CMake بالتزامن مع مصفوفة الاختبارات `Tests/TEST_MATRIX.md`. لا يجوز أن تكون قائمة الأهداف في CMake ومصفوفة المصادر متعارضتين.

### 9.1 Unit

ينبغي أن تغطي اختبارات الوحدة، وفق الواجهات الفعلية:
- تعريف القيم وأنواعها والتحويلات وحدودها.
- Schema والتوافق بين إصدارات العقود.
- Validator ورسائل الأخطاء والتحذيرات.
- Resolver وترتيب مصادر القيم وأولوية الطبقات.
- Defaults وProvider وContext.
- Service ودورة حياة القراءة والتحديث.
- Snapshot وrevision semantics.
- Transaction وcommit/rollback وcancellation.
- Apply coordinator وdeadline والتراجع.
- Profiles وprofile store والمقارنة والتطبيق.
- Serialization/Deserialization وثبات التمثيل.
- Migration ومسارات التوافق.
- Watcher/Events وإشعارات التغيير دون استدعاء callbacks تحت أقفال داخلية.

يجب أن تختبر كل مجموعة النتائج الإيجابية والسلبية والحدود، وليس مجرد إنشاء كائن أو استدعاء دالة.

### 9.2 Persistence وFailureRecovery

يجب أن تشمل اختبارات التخزين والاستعادة حالات مثل:
- إنشاء ملف جديد وقراءة ملف قائم.
- الكتابة الذرية وعدم إظهار ملف جزئي.
- فشل الكتابة قبل commit وأثناءه وبعده.
- تعطل العملية أو انقطاعها في نقاط الحفظ الحرجة.
- استعادة النسخة السليمة بعد تلف الملف أو snapshot.
- تعارض عمليات حفظ متزامنة.
- أسماء ملفات مؤقتة فريدة وعدم استبدال عمل عملية أخرى.
- locking بين العمليات عندما يكون ضمن عقد التخزين.
- توافق النسخة المخزنة مع schema/version.
- تنظيف الملفات المؤقتة والنسخ الاحتياطية وفق retention policy.
- جمع أخطاء rollback والتنظيف دون إخفاء الخطأ الأصلي.

يجب أن تكون نقاط الفشل قابلة للحقن عبر واجهة اختبار أو backend اصطناعي، لا عبر الاعتماد على فشل عشوائي في الجهاز.

### 9.3 Security

يجب أن تثبت اختبارات الأمن:
- fail-closed عند غياب الحماية أو فشل المصادقة.
- عدم تخزين السر كنص واضح في موضع يفترض حمايته.
- عدم تسريب الأسرار في logs أو diagnostics أو audit أو exceptions.
- صحة التشفير/فك التشفير عبر مزود المنصة الحقيقي ضمن بيئة الاختبار المناسبة.
- رفض ciphertext المعدّل أو metadata غير المطابقة.
- سياسة صلاحيات deny-by-default.
- عزل المستخدم/المؤسسة/المستأجر حسب العقد.
- التحقق من هوية principal قبل القراءة والكتابة والحذف.
- عدم السماح باستدعاء API قديم يتجاوز التفويض في production.
- حماية مسارات الملفات من symlink traversal والتلاعب بمجلدات الوجهة.
- مسح الذاكرة المؤقتة للقيم السرية حيثما تسمح واجهات اللغة والمنصة.
- عدم تصدير الأسرار عند backup أو profile export إلا وفق سياسة صريحة ومصرح بها.

اختبار تشفير اصطناعي أو اختبار HMAC لا يثبت وحده تكامل DPAPI أو Android Keystore. يجب أن تُصنف اختبارات backend الأصلية حسب منصة التشغيل التي نفذتها.

### 9.4 Compatibility وMigration

يجب الاحتفاظ بملفات fixtures قديمة ثابتة ومعروفة المصدر، والتحقق من:
- قراءة كل صيغة قديمة ما زالت مدعومة.
- التحويل إلى النموذج الحديث دون فقد صامت.
- الحفاظ على القيم والأنواع والمعنى.
- معالجة المفاتيح المجهولة والمكررة والبيانات غير الصالحة.
- سلوك الإصدارات غير المدعومة.
- الترحيل المتكرر دون تغيير النتيجة (idempotency) إذا كان العقد يتطلب ذلك.
- عدم ترحيل أو استيراد الأسرار بآلية تتجاوز الحماية الحالية.

يجب أن تستهدف الاختبارات API الحديثة. لا تُعاد مصادر Legacy/Archive إلى البناء لمجرد أنها تاريخية.

### 9.5 Integration وPackage Consumer

يجب أن تثبت اختبارات التكامل:
- أن الخدمة تتعامل فعلياً مع resolver وstore وvalidator وprofile components.
- أن عمليات apply/rollback تربط نتائج المكونات المتأثرة.
- أن الأحداث تحمل سياقاً صحيحاً ولا تحتوي أسراراً.
- أن تكاملات المنصة تنفذ العقد الحقيقي لا مجرد فحص أسماء الملفات.
- أن الحزمة المثبتة تُكتشف بواسطة `find_package` من مشروع مستقل.
- أن المستهلك يستطيع تضمين رأس عام واستخدام target المستورد.
- أن المستهلك لا يحتاج إلى source tree أو build tree الأصليين.
- أن dependencies المنشورة مكتملة وقابلة للحل.
- أن الحزمة لا تقبل major version غير متوافق.

اختبار package consumer يجب أن يبني فعلياً executable خارج مجلد Configuration، لا أن يكتفي بوجود ملفات export.

### 9.6 Concurrency وStress

عند إضافة هذه الأجنحة يجب أن تختبر:
- القراءة والكتابة المتزامنتين.
- تنافس عمليتين على حفظ revision واحد.
- ثبات snapshot تحت التحديث.
- ترتيب الإشعارات وعدم فقد التغييرات.
- سلامة callbacks وعدم استدعائها أثناء امتلاك أقفال داخلية.
- منع deadlock وlivelock.
- سلوك cancellation أثناء عمليات متعددة المراحل.
- الأحمال الكبيرة وعدد المفاتيح والطبقات والملفات.
- الذاكرة وزمن resolver وvalidation وserialization.
- التشغيل الطويل وتكرار الفشل والاستعادة.

Stress/Soak وBenchmarks يجب أن تكون منفصلة عن مجموعة Unit السريعة. لا يجوز جعل اختبارات الأداء بوابة CTest عادية أو فرضها على كل مطور.

## 10. اختبارات المنصات وقيود الإثبات

يجب الفصل بين:
- اختبار C++ محلي على Windows.
- اختبار مصدر ثابت (Static Contract).
- اختبار package consumer.
- اختبار Android JVM.
- اختبار Android instrumentation على جهاز/محاكي.
- اختبار JNI native round-trip.
- اختبار فعلي لمزود DPAPI على Windows.

فحص تطابق ملف Java بين المصدر والقالب يثبت تطابق المصدر فقط؛ ولا يثبت أن Gradle ضم الملف إلى APK أو أن AndroidKeyStore عمل على جهاز. وكذلك فحص ترتيب استدعاء JNI نصياً لا يثبت نجاح JNI وقت التشغيل.

يجب ألا يُسجّل اختبار يتطلب جهازاً على أنه ناجح لمجرد نجاح configure أو compile. يمكن تسجيله في مسار منصة منفصل أو workflow يدوي أو CTest label مناسب، مع إبقاء سياسة تشغيل Actions خاضعة لقرار المستخدم.

## 11. Labels ووقت التشغيل وCTest

يجب استخدام CTest labels عند الحاجة لتمييز مجموعات التشغيل، مثل:
- `Unit`
- `Integration`
- `Compatibility`
- `Security`
- `Recovery`
- `Concurrency`
- `Stress`
- `PackageConsumer`
- `StaticContract`
- `Platform.Windows`
- `Platform.Android`

لا تُضف label إلا عندما يعكس تصنيفاً حقيقياً. ويجب أن تكون الاختبارات قابلة للتشغيل منفردة وبحسب المجموعة.

يمكن استخدام خصائص CTest:
- `TIMEOUT` لمنع التعليق غير المحدود.
- `LABELS` لتصفية مجموعات الاختبار.
- `RESOURCE_LOCK` عندما يتطلب اختبار مورد مشتركاً لا يمكن عزله.
- `PROCESSORS` لتوضيح الاستهلاك التقريبي للموارد.
- `WORKING_DIRECTORY` عند الحاجة، مع تفضيل المسارات المطلقة.
- `ENVIRONMENT` لتهيئة بيئة معزولة.
- `FIXTURES_SETUP/CLEANUP/REQUIRED` عندما تكون هناك علاقة إعداد وتنظيف معلنة.

لا تستخدم `RUN_SERIAL` كحل عام لإخفاء مشاركة حالة أو سباق؛ أصلح العزل أولاً، ولا تستخدم التسلسل إلا عندما تكون هناك قيود مورد حقيقية ومبررة.

## 12. دعم Debug وRelease والمترجمات

يجب أن تعمل اختبارات Configuration على جميع التركيبات التي يعلن المشروع دعمها. يجب ألا تعتمد على:
- ترتيب تنفيذ غير مضمون.
- سلوك undefined behavior.
- وقت حقيقي أو ساعة النظام دون حقن clock عند الحاجة.
- عناوين ذاكرة ثابتة.
- مسارات جهاز ثابتة.
- صلاحيات مسؤول النظام دون تصريح.
- إعدادات compiler محلية غير معلنة.

يجب الحفاظ على assertions في Release إذا كانت الاختبارات تعتمد عليها، دون تغيير خصائص مكتبة الإنتاج. يجب أن تكون خيارات التحذير وsanitizer مملوكة للهدف الصحيح أو للسياسة العليا، وألا يفرض هذا الملف CRT أو sanitizer على بقية المشروع.

## 13. اختبار package consumer: عقد مستقل

يجب أن يكون اختبار المستهلك الخارجي قابلاً للتكرار ويعمل كالتالي:

1. تثبيت Configuration إلى prefix مؤقت.
2. إنشاء مجلد build منفصل للمستهلك.
3. تهيئة مشروع PackageConsumer باستخدام `find_package(GPlatformConfiguration CONFIG REQUIRED)`.
4. طلب النسخة التي تدعمها الحزمة.
5. ربط `GPlatform::Configuration`.
6. تضمين header عام واستخدام API حقيقي بسيط.
7. بناء executable للمستهلك.
8. رفض major version غير متوافق.
9. تنظيف المجلد المؤقت دون حذف أي مسار خارج مساحة الاختبار.

يجب تمرير generator وtoolchain وABI وإعداد البناء ذات الصلة بصورة صحيحة. إذا كانت هناك إعدادات generator platform أو toolset أو multi-config أو Android غير ممررة، فيجب توثيق القيد وعدم الادعاء بأن كل التركيبات قد اختُبرت.

## 14. مصفوفة المصادر وحوكمة التغيير

تُعد `Tests/TEST_MATRIX.md` المرجع التصنيفي لمصادر الاختبارات في الوحدة. يجب تحديثها في نفس التغيير الذي يضيف أو يحذف أو ينقل مصدراً أو يغير حالته.

قواعد الحوكمة:
- كل مصدر نشط: تصنيف، هدف، تسجيل CTest، وسبب الملكية.
- كل مصدر مؤرشف: سبب الأرشفة، وعدم احتسابه كتغطية نشطة.
- كل مصدر توافق قديم: يجب أن يختبر ضمان توافق ما زال مدعوماً في المنتج.
- لا يوجد هدف يتيم غير موثق.
- لا يوجد test source جديد خارج المصفوفة.
- لا يوجد مصدر أرشيفي يدخل البناء عرضاً بسبب GLOB.
- أي تغيير في اسم test أو target يجب أن يراجع أثره على تقارير CTest والسكريبتات الخارجية.

يجب أن يكون التحقق آلياً بقدر مناسب، مع تجنب بناء نظام انعكاس معقد يصعب صيانته. يمكن فحص وجود المصادر، uniqueness للأسماء، والتطابق بين مصفوفة الاختبارات والتسجيلات، لكن لا ينبغي أن تتحول القواعد إلى قوائم أسماء مكررة تتعطل عند إعادة تنظيم سليمة.

## 15. سياسة Legacy/Archive

كل ما تحت `Tests/Legacy/Archive` هو سجل تاريخي، وليس suite نشطاً. لا يجوز:
- إدراجه باستخدام GLOB.
- إعادة تعريف واجهات قديمة كي ينجح بناؤه.
- اعتباره دليلاً على صحة API الحديث.
- ربطه بمكتبة إنتاج بديلة.
- نقل ملف منه إلى Active دون مراجعة وتحديث API ومصفوفة الاختبارات.

عند استبدال اختبار قديم يجب أن يحدد `Tests/Legacy/README.md` الاختبارات الحديثة التي تغطي العقد المقابل. وإذا لم توجد تغطية حديثة فعلية، يجب التصريح بالفجوة بدلاً من الإيحاء بأن الأرشيف يغطيها.

## 16. نموذج تنظيمي استرشادي

النمط التالي يوضح أسلوباً ممكناً لتنظيم suite مستقبلية. الأسماء والمسارات توضيحية ولا تعني أن هذه المصادر موجودة حالياً:

```cmake
# Unit
add_executable(GPlatformConfigurationResolverTests
    Unit/ConfigurationResolverTests.cpp
)
target_link_libraries(GPlatformConfigurationResolverTests
    PRIVATE GPlatform::Configuration
)
add_test(
    NAME GPlatform.Configuration.Unit.Resolver
    COMMAND GPlatformConfigurationResolverTests
)

# Security
add_executable(GPlatformConfigurationSecretPolicyTests
    Security/ConfigurationSecretPolicyTests.cpp
)
target_link_libraries(GPlatformConfigurationSecretPolicyTests
    PRIVATE GPlatform::Configuration
)
add_test(
    NAME GPlatform.Configuration.Security.SecretPolicy
    COMMAND GPlatformConfigurationSecretPolicyTests
)

# Optional, expensive recovery/concurrency suite:
option(GPLATFORM_CONFIGURATION_BUILD_EXTENDED_TESTS
    "Build extended Configuration recovery and concurrency tests" OFF
)
if(GPLATFORM_CONFIGURATION_BUILD_EXTENDED_TESTS)
    add_executable(GPlatformConfigurationRecoveryTests
        FailureRecovery/ConfigurationRecoveryTests.cpp
    )
    target_link_libraries(GPlatformConfigurationRecoveryTests
        PRIVATE GPlatform::Configuration
    )
    add_test(
        NAME GPlatform.Configuration.Recovery.Persistence
        COMMAND GPlatformConfigurationRecoveryTests
    )
    set_tests_properties(
        GPlatform.Configuration.Recovery.Persistence
        PROPERTIES LABELS "Recovery;Extended" TIMEOUT 120
    )
endif()
```

هذا نموذج توضيحي فقط. لا يجوز نسخ أسماء مصادر غير موجودة أو إنشاء targets لا تقابل اختبارات حقيقية. يجب أن يظل كل خيار extended متوافقاً مع سياسة المشروع العليا، وألا يخلق بوابة موازية غامضة.

## 17. الحالة المرجعية التي تمت مراجعتها

هذه الفقرة تسجل ما كان موجوداً في `main` عند إعداد هذه المواصفة، ولا تحوّل الموجود إلى معيار نهائي أو إلى ادعاء نجاح تشغيل.

### 17.1 مصادر نشطة مسجلة في CMake

وفق `Tests/TEST_MATRIX.md` وقراءة `Tests/CMakeLists.txt`، المصادر التنفيذية النشطة المسجلة هي:

| الفئة | المصدر | هدف CMake |
|---|---|---|
| Unit | `Unit/ConfigurationServiceTests.cpp` | `GPlatformConfigurationTests` |
| Unit | `Unit/ConfigurationSchemaContractTests.cpp` | `GPlatformConfigurationSchemaContractTests` |
| Unit | `Unit/ConfigurationApplyCancellationTests.cpp` | `GPlatformConfigurationApplyCancellationTests` |
| Compatibility | `Compatibility/ConfigurationFormatMigrationTests.cpp` | `GPlatformCompatibilityFormatMigrationTests` |
| Security | `Security/ConfigurationSecretStorageTests.cpp` | `GPlatformConfigurationSecretStorageTests` |
| Security | `Security/ConfigurationPlatformPathTests.cpp` | `GPlatformConfigurationPlatformPathTests` |
| Security | `Security/ConfigurationAuditStoreTests.cpp` | `GPlatformConfigurationAuditStoreTests` |
| Security | `Security/ConfigurationAuthorizationAuditTests.cpp` | `GPlatformConfigurationAuthorizationAuditTests` |
| Security | `Security/ConfigurationAuthenticatorTests.cpp` | `GPlatformConfigurationAuthenticatorTests` |
| Security | `Security/ConfigurationBackupRepositoryTests.cpp` | `GPlatformConfigurationBackupRepositoryTests` |

كل executable أعلاه يرتبط في الملف الحالي بـ `GPlatform::Configuration`. توجد كذلك ثلاثة اختبارات CTest غير مبنية كـ C++ executables محلية:
- `GPlatformConfigurationAndroidBridgeParity`: مقارنة مصدر جسر Android canonical بنسخة قالب Android.
- `GPlatformConfigurationAndroidApplicationIntegration`: فحص static لعقد دمج مصدر Android وترتيب تهيئة JNI.
- `GPlatformConfigurationInstalledPackageConsumer`: تثبيت الحزمة وبناء مستهلك مستقل والتحقق من رفض major version غير متوافق.

إضافة هذه الاختبارات إلى CTest تعني أنها **مسجلة** فقط؛ لا تثبت أنها نُفذت أو نجحت في بيئة معينة.

### 17.2 المصادر المؤرشفة

توجد مصادر تحت `Tests/Legacy/Archive`، ومنها اختبارات persistence وlayer stack وprofiles وsecurity وvalidation وtesting framework القديمة. هذه المصادر مستبعدة من البناء الحديث ومصنفة في `Tests/TEST_MATRIX.md` و`Tests/Legacy/README.md`. لا يجوز احتسابها ضمن التغطية النشطة.

### 17.3 ما لا ينبغي استنتاجه من الحالة الحالية

من القراءة المصدرية وحدها لا يجوز الادعاء بأن:
- جميع اختبارات CTest بُنيت أو نجحت.
- Android Keystore أو JNI تم اختباره على جهاز.
- DPAPI اجتاز اختبار تشغيل فعلي على Windows.
- اختبارات concurrency أو stress أو failure injection الشاملة موجودة أو ناجحة لمجرد ذكرها في هذه المواصفة.
- كل تركيبات Debug/Release أو ABI أو toolchain قد تم اختبارها.
- package consumer نجح على كل مولد أو منصة.
- تغطية الاختبارات شاملة لكل مسؤولية Configuration.

يجب أن يذكر تقرير التنفيذ فقط النتائج التي أثبتتها أوامر البناء والاختبار الفعلية مع البيئة المستخدمة.

## 18. بوابات القبول النهائية

لا يُعد ملف `Tests/CMakeLists.txt` مكتملاً هندسياً لمجرد أن CMake استطاع تحليل الملف. يجب اجتياز البوابات التالية:

| البوابة | معيار القبول |
|---|---|
| Ownership | كل اختبار في موضع المالك الصحيح |
| Source inventory | كل مصدر موجود ومصنف ومذكور في المصفوفة |
| Target identity | لا أسماء أهداف مكررة أو أهداف اختبار يتيمة |
| Product linkage | كل اختبار يختبر هدف الإنتاج الحقيقي |
| CTest registration | كل executable نشط مسجل باسم فريد |
| Isolation | لا اعتماد على ملفات مستخدم أو مسارات ثابتة أو حالة مشتركة |
| Assertions | assertions فعالة في كل build configuration مدعوم |
| Security | لا أسرار حقيقية ولا تسريب في التقارير |
| Compatibility | fixtures قديمة تختبر عقوداً ما زالت مدعومة |
| Recovery | حقن فشل ونتائج استعادة قابلة للتحقق عند توفر suite |
| Concurrency | تشغيل متزامن حتمي قدر الإمكان دون سباقات أو deadlocks |
| Extended suites | Stress/Soak opt-in وليست جزءاً من الوحدة السريعة |
| Package consumer | مشروع خارجي يكتشف الحزمة ويبنيها من install prefix |
| Platform boundaries | الاختبارات المصدرية لا تُعرض كاختبارات جهاز |
| Release | لا تختفي assertions أو تتغير صحة الاختبار بسبب NDEBUG |
| Clean build | لا تكتب الاختبارات مخرجات غير مقصودة في source tree |
| Evidence | تقارير التشغيل تسجل البيئة والنتائج الفعلية |

### 18.1 مصفوفة التشغيل

يجب تنفيذ التركيبات ذات الصلة لكل منصة مدعومة:
- اختبارات Configuration مستقلة ON/OFF.
- مفتاح اختبارات المستودع ON/OFF.
- Debug وRelease.
- Windows toolchain المعتمد.
- Android NDK/ABI عند تشغيل suite Android المناسبة.
- بناء خارجي نظيف.
- تشغيل CTest لكل labels ذات الصلة.
- package install + external consumer.
- تشغيل متكرر لاكتشاف الاعتماد على حالة متبقية.
- تشغيل متوازٍ للاختبارات القابلة للتوازي.

لا يُطلب تشغيل اختبارات جهاز Android من بناء Windows desktop، ولا يجوز إعلان نجاحها اعتماداً على اختبارات static.

### 18.2 الأدلة الواجب حفظها

لكل تشغيل قبول يجب أن يتوفر:
- commit SHA الذي اختُبر.
- إصدار CMake والمولد والمترجم.
- المنصة وABI وtoolchain.
- خيارات configure.
- أمر البناء والنتيجة.
- أمر CTest والـ labels المستخدمة.
- عدد الاختبارات المسجلة والمنفذة والناجحة والفاشلة والمتجاوزة.
- سجلات الفشل عند وجودها.
- نتيجة install/package consumer.
- الاختبارات التي لم تُنفذ وسبب عدم تنفيذها.

## 19. تعريف الإنجاز

يكون `Tests/CMakeLists.txt` في حالته الهندسية النهائية عندما:
- يترجم سياسة الاختبار إلى أهداف صحيحة دون امتلاك سياسة المستودع.
- يحافظ على الملكية المعمارية لوحدة Configuration.
- يختبر مكتبة الإنتاج الفعلية لا نسخاً منها.
- يفصل Unit عن Integration وSecurity وCompatibility وRecovery وConcurrency وStress.
- يعزل الملفات والبيانات والموارد.
- لا يخلط بين الفحص الثابت وإثبات التشغيل الحقيقي.
- يربط كل مصدر بمصفوفة اختبار موثوقة.
- يحافظ على الحزمة المستقلة وعلى البناء دون اختبارات.
- يوفر أسماء ونتائج CTest قابلة للتتبع.
- لا يعلن أي نجاح غير مثبت.

**المعيار الأعلى:** يجب أن يستطيع مطور آخر تشغيل اختبارات Configuration من build tree نظيف وبإعداد معلن، وفهم ما الذي اختُبر وما لم يُختبر، وإعادة إنتاج الفشل، دون الاعتماد على حالة جهاز المطور أو على مصادر Legacy أو على ادعاءات غير مدعومة.

---

## 20. الوثائق المرجعية داخل الوحدة

- `../CMakeLists.txt`: عقد بناء مكتبة Configuration وتفعيل مجلد الاختبارات.
- `../CMakeLists.README.md`: مواصفة بناء المكتبة وتثبيتها وتصديرها.
- `TEST_MATRIX.md`: التصنيف المرجعي للمصادر النشطة والمؤرشفة.
- `Legacy/README.md`: خريطة الأرشيف التاريخي والاختبارات الحديثة البديلة.
- `../README.md`: الرؤية المعمارية النهائية لنظام Configuration.
- `../../../../TEST_OWNERSHIP.md`: سياسة ملكية الاختبارات على مستوى المستودع.

هذه المراجع تكمل بعضها: هذه الوثيقة تحدد ما يجب أن يحققه **بناء الاختبارات**، أما مصفوفة الاختبارات فتحدد المصادر المصنفة، وملفات الاختبار نفسها هي التي يجب أن تثبت السلوك عند تنفيذها.
