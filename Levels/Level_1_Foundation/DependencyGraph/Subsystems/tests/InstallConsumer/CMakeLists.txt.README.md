# InstallConsumer/CMakeLists.txt — مواصفة المستهلك الخارجي لحزمة DependencyGraph

> **نوع الوثيقة:** مواصفة هندسية مرجعية لملف CMake الخاص بمستهلك مستقل بعد التثبيت.
>
> **الملف الموثّق:** `Levels/Level_1_Foundation/DependencyGraph/Subsystems/tests/InstallConsumer/CMakeLists.txt`
>
> **المالك:** Level 1 — Foundation / DependencyGraph.
>
> **طبيعة الاختبار:** اختبار تكامل للحزمة (Installed-package consumer integration test)، وليس اختباراً داخلياً يعتمد على شجرة بناء GPlatform.
>
> **قاعدة القراءة:** تصف هذه الوثيقة العقد الذي يجب أن يحققه الملف عند اكتمال تصميمه. لا تعتبر كل نقطة وصفاً مضموناً للتنفيذ الحالي، ولا تستخدم وجود هذا الملف وحده دليلاً على نجاح التثبيت أو البناء أو التشغيل.

---

## 1. الغرض والحدود

هذا الملف هو نقطة دخول مشروع CMake صغير ومستقل يمثّل عميلاً خارجياً يريد استخدام محرك DependencyGraph بعد تثبيت GPlatform. وظيفته الأساسية إثبات أن الحزمة المنشورة قابلة للاكتشاف والاستهلاك من خلال واجهتها العامة، دون الاعتماد على بنية المستودع أو ملفات البناء الداخلية.

يجب أن يجيب المشروع المستهلك عملياً عن الأسئلة التالية:

1. هل يستطيع CMake العثور على حزمة `GPlatformDependencyGraph` من install prefix معلن؟
2. هل يحمّل ملف الحزمة أهداف التصدير الصحيحة؟
3. هل يظهر الهدف العام `GPlatform::Level1::DependencyGraph` للمستهلك؟
4. هل يستطيع المستهلك تضمين الرؤوس العامة المنشورة من الحزمة؟
5. هل تنتقل متطلبات اللغة والتبعيات العامة من الهدف المستورد إلى المستهلك بصورة صحيحة؟
6. هل يمكن تكوين المستهلك وبناؤه من دون مسارات source-tree أو build-tree أو أهداف غير مثبتة؟
7. هل يظل DependencyGraph مستقلاً عن حزمة Subsystems Lifecycle؟
8. هل يمكن تشغيل smoke test صغير يثبت أن الواجهة العامة ليست مجرد ملفات رؤوس قابلة للتضمين، بل تصل إلى تنفيذ المكتبة المثبتة؟

هذا المشروع ليس مكاناً لإعادة بناء DependencyGraph أو تجميع ملفاته المصدرية بنفسه. إنه عميل خارجي؛ لذلك يجب أن يتعامل مع الحزمة المثبتة كما يتعامل معها أي مشروع تابع لطرف ثالث.

## 2. موضعه في معمارية البناء

تسلسل الملكية والاستهلاك المقصود هو:

```text
Level 1 / DependencyGraph
        |
        +-- Subsystems/DependencyGraphCore implementation
        |
        +-- GPlatformDependencyGraph (public INTERFACE facade)
                    |
                    +-- install/export: GPlatformDependencyGraphTargets
                    +-- package config: GPlatformDependencyGraphConfig.cmake
                    +-- package version: GPlatformDependencyGraphVersion.cmake
                                |
                                v
                    temporary install prefix
                                |
                                v
                    InstallConsumer (this directory)
                                |
                                +-- find_package(GPlatformDependencyGraph CONFIG REQUIRED)
                                +-- GPlatform::Level1::DependencyGraph
                                +-- consumer executable
```

يُنشأ المشروع المستهلك من مصدره الموجود في هذا المجلد، لكن لا يجوز له الرجوع إلى مجلدات المصدر الأصلية أو ملفات البناء الخاصة بالحزمة بعد اكتمال التثبيت.

### 2.1 الحزمة التي يختبرها

اسم الحزمة العامة هو:

- Package: `GPlatformDependencyGraph`
- Config file: `GPlatformDependencyGraphConfig.cmake`
- Version file: `GPlatformDependencyGraphVersion.cmake`
- Export file: `GPlatformDependencyGraphTargets.cmake`
- Public target: `GPlatform::Level1::DependencyGraph`
- Public API include root: `<GPlatform/DependencyGraph/...>`

يجب أن تتطابق هذه الأسماء مع إعدادات `configure_package_config_file` و`write_basic_package_version_file` و`install(EXPORT ... NAMESPACE GPlatform::Level1::)` في مالك الحزمة.

### 2.2 استقلال DependencyGraph عن Subsystems Lifecycle

يمثل DependencyGraph نموذج الاعتماديات وتحليل الرسم البياني. أما `GPlatform::Subsystems` فيمثل تسجيل الأنظمة الفرعية ودورة حياتها. وجودهما في نطاق Level 1 نفسه لا يبرر دمج حزميهما أو فرض استهلاك إحداهما عند استخدام الأخرى.

لذلك يجب أن يثبت المستهلك أن:

- `find_package(GPlatformDependencyGraph CONFIG REQUIRED)` يكفي للحصول على واجهة DependencyGraph.
- لا يحتاج المستهلك إلى `find_package(GPlatformSubsystems)`.
- لا يعتمد الهدف العام المستورد على هدف Lifecycle غير موجود في حزمة DependencyGraph.
- لا يحتاج المستهلك إلى إضافة مجلدات include خاصة بـ Subsystems أو Runtime أو أي Level آخر.

إذا احتاجت الحزمة مستقبلاً إلى تبعية خارجية حقيقية، فيجب أن يعلن ملف Config عنها باستخدام `find_dependency(...)`، وأن تكون التبعية جزءاً من العقد الموثق. لا يجوز حل النقص بإضافة مسارات يدوية إلى المستهلك.

## 3. المسؤولية الدقيقة لهذا الملف

يجب أن يقتصر `CMakeLists.txt` على تعريف مشروع العميل الخارجي وعقد استهلاكه. وتشمل مسؤولياته:

1. تحديد الحد الأدنى لإصدار CMake اللازم للميزات المستخدمة.
2. تعريف مشروع مستقل بلغة C++ فقط.
3. منع الاعتماد العرضي على حزمة Lifecycle عند اختبار استقلال DependencyGraph.
4. اكتشاف حزمة DependencyGraph المثبتة بوضع Config mode وباشتراط وجودها.
5. التحقق المبكر من وجود الهدف العام المتوقع، مع رسالة خطأ واضحة إذا كان عقد الحزمة مكسوراً.
6. إنشاء executable صغير من مصدر المستهلك المحلي `main.cpp).
7. طلب معيار C++20 من خلال خصائص الهدف، لا من خلال إعداد عام يسرّب إلى مشاريع أخرى.
8. ربط executable بالهدف العام المستورد وحده.
9. تسجيل smoke test قابل للتشغيل عبر CTest إذا كان اختبار التشغيل جزءاً من بوابة التحقق.
10. عدم إضافة ملفات تنفيذ DependencyGraph إلى هذا المشروع أو إعادة تعريف أهداف الحزمة.

لا ينبغي أن يحتوي هذا الملف على منطق تحليل الرسم البياني أو تفاصيل تنفيذه أو قوائم مصادر المكتبة الإنتاجية. كما لا ينبغي أن يتحول إلى نسخة مصغرة من CMakeLists الخاص بالحزمة.

## 4. العقد المتوقع لملف CMake

يجب أن يكون ترتيب الأوامر واضحاً ومباشراً، وأن يحقق المبادئ التالية.

### 4.1 إصدار CMake والمشروع

- استخدم `cmake_minimum_required(VERSION 3.20)) أو إصداراً أعلى إذا أضيفت ميزة تتطلب ذلك.
- عرّف اسماً مميزاً للمشروع، مثل `GPlatformDependencyGraphConsumer`.
- استخدم `LANGUAGES CXX` فقط؛ لا يحتاج هذا المستهلك إلى تفعيل C أو لغات أخرى.
- لا تستدعِ `project(GPlatform ...)` ولا تعِد تهيئة المشروع الأصلي.

يجب أن يكون الحد الأدنى متوافقاً مع أقل إصدار تدعمه حزمة GPlatformDependencyGraph فعلياً. لا ترفع الإصدار لمجرد التجميل، ولا تخفضه إذا كانت أوامر الملف أو الحزمة تتطلب إصداراً أحدث.

### 4.2 عزل حزمة Lifecycle

يجب الحفاظ على استقلال حزمة DependencyGraph عن `GPlatformSubsystems`. يمكن استخدام متغير CMake:

```cmake
set(CMAKE_DISABLE_FIND_PACKAGE_GPlatformSubsystems TRUE)
```

قبل اكتشاف حزمة DependencyGraph، بوصفه حاجزاً سلبياً يمنع نجاح الاختبار بسبب اكتشاف عرضي لحزمة Lifecycle. هذا المتغير ليس بديلاً عن فحص graph التصدير؛ يجب أن تكون الحزمة نفسها مستقلة بالفعل.

لا تضف `find_package(GPlatformSubsystems)` إلى المستهلك، ولا تجعل نجاح الاختبار مشروطاً بتثبيت تلك الحزمة.

### 4.3 اكتشاف الحزمة

يجب استخدام:

```cmake
find_package(GPlatformDependencyGraph CONFIG REQUIRED)
```

الدلالات المطلوبة:

- `CONFIG` يطلب ملف Config المصدّر من الحزمة، بدلاً من العثور على Find-module غير رسمي.
- `REQUIRED` يجعل غياب الحزمة فشلاً صريحاً.
- يجب أن يمر install prefix من مشغل الاختبار عبر آلية CMake القياسية مثل `CMAKE_PREFIX_PATH` أو `<PackageName>_DIR`.
- لا تضع مسار جهاز المطور أو مساراً ثابتاً داخل المستودع.
- لا تستخدم مسار المصدر أو مجلد build الخاص بالحزمة كبديل عن install prefix.

يجب أن يكون اكتشاف الحزمة قابلاً لإعادة الإنتاج في مجلد بناء جديد ونظيف.

### 4.4 التحقق من الهدف العام

بعد `find_package`، يجب أن يكون الهدف التالي متاحاً:

```cmake
GPlatform::Level1::DependencyGraph
```

من الأفضل فحصه صراحة قبل إنشاء executable:

```cmake
if(NOT TARGET GPlatform::Level1::DependencyGraph)
    message(FATAL_ERROR
        "GPlatformDependencyGraph was found but did not export GPlatform::Level1::DependencyGraph.")
endif()
```

هذا الفحص يحوّل خطأ التصدير إلى رسالة مفهومة، بدلاً من ترك المستخدم يواجه خطأ ربط غامض في مرحلة لاحقة.

لا يجوز للمستهلك إنشاء ALIAS بديل أو IMPORTED target يدوي بالاسم نفسه؛ وجود الهدف مسؤولية ملف Targets الذي تثبته الحزمة.

### 4.5 إنشاء executable

يجب أن ينشئ الملف هدفاً تنفيذياً واحداً واضحاً، مثل:

```cmake
add_executable(gplatform_dependency_graph_consumer
    main.cpp
)
```

قواعد هذا الهدف:

- مصدره الوحيد هو ملف smoke consumer المحلي ما لم توجد حاجة اختبارية مبررة.
- لا يضم ملفات `.cpp` من مجلدات DependencyGraph أو Subsystems.
- لا يعيد ترجمة تنفيذ المكتبة داخل المستهلك.
- لا ينسخ الرؤوس إلى مجلد محلي كي يتجاوز التثبيت.
- لا يعتمد على executable أو library من build tree الأصلي.

### 4.6 معيار اللغة

يجب طلب C++20 على الهدف نفسه:

```cmake
target_compile_features(gplatform_dependency_graph_consumer PRIVATE cxx_std_20)
```

يضمن ذلك أن متطلبات ترجمة المستهلك صريحة ومحلية. وإذا كانت واجهة الحزمة العامة تفرض معياراً أعلى أو متطلبات إضافية، فيجب إعلانها على أهداف المكتبة المصدّرة حتى تنتقل تلقائياً، لا إخفاؤها في إعدادات هذا المستهلك.

### 4.7 الربط

يجب أن يربط المستهلك الهدف العام:

```cmake
target_link_libraries(gplatform_dependency_graph_consumer
    PRIVATE
        GPlatform::Level1::DependencyGraph
)
```

هذا الربط هو الاختبار الحقيقي لواجهة الحزمة. يجب ألا يربط المستهلك `GPlatformDependencyGraphCore` مباشرة أو يستخدم اسم هدف داخلي غير معلن أو مسار مكتبة ثابتاً.

يجب أن تنتقل من الهدف المستورد، عبر خصائصه، كل متطلبات include directories وcompile features والربط والتبعيات اللازمة. إذا فشل ذلك، فالمشكلة في عقد الحزمة أو export set، وليست مبرراً لتوسيع المستهلك بمسارات يدوية.

## 5. اختبار CTest وسلوك التشغيل

هناك مستويان منفصلان يجب عدم الخلط بينهما:

1. **اختبار التكوين والبناء:** يثبت أن الحزمة قابلة للاكتشاف وأن المستهلك يستطيع الترجمة والربط.
2. **اختبار التشغيل:** يثبت أن executable يستطيع تنفيذ مسار API حقيقياً والعودة برمز نجاح.

إذا كانت بوابة `InstallConsume` مطالبة بإثبات التشغيل، فينبغي أن يسجل هذا المشروع اختباراً عبر CTest، مثلاً:

```cmake
include(CTest)
if(BUILD_TESTING)
    add_test(
        NAME GPlatform.DependencyGraph.InstalledConsumer
        COMMAND gplatform_dependency_graph_consumer
    )
endif()
```

يجب أن يتطابق اسم الاختبار مع سياسة تسمية CTest في المشروع، وألا يتكرر مع اسم اختبار آخر. على مشغل التثبيت والاستهلاك الخارجي أن يستدعي CTest بعد configure/build إذا كان هذا المستوى مطلوباً؛ مجرد إنشاء executable لا يشغّله تلقائياً.

إذا كان المشروع المستهلك يُستخدم فقط كمرحلة build ضمن اختبار خارجي يتولى تشغيل الملف التنفيذي بنفسه، فيجب توثيق هذه المسؤولية في مشغل الاختبار، وعدم الادعاء بأن CMakeLists وحده يثبت نجاح التشغيل.

### 5.1 شروط نجاح التشغيل

يجب أن يكون executable صغيراً وحتمياً، وألا يحتاج إلى:

- نافذة رسومية أو جهاز إدخال.
- اتصال شبكة.
- ملفات أصول خارجية.
- بيانات مستخدم أو إعدادات جهاز.
- خدمة Runtime أو Studio.
- موارد موجودة في مجلد المصدر أو مجلد البناء الأصلي.

يجب أن ينفذ عملية API عامة ذات أثر قابل للتحقق، مثل إنشاء مخزن لقطة، وبدء معاملة، وإضافة عقدة صالحة، ثم اعتماد المعاملة والتحقق من نتيجة الاعتماد. يجب أن يعيد رمز خروج غير صفري عند فشل أي خطوة، مع رموز أو تشخيصات واضحة قدر الإمكان.

## 6. عقد المستهلك مع واجهة C++ العامة

يجب أن يستخدم `main.cpp` ترويسة عامة منشورة، مثل:

```cpp
#include <GPlatform/DependencyGraph/DependencyGraph.hpp>
```

ويجب أن يثبت استخداماً فعلياً للواجهة التي توفرها الحزمة، لا مجرد تضمين الرأس ثم إنهاء البرنامج.

الحد الأدنى لمسار smoke مناسب:

1. إنشاء كائن عام لإدارة اللقطات أو الرسم البياني.
2. بدء معاملة وفق API المنشورة.
3. إنشاء عقدة ببيانات وهوية ومصدر صالحين.
4. إضافة العقدة والتحقق من قبول العملية.
5. اعتماد المعاملة والتحقق من نجاح النشر.
6. إنهاء البرنامج برمز نجاح فقط عند اكتمال المسار كله.

يجب أن تبقى أسماء الأنواع والدوال والحقول مطابقة للترويسة العامة الحالية التي يستهلكها الاختبار. لا يجوز أن تخترع الوثيقة API أو تفرض أسماء غير موجودة في العقد المنشور.

## 7. عزل المصدر والبناء والتثبيت

هذا أهم شرط في الاختبار: يجب أن يكون المستهلك أعمى عن شجرة مصدر GPlatform بعد التثبيت.

يجب ألا يتضمن هذا الملف:

- `PROJECT_SOURCE_DIR` الخاص بمستودع GPlatform.
- `CMAKE_CURRENT_SOURCE_DIR` لمسارات include الخاصة بمكتبات المنتج.
- مسارات مطلقة إلى مجلدات المستخدم.
- `target_include_directories` تشير إلى مجلدات Level 1 أو Subsystems.
- `link_directories` أو مسارات يدوية لملفات `.lib` أو `.a` أو `.so`.
- `add_subdirectory` إلى مجلدات المنتج.
- `FetchContent` لجلب شيفرة الحزمة أثناء اختبار install package.
- تعريفات بديلة للأهداف التي يفترض أن تصدرها الحزمة.

المسار الوحيد إلى الحزمة يجب أن يكون install prefix الذي يمرره مشغل الاختبار. ويجب أن يكون مجلد بناء المستهلك منفصلاً عن مجلد بناء الحزمة.

### 7.1 منع النجاح الزائف

يجب ألا ينجح الاختبار بسبب:

- تثبيت سابق قديم موجود في الجهاز.
- حزمة أخرى بالاسم نفسه في Package Registry.
- متغير بيئة يوجه إلى نسخة غير التي بناها الاختبار.
- مسار مصدر مضاف ضمناً إلى `CMAKE_PREFIX_PATH`.
- ملف Config من نسخة أخرى.
- هدف build-tree بقي مسجلاً في نفس عملية CMake.

لذلك يجب أن ينشئ مشغل الاختبار install prefix ومجلدات البناء في مساحة مؤقتة نظيفة، وأن يمرر المسارات صراحة. ويستحسن أن يزيل أي تثبيت سابق في المساحة المؤقتة قبل البدء، دون حذف أي ملفات خارج تلك المساحة.

## 8. الاعتماديات الانتقالية وملف Config

لا ينبغي للمستهلك إصلاح تبعيات الحزمة بنفسه. يجب أن يعلن ملف `GPlatformDependencyGraphConfig.cmake` عن الاعتماديات الخارجية اللازمة قبل تحميل ملف Targets.

بالنسبة إلى العقد الحالي، يجب أن تكون `Threads::Threads` متاحة إذا كانت ضمن الواجهة العامة المستوردة. لذلك ينبغي لملف Config استخدام `CMakeFindDependencyMacro` و`find_dependency(Threads REQUIRED)` قبل تضمين `GPlatformDependencyGraphTargets.cmake`.

إذا أضيفت تبعية عامة جديدة، فيجب أن:

1. يعلنها الهدف المالك بـ`target_link_libraries` على النطاق الصحيح.
2. يضمن ملف Config اكتشافها.
3. تكون متاحة في بيئة المستهلك وفق سياسة التوزيع.
4. يثبتها اختبار InstallConsumer دون أي إعداد يدوي خاص بها.
5. يفشل الاختبار برسالة واضحة إذا كانت التبعية غير متوفرة.

لا تضع `find_package(Threads)` في هذا المستهلك لتعويض Config ناقص؛ يجب اختبار أن الحزمة تعلن اعتمادياتها بنفسها.

## 9. قابلية النقل وتعدد المولدات

يجب أن يبقى المشروع المستهلك مستقلاً عن مولد CMake قدر الإمكان:

- لا يفرض Visual Studio أو Ninja أو Makefiles.
- لا يثبت نوع البناء `Debug` أو `Release` في منطق المشروع نفسه.
- لا يفترض امتداد executable أو مساره على منصة بعينها.
- لا يستخدم أوامر shell خاصة بنظام تشغيل لتشغيل smoke test.
- يترك للمولد تحديد تفاصيل المسارات والامتدادات.
- يتجنب خيارات مترجم خاصة بـMSVC أو GCC/Clang ما لم تكن مشروطة بوضوح ومطلوبة للاختبار.

يجب أن يظل الحد الأدنى C++20 متوافقاً مع المترجمات التي يدعمها المنتج. ويجب أن تختبر مصفوفة التحقق الحزمة على المولدات والمنصات المدعومة، لا أن تحوّل هذا الملف إلى مكان لإدارة مصفوفة البناء.

## 10. رسائل الأخطاء والتشخيص

يجب أن تكون أخطاء المستهلك قابلة للتشخيص. ينبغي أن تميّز بوابة الاختبار بين:

- فشل configure لحزمة المنتج.
- فشل بناء المكتبة.
- فشل install.
- عدم العثور على ملف Config.
- العثور على Config مع غياب الهدف العام المتوقع.
- فشل تكوين المستهلك.
- فشل ترجمة أو ربط المستهلك.
- فشل تشغيل smoke test.
- فشل بسبب تبعية انتقالية غير متاحة.

يجب ألا تخفي أوامر `execute_process` مخرجات CMake والمترجم. يجب أن يضيف مشغل الاختبار رسالة سياقية عند الفشل، مع إبقاء مخرجات العملية الأصلية متاحة. ولا ينبغي أن يحوّل فشل مرحلة إلى تحذير يسمح باستمرار الاختبار.

## 11. التكامل مع مشغل InstallConsume

المسؤوليات موزعة بين ملفين:

| الملف | المسؤولية |
|---|---|
| `tests/InstallConsumer/CMakeLists.txt` | تعريف عميل خارجي يكتشف الحزمة المثبتة، وينشئ executable ويربطه بالهدف العام. |
| `cmake/InstallConsume.cmake` | تنسيق configure/build/install للحزمة، ثم configure/build للمستهلك، وتشغيله أو تشغيل CTest عند اشتراط اختبار runtime. |

يجب أن يمرر المشغل إلى المستهلك install prefix المؤقت فقط، وألا يمرر له مسارات شجرة المصدر بغرض تضمين الرؤوس أو ربط المكتبة.

تسلسل البوابة الكامل:

```text
Fresh package build directory
        |
        v
Configure GPlatformDependencyGraph
        |
        v
Build exported implementation
        |
        v
Install into isolated prefix
        |
        v
Fresh consumer build directory
        |
        v
Configure InstallConsumer using install prefix
        |
        v
Build consumer executable
        |
        v
Run consumer / CTest smoke test
        |
        v
PASS only if every required stage succeeds
```

يجب أن تكون كل مرحلة ذات رمز خروج مستقل، وأن تتوقف البوابة فور فشل أي مرحلة مطلوبة. ويجب ألا تعتمد النتيجة على مجلد تثبيت دائم أو ناتج بناء سابق.

## 12. الأمن والنظافة

رغم أن هذا المشروع اختبار محلي، يجب أن يتبع قواعد النظافة نفسها التي يتبعها مشروع CMake خارجي:

- لا أسرار أو رموز وصول أو بيانات اعتماد.
- لا تنزيل أو تنفيذ شيفرات خارجية.
- لا كتابة في شجرة المصدر.
- لا استخدام لمسارات مطلقة خاصة بالمطور.
- لا اعتماد على متغيرات بيئة غير موثقة.
- لا تعديل لحالة Git أو ملفات المنتج.
- لا تشغيل workflows أو إجراءات CI من داخل الاختبار.
- يجب أن تظل كل المخرجات في مجلد البناء المؤقت.

## 13. ما يجب ألا يفعله الملف

يعد خرقاً للعقد إذا قام `CMakeLists.txt` بأي مما يلي:

1. أضاف مصادر DependencyGraph الإنتاجية إلى executable المستهلك.
2. ربط هدفاً داخلياً غير عام بدلاً من `GPlatform::Level1::DependencyGraph`.
3. أضاف include directories يدوية للوصول إلى رؤوس المنتج.
4. استخدم `add_subdirectory` على مصدر المنتج أو اعتمد على build tree.
5. طلب حزمة `GPlatformSubsystems` لتشغيل DependencyGraph.
6. عرّف target مستورداً محلياً لتغطية نقص export.
7. ثبت مسارات SDK أو أدوات أو مجلدات مستخدم.
8. عطّل فشل `find_package` أو فشل الربط كي يستمر الاختبار.
9. أدرج اختبارات المنتج الداخلية في مشروع المستهلك.
10. يخلط مسؤولية بناء الحزمة بمسؤولية استهلاكها.
11. يكتب ملفات مولدة في مجلد المصدر.
12. يعلن نجاح اختبار التشغيل دون تشغيل executable فعلياً.

## 14. نموذج مرجعي مختصر للبنية المتوقعة

المثال التالي يوضح شكل العقد، وليس بديلاً عن مطابقة أسماء الحزمة والأهداف في مصدرها المالك:

```cmake
cmake_minimum_required(VERSION 3.20)

project(GPlatformDependencyGraphConsumer LANGUAGES CXX)

# DependencyGraph must remain consumable without the Subsystems lifecycle package.
set(CMAKE_DISABLE_FIND_PACKAGE_GPlatformSubsystems TRUE)

find_package(GPlatformDependencyGraph CONFIG REQUIRED)

if(NOT TARGET GPlatform::Level1::DependencyGraph)
    message(FATAL_ERROR
        "GPlatformDependencyGraph was found but did not export "
        "GPlatform::Level1::DependencyGraph.")
endif()

add_executable(gplatform_dependency_graph_consumer
    main.cpp
)

target_compile_features(gplatform_dependency_graph_consumer
    PRIVATE
        cxx_std_20
)

target_link_libraries(gplatform_dependency_graph_consumer
    PRIVATE
        GPlatform::Level1::DependencyGraph
)

include(CTest)
if(BUILD_TESTING)
    add_test(
        NAME GPlatform.DependencyGraph.InstalledConsumer
        COMMAND gplatform_dependency_graph_consumer
    )
endif()
```

يجب أن يبقى المثال متزامناً مع الاسم العام الحقيقي للهدف ومع سياسة CTest في المستودع. إذا لم يكن تشغيل CTest جزءاً من مسؤولية هذا المشروع في تصميم المشغل، فيجب أن يتولى المشغل تشغيل executable صراحة بدلاً من تسجيل اختبار غير منفذ.

## 15. معايير القبول

لا يعتبر ملف `InstallConsumer/CMakeLists.txt` محققاً لغرضه إلا بعد اجتياز جميع البنود المناسبة:

| المجال | معيار القبول |
|---|---|
| استقلال المشروع | يتكون كمشروع CMake منفصل دون `add_subdirectory` إلى المنتج. |
| اكتشاف الحزمة | يعثر على `GPlatformDependencyGraphConfig.cmake` من install prefix المحدد. |
| صحة الهدف | يتوفر `GPlatform::Level1::DependencyGraph` بوصفه هدفاً مستورداً. |
| استقلال Lifecycle | لا يحتاج إلى `GPlatformSubsystems`. |
| واجهة الرؤوس | يضمّن رأس DependencyGraph عاماً من التثبيت. |
| معيار اللغة | يترجم وفق C++20 من خلال خصائص الهدف. |
| الربط | يربط الهدف العام المستورد، لا مكتبة أو مساراً داخلياً. |
| عزل المسارات | لا يستخدم source-tree أو build-tree أو مسارات مطور ثابتة. |
| التبعيات | تنتقل كل التبعيات العامة من Config/Targets دون ترقيع المستهلك. |
| البناء | ينجح configure وbuild في مجلد مستهلك نظيف. |
| التشغيل | ينجح smoke test حقيقي إذا كانت بوابة التحقق تتطلب runtime validation. |
| الفشل | كل مرحلة فاشلة تنتج رمز خروج غير صفري وتشخيصاً محدداً. |
| النظافة | لا يترك مخرجات أو ملفات مولدة في شجرة المصدر. |
| قابلية النقل | لا يفرض مولداً أو منصة أو امتداد ملف تنفيذي بعينه. |

### بوابة القبول النهائية

النجاح الحقيقي ليس مجرد أن `find_package` وجد ملف Config، ولا أن executable تم إنشاؤه. النجاح هو أن مشروعاً خارجياً نظيفاً يستطيع اكتشاف الحزمة المثبتة، واستخدام هدفها العام ورؤوسها واعتمادياتها المعلنة، ثم ترجمة وربط وتشغيل مسار API فعلي دون معرفة أي تفصيل داخلي عن مستودع GPlatform.

## 16. العلاقة بالوثائق والمصادر المالكة

عند تغيير عقد الحزمة أو أسماء أهدافها، يجب مراجعة الوثائق والملفات المالكة ذات الصلة معاً، وأهمها:

- `Levels/Level_1_Foundation/DependencyGraph/CMakeLists.txt` — تعريف الواجهة العامة وتصدير حزمة DependencyGraph.
- `Levels/Level_1_Foundation/DependencyGraph/cmake/GPlatformDependencyGraphConfig.cmake.in` — اكتشاف التبعيات وتحميل أهداف الحزمة.
- `Levels/Level_1_Foundation/DependencyGraph/Subsystems/CMakeLists.txt` — بناء DependencyGraphCore وتصدير هدف التنفيذ.
- `Levels/Level_1_Foundation/DependencyGraph/Subsystems/cmake/InstallConsume.cmake` — تنسيق اختبار التثبيت والاستهلاك.
- `Levels/Level_1_Foundation/DependencyGraph/Subsystems/cmake/GPlatformSubsystemsConfig.cmake.in` — حزمة Lifecycle المستقلة، وليست بديلاً عن DependencyGraph.
- `Levels/Level_1_Foundation/DependencyGraph/Subsystems/README.md` — حدود ملكية المكتبتين وسياسة البناء والاختبارات.
- `Levels/TEST_OWNERSHIP.md` — ملكية الاختبارات وحدود مجموعاتها.

أي تغيير في target namespace أو package name أو export set أو include layout يجب أن ينعكس في المستهلك الخارجي والوثائق في التغيير نفسه، حتى لا تبقى الواجهة الموثقة منفصلة عن الواجهة المنشورة.

---

**المبدأ الحاكم:** هذا المستهلك هو اختبار استقلال الحزمة وصدق عقدها العام. يجب أن ينجح لأنه يستخدم ما تم تثبيته وتصديره فعلاً، لا لأنه يعرف كيف يصل إلى الشيفرة داخل مستودع GPlatform.
