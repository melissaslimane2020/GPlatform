# EntityTargetResolution — مرجع عقد البناء CMake

## 1. الغرض من هذه الوثيقة

تحدد هذه الوثيقة ما يجب أن يضمنه ملف:

`Levels/Level_11_Control_Commands_and_Automation/EntityTargetResolution/CMakeLists.txt`

حتى يكون نظام **EntityTargetResolution** وحدة بناء عامة، قابلة للاستهلاك والاختبار والتثبيت والتصدير، ومتوافقة مع حدود الملكية المعمارية في GPlatform.

هذه مواصفة للحالة الهندسية المستهدفة وليست وصفاً تجميلياً للتنفيذ الحالي. وجود أمر CMake أو هدف باسم صحيح لا يثبت وحده اكتمال الاعتماديات أو سلامة الحزمة أو نجاح الاختبارات. يجب قياس كل ادعاء بنتيجة تحقق فعلية.

الوثيقة تخص عقد البناء. أما دلالات حل الكيانات، والهوية، والنطاق، والمقابض، والالتباس، وسياسات المطابقة، فهي مملوكة للعقد العام في `README.md` والرأس العام للنظام، ولا يجوز أن يعيد CMake تعريفها.

## 2. مكان النظام ومسؤوليته

يقع النظام في Level 11 — Control, Commands and Automation. وهو طبقة تحديد هدف تستهلكها الأوامر وأدوات التحكم والأتمتة التي تحتاج إلى مرجع كيان موثوق.

يجب أن يظل الفصل واضحاً بين المسؤوليات:

- **EntityTargetResolution (Level 11):** يوفّر عقد حل الطلب إلى نتيجة صريحة ومقيدة بنطاق، ولا ينشئ الكيانات ولا يعدلها ولا ينفذ أوامر عليها.
- **ECSWorld (Level 3):** المالك الوحيد لنموذج World وEntity وEntityId وEntityHandle ودورة حياة الكيان والتحقق من صلاحية المقبض.
- **SceneManager / SceneCommandProcessor (Level 3):** يملك تطبيق أوامر المشهد وتعديل مكوناته. لا يجوز نسخ تنفيذه داخل مكتبة حل الأهداف الإنتاجية.
- **CommandPermissionSystem (Level 11):** يقرر ما إذا كان الفاعل مخولاً بالعملية؛ العثور على كيان لا يمنح إذناً.
- **CommandScheduling وTransactionalCommandExecution وCommandHistoryStore (Level 11):** تستهلك نتيجة الحل ضمن دورة الأمر؛ ولا تصبح تبعيات داخلية لمحرك حل الأهداف لمجرد أنها تستعمله.
- **المستهلكون في Level 10 أو مستويات أخرى:** يعتمدون على الهدف العام والعقد المنشور، لا على مسارات ملفات داخلية أو نسخ من قواعد المطابقة.

يجب ألا ينشأ اعتماد دائري بين محلل الأهداف وRuntime أو SceneManager أو المجدول أو الصلاحيات. إذا احتاج الرأس العام إلى نوع يملكه ECSWorld، فيجب أن يأتي ذلك عبر عقد المالك أو واجهة تضمين معتمدة، لا عبر إعادة تعريف النوع في Level 11.

## 3. نوع الهدف المناسب

العقد الحالي للرأس العام هو عقد header-only: لا يحتاج إلى مكتبة تنفيذ مستقلة ذات ملفات ترجمة خاصة به. لذلك يجب أن يكون الهدف الأساسي من نوع `INTERFACE` ما دامت كل الوظائف معرفة في الرؤوس.

الهدف الداخلي المقترح:

- `GPlatformEntityTargetResolution`

والاسم العام الثابت:

- `GPlatform::EntityTargetResolution`

يجب إنشاء ALIAS واحد للاسم العام، وضبط `EXPORT_NAME` حتى يبقى اسم الهدف بعد التثبيت متسقاً مع واجهة المستهلك.

لا يجوز إنشاء STATIC أو SHARED library فارغة فقط لإعطاء النظام مظهراً مستقلاً. إذا أضيف لاحقاً ملف تنفيذ فعلي، يجب إعادة تقييم نوع الهدف بناءً على الملكية ودورة الحياة والربط، لا إضافة مصادر شكلية.

## 4. متطلبات CMake العامة

يجب أن يحقق الملف المتطلبات التالية:

1. استخدام أو احترام إعدادات CMake الموروثة من الجذر، وعدم إعادة تعريف سياسة المشروع أو معيار اللغة أو CRT.
2. استخدام `GNUInstallDirs` قبل الاعتماد على `CMAKE_INSTALL_INCLUDEDIR`.
3. تعريف هدف واحد مسؤول عن الواجهة العامة.
4. تعريف ALIAS عام مستقر.
5. إعلان متطلبات اللغة التي يحتاجها الرأس عبر `target_compile_features`، لا عبر متغير عالمي يفرض على كل المشروع دون ضرورة.
6. الفصل بين مسارات البناء ومسارات التثبيت باستخدام generator expressions.
7. التعبير عن الاعتماديات العامة عبر أهداف CMake المملوكة للأنظمة المالكة متى كانت متاحة.
8. إنشاء الاختبارات وتسجيلها فقط عند تفعيل `GPLATFORM_BUILD_TESTS`.
9. تثبيت الرؤوس العامة والهدف في Export Set المعتمد مركزياً.
10. عدم تثبيت الاختبارات أو ملفاتها أو تفاصيل شجرة المصدر بوصفها API إنتاجياً.
11. عدم إضافة مسارات مطلقة من جهاز المطور أو مجلد البناء إلى واجهة الهدف المثبتة.
12. عدم إخفاء اعتماد مفقود بإضافة جذر المستودع كله إلى include directories.

## 5. واجهة التضمين العامة وإغلاق الاعتماديات

يجب أن يتيح الهدف للمستهلك تضمين:

`GPlatform/Scene/EntityTargetResolver.hpp`

دون أن يحتاج المستهلك إلى معرفة موقع الوحدة داخل المستودع.

### 5.1 مسارات BUILD_INTERFACE

في شجرة المصدر، يحتاج الرأس إلى مسار تضمين الوحدة نفسها، كما يحتاج إلى عقد World الذي يملكه ECSWorld. يجب أن تكون هذه المسارات محددة ومقصودة.

يجب تجنب إضافة `PROJECT_SOURCE_DIR/include` إلى واجهة عامة لمجرد أن اختباراً أو رأساً مجاوراً يحتاج إليه. هذا المسار الواسع قد يجعل تضميناً قديماً أو غير مملوك ينجح عرضياً، ويخفي اعتماداً لم يعلن عنه الهدف.

### 5.2 مسارات INSTALL_INTERFACE

بعد التثبيت، يجب أن تصبح الرؤوس العامة متاحة تحت مسار التضمين القياسي، مثل:

`<prefix>/<CMAKE_INSTALL_INCLUDEDIR>/GPlatform/Scene/EntityTargetResolver.hpp`

لا يجوز أن تشير خصائص الهدف المثبت إلى `CMAKE_CURRENT_SOURCE_DIR` أو `PROJECT_SOURCE_DIR` أو أي مسار من مجلد البناء.

### 5.3 اعتماد ECSWorld

الرأس العام يتضمن عقد World، ولذلك لا يكفي تثبيت رأس EntityTargetResolver وحده إذا لم يتم تثبيت كل الرؤوس التابعة اللازمة.

يجب أن يوفر Level 3 واجهة بناء عامة قابلة للاستهلاك والتصدير لعقد ECSWorld. في حال لم يكن لدى المالك هدف عام قابل للربط بعد، يجب تسجيل ذلك كفجوة في عقد المالك ومعالجتها هناك. لا يجوز اختراع اسم هدف وهمي أو إنشاء ALIAS في Level 11 يوحي بأن ملكية ECSWorld انتقلت إليه.

إلى أن تتوفر واجهة المالك، يجب أن تكون أي مسارات تضمين مباشرة محدودة إلى مجلد الواجهة الذي يملكه ECSWorld، ومستخدمة في BUILD_INTERFACE فقط، مع ضمان أن حزمة التثبيت تحتوي على الإغلاق الكامل للرؤوس المطلوبة.

### 5.4 لا تسريب لواجهات التنفيذ

يجب ألا ينشر الهدف:
- مسارات مجلدات الاختبارات.
- مسارات مجلدات `src` الخاصة بـ SceneManager.
- مسارات مجلدات البناء.
- تعريفات أو خيارات مترجم خاصة باختبار بعينه.
- مصادر تنفيذ SceneCommandProcessor باعتبارها جزءاً من مكتبة EntityTargetResolution.

## 6. متطلبات اللغة وإعدادات المترجم

يجب إعلان معيار اللغة الذي يتطلبه الرأس العام صراحة. معيار C++20 هو المعيار المعتمد في جذر GPlatform حالياً، ويجب أن يكون الهدف متوافقاً معه.

يجب عدم وضع خيارات MSVC مثل `/W4` أو `/permissive-` أو `/UNDEBUG` على هدف INTERFACE؛ فهي إعدادات اختبار/ترجمة وليست جزءاً من عقد المستهلك العام.

خيارات المترجم الخاصة بالاختبار توضع على أهداف الاختبار وحدها، وتكون مشروطة بـ `MSVC` إذا كانت خاصة به. يجب أن يرث الاختبار إعدادات CRT والتحذيرات وسياسات المشروع من الجذر، وألا يفرض سياسة متعارضة.

لا ينبغي إضافة `WIN32_LEAN_AND_MEAN` أو `NOMINMAX` إلى الواجهة العامة إلا إذا أثبت العقد العام حاجتهما؛ وعند الحاجة يجب أن يكون تأثيرهما محصوراً في الهدف الذي يحتاج إليهما.

## 7. نموذج الاختبارات الذي يجب أن يعكسه CMake

وجود اختبار واحد لا يثبت كل ضمانات النظام. يجب فصل الاختبارات حسب مسؤوليتها، وألا يطلق على اختبار Unit اسم Integration أو Security دون إثبات فعلي.

### 7.1 Unit Tests

تختبر عقد EntityTargetResolver مباشرة، دون تنفيذ أوامر مشهد حقيقية. يجب أن تغطي، على الأقل:

- حل الهوية ضمن World الصحيح.
- حل SafeHandle والتحقق من World والجيل.
- رفض المقبض القديم بعد حذف الكيان وإعادة استخدام موضعه.
- رفض النطاق المفقود أو غير المتطابق.
- رفض الطلب الذي يحدد أكثر من مصدر متعارض.
- رفض معرفات غير صالحة وأسماء فارغة أو مفرطة الحجم.
- التطبيع النصي وفق السياسة المعلنة، بما في ذلك حدود ASCII وUTF-8.
- NotFound وAmbiguous وResourceLimitExceeded.
- ترتيب المرشحين الحتمي دون استخدامه لكسر التعادل.
- عدم تعديل World أو ChangeCursor أثناء الحل.
- عدم إصدار هدف تنفيذي في حالة الغموض أو الفشل.

### 7.2 Integration Tests

تختبر عبور نتيجة الحل إلى المستهلك الحقيقي، مثل SceneCommandProcessor، من خلال هدف SceneManager المملوك للمالك، لا عبر إعادة ترجمة ملف مصدر تابع له داخل هدف Unit الأساسي.

يجب أن تثبت اختبارات التكامل:
- أن الهدف المحسوم وحده هو الذي يصل إلى مسار الأمر.
- أن الغموض أو المرجع القديم أو النطاق غير الصحيح يمنع التعديل.
- أن فشل الحل لا يترك حالة مشهد معدلة أو علامة dirty غير صحيحة.
- أن إعادة التحقق عند حد التنفيذ تمنع سباق تغيير الهدف بين الحل والتطبيق.

إذا تعذر ربط هدف SceneManager الرسمي بسبب عدم وجوده كهدف قابل للاستهلاك، يجب توثيق الفجوة لدى Level 3 بدلاً من تحويل مصدره إلى مصدر مملوك لـ Level 11.

### 7.3 Concurrency Tests

إذا كان World أو خدمة الحل تدعم القراءة المتزامنة، يجب أن تثبت الاختبارات سلامة التزامن وفق عقد World الفعلي. لا يجوز افتراض أن `const World&` يعني تلقائياً أن عمليات القراءة آمنة بالتوازي مع الكتابة.

يجب أن تكون اختبارات التزامن منفصلة وموسومة فقط عند وجود تنفيذ متزامن حقيقي، مع قواعد واضحة لملكية الأقفال واللقطات.

### 7.4 Failure Recovery / Stress / Security

لا تسجل هذه التصنيفات إلا عند وجود اختبارات تثبتها فعلياً:
- Stress: حدود الأداء والذاكرة وأعداد الكيانات والمرشحين الكبيرة.
- Failure Recovery: تغير دورة الحياة أو إبطال المرجع أو فشل مصدر النطاق.
- Security: منع كشف مرشحين خارج الصلاحية، وعدم اعتبار حل الهدف تفويضاً، وعدم تسريب معلومات الكيانات المخفية.

### 7.5 بوابة الاختبارات

عند `GPLATFORM_BUILD_TESTS=ON`:
- تنشأ أهداف الاختبارات الفعلية فقط.
- يسجل كل اختبار في CTest مرة واحدة.
- يحمل كل اختبار Labels تصف نوعه الحقيقي.
- يحدد Timeout مناسباً.
- تبقى التأكيدات فعالة في إعدادات Release المدعومة.

عند `GPLATFORM_BUILD_TESTS=OFF`:
- لا تنشأ executables خاصة باختبارات هذا النظام.
- لا تسجل اختبارات خاصة به.
- لا تدخل مصادر الاختبارات في أهداف الإنتاج.

## 8. التكامل مع SceneCommandProcessor

يجب أن يحافظ CMake على فصل ملكية Resolver عن CommandProcessor.

المبدأ الصحيح:
- Resolver يحدد الهدف ويعيد نتيجة صريحة.
- CommandProcessor يستهلك النتيجة ويطبق الأمر وفق عقد المشهد.
- PermissionSystem يقرر التفويض.
- TransactionalCommandExecution يحدد ضمانات المعاملة.
- CommandScheduling يحدد توقيت التنفيذ.

لا يجوز أن يصبح SceneCommandProcessor جزءاً من مكتبة Resolver الإنتاجية. وإذا احتاج اختبار تكامل إلى تنفيذه، فيجب أن يكون ذلك ضمن هدف Integration مستقل أو عبر هدف المالك الرسمي.

يجب أن يظل الاعتماد باتجاه المستهلك: SceneManager أو Command Processor يعتمد على Resolver؛ وليس Resolver معتمداً على كامل SceneManager كي يستطيع حل كيان.

## 9. التثبيت والتصدير

يجب أن تكون الواجهة العامة قابلة للاستهلاك من تثبيت GPlatform خارج شجرة المصدر.

يتطلب ذلك:
- تثبيت الرؤوس المملوكة لـ EntityTargetResolution تحت `CMAKE_INSTALL_INCLUDEDIR/GPlatform`.
- تثبيت/تصدير الهدف `GPlatformEntityTargetResolution` ضمن Export Set الرسمي الذي تستخدمه حزمة Runtime إذا كان هذا هو عقد الحزمة المركزي.
- ضبط `EXPORT_NAME EntityTargetResolution`.
- التأكد من وجود الرؤوس التابعة المملوكة لـ ECSWorld في الحزمة.
- التأكد من أن كل هدف عام يعتمد عليه الهدف متاح في الحزمة نفسها أو في حزمة معلنة ومطلوبة.
- عدم تصدير مسارات source/build مطلقة.
- عدم تثبيت الاختبارات أو مصادر الاختبار أو أدوات التطوير الداخلية.
- اختبار الاستهلاك من مشروع خارجي يستخدم الحزمة المثبتة فقط.

لا يكفي نجاح `install(DIRECTORY ...)` لإثبات اكتمال الحزمة. يجب أن ينجح مستهلك مستقل في تضمين الرأس العام وربط الهدف المستورد دون أي include path يدوي إلى المستودع.

## 10. علاقته ببناء الجذر وترتيب التهيئة

يجب أن يضاف مجلد النظام إلى شجرة بناء المشروع مرة واحدة فقط، وفي موضع يضمن تهيئة عقود المالكين قبل المستهلكين.

يجب مراجعة:
- أن الجذر يهيئ Level 3/ECSWorld قبل أي هدف يستهلك عقد World.
- أن هدف EntityTargetResolution موجود قبل تكوين أي مستهلك يربط `GPlatform::EntityTargetResolution`.
- ألا يؤدي إدراج المجلد من الجذر ومن مجلد فرعي آخر إلى تكوين مزدوج.
- ألا يعتمد نجاح البناء على ترتيب عرضي لمسارات include.
- أن تفعيل/تعطيل الاختبارات متسق مع `GPLATFORM_BUILD_TESTS` المركزي.

إذا كان النظام يهيأ حالياً من مجلد فرعي، فيجب أن يكون ذلك موثقاً ومتوافقاً مع ملكية Level 11. لا تضف `add_subdirectory` ثانياً قبل تحديد موضع التهيئة الحالي.

## 11. نموذج مرجعي لاتجاه CMake المستهدف

المقتطف التالي يوضح شكل العقد المرغوب، وليس تصريحاً بأن كل هدف مالك مشار إليه موجود حالياً. يجب التحقق من أسماء الأهداف العامة الحقيقية لدى المالك قبل ربطها. لا تنشئ أهدافاً شكلية لتجاوز غياب واجهة المالك.

```cmake
include(GNUInstallDirs)

add_library(GPlatformEntityTargetResolution INTERFACE)
add_library(GPlatform::EntityTargetResolution
    ALIAS GPlatformEntityTargetResolution
)

set_target_properties(GPlatformEntityTargetResolution PROPERTIES
    EXPORT_NAME EntityTargetResolution
)

target_compile_features(GPlatformEntityTargetResolution
    INTERFACE cxx_std_20
)

target_include_directories(GPlatformEntityTargetResolution INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    # The ECSWorld public contract must be supplied by its canonical owner.
    # Do not add the repository root as a substitute for a missing owner target.
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

# Link canonical owner targets here only after their real exported target
# names and package availability have been verified.

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformEntityTargetResolutionUnitTests
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/EntityTargetResolutionTests.cpp
    )
    target_link_libraries(GPlatformEntityTargetResolutionUnitTests PRIVATE
        GPlatform::EntityTargetResolution
    )

    if(MSVC)
        target_compile_options(GPlatformEntityTargetResolutionUnitTests PRIVATE
            /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG
        )
    endif()

    add_test(
        NAME GPlatform.EntityTargetResolution.Unit
        COMMAND GPlatformEntityTargetResolutionUnitTests
    )
    set_tests_properties(GPlatform.EntityTargetResolution.Unit PROPERTIES
        LABELS "commands;entity-target-resolution;unit"
        TIMEOUT 60
    )

    # Integration tests belong in a separate target and must consume the
    # canonical SceneManager/World owner targets rather than compiling a
    # foreign production .cpp into this module's unit-test executable.
endif()

install(TARGETS GPlatformEntityTargetResolution
    EXPORT GPlatformRuntimeTargets
)

install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform"
)
```

هذا نموذج اتجاهي. لا يكتمل عقد التثبيت إلا بعد التأكد من أن Export Set `GPlatformRuntimeTargets` معرف ومثبت ومصدر في موضع مركزي، وأن اعتماد ECSWorld العام متاح للمستهلك المثبت. لا تنسخ هذا المقتطف حرفياً إذا كان تنظيم الحزمة الفعلي يفرض موضعاً مركزياً مختلفاً.

## 12. معايير القبول القابلة للتحقق

| المجال | معيار القبول |
|---|---|
| Configure | ينجح تكوين المشروع على ملفات البناء المدعومة |
| Target | يوجد هدف داخلي واحد وALIAS عام ثابت |
| Header-only | لا توجد مكتبة تنفيذ فارغة أو مصادر غير مملوكة |
| Language | متطلبات C++ معلنة على الهدف |
| Build includes | كل رأس تابع متاح عبر عقد مالكه |
| Install includes | لا توجد مسارات مصدر/بناء في الواجهة المثبتة |
| Dependency closure | يستطيع المستهلك تضمين الرأس دون مسارات يدوية إضافية |
| Direction | Resolver لا يعتمد على CommandProcessor أو Scheduler أو Permission |
| Tests ON | تنشأ الاختبارات المطلوبة وتسجل مرة واحدة |
| Tests OFF | لا تنشأ أهداف أو تسجيلات اختبار |
| Unit | تختبر Resolver وحده دون آثار جانبية |
| Integration | تختبر المستهلك الحقيقي عبر هدف المالك |
| CTest | Labels وTimeout يعكسان طبيعة الاختبار |
| Assertions | لا تختفي تأكيدات الاختبارات في Release |
| Install | تثبت الرؤوس والهدف ضمن الوجهة الرسمية |
| Export | يستهلك مشروع خارجي الهدف المستورد |
| Ownership | لا نسخ لعقود World أو Scene أو تنفيذها |
| Security | لا يصبح العثور على كيان بديلاً عن التفويض |
| Reporting | لا يوصف أي تحقق بأنه ناجح قبل تشغيله ومراجعة نتيجته |

## 13. أوامر تحقق مقترحة

الأوامر التالية خطة تحقق لبيئة Windows/MSVC المدعومة، وليست نتائج تنفيذ:

```powershell
cmake -S . -B build-entity-target-resolution -DGPLATFORM_BUILD_TESTS=ON
cmake --build build-entity-target-resolution --config Debug --target GPlatformEntityTargetResolutionUnitTests
ctest --test-dir build-entity-target-resolution -C Debug -R "EntityTargetResolution" --output-on-failure

cmake -S . -B build-entity-target-resolution-no-tests -DGPLATFORM_BUILD_TESTS=OFF
cmake --build build-entity-target-resolution-no-tests --config Release

cmake --install build-entity-target-resolution --config Release --prefix <install-prefix>
```

بعد التثبيت يجب إنشاء مشروع مستهلك مستقل يضمّن `GPlatform/Scene/EntityTargetResolver.hpp` ويستخدم الهدف المستورد من حزمة GPlatform. يجب ألا يضيف المستهلك مسارات إلى مجلدات المستودع.

يجب كذلك فحص خصائص الهدف المصدّر وملفات Targets المثبتة للتأكد من عدم تسرب مسارات المصدر والبناء، ومن وجود كل الرؤوس التابعة المطلوبة.

## 14. قراءة مراجعة النسخة الحالية على main

عند مراجعة النسخة المقروءة من `main`، كان ملف CMake الحالي يحقق بعض الأساسيات:
- ينشئ `GPlatformEntityTargetResolution` كهدف INTERFACE.
- ينشئ الاسم العام `GPlatform::EntityTargetResolution`.
- يحدد `EXPORT_NAME EntityTargetResolution`.
- يعلن مسار تضمين الوحدة ومسار ECSWorld في BUILD_INTERFACE ومسار التثبيت القياسي.
- يثبت الهدف ضمن `GPlatformRuntimeTargets` ويثبت رؤوس الوحدة.
- يضع اختباراً واحداً خلف `GPLATFORM_BUILD_TESTS`.

لكن يجب ألا تعتبر هذه النقاط دليلاً على اكتمال عقد البناء. المراجعة الحالية كشفت نقاطاً ينبغي أن توجه التطوير:

1. يجب إعلان متطلب C++20 على هدف الواجهة نفسه، بدلاً من الاعتماد فقط على إعداد الجذر.
2. يجب مراجعة مسار `PROJECT_SOURCE_DIR/include` ومسارات SceneManager وTransformSystem في إعداد الاختبار؛ فكل مسار يجب أن يكون مبرراً ومحدوداً.
3. هدف الاختبار الحالي يترجم `SceneCommandProcessor.cpp` مباشرة. يجب فصل Unit عن Integration، ونقل تكامل SceneCommandProcessor إلى هدف اختبار مستقل أو استهلاك هدف المالك الرسمي.
4. خيارات MSVC في الاختبار ينبغي أن تكون مشروطة بالمنصة، وألا تنتقل إلى المستهلك العام.
5. لا تظهر في تسجيل CTest الحالي Labels أو Timeout؛ يجب أن تعكس البيانات الوصفية نوع الاختبار وحدوده.
6. يجب التحقق من أن Export Set والحزمة المركزية يصدّران الهدف وكل اعتماديات الرؤوس التابعة فعلياً.
7. يجب التحقق من أن الجذر أو المجلد المالك يهيئ هذا النظام مرة واحدة فقط وبترتيب صحيح.
8. لا يثبت اختبار Resolver الحالي تكامل كل مستهلكي Level 11 أو أمان التفويض؛ يجب أن تبقى تلك الادعاءات ضمن اختبارات مالكيها.

هذه قائمة مراجعة موجهة إلى العقد المستهدف، وليست حكماً بأن كل نقطة قد فشلت في بيئة البناء. لا يمكن إثبات خصائص configure أو build أو install أو CTest من قراءة الملفات وحدها.

## 15. قواعد الصيانة والتغيير

عند تغيير هذا الملف مستقبلاً:
- حافظ على الاسم العام للهدف ما لم توجد خطة ترحيل موثقة.
- لا تضف اعتماداً عاماً إلا إذا كان الرأس العام يحتاجه فعلاً.
- أضف الاعتماد عند المالك الصحيح، لا تنقل ملكية المكونات إلى Level 11.
- لا تضف مسارات include واسعة لتجاوز خطأ ترجمة.
- لا تخلط Unit وIntegration في executable واحد إذا أدى ذلك إلى إخفاء حدود الملكية.
- لا تسجل اختبارات لا تنفذ سلوكاً حقيقياً.
- حدّث README الخاص بالنظام وعقد المستوى عند تغير API أو الاعتماديات أو الحزمة.
- افحص التكرار في `add_subdirectory` وأسماء الأهداف والـ ALIAS والاختبارات.
- أعد اختبار تثبيت واستهلاك خارجي عند أي تغيير في واجهة التصدير.
- وثّق القيود والنتائج الفعلية، ولا تحول النية المستقبلية إلى ادعاء تنفيذ.

## 16. الخلاصة الهندسية

يجب أن يجعل `CMakeLists.txt` من EntityTargetResolution واجهة صغيرة وواضحة: هدف header-only عام، يعتمد على عقد World المملوك لـ Level 3، ويقدم include closure صحيحاً، ويفصل الاختبارات عن الإنتاج، ويصدر رؤوسه وهدفه ضمن حزمة GPlatform الرسمية.

نجاح هذا الملف لا يقاس بعدد أسطره أو بعدد أوامر CMake فيه، بل بقدرة أي مستهلك صحيح على استخدام العقد من شجرة البناء ومن الحزمة المثبتة، مع احترام الملكية والاعتماديات والاختبارات ودون مسارات خفية أو نسخ موازية أو ادعاءات غير مثبتة.
