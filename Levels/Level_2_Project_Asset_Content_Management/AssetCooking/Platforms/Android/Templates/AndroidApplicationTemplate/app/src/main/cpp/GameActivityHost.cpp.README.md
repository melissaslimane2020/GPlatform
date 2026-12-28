# GameActivityHost.cpp — المواصفة الهندسية المرجعية للمضيف الأصلي لألعاب Android

> **نوع الوثيقة:** مواصفة تصميم وعقد تشغيل وقبول للملف المستهدف. تصف هذه الوثيقة ما يجب أن يقدمه المضيف الأصلي في صورته الإنتاجية، ولا تجعل تفاصيل التنفيذ القائم أو حدوده الحالية معياراً دائماً. عند تعارض تنفيذ مع عقد أعلى موثق، تكون الأولوية للعقد المعتمد وتُعالج الفجوة باختبارات وتغيير صريح.

## 1. الهوية والمسؤولية

يمثل `GameActivityHost.cpp` نقطة الدخول الأصلية (Native Host Entry Point) لتطبيق اللعبة المُصدّر من GPlatform على Android. وهو طبقة التكييف التي تربط دورة حياة Android وواجهة GameActivity ونافذة العرض والإدخال والجدولة الزمنية والخدمات الأصلية بعقود Runtime في Level 6، ومحرك العرض في Level 5، ومزوّد الأصول في Level 2، وجسر الإعلانات والخصوصية عند وجوده، والصوت في Level 7.

يجب أن يكون الملف **مضيفاً ومنسقاً لا محركاً موازياً**: يستقبل أحداث النظام، يترجمها إلى عقود GPlatform، يملك موارد الربط اللازمة طوال عمرها، ويضمن ترتيب الإنشاء والإيقاف والتحرير. لا ينبغي أن يعيد تنفيذ منطق اللعبة أو إدارة المشاهد أو رسم العالم أو سياسات الإعلانات أو تخزين الأصول أو خوارزميات الصوت.

### النتيجة التي يجب أن يضمنها

- بدء جلسة اللعبة فقط بعد التحقق من واجهاتها واعتمادياتها الأساسية.
- ربط النافذة الأصلية بواجهة Renderer وفق جيل السطح الحالي.
- تمرير أحداث الإدخال والقياسات والأحداث غير المتزامنة عبر ABI معلن ومستقر.
- تشغيل إطار اللعبة وفق ساعة العرض التي يوفرها Android دون إنشاء حلقة أو خيط منافس.
- احترام حالات Start/Resume/Pause/Stop/Focus/Surface/Destroy.
- التوقف الآمن عند فقدان سطح العرض أو فشل مكوّن أساسي.
- إنهاء جميع الموارد قبل إغلاق المكتبات التي تحتوي على الدوال المستدعاة.
- إنتاج تشخيصات قابلة للربط والتحليل، من دون كشف أسرار أو إغراق السجل برسائل الإطار.

## 2. موقع الملف في المعمارية

المسار:
`Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Templates/AndroidApplicationTemplate/app/src/main/cpp/GameActivityHost.cpp`

الملف جزء من قالب Android الذي ينتجه/يجهزه مسار التصدير، ويُبنى داخل المكتبة الأصلية `gplatform_android_game` مع `GPlatformAndroidDiagnostics.cpp`. نقطة الدخول `android_main(android_app*)` هي مدخل GameActivity Native App Glue، واسم المكتبة يجب أن يتطابق مع `android.app.lib_name` في Manifest ومع هدف CMake ومع تحميل المكتبة في Activity.

حدود الملكية:

| المجال | المالك | مسؤولية المضيف |
|---|---|---|
| Activity وNative App Glue وLooper | Android / GameActivity | استقبال الأحداث وربط callbacks |
| آلة حالات دورة الحياة | Level 6 / `AndroidLifecycleState.hpp` | إرسال أحداث الانتقال والتحقق من قبولها |
| تنسيق الجلسة والنافذة والصوت | Level 6 / `AndroidHostCoordinator.hpp` | توفير adapters وتنفيذ ترتيب الاستدعاءات |
| عقد Runtime C ABI | Level 6 / `AndroidGameSessionApi.h` | التحقق من الإصدار والحجم والدوال قبل الاستخدام |
| Renderer | Level 5 | تحميل ABI وتوفير نافذة/إطار دون إعادة تنفيذ الرسم |
| أصول Android | Level 2 / `AndroidAssetProvider` | إنشاء AssetStore وتمرير واجهته ومسارات الحزمة |
| JNI للإعلانات وUMP | Level 6 / `AndroidAdsJniBridge.hpp` مع Java bridge | التهيئة والتمرير وجمع الأحداث والإغلاق |
| حماية أسرار الإعدادات | Configuration Platform | التهيئة والإغلاق وعدم تسريب الأسرار |
| الصوت | Level 7 | توصيل واجهة الصوت وإشعارات التركيز ودورة الحياة |
| التشخيص | `GPlatformAndroidDiagnostics.*` | تسجيل أحداث المضيف والتحولات والأخطاء |

لا يجوز للمضيف أن يصبح مالكاً بديلاً لهذه المجالات أو أن يضيف API خاصاً يكرر عقودها.

## 3. العقد العام ونقطة الدخول

يجب أن يظل الملف ترجمة تنفيذية خاصة بالقالب، لا واجهة عامة يستهلكها باقي المحرك. العقد الخارجي الأساسي هو رمز الدخول الذي يتطلبه GameActivity:

```cpp
extern "C" void android_main(android_app* app);
```

متطلبات نقطة الدخول:

1. التحقق من المؤشر `app` قبل أي dereference، والخروج دون أثر عند عدم صلاحيته.
2. استدعاء `app_dummy()` حيث تتطلبه آلية الربط الخاصة بـ Native App Glue.
3. تسمية خيط المضيف باسم ثابت يسهل تمييزه في Android Studio Profiler وSystem Trace.
4. إنشاء حالة مضيف واحدة ذات عمر يغطي حلقة الأحداث وكل callbacks المسجلة.
5. تثبيت `userData` و`onAppCmd` قبل السماح بوصول أحداث تعتمد عليهما.
6. إزالة callbacks و`userData` قبل إتلاف الحالة التي تشير إليها.
7. عدم رمي استثناء عبر حدود C أو JNI أو callbacks النظام؛ جميع نقاط العبور تتعامل مع الفشل صراحة.

يجب ألا يعرّف الملف نقطة دخول ثانية، أو ينشئ NativeActivity موازية، أو يستدعي `android_main` يدوياً.

## 4. نموذج الحالة وملكية الموارد

ينبغي أن تجمع حالة المضيف (Host State) كل ما يلزم لربط callbacks بالجلسة الحالية، مع ملكية صريحة لكل مورد. وتشمل منطقياً:

- `android_app*` ومرجع Choreographer المرتبط بخيط المضيف.
- منسق دورة الحياة `AndroidHostCoordinator`.
- مؤشرات ABI الخاصة بـ Runtime، ومقبض المكتبة، ومقبض كائن Runtime.
- مقبض مكتبة Renderer وكائن Renderer ودوال الإنشاء/الإتلاف/الربط/الفصل/التغيير/العرض.
- مقبض مكتبة Audio وكائن Audio ودوال دورة حياته وتركيزه.
- AssetStore ومعلومات توفر Runtime Manifest.
- جسر JNI للإعلانات، وحالة تهيئته.
- حالة جدولة الإطار، والطابع الزمني السابق، ومؤشرات تشخيص تمنع تكرار الرسائل.
- رقم جيل السطح ورقم الإطار، أو الوصول إليهما من المصدر الوحيد المالك لهما.

### قواعد الملكية

- كل `dlopen` ناجح يقابله `dlclose` واحد بعد تحرير كل كائن ودالة تابعة للمكتبة.
- كل كائن أنشأته دالة ABI له دالة destroy مطابقة تُستدعى مرة واحدة فقط.
- نافذة `ANativeWindow*` التي تصل إلى المضيف مستعارة؛ لا يحتفظ بها المضيف بعد انتهاء صلاحية الحدث. إذا احتاج Renderer إلى الاحتفاظ بها فعليه أخذ مرجع أصلي وإسقاطه وفق عقد Level 5.
- `AAssetManager*` وبيانات `android_app` وواجهات ABI الممررة إلى Runtime مستعارة، وصلاحيتها تنتهي عند تدمير المضيف/الجلسة وفق العقد.
- مراجع JNI العامة والمحلية تُدار وفق قواعد JNI؛ لا يحتفظ المضيف بـ `JNIEnv*` بين الاستدعاءات أو عبر الخيوط.
- لا يجوز نسخ كائنات تملك موارد أصلية أو نقلها بطريقة تترك callbacks بمؤشرات معلقة.
- يفضّل تمثيل مقابض المكتبات والكائنات بمالكي RAII أو حراس نطاق واضحين لتقليل مسارات التسرب عند فشل التهيئة الجزئية.

يجب أن تكون عملية التهيئة قابلة للفشل في أي مرحلة مع rollback عكسي وآمن؛ لا يجوز أن يفترض التنظيف أن كل الموارد قد أُنشئت.

## 5. تسلسل التهيئة

يجب أن تتبع التهيئة ترتيباً حتمياً قابلاً للتدقيق:

1. التحقق من `app` وإعداد اسم خيط المضيف.
2. إنشاء حالة المضيف وتحديد سياق correlation/session ID غير حساس إن توفر.
3. تهيئة مزود حماية أسرار الإعدادات من خلال واجهة Configuration الرسمية. عند الفشل يجب أن تفشل عمليات الأسرار مغلقة (fail closed)، ولا يجوز تخزين بديل غير آمن.
4. الحصول على Choreographer من خيط المضيف والتحقق من نجاحه قبل جدولة الإطارات.
5. تهيئة جسر JNI الاختياري باستخدام `JavaVM*` ومرجع Activity صالح. عدم وجود جسر الإعلانات في تصدير لا يستخدم AdMob ليس سبباً لإسقاط اللعبة.
6. إنشاء AssetStore من `AAssetManager*` عبر Level 2، والتحقق من إمكانية فتح Runtime Manifest المطلوب وغير الفارغ.
7. تحميل المكتبات الأصلية المطلوبة باستخدام أسماء artifacts المثبتة في Runtime Manifest/التصدير، لا أسماء تخمينية أو مسارات جهاز مطور.
8. حل رموز ABI المطلوبة، والتحقق من الإصدار والحجم والحد الأدنى من callbacks قبل إنشاء أي كائن.
9. إنشاء Renderer وAudio وفق سياسات الاعتماديات؛ يجب أن يكون التعامل مع غياب الصوت متوافقاً مع سياسة المنتج، بينما لا يجوز تقديم صورة نجاح إذا غاب Renderer أو Runtime الإلزامي.
10. إنشاء Runtime بتمرير `GpAndroidRuntimeHostV1` صحيح العمر، يحوي Asset API وAssetStore وManifest path وAds API الاختياري.
11. إنشاء adapters ثم `AndroidHostCoordinator` وربط callbacks.
12. ضبط مرشحات الإدخال ومحاور المؤشر المطلوبة وفق عقد الإدخال.
13. بدء معالجة أحداث Android؛ لا يبدأ الإطار قبل أن تسمح آلة الحالات بوجود جلسة نشطة وسطح صالح وRenderer مربوط.

يجب أن يفرق المضيف بين:
- **متطلب إلزامي:** فشل Runtime أو ABI أو Manifest أو Renderer أو Choreographer يمنع تقديم جلسة قابلة للعب.
- **تكامل اختياري:** غياب Ads bridge أو ميزة اختيارية معلنة لا يمنع التشغيل الأساسي.
- **تكامل قابل للتعطيل بسياسة:** Audio أو Vulkan validation أو أدوات Profiling بحسب إعداد التصدير والجهاز.

لا يجوز اعتبار مجرد نجاح `dlopen` دليلاً على توافق المكتبة.

## 6. التحقق من ABI والتحميل الديناميكي

يعتمد المضيف على عقود C versioned بدلاً من ربط غير مضبوط بين مكتبات مستقلة. يجب التحقق من:

- وجود الرمز الذي يعيد جدول API.
- أن `abi_version` يطابق الإصدار المطلوب.
- أن `struct_size` يغطي كل حقل سيُقرأ أو يستدعى.
- وجود كل callback إلزامي قبل استعماله.
- التعامل مع الحقول اللاحقة (tail extensions) على أنها اختيارية ما لم يرفع إصدار ABI العقد إلى إلزاميتها.
- عدم استدعاء مؤشر دالة null أو حقل خارج `struct_size`.
- رفض ABI غير متوافق برسالة تشخيص تتضمن اسم المكوّن والإصدار المتوقع والمرصود، دون طباعة بيانات حساسة.
- عدم تمرير بنى من C++ أو STL عبر حدود المكتبات؛ تبقى الحدود C ABI ذات أنواع ثابتة الحجم.

يجب أن تكون دوال `dlsym` محصورة في طبقة تحميل واحدة، مع تحويل الأنواع إلى function pointers مطابقة تماماً للتواقيع الرسمية. لا يجوز استخدام cast لتغطية اختلاف فعلي في التوقيع.

### توافق Runtime ABI

العقد المرجعي هو `GpAndroidRuntimeApiV1` و`GpAndroidRuntimeHostV1` في Level 6. يجب أن يظل المضيف متوافقاً مع سياسة `struct_size`، ويضمن أن المؤشرات التي يقدمها Runtime Host صالحة حتى `destroy()`. لا يحتفظ Runtime بمؤشرات مؤقتة إلى بيانات callback أو بنى stack إلا إذا نص العقد صراحة على ذلك.

### توافق Renderer ABI

يجب التحقق من إصدار Renderer وكل رموز الإنشاء والإتلاف وربط النافذة وفصلها وتغييرها وتقديم الإطار. يجب تمرير جيل السطح إلى واجهة الربط، وتجنب استدعاء Renderer بعد فصله أو بعد `dlclose`. عند اعتماد أكثر من backend، يجب أن يحدد Runtime Manifest الاختيار وقدراته، ويجب أن يكون fallback معلناً ومتحققاً منه لا اختياراً صامتاً.

## 7. Runtime Manifest والأصول

Runtime Manifest هو مصدر الحقيقة لهوية التصدير، والمشهد الابتدائي، وإصدار ABI، وBackend الرسومي، وABIs المستهدفة، والمكتبات الأصلية وبصماتها، والأصول والمستندات وShader Artifacts وبيانات التكامل.

يجب أن:

- يفتح المضيف المسار المنطقي المتفق عليه مع Asset Provider، مع احترام بادئة الحزمة التي يضيفها المزود.
- يرفض Manifest المفقود أو الفارغ أو غير القابل للقراءة قبل إنشاء Runtime.
- لا يعتبر اختبار الحجم وحده تحققاً كاملاً من Manifest؛ التحقق البنيوي والدلالي والبصمات مسؤولية طبقة التحقق/Runtime المحددة بالعقد.
- لا يبني مسارات من مدخلات غير موثوقة، ولا يسمح بالانتقال خارج جذر الأصول.
- لا يقرأ الحزمة كلها على خيط الإطار؛ التحميل الثقيل مسؤولية Runtime/Asset systems غير المتزامنة.
- لا يغلق AssetStore قبل تدمير Runtime وكل مستخدم محتمل له.
- يمرر واجهة الأصول ذات ABI الإصدار 1، مع الحفاظ على حدود read/seek/close الموثقة.

يجب أن يكون الفشل في فتح أصل أو قراءة Manifest قابلاً للتشخيص مع اسم المورد/رمزه عند عدم حساسيته، ورمز خطأ واضح، وألا يتحول إلى dereference أو crash.

## 8. دورة حياة Android

تُترجم أوامر GameActivity إلى أحداث آلة الحالات في Level 6، ويجب أن تكون التحولات متسقة حتى عند تكرار الأحداث أو وصولها بترتيب غير مثالي.

| أمر Android | الحدث/الإجراء المطلوب |
|---|---|
| `APP_CMD_START` | `LifecycleEvent::Start` |
| `APP_CMD_RESUME` | إعادة ضبط قياس dt، ثم Resume للجلسة والصوت وAds، ثم جدولة إطار إذا تحققت الشروط |
| `APP_CMD_PAUSE` | إيقاف الجدولة، Pause للجلسة والصوت، وإبلاغ Ads بالخلفية |
| `APP_CMD_STOP` | Stop lifecycle حسب عقد Level 6، وإيقاف foreground للخدمات التابعة |
| `APP_CMD_GAINED_FOCUS` | تحديث التركيز والصوت والسماح بإدخال اللعب |
| `APP_CMD_LOST_FOCUS` | سحب التركيز ومنع إدخال اللعب حسب آلة الحالات |
| `APP_CMD_INIT_WINDOW` | ربط النافذة مرة واحدة لجيل السطح الجديد، نشر القياسات، وطلب إطار |
| `APP_CMD_TERM_WINDOW` | إيقاف الإطارات وفصل Renderer عن جيل السطح الحالي |
| resize/content/config change | تحديث النافذة والقياسات دون إنشاء Renderer جديد بلا داعٍ |
| redraw needed | طلب إطار واحد وفق شروط الجدولة |
| low memory | إرسال تنبيه للأنظمة المالكة للذاكرة عند توفر العقد؛ لا ينفذ المضيف إفراغاً عشوائياً |
| destroy | انتقال نهائي، فصل السطح وإيقاف الخدمات وإغلاق الموارد |

### قواعد حاسمة

- لا تُقبل إدخالات اللعب إلا عندما تسمح آلة الحالات بذلك، ولا يكفي أن تكون Activity في foreground وحدها.
- لا يُقدّم إطار دون جلسة بدأت ونافذة صالحة وRenderer مربوط.
- تكرار `INIT_WINDOW` لا يؤدي إلى attach مزدوج.
- كل SurfaceCreated جديد يزيد generation؛ لا تقبل عمليات resize أو callbacks المتأخرة من generation سابق.
- بعد Destroy تصبح الحالة نهائية، وترفض أي انتقال أو callback جديد.
- Pause لا يعني بالضرورة تدمير السطح؛ يجب الفصل بين حالة Activity وحالة Surface.
- عند رفض انتقال، يسجل المضيف السبب ولا يحدّث حالة محلية تناقض الحالة الفعلية للمنسق.

## 9. حلقة الأحداث وجدولة الإطار

يجب أن تعتمد اللعبة على Looper الخاص بـ GameActivity و`AChoreographer`، لا على حلقة رسم مصطنعة أو خيط polling إضافي.

المتطلبات:

1. تستخدم حلقة المضيف `ALooper_pollOnce` لمعالجة مصادر Android، مع عدم حجب callbacks اللازمة لاستمرار الإطار.
2. يسجل callback إطار واحد فقط في أي وقت؛ يمنع علم `framePosted` تراكم callbacks.
3. عند دخول callback، يحرر علم الجدولة أولاً، ثم يتحقق من صلاحية التطبيق والحالة والسطح.
4. يحسب `deltaSeconds` من طوابع Choreographer monotonic؛ أول إطار بعد بدء/استئناف/إعادة إنشاء السطح يستخدم قيمة ابتدائية معقولة.
5. يرفض dt غير المحدود أو غير الموجب، ويحد الفواصل الطويلة بعد التعليق وفق سياسة Level 6 (الحد المرجعي للمنسق 0.25 ثانية).
6. يمرر الإطار إلى `AndroidHostCoordinator::OnFrame`، وهو المالك لترتيب تحديث Runtime ثم Renderer وإدارة frame index.
7. يعيد جدولة الإطار فقط بعد نجاح الإطار واستمرار شروط العرض.
8. عند فشل تقدم Runtime أو العرض، يوقف الجدولة أو يدخل حالة تعافٍ محددة؛ لا يستمر في استهلاك CPU ضمن حلقة فشل.
9. لا يستخدم `sleep` أو busy wait أو `while(true)` لتوقيت الإطارات.
10. لا يخلق المضيف Thread ثانياً لتحديث اللعبة أو العرض؛ العمل غير المتزامن يملكه النظام المختص.

يجب عدم مضاعفة ملكية frame index أو ads clock داخل المضيف إذا كان المنسق يملكها بالفعل. يجب أن يكون لكل قيمة زمنية/تسلسلية مصدر حقيقة واحد.

## 10. الإدخال: لوحة المفاتيح واللمس والمؤشر

يجب أن يترجم المضيف مخازن GameActivity إلى `GpAndroidInputEventV1` دون فقد معلومات Android اللازمة للألعاب.

### ترتيب الأحداث

- تبديل مخزن الإدخال باستخدام واجهة GameActivity المخصصة.
- التحقق من أعداد الأحداث وحدود السعة قبل الوصول إلى المصفوفات.
- جمع key وmotion في قائمة مؤقتة محدودة الحجم.
- ترتيب الأحداث زمنياً مع الحفاظ على الترتيب النسبي عند تساوي الطابع الزمني.
- تمرير كل حدث فقط إذا كان Runtime صالحاً والحالة تسمح بإدخال اللعب.
- مسح مخزني key وmotion دائماً، حتى أثناء pause أو فقد التركيز، لمنع إعادة تشغيل أحداث قديمة بعد الاستئناف.

### دقة البيانات

يجب الحفاظ على نوع الحدث، action الأصلي، source، device ID، key code، meta state، repeat count، flags، modifiers، edge flags، button state، action button، classification، precision، down time، event time، وعدد pointers. تحول أزمنة Android من milliseconds إلى nanoseconds مع حماية overflow.

بالنسبة للحركة متعددة اللمس:

- يقتصر عدد المؤشرات على `GPLATFORM_ANDROID_RUNTIME_MAX_POINTERS`.
- لا يقرأ المضيف pointer خارج العدد الفعلي أو السعة المتفق عليها.
- ينسخ ID وX/Y والضغط والحجم والمحاور القياسية ومصفوفة المحاور الكاملة وفق ABI.
- يفعّل المحاور التي يتطلبها العقد قبل استقبال أحداثها.
- لا يحتفظ بمؤشرات إلى بيانات GameActivity بعد انتهاء callback.

يجب أن يكون dispatch سريعاً ومحدوداً، وألا ينفذ تحميل موارد أو عمليات قرص أو JNI ثقيلة داخل مسار الإدخال.

## 11. النافذة والقياسات وتغيّر التكوين

يجب نشر `GpAndroidDisplayMetricsV1` إلى Runtime عند إنشاء السطح وبعد تغييرات الحجم/التكوين ذات الصلة. الحقول تشمل أبعاد البكسل، density DPI، orientation، rotation، refresh rate، وsurface generation.

- القياسات تصف الجيل الحالي فقط.
- القيم غير المتاحة تمثل بقيم موثقة (مثل صفر) ولا تُخمن.
- لا تستخدم كثافة الشاشة بدلاً من أبعاد البكسل.
- لا تفترض أن اتجاه الشاشة ثابت أو أن مساحة المحتوى تطابق أبعاد النافذة دائماً.
- تغيّر النافذة يمر عبر `OnWindowChanged` ويُرفض إذا كان السطح غير موجود أو Renderer غير مربوط.
- على Runtime تحديث viewport وinput coordinate mapping عند وصول القياسات.
- يجب تجنب إعادة إنشاء الجهاز الرسومي لمجرد تغير بسيط في Content Rect ما لم يتطلب backend ذلك.

## 12. الصوت والتركيز

المضيف يكيّف Level 7 عبر `IAndroidAudioHost`، ولا يدير Audio Engine داخلياً.

- بدء الصوت مرة واحدة عند بدء الجلسة وفق سياسة المنسق.
- Pause/Resume/Stop متسقة مع دورة الحياة.
- إرسال FocusGained/FocusLost إلى طبقة الصوت.
- عدم استدعاء دوال تحكم قد تحجب خيط الإطار.
- فشل الصوت الاختياري يجب أن ينتج حالة degraded واضحة وفق سياسة التصدير، لا أن يترك كائناً نصف مهيأ.
- تحرير كائن الصوت قبل إغلاق مكتبة الصوت.
- لا تُكتب تشخيصات أو أقفال أو تخصيصات في callbacks الصوتية ذات الزمن الحقيقي.

## 13. تكامل الإعلانات والخصوصية عبر JNI

يجب أن يظل تكامل AdMob/UMP اختيارياً ومحصوراً في جسر Level 6 والـ Java bridge المولد من التصدير.

- تهيئة JNI من Activity الصحيحة وبـ ClassLoader الخاص بها.
- لا تخزن `JNIEnv*` بين الخيوط؛ احصل عليه لكل استدعاء واربط/افصل الخيط عند الضرورة.
- نظف كل local/global references والاستثناءات قبل العودة.
- لا تستدعِ UI أو SDK من خيط غير مناسب؛ Java bridge هو المسؤول عن marshalling إلى Main Thread.
- تمرر طلبات foreground/background، وتحميل/عرض/إتلاف الوحدات، وPrivacy Options عبر ABI المعلن.
- تجمع الأحداث بعدد محدود في كل دورة لتجنب احتكار المضيف، وتحولها إلى `on_ad_event` فقط عندما يغطي `struct_size` الحقل وتكون الدالة موجودة.
- لا تخلط بين عدم وجود Ads bridge وبين فشل Runtime الأساسي.
- لا تمنح مكافأة من المضيف؛ التحقق ومنح المكافآت وسياسة التكرار مسؤولية Level 6 وخدمة اللعبة.
- لا يطبع المضيف معرفات إعلانية أو بيانات مستخدم أو محتوى consent حساساً.

يجب أن يضمن الإغلاق إبطال callbacks/requests قبل تحرير المراجع، وأن لا يستمر callback متأخر في الوصول إلى Activity أو Runtime بعد تدميرهما.

## 14. التهيئة الآمنة وحماية الأسرار

يجب أن يستخدم المضيف `ConfigurationAndroidSecretProtector` حصراً لتهيئة تكامل Keystore، مع اتباع قواعد JNI وإغلاق الخدمة عند نهاية المضيف.

- عند تعذر التهيئة لا ينشئ المضيف مفتاحاً نصياً أو ملفاً بديلاً غير محمي.
- لا يطبع قيمة سر أو token أو configuration secret في Logcat.
- يجب أن يكون Shutdown متوازناً حتى لو فشلت التهيئة جزئياً.
- يجب ألا يؤدي غياب تكامل الأسرار إلى فساد بقية التنظيف.
- لا يحتفظ بمرجع Activity أو VM بعد إغلاق الجسر.

## 15. التشخيص والتتبع

التشخيصات جزء من عقد التشغيل، لكنها control-plane فقط. يستخدم المضيف واجهة `GPlatform::Android::Diagnostics` مع Severity وSubsystem وEvent وDetail وCorrelation ID.

يجب أن تسجل الأحداث المهمة:
- بدء/استئناف/إيقاف Activity واكتساب/فقدان التركيز.
- إنشاء/تدمير/تغيير Surface مع generation.
- نجاح/فشل تحميل كل مكتبة والتحقق من ABI.
- Manifest مفقود أو غير صالح.
- فشل إنشاء Runtime أو Renderer أو Audio.
- رفض انتقال lifecycle.
- فشل تقدم الإطار/العرض مع سبب أو رمز خطأ.
- جاهزية Runtime وأول إطار مقدم لكل generation.
- فشل JNI/Ads عند كون الميزة مفعلة.
- بداية التنظيف ونهايته عند الحاجة.

يجب أن تكون الرسائل محدودة الطول، ثابتة البنية، قابلة للبحث، مع correlation ID وthread/event. لا تسجل رسالة لكل إطار في الوضع العادي؛ استخدم trace sections وعدادات/عينات profiling عند تفعيلها. يمنع استدعاء formatter الذي يستخدم mutex أو تخصيصات من audio/render real-time callbacks.

## 16. الأداء والذاكرة والتزامن

- لا تخصيص ديناميكي غير ضروري داخل frame callback أو مسار الإدخال.
- استخدم buffers محدودة الحجم تتطابق مع حدود Native App Glue وABI.
- تجنب نسخ بيانات motion أكثر من مرة دون حاجة.
- لا تنفذ عمليات ملفات متزامنة في خيط المضيف أثناء اللعب.
- يجب أن تكون callbacks متسلسلة أو محمية وفق عقد واضح؛ لا تفترض thread safety في Runtime أو Renderer دون نص.
- لا تحتفظ بنافذة أو pointer أو jobject بعد انتهاء صلاحيتها.
- لا تستدعِ `dlclose` بينما قد ينفذ callback دالة من المكتبة.
- يجب أن تكون عمليات JNI محدودة وغير متكررة لكل محور/مؤشر بلا داعٍ.
- أدوات profiling اختيارية compile-time، ولا تغير سلوك الإنتاج أو تضيف trace overhead عندما تكون معطلة.
- يجب أن تقاس frame time وinput latency وstartup time وmemory peaks على أجهزة فعلية، لا على المحاكي فقط.

## 17. سياسة الفشل والتعافي

كل عملية تهيئة أو callback لها نتيجة محددة. يجب التفريق بين الخطأ القابل للاسترداد والخطأ الذي يمنع التشغيل.

| الحالة | الاستجابة الصحيحة |
|---|---|
| `app == nullptr` | خروج آمن دون dereference |
| Choreographer غير متاح | منع جدولة الإطارات وإظهار فشل مضيف واضح |
| Runtime Manifest مفقود/فارغ | منع إنشاء جلسة Runtime |
| Runtime library/ABI غير صالح | رفض Runtime وعدم استدعاء رموز غير متوافقة |
| Renderer غير متاح | عدم ادعاء أن اللعبة تعرض إطاراً |
| Audio غير متاح | تطبيق سياسة الصوت الاختيارية/الإلزامية المعلنة |
| Ads bridge غير موجود | تعطيل التكامل الإعلاني فقط إن لم يكن مطلوباً |
| Surface destroyed | فصل Renderer وإيقاف الإطار حتى جيل جديد |
| Resize على سطح غير صالح | رفض التغيير دون dereference |
| إدخال أثناء pause/unfocused | إسقاطه مع تفريغ المخزن |
| Runtime advance/render failure | وقف الجدولة وتسجيل انتقال خطأ/تعافٍ واضح |
| JNI exception | مسح الاستثناء وتسجيل رمز/سياق غير حساس |
| فشل جزئي أثناء التهيئة | rollback عكسي ثم تنظيف آمن |
| Destroy متكرر/متأخر | idempotent cleanup ورفض callbacks اللاحقة |

لا يجوز ابتلاع الفشل ثم مواصلة تقديم إطار وهمي. كما لا يجوز تنفيذ retry غير محدود أو إعادة تحميل مكتبة في كل إطار.

## 18. تسلسل الإغلاق

يجب أن يكون الإغلاق معكوساً لترتيب التهيئة، مع مراعاة التبعيات الفعلية:

1. الانتقال إلى Destroy مرة واحدة عبر المنسق.
2. إيقاف جدولة الإطار ومنع قبول callbacks جديدة.
3. إزالة `onAppCmd` و`userData` قبل إتلاف حالة المضيف.
4. تدمير Runtime بينما AssetStore وواجهاته ومكتبات الاعتماديات لا تزال صالحة.
5. تدمير Renderer وAudio عبر destroy callbacks الخاصة بهما.
6. إيقاف Ads bridge وإبطال callbacks ثم تحرير JNI global references.
7. إتلاف AssetStore بعد أن يتوقف Runtime عن استخدامه.
8. إغلاق مكتبات Runtime وRenderer وAudio بعد تدمير كل كائناتها.
9. إغلاق Configuration secret protector.
10. تصفير المقابض والحالات لمنع double free أو use-after-free.

يجب أن يكون كل بند آمناً إذا لم تنجح المرحلة المقابلة في التهيئة. يجب عدم استدعاء destroy callback من مكتبة بعد `dlclose`، وعدم إتلاف Activity أو android_app من المضيف؛ ملكيتهما للنظام.

## 19. البناء والتبعيات

يُبنى الملف ضمن هدف `gplatform_android_game` في:
`app/src/main/cpp/CMakeLists.txt`

العقد المتوقع:
- C++20 مع تحذيرات `-Wall -Wextra -Wpedantic`.
- GameActivity من Prefab عبر `find_package(game-activity REQUIRED CONFIG)` واستخدام `game-activity::game-activity_static`؛ لا تخلطها بمصدر Native App Glue بديل.
- Configuration من الحزمة/الهدف الرسمي.
- Android system libraries اللازمة مثل `android` و`log`، ومكتبات النظام اللازمة للتحميل الديناميكي وفق NDK toolchain.
- رؤوس Level 2 وLevel 6 وLevel 7 وLevel 5 من أهداف البناء الرسمية، لا نسخ محلية منها.
- يجب أن تكون أسماء ملفات المكتبات وABI وManifest متوافقة مع مخرجات Exporter وGradle artifact verification.
- يجب أن يظل `android_main` في المكتبة التي يشير إليها Manifest، وأن يتطابق اسم `gplatform_android_game` في CMake وManifest.

إصدارات Android SDK/NDK/CMake وGameActivity وGradle لا تُخترع داخل هذا الملف؛ تُدار من Gradle والـ toolchain lock الرسميين. يجب احترام ABIs التي يعلنها التصدير ولا hardcode ABI إضافياً داخل المضيف.

## 20. الاختبارات المطلوبة

يجب ألا يعتمد قبول المضيف على نجاح الترجمة وحده. توزع الاختبارات على العقود التالية:

### 20.1 اختبارات ABI والتحميل
- جدول API null، إصدار غير مدعوم، `struct_size` أقصر من كل حقل مستخدم.
- رمز مفقود، callback إلزامي مفقود، ودوال اختيارية غائبة.
- مكتبة موجودة لكن create يفشل أو يعيد handle غير متسق.
- ترتيب create/destroy وdlopen/dlclose وعدم تكرار الإتلاف.

### 20.2 اختبارات دورة الحياة
- Surface قبل Start وبعده، Resume/Pause متكرر، Stop ثم Start، Focus transitions.
- INIT_WINDOW مكرر، TERM_WINDOW دون جلسة، إعادة إنشاء سطح بجيل جديد.
- Destroy أثناء جلسة نشطة، Destroy بعد فشل تهيئة جزئية، callback متأخر بعد الإغلاق.
- عدم attach مرتين وعدم render بعد detach.

### 20.3 اختبارات الإطار
- عدم جدولة أكثر من callback واحد.
- dt أولي، dt غير موجب/غير finite، dt طويل بعد pause.
- فشل Runtime advance وفشل Renderer present وإيقاف الجدولة.
- عدم إنشاء loop أو thread ثانٍ.

### 20.4 اختبارات الإدخال
- key وmotion منفصلان ومختلطان بترتيب زمني.
- تساوي timestamps والحفاظ على الترتيب.
- الحد الأعلى لعدد pointers ومحاور الإدخال.
- overflow في تحويل الزمن.
- إدخال أثناء فقد التركيز أو pause وتأكيد تفريغ الطوابير وعدم replay.

### 20.5 اختبارات Android/JNI فعلية
- تدوير الجهاز، قفل الشاشة، العودة من الخلفية، تبديل التطبيقات، إغلاق Activity.
- فقد/إعادة إنشاء Surface، تغيير الدقة والكثافة، أجهزة بمعدلات تحديث مختلفة.
- أجهزة arm64-v8a وx86_64 حيث يدعمها التصدير.
- وجود/غياب Ads bridge، UMP privacy flow، وعدم تسريب JNI references.
- التحقق من Logcat وPerfetto/Android Studio Profiler وNative crash symbolication.

### 20.6 اختبارات Level 6 ذات الصلة
يجب ربط اختبار المضيف باختبارات:
- `AndroidHostCoordinatorTests.cpp`
- `AndroidLifecycleStateTests.cpp`
- `AndroidAssetApiAdapterTests.cpp`
- `AndroidAdsSessionTests.cpp`

كما يجب أن تظل اختبارات Android في Level 2 مثل `test_android_diagnostics.py` و`test_android_admob_bridge_contract.py` متوافقة مع السلوك الموثق. الاختبارات النصية الثابتة مفيدة لحراسة العقد، لكنها لا تحل محل ترجمة NDK واختبارات الجهاز الفعلية.

## 21. معايير القبول النهائية

يُقبل `GameActivityHost.cpp` عندما تتحقق جميع النقاط الآتية:

- [ ] نقطة دخول واحدة مطابقة لعقد GameActivity.
- [ ] ملكية واضحة لكل مورد ومؤشر ومرجع JNI.
- [ ] ABI version/size/function validation قبل كل استدعاء خارجي.
- [ ] التحقق من Manifest والأصول قبل بدء Runtime.
- [ ] دورة حياة كاملة متوافقة مع `AndroidHostCoordinator` و`LifecycleState`.
- [ ] Surface generation يمنع callbacks والعمليات القديمة.
- [ ] Choreographer هو منظم الإطار الوحيد ولا توجد حلقة رسم موازية.
- [ ] dt صالح ومحدود بعد التوقف/التعليق.
- [ ] إدخال key/motion كامل، مرتب، bounded، ويفرغ المخازن دائماً.
- [ ] قياسات الشاشة صحيحة ومؤرخة بجيل السطح.
- [ ] الصوت والإعلانات وKeystore تكاملات عبر واجهات مالكيها.
- [ ] التشخيصات قابلة للربط ولا تعمل في المسارات الزمنية الحقيقية.
- [ ] فشل التهيئة الجزئية والإغلاق لا يسبب تسرباً أو double destroy أو use-after-free.
- [ ] لا يستمر العرض بعد فشل أساسي ولا يعلن الجاهزية دون دليل من Runtime.
- [ ] البناء يستخدم GameActivity وNDK والعقود المقفلة رسمياً.
- [ ] اختبارات الوحدة والعقد والتكامل والجهاز الحقيقي تغطي الحالات الطبيعية والحدية والفشل.
- [ ] لا يعتمد التطبيق المُصدّر على شجرة مصدر GPlatform أو مسارات المطور بعد التوزيع.

## 22. المراجع الداخلية ذات الصلة

هذه الملفات هي العقود المرجعية التي ينبغي أن تبقى متوافقة مع هذا المضيف:

- `Levels/Level_6_Game_Runtime_and_Execution/AndroidGameRuntime/include/GPlatform/Runtime/Android/AndroidHostCoordinator.hpp`
- `Levels/Level_6_Game_Runtime_and_Execution/AndroidGameRuntime/include/GPlatform/Runtime/Android/AndroidLifecycleState.hpp`
- `Levels/Level_6_Game_Runtime_and_Execution/AndroidGameRuntime/include/GPlatform/Runtime/Android/AndroidGameSessionApi.h`
- `Levels/Level_6_Game_Runtime_and_Execution/AndroidGameRuntime/include/GPlatform/Runtime/Android/AndroidAdsJniBridge.hpp`
- `Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/native/AndroidAssetProvider.cpp`
- `Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/schema/gplatform-android-runtime-manifest.v1.schema.json`
- `Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Templates/AndroidApplicationTemplate/app/src/main/cpp/GPlatformAndroidDiagnostics.hpp`
- `Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Templates/AndroidApplicationTemplate/app/src/main/cpp/GPlatformAndroidDiagnostics.cpp`
- `Levels/Level_5_Rendering_and_3D_Engine/VulkanBackend/AndroidGraphicsBackendC.cpp`
- `Levels/Level_5_Rendering_and_3D_Engine/OpenGLESBackend/CMakeLists.txt`
- `Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/CMakeLists.txt`
- `Levels/DOMAIN_OWNERSHIP_AND_RUNTIME_CONTRACTS.md`

### المبدأ الحاكم

**GameActivityHost هو حدّ الثقة والتنسيق بين Android والأنظمة الأصلية في GPlatform.** يجب أن يكون صغير المسؤولية، صريح العقود، صارماً في التحقق، حتمياً في دورة الحياة، قليل الكلفة في مسار الإطار، وآمناً في الفشل والإغلاق. نجاحه لا يعني أن Activity ظهرت فقط؛ بل يعني أن جلسة Runtime موثقة قد بدأت، وأن Renderer مرتبط بسطح صالح، وأن الإدخال والأحداث والموارد تمر عبر واجهات متوافقة، وأن كل ذلك يمكن إيقافه وتحريره دون تسرب أو فساد أو اعتماد خفي.
