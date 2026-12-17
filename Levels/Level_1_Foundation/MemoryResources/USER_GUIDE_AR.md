# دليل نظام الذاكرة والموارد في GPlatform
## Engine Memory — الدليل التعليمي والتقني

**المسار:** `Levels/Level_1_Foundation/MemoryResources/`  
**المكتبة:** `EngineMemory`  
**اسم CMake المستعار:** `EngineMemory::EngineMemory`  
**لغة التنفيذ:** C++20  
**حالة هذا الدليل:** يشرح التنفيذ الموجود في المستودع على الفرع `main`، ويميّز بين الوظائف الموجودة حالياً والأنظمة التي لا ينبغي افتراض وجودها.

---

## 1. ما هو نظام Engine Memory؟

نظام Engine Memory هو طبقة البنية التحتية المسؤولة عن تنظيم تخصيص الذاكرة وإعادتها ومراقبتها داخل محرك GPlatform. بدلاً من أن تعتمد أجزاء المحرك مباشرة على `new` و`delete` في كل مكان، يوفّر النظام مجموعة من واجهات ومديري الذاكرة التي تسمح بتحديد طريقة التخصيص، ومراقبة الاستهلاك، ووضع حدود للميزانيات، وإدارة كتل مؤقتة، وتتبع بعض أخطاء الذاكرة، وإدارة موارد ذات معرّفات آمنة نسبياً.

النظام ليس جامع قمامة (Garbage Collector)، ولا نظام تخزين دائم للموارد، ولا محمّل ملفات غير متزامن. وظيفته الحالية أضيق وأكثر تحديداً: **تخصيص الذاكرة وإدارتها ومراقبتها، مع سجل موارد typed registry بسيط**.

### لماذا يحتاج المحرك إلى هذه الطبقة؟

تحتاج أنظمة المحرك المختلفة إلى أنماط ذاكرة مختلفة:

- نظام المشاهد قد ينشئ ويحذف عدداً كبيراً من الكائنات.
- نظام الفيزياء يحتاج إلى تخصيصات متكررة وسريعة لبيانات مؤقتة.
- نظام الرسوميات يحتفظ ببيانات CPU مرتبطة بموارد GPU.
- نظام الصوت يحتفظ بمخازن مؤقتة وأصوات محمّلة.
- نظام الموارد يحتاج إلى وسيلة للإشارة إلى كائن دون الاعتماد على عنوانه الخام وحده.
- أدوات التشخيص تحتاج إلى معرفة حجم الذاكرة الحية والذروة والتخصيصات التي لم تُحرر.

لا يوجد مخصص واحد هو الأفضل لكل هذه الاستخدامات. لذلك يجمع Engine Memory بين عدة أدوات، ويتيح للمكونات اختيار الأداة المناسبة.

---

## 2. موقع النظام داخل المستودع

يتكون النظام من مكتبة مستقلة في البناء، مع الاحتفاظ بالتنفيذ وبعض الواجهات القديمة في مسارات Engine الحالية.

### الملفات الأساسية

| المسار | المسؤولية |
|---|---|
| `Levels/Level_1_Foundation/MemoryResources/CMakeLists.txt` | إنشاء المكتبة الثابتة وإعداد التثبيت وحزمة CMake |
| `Levels/Level_1_Foundation/MemoryResources/README.md` | مقدمة مختصرة عن المكتبة |
| `Levels/Level_1_Foundation/MemoryResources/ARCHITECTURE.md` | اتجاه الاعتماد المعماري |
| `Levels/Level_1_Foundation/MemoryResources/ARCHITECTURE_FILE_MAP.md` | خريطة الملفات والطبقات |
| `Levels/Level_1_Foundation/MemoryResources/include/Levels/Level_1_Foundation/MemoryResources/MemoryTypes.hpp` | الأنواع المشتركة وأحجام الذاكرة والأجيال |
| `Levels/Level_1_Foundation/MemoryResources/include/Levels/Level_1_Foundation/MemoryResources/MemoryConfig.hpp` | إعدادات الذاكرة الافتراضية |
| `Levels/Level_1_Foundation/MemoryResources/include/Levels/Level_1_Foundation/MemoryResources/MemoryErrors.hpp` | أصناف أخطاء الذاكرة |
| `Levels/Level_1_Foundation/MemoryResources/include/Levels/Level_1_Foundation/MemoryResources/Memory.hpp` | الرأس الجامع للواجهات |
| `Levels/Level_1_Foundation/MemoryResources/include/Levels/Level_1_Foundation/MemoryResources/Arena/StackArena.hpp` | مخصص Stack Arena مع marker/rewind |
| `Levels/Level_1_Foundation/MemoryResources/include/Levels/Level_1_Foundation/MemoryResources/Arena/ArenaScope.hpp` | استرجاع تلقائي لموضع Arena عند نهاية النطاق |
| `Levels/Level_1_Foundation/MemoryResources/include/Levels/Level_1_Foundation/MemoryResources/Arena/FrameArena.hpp` | Arena ذات دورة حياة مرتبطة بإطار المحرك |
| `Levels/Level_1_Foundation/MemoryResources/include/Levels/Level_1_Foundation/MemoryResources/Arena/DoubleBufferedArena.hpp` | التناوب بين منطقتي ذاكرة للإطارات |
| `Levels/Level_1_Foundation/MemoryResources/include/Levels/Level_1_Foundation/MemoryResources/Arena/ThreadLocalArena.hpp` | Arena مقيدة بخيط الإنشاء ومناسبة لنسخة لكل worker |
| `Levels/Level_1_Foundation/MemoryResources/include/Levels/Level_1_Foundation/MemoryResources/Ownership/ResourceRef.hpp` | مراجع قوية وضعيفة وleases لإدارة عمر الموارد |
| `Levels/Level_1_Foundation/MemoryResources/include/Levels/Level_1_Foundation/MemoryResources/Ownership/ResourceHandle.hpp` | معرّف مورد typed مع generation |
| `Levels/Level_1_Foundation/MemoryResources/include/Levels/Level_1_Foundation/MemoryResources/Resources/ResourceManager.hpp` | سجل موارد typed وإدارة عمرها |
| `Levels/Level_1_Foundation/MemoryResources/include/Levels/Level_1_Foundation/MemoryResources/Allocator.hpp` | واجهة المخصصات وتطبيقاتها |
| `Levels/Level_1_Foundation/MemoryResources/src/Memory/Allocator.cpp` | تنفيذ المخصصات |
| `Levels/Level_1_Foundation/MemoryResources/include/Levels/Level_1_Foundation/MemoryResources/MemoryManager.hpp` | مدير الذاكرة والميزانيات والفئات والمسابح |
| `Levels/Level_1_Foundation/MemoryResources/src/Memory/MemoryManager.cpp` | تنفيذ مدير الذاكرة |
| `Levels/Level_1_Foundation/MemoryResources/include/Levels/Level_1_Foundation/MemoryResources/LinearArena.hpp` | واجهة Linear Arena الحالية |
| `Levels/Level_1_Foundation/MemoryResources/src/Memory/LinearArena.cpp` | تنفيذ Linear Arena |
| `Levels/Level_1_Foundation/MemoryResources/Tests/Unit/MemoryModuleTests.cpp` | اختبار أولي للمخصصات وStackArena وسجل الموارد |

> ملاحظة حول تنظيم المسارات: ملفات الواجهات الجديدة موجودة تحت `Levels/Level_1_Foundation/MemoryResources/include`، بينما بعض الواجهات الأقدم التي تعتمد عليها المكتبة ما زالت في `Engine/include`. هذا الفصل جزء من الوضع الحالي للمستودع، ولا يعني أن جميع الملفات قد نُقلت إلى شجرة موحدة.

---

## 3. طبقات النظام وعلاقات الاعتماد

يمكن فهم النظام من الأسفل إلى الأعلى:

1. **المخصص الأساسي:** يحصل على كتلة ذاكرة فعلية من النظام.
2. **مخصصات السياسات:** تضيف التتبع أو الميزانية أو الحوكمة أو فحص الحواجز.
3. **مدير الذاكرة:** ينسق الاستخدام العام والفئات والمسابح.
4. **Arena:** توفر تخصيصاً سريعاً لمجموعة بيانات ذات عمر متقارب.
5. **ملكية الموارد:** توفر handles typed وتتحقق من صلاحيتها.
6. **التكامل مع المحرك:** يربط المكتبة بهدف Engine في CMake.

اتجاه الاعتماد المقصود هو أن تعتمد أنظمة المحرك على Engine Memory، وألا تعتمد مكتبة Engine Memory على Renderer أو Physics أو ECS أو Audio أو Editor. هذا يمنع تحول طبقة الذاكرة إلى طبقة مرتبطة بنظام فرعي بعينه.

---

## 4. الأنواع والإعدادات والأخطاء المشتركة

### 4.1 MemoryTypes.hpp

يعرّف الأنواع الأساسية:

- `MemorySize`: يمثل حجم الذاكرة باستخدام `std::size_t`.
- `MemoryAlignment`: يمثل متطلبات المحاذاة.
- `ResourceGeneration`: رقم جيل المورد، وهو عدد صحيح 32-bit.
- `InvalidResourceGeneration`: قيمة الجيل غير الصالحة، وهي صفر.
- `MemoryRegion`: مؤشر إلى بداية منطقة ذاكرة وحجمها.
- `MemoryUsage`: الاستهلاك الحالي والذروة والحد.

وجود أنواع مشتركة يقلل اختلاف التمثيل بين واجهات النظام.

### 4.2 MemoryConfig.hpp

تتضمن الإعدادات الافتراضية الحالية:

- ميزانية عامة افتراضية مقدارها 256 MiB.
- حجم Arena افتراضي مقداره 4 MiB.
- حد أقصى افتراضي لعدد الموارد مقداره (2^{20}).
- خيار جمع آثار التخصيص.
- خيار التحقق عند تحرير الذاكرة.

هذه القيم هي إعدادات معرفة في بنية الإعدادات؛ لا يعني وجود الحقول أن جميعها موصولة حالياً بكل مكون. يجب التحقق من موضع استهلاك كل خيار قبل اعتباره سياسة مفعّلة في وقت التشغيل.

### 4.3 MemoryErrors.hpp

توجد أصناف أخطاء متخصصة:

- `MemoryError`: الخطأ الأساسي.
- `AllocationError`: فشل أو تعذر تخصيص الذاكرة.
- `MemoryBudgetExceeded`: تجاوز ميزانية الذاكرة.
- `InvalidResourceHandle`: handle غير صالح أو قديم أو من نوع غير مطابق.

تساعد هذه الأصناف على التمييز بين فشل الذاكرة ومشكلات هوية الموارد.

---

## 5. المخصصات Allocators

المخصص هو كائن مسؤول عن الحصول على كتلة ذاكرة وإعادتها. الواجهة الأساسية هي `IAllocator`، وتوفر عمليتين:

- `allocate(bytes, alignment)`: طلب عدد من البايتات مع محاذاة محددة.
- `deallocate(pointer, bytes, alignment)`: إعادة الكتلة.

المحاذاة يجب أن تكون قوة للعدد 2 في التطبيقات التي تتحقق من ذلك. لا يجوز تمرير مؤشر إلى مخصص غير المخصص الذي أنشأه، ولا يجوز تحرير المؤشر مرتين.

### 5.1 HeapAllocator

هو المخصص الأساسي الذي يستخدم تخصيص C++ بمحاذاة صريحة عبر `operator new` و`operator delete`.

مسؤولياته:
- رفض الحجم الصفري والمحاذاة غير الصالحة.
- رفع المحاذاة إلى الحد المناسب لـ `std::max_align_t).
- محاولة التخصيص وإرجاع `nullptr` عند الفشل وفق التنفيذ الحالي.
- استخدام المحاذاة المطابقة عند التحرير.

استخدمه عندما تحتاج إلى تخصيص مستقل العمر ولا يناسبك تخصيص Arena أو Pool.

### 5.2 TrackingAllocator

يلتف حول مخصص آخر يسمى upstream allocator، ويسجل كل كتلة حية في خريطة داخلية.

المعلومات التي يحتفظ بها:
- عنوان الكتلة.
- حجمها.
- محاذاتها.
- عدد التخصيصات الحية.
- عدد البايتات الحية.
- أعلى استهلاك وصل إليه.

تتيح الدالة `leaks()` الحصول على التخصيصات التي ما زالت مسجلة عند لحظة الاستعلام. هذا سجل للتخصيصات الحية، وليس بالضرورة تقريراً كاملاً عن سبب التسرب أو stack trace لكل تخصيص.

عند تدمير TrackingAllocator، يقوم التنفيذ الحالي بإعادة الكتل التي لا تزال مسجلة إلى المخصص الأساسي. لذلك يجب أن يكون المخصص الأساسي صالحاً وأطول عمراً من TrackingAllocator.

### 5.3 BudgetAllocator

يضع سقفاً بالبايتات على التخصيصات التي تمر من خلاله.

آلية العمل:
1. يتحقق من صحة الحجم والمحاذاة.
2. يحجز الحجم المطلوب من الميزانية تحت قفل.
3. يطلب الذاكرة من المخصص الأساسي خارج القفل.
4. يسجل المؤشر والحجم والمحاذاة.
5. يحول الحجز المؤقت إلى استهلاك حي.
6. عند التحرير، يزيل السجل ويعيد الذاكرة إلى المخصص الأساسي.

الحجز المؤقت مهم عند وجود عدة خيوط؛ فهو يمنع عدة طلبات متزامنة من تجاوز الحد قبل أن ينتهي كل طلب من التخصيص.

الاستعلامات المتاحة تشمل:
- `limit()`
- `live_bytes()`
- `peak_bytes()`
- `live_allocations()`
- `set_limit()`

لا يمكن تخفيض الحد إلى قيمة أدنى من الاستهلاك الحالي أو الحجوزات الجارية.

### 5.4 GovernedAllocator

يربط التخصيص بنظام `EngineResourceGovernor` الموجود في المحرك.

عند التخصيص:
1. يطلب حجزاً لفئة محددة من الـ governor.
2. إذا رفض الـ governor الحجز، يفشل التخصيص.
3. إذا قُبل الحجز، يطلب الذاكرة من المخصص الأساسي.
4. يحتفظ بسجل يربط المؤشر بالحجز.
5. عند التحرير يعيد الذاكرة ويحرر الحجز.

يستخدم هذا المخصص عندما تريد إخضاع نوع معين من الذاكرة لميزانية فئة، بدلاً من الاكتفاء بميزانية عامة.

**قيد عمر مهم:** يحتفظ المخصص بمراجع إلى المخصص الأساسي والـ governor؛ لذلك يجب أن يظلا موجودين طوال عمره وطوال وجود التخصيصات التي يديرها.

### 5.5 GuardedAllocator

مخصص تشخيصي يضيف مناطق حراسة حول البيانات، ويحتفظ بالكتل المحررة في quarantine لفترة محدودة.

يضيف التنفيذ الحالي:
- منطقة حراسة قبل الكتلة.
- منطقة حراسة بعدها.
- نمطاً معروفاً يكتب داخل البيانات بعد تحريرها.
- سجلاً للكتل الحية والمحررة.
- قائمة quarantine محدودة بالحجم.
- عدادات لمخالفات الذاكرة.

أنواع المخالفات تشمل:
- `BufferUnderflow`: كتابة قبل بداية المنطقة.
- `BufferOverflow`: كتابة بعد نهاية المنطقة.
- `UseAfterFree`: تعديل بيانات كتلة بعد تحريرها وأثناء بقائها في quarantine.
- `DoubleFree`: محاولة تحرير الكتلة مرة ثانية أثناء الاحتفاظ بسجلها.
- `InvalidFree`: مؤشر غير معروف للمخصص.

الدوال المهمة:
- `validate()`: فحص الحواجز والكتل الموجودة في quarantine.
- `stats()`: قراءة الإحصاءات.
- `set_quarantine_limit()`: تغيير حد quarantine.
- `drain_quarantine()`: تحرير الكتل المحتجزة.

هذا نظام كشف تشخيصي وليس عزلاً أمنياً كاملاً للذاكرة. كما أن بعض أخطاء الكتابة لا يمكن اكتشافها بعد أن تكون الكتلة قد خرجت من quarantine وأعيدت إلى النظام.

### 5.6 PoolAllocator

يحجز كتلة كبيرة واحدة ويقسمها إلى عدد ثابت من الكتل المتساوية.

النتيجة:
- تخصيص سريع من قائمة الكتل الحرة.
- عدم الحاجة إلى طلب تخصيص مستقل من النظام لكل عنصر.
- سعة ثابتة يمكن توقعها.
- إمكانية معرفة عدد الكتل المتاحة.

قيوده الحالية:
- حجم الكتل ثابت بعد الإنشاء.
- لا يناسب تخصيصات أكبر من حجم الكتلة.
- المحاذاة المدعومة محدودة بمحاذاة التخزين الأساسي.
- لا ينمو تلقائياً عندما تنفد الكتل.
- لا ينبغي تحرير مؤشر لم يصدر عن هذا الـ pool.

---

## 6. MemoryManager: نقطة الإدارة المركزية

يضم `MemoryManager` مجموعة من الأدوات في كائن واحد:

- `HeapAllocator` كمخصص أساسي.
- `EngineResourceGovernor` للميزانيات.
- `GovernedAllocator` للتخصيص العام المحكوم.
- `TrackingAllocator` لتسجيل التخصيصات.
- مجموعة من `PoolAllocator` المسماة.
- سجل للتخصيصات المصنفة حسب الفئة.

### 6.1 التخصيص العام

الدالة:

```cpp
void* allocate(std::size_t bytes,
               std::size_t alignment = alignof(std::max_align_t));
```

تمر عبر TrackingAllocator، ثم GovernedAllocator، ثم HeapAllocator. وبهذا تجمع بين:
- تخصيص فعلي.
- حجز من governor للفئة العامة.
- تسجيل التخصيص الحي.

### 6.2 التخصيص حسب الفئة

الدالة:

```cpp
void* allocate(std::string_view category,
               std::size_t bytes,
               std::size_t alignment = alignof(std::max_align_t));
```

تطلب حجزاً من governor باسم الفئة، ثم تخصص الذاكرة من heap وتسجل الحجز مع المؤشر.

يسمح ذلك بفصل استهلاك الفئات، مثل بيانات نظام فرعي أو نوع من الموارد، بشرط أن يحدد المستدعي أسماء الفئات ويضبط حدودها.

### 6.3 التحرير

تستقبل `deallocate(pointer)` المؤشر. يبحث المدير أولاً في سجل التخصيصات المصنفة؛ إذا وجده يعيد الذاكرة ويحرر الحجز. وإلا يمرره إلى TrackingAllocator للتعامل مع التخصيص العام.

لذلك يجب أن تكون عملية التحرير من خلال المدير الذي أنشأ التخصيص، وألا تستخدم `delete` مباشرة على المؤشر.

### 6.4 الميزانيات والإحصاءات

عند تغيير الحد العام عبر `set_global_limit()` تتم مزامنة حد فئة `general` أيضاً؛ وإلا فقد يرتفع الحد العام بينما يبقى المسار الافتراضي مقيداً بالحد القديم.

الواجهات الحالية تتضمن:
- ضبط الحد العام.
- ضبط حد فئة معينة.
- أخذ snapshot من governor.
- عدد التخصيصات الحية.
- عدد البايتات الحية.
- ذروة الاستهلاك.
- قائمة التخصيصات المسجلة في `leaks()`.

هذه البيانات مفيدة للمراقبة والتحليل، لكنها لا تعوض نظام telemetry تاريخياً أو profiler كامل مع stack traces.

### 6.5 المسابح المسماة

`create_pool(name, block_size, blocks)` ينشئ pool باسم معين، ويحجز ميزانيته قبل إنشاء التخزين.

بعد الإنشاء يمكن:
- الحصول على pool بالاسم.
- تخصيص كتلة منه.
- إعادة الكتلة إليه.

يجب الاحتفاظ باسم pool الصحيح عند التحرير. كما أن المؤشر العائد من pool ليس تخصيصاً عاماً؛ لا تمرره إلى `MemoryManager::deallocate` بدلاً من `deallocate_to_pool`.

---

## 7. Arena: تخصيص الذاكرة المؤقتة

Arena مناسبة عندما تنشئ مجموعة من البيانات التي تنتهي صلاحيتها في وقت متقارب. بدلاً من تحرير كل كائن على حدة، تحرك مؤشراً داخل كتلة محجوزة، ثم تعيد المؤشر إلى نقطة سابقة أو تصفره.

### 7.1 LinearArena

تحتفظ بكتلة ذاكرة واحدة ومؤشر offset. كل طلب يحسب عنواناً بمحاذاة مناسبة ثم يتقدم المؤشر.

الواجهات الحالية:
- `allocate(bytes, alignment)`
- `create<T>(...)` لإنشاء كائن في الذاكرة المحجوزة باستخدام placement new.
- `reset()`
- `capacity()`
- `used()`
- `remaining()`

**تنبيه مهم:** إعادة ضبط Arena لا تعني تلقائياً استدعاء destructors لكل الكائنات المنشأة عبر `create<T>`. إذا كان للكائن destructor مهم، يجب على المستدعي إدارة عمره قبل إعادة استخدام الذاكرة.

### 7.2 StackArena

تقدم StackArena مفهوماً مشابهاً مع إمكانية وضع علامة على موضع التخصيص والعودة إليها لاحقاً.

الواجهات:
- `allocate(bytes, alignment)`
- `mark()`: حفظ offset الحالي.
- `rewind(marker)`: الرجوع إلى marker صالح لا يتجاوز الموضع الحالي.
- `reset()`: العودة إلى بداية التخزين.
- `used()` و`capacity()`.

كل عملية داخلية تستخدم mutex لحماية تعديل المؤشر. لكن هذا لا يجعل استخدام المؤشرات التي تم إبطالها بواسطة rewind آمناً بين الخيوط. يجب ألا يعيد خيط استخدام المنطقة بينما لا يزال خيط آخر يقرأ بياناتها.

### 7.3 ArenaScope

كائن RAII يحفظ marker عند إنشائه ويعيد Arena إلى هذا الموضع عند تدميره.

مثال:

```cpp
Engine::StackArena scratch(4096);

{
    Engine::ArenaScope scope(scratch);
    void* temporary = scratch.allocate(256, 16);
    // استخدم temporary داخل هذا النطاق فقط.
} // يعاد offset تلقائياً إلى العلامة السابقة.
```

يمكن استدعاء `release()` لمنع الاسترجاع التلقائي. هذا لا يحرر كتلة التخزين نفسها؛ بل يوقف فقط سلوك rewind الذي ينفذه destructor.

### 7.3 FrameArena

`FrameArena` تغلف LinearArena وتربط إعادة استخدام الذاكرة بحد إطار جديد:
- `allocate()` و`create()` يخصصان من الإطار الحالي.
- `begin_frame()` يصفر المؤشر ويزيد رقم الإطار.
- `frame_index()` يعرض رقم الإطار الحالي.
- `used()` و`capacity()` يعرضان الاستهلاك والسعة.

لا تستدعِ `begin_frame()` قبل انتهاء جميع عمليات CPU التي تستخدم المؤشرات القديمة. كما أن الكائنات المنشأة عبر `create<T>` لا تُدمّر تلقائياً عند بدء الإطار الجديد.

### 7.4 DoubleBufferedArena

تحتفظ بمنطقتين مستقلتين وتبدل المنطقة النشطة عند `begin_frame()`، ثم تعيد ضبط المنطقة التي ستعاد استخدامها. هذا مفيد عندما يحتاج الإطار الحالي إلى مساحة مختلفة عن الإطار السابق.

هذه الطبقة لا تنشئ GPU fence ولا تتحقق من انتهاء عمل GPU. على المستدعي التأكد من أن المنطقة التي ستعاد تهيئتها لم تعد مستخدمة من GPU أو من أي خيط آخر. يوفر `frame_index()` رقم دورة التبديل، وتعرض `used()` الاستهلاك الحالي و`capacity_per_buffer()` سعة كل منطقة.

### 7.5 ThreadLocalArena

هي LinearArena مرتبطة بالخيط الذي أنشأها. يمكن إنشاء نسخة مستقلة لكل worker، مثلاً عبر متغير `thread_local`. ترفض `allocate()` و`create()` و`reset()` إذا استدعيت من خيط مختلف؛ وهذا يمنع الاستخدام المتزامن الخاطئ بدلاً من محاولة مشاركة الذاكرة.

`is_owner_thread()` للتحقق من ملكية الخيط. قراءة `used()` و`capacity()` متاحة للاستعلام، لكن تخصيص الذاكرة وإعادة ضبطها يجب أن يحدثا على خيط المالك فقط.

---

## 8. ملكية الموارد: ResourceHandle

المؤشر الخام يتغير أو يصبح غير صالح عند تحرير الكائن. لذلك يقدم النظام `ResourceHandle<T>`، وهو معرّف يتكون من:

- `index`: موضع المورد في سجل ResourceManager.
- `generation`: رقم جيل الموضع.

الجيل يمنع مشكلة ABA الشائعة: قد يُحذف مورد ثم يعاد استخدام موضعه لمورد آخر. إذا احتفظ جزء من البرنامج بالـ handle القديم، فإن اختلاف generation يجعل هذا الـ handle غير صالح بدلاً من أن يشير بصمت إلى المورد الجديد.

القيمة صفر محجوزة للجيل غير الصالح. والـ handle الذي لا يملك index أو generation صالحين يتحول إلى false في سياق منطقي.

هذا handle typed؛ فـ `ResourceHandle<Texture>` يختلف عن `ResourceHandle<Mesh>` على مستوى النوع.

### 8.1 ResourceRef وWeakResourceRef وResourceLease

أضيفت طبقة ملكية أعلى من handle:
- `ResourceRef<T>` يحتفظ بـ `shared_ptr<T>` ويعمل كمرجع قوي typed مع handle الأصلي.
- `WeakResourceRef<T>` يحتفظ بـ `weak_ptr<T>` ولا يمدد عمر الكائن. `lock()` يحاول إنشاء `ResourceRef<T>` إذا كان الكائن ما زال حياً.
- `ResourceLease<T>` يمثل حجز عمر RAII صريحاً. يبقى المورد حياً ما دامت الـ lease تحتفظ بمرجع قوي.

تعتمد هذه الطبقة على control block القياسي الذي توفره `std::shared_ptr` بدلاً من إنشاء عداد مراجع موازٍ قد يسبب اختلافاً بين الملكية الفعلية والعداد.

---

## 9. ResourceManager: سجل الموارد وعمر الكائن

`ResourceManager` الحالي سجل موارد داخل الذاكرة، وليس Resource Pipeline كاملاً.

### 9.1 إنشاء مورد

```cpp
auto handle = resources.create<MyResource>(constructorArgument);
```

ينشئ الكائن باستخدام `std::make_shared`، ثم يضعه في slot متاح أو ينشئ slot جديداً. يسجل نوع الكائن والجيل الحالي ويعيد handle typed.

### 9.2 الحصول على مورد

```cpp
auto resource = resources.get(handle);
```

يتحقق المدير من:
1. أن handle صالح.
2. أن index داخل حدود السجل.
3. أن slot يحتوي كائناً.
4. أن generation مطابق.
5. أن النوع المسجل يطابق النوع المطلوب.

عند النجاح يعيد `std::shared_ptr<T>`.

### 9.3 لماذا يعيد shared_ptr؟

لأن الحصول على المورد ينتج lifetime pin. إذا حذف أحد أجزاء البرنامج المورد من السجل بعد حصول جزء آخر على shared_ptr، فإن الكائن نفسه يبقى حياً إلى أن تنتهي كل المراجع المشتركة.

هذا يفصل بين:
- إزالة المورد من السجل.
- تدمير الكائن فعلياً.

هذه خاصية مفيدة لتجنب إبطال كائن ما زال قيد الاستخدام.

### 9.3.1 واجهات الملكية الجديدة

يوفر المدير الآن:
- `acquire(handle)`: يعيد `ResourceRef<T>` قوية.
- `weak(handle)`: ينشئ `WeakResourceRef<T>` لا يمدد عمر المورد.
- `lease(handle)`: يعيد `ResourceLease<T>` لإظهار فترة الاستخدام بوضوح.

عند استدعاء `destroy(handle)` يزال المورد من السجل ويصبح handle غير صالح للاستعلام الجديد. لكن أي `ResourceRef` أو `ResourceLease` موجودة مسبقاً تبقي الكائن حياً. وقد تنجح `WeakResourceRef::lock()` خلال تلك الفترة ما دام مرجع قوي آخر يحتفظ بالكائن؛ بعد تحرير آخر مرجع قوي تصبح weak reference منتهية.

### 9.4 حذف مورد

```cpp
bool removed = resources.destroy(handle);
```

يتحقق المدير من صلاحية الهوية والنوع والجيل، ثم ينقل المرجع القوي خارج قفل السجل، ويبطل slot ويزيد generation. نقل المرجع خارج القفل مهم لأن destructor الخاص بالمورد قد يستدعي ResourceManager مرة أخرى؛ تدمير الكائن أثناء الاحتفاظ بقفل السجل قد يؤدي إلى deadlock. إذا وصل generation إلى أعلى قيمة في نوعه، يُعطّل slot نهائياً بدلاً من إعادة الرقم إلى قيمة قديمة؛ وهذا يمنع إعادة صلاحية handle تاريخي بعد التفاف العداد. إذا تعذر توسيع قائمة الخانات الحرة، يبقى slot مبطلاً ولا يعاد استخدامه، حفاظاً على سلامة السجل.

بعد الحذف:
- يفشل `get(oldHandle)`.
- لا يعود handle القديم صالحاً.
- قد يبقى الكائن حياً مؤقتاً إذا كان هناك shared_ptr سابق ما زال يحتفظ به.

### 9.5 عدد الموارد

`live_count()` يحصي slots التي تحتوي على كائنات مسجلة حالياً.

### 9.6 ما الذي لا يفعله ResourceManager حالياً؟

لا ينبغي الخلط بين هذا السجل وبين نظام أصول متكامل. التنفيذ الحالي لا يوفر بحد ذاته:
- تحميل ملفات أو فك ترميزها.
- ResourceLoader أو ResourceFactory عامة.
- تحميل غير متزامن.
- dependency graph.
- cache بسياسات eviction.
- streaming.
- hot reload أو versioning.
- تخزيناً دائماً أو استعادة بعد إعادة تشغيل التطبيق.
- weak resource references أو leases مستقلة.
- إدارة موارد GPU الفعلية.

هذه أنظمة يمكن إضافتها لاحقاً، لكنها ليست نتيجة تلقائية لوجود ResourceManager.

---

## 10. واجهة التجميع Memory.hpp

يمكن تضمين الرأس الجامع:

```cpp
#include "Levels/Level_1_Foundation/MemoryResources/Memory.hpp"
```

وهو يجمع الأنواع والإعدادات والأخطاء والمخصصات ومدير الذاكرة وLinearArena وPMR وStackArena وArenaScope وResourceHandle وResourceManager.

الرأس الجامع يسهل الاستعمال، لكنه لا يعني أن جميع هذه الأنظمة تملك دورة حياة موحدة؛ يجب الالتزام بقواعد كل نوع على حدة.

---

## 11. التكامل مع CMake والمحرك

يعرّف `Levels/Level_1_Foundation/MemoryResources/CMakeLists.txt` مكتبة static باسم `EngineMemory` ويضيف alias:

```cmake
EngineMemory::EngineMemory
```

المصادر التي يجري تجميعها في الهدف حالياً:
- `Levels/Level_1_Foundation/MemoryResources/src/Memory/LinearArena.cpp`
- `Levels/Level_1_Foundation/MemoryResources/src/Memory/Allocator.cpp`
- `Levels/Level_1_Foundation/MemoryResources/src/Memory/MemoryManager.cpp`

ويستخدم الهدف:
- C++20.
- Threads.
- include directories المناسبة للبناء والتثبيت.
- Position Independent Code.
- إعدادات package config وversion.
- install/export لهدف المكتبة.

في `Engine/CMakeLists.txt` يضاف مجلد Memory، ثم يرتبط هدف Engine بالمكتبة `EngineMemory::EngineMemory`. أزيلت ملفات التنفيذ الثلاثة من قائمة مصادر Engine حتى لا تُجمع مرتين. يفصل التثبيت الآن export الخاص بـ EngineMemory عن export الخاص بـ Engine، ويثبت الرؤوس الجديدة والقديمة التي تعتمد عليها المكتبة، كما يطلب `EngineConfig.cmake` حزمة EngineMemory قبل تحميل هدف Engine.

هذا الفصل يجعل المكتبة هدف بناء مستقلاً، لكنه لا يثبت وحده أن كل تطبيق خارجي يستطيع استخدامها بنجاح؛ يلزم اختبار التثبيت والاستهلاك من مشروع منفصل للتحقق من حزمة CMake عملياً.

---

## 12. أمثلة استخدام عملية

### 12.1 تخصيص عام مع مدير الذاكرة

```cpp
#include "Levels/Level_1_Foundation/MemoryResources/MemoryManager.hpp"

Engine::MemoryManager memory(64u * 1024u * 1024u);

void* data = memory.allocate(1024, 16);
if (data) {
    // استخدم الذاكرة.
    memory.deallocate(data);
}
```

لا تستعمل `delete` مع هذا المؤشر؛ أعده إلى MemoryManager.

### 12.2 تخصيص ضمن فئة

```cpp
memory.set_category_limit("audio", 8u * 1024u * 1024u);

void* audioBuffer = memory.allocate("audio", 4096, 16);
if (audioBuffer) {
    // استخدم المخزن المؤقت.
    memory.deallocate(audioBuffer);
}
```

يجب أن يكون اسم الفئة ثابتاً ومتفقاً عليه بين المكون الذي يخصص والمكون الذي يضبط الميزانية.

### 12.3 استخدام Pool

```cpp
auto result = memory.create_pool("particles", 128, 1000);
if (result) {
    void* particle = memory.allocate_from_pool("particles", 96);
    if (particle) {
        // استخدم الكتلة.
        memory.deallocate_to_pool("particles", particle);
    }
}
```

لا تطلب من pool كتلة أكبر من block size، ولا تستخدم مؤشره بعد إعادته.

### 12.4 استخدام ResourceManager

```cpp
#include "Levels/Level_1_Foundation/MemoryResources/Memory.hpp"

struct MaterialData {
    explicit MaterialData(int value) : id(value) {}
    int id;
};

Engine::ResourceManager resources;

auto materialHandle = resources.create<MaterialData>(12);
auto material = resources.get(materialHandle);

if (material) {
    // الوصول إلى المورد عبر lifetime pin.
    const int id = material->id;
}

resources.destroy(materialHandle);
// يبطل handle في السجل، لكن shared_ptr السابق يبقي الكائن حياً.
```

### 12.5 استخدام StackArena

```cpp
Engine::StackArena scratch(16 * 1024);

auto outer = scratch.mark();
void* first = scratch.allocate(512, 16);

{
    Engine::ArenaScope scope(scratch);
    void* temporary = scratch.allocate(1024, 32);
    // استخدم temporary داخل النطاق.
}

scratch.rewind(outer);
// لا تستخدم first أو أي مؤشر بعد الموضع المسترجع.
```

---

## 13. قواعد العمر والسلامة

هذه القواعد أساسية لتجنب أخطاء الذاكرة:

1. يجب أن يعيش upstream allocator مدة أطول من كل allocator adapter يعتمد عليه.
2. يجب أن يعيش EngineResourceGovernor مدة أطول من GovernedAllocator؛ أما Reservation فتحتفظ بحالة المحاسبة المشتركة ويمكنها أن تعيش بعد واجهة Governor.
3. لا تحرر مؤشراً بمخصص غير الذي أنشأه.
4. لا تحرر المؤشر مرتين.
5. لا تستخدم مؤشراً بعد deallocate أو بعد rewind/reset للـ Arena التي خصصته.
6. لا تفترض أن Arena تستدعي destructors للكائنات المنشأة بـ placement new.
7. لا تحتفظ بـ raw pointer من ResourceManager بعد انتهاء lifetime pin إذا كان من الممكن حذف المورد.
8. عند مشاركة مورد بين أجزاء مستقلة، احتفظ بـ shared_ptr الذي أعاده `get()` طوال مدة الاستخدام.
9. لا تجعل خيطاً يعيد ضبط Arena بينما خيط آخر يقرأ بياناتها.
10. لا تستخدم Pool pointer بعد إعادته إلى قائمة الكتل الحرة.
11. لا تفترض أن GuardedAllocator بديل عن أدوات sanitizers أو حدود حماية نظام التشغيل.
12. MemoryConfig يضبط global_budget وdefault_arena_size وmax_resource_count؛ خيارات تتبع التخصيص والتحقق عند التحرير غير موجودة في العقد حتى يتم تنفيذها فعلياً.

---

## 14. الاختبارات الموجودة وما تثبته

يوجد اختبار أولي في:

`Levels/Level_1_Foundation/MemoryResources/Tests/Unit/MemoryModuleTests.cpp`

ويغطي حالياً حالات من الأنواع التالية:

- HeapAllocator مع BudgetAllocator.
- محاذاة تخصيص إلى 64 بايت.
- رفض تخصيص يتجاوز الميزانية المتبقية.
- عودة عدد البايتات الحية إلى صفر بعد التحرير.
- StackArena والتخصيص والمحاذاة.
- marker وrewind.
- الاسترجاع التلقائي عبر ArenaScope.
- إنشاء مورد typed والحصول عليه.
- حذف المورد ورفض handle القديم.
- استمرار صلاحية الكائن عبر shared_ptr بعد حذفه من السجل.
- إعادة استخدام slot مع generation جديد.
- تدمير مورد يطلب destructor الخاص به الاستعلام من ResourceManager، للتحقق من أن destructor يعمل خارج قفل السجل.
- إنشاء الموارد والحصول عليها وحذفها بالتوازي عبر عدة خيوط.

**حدود هذا الاختبار:** وجود ملف الاختبار وتسجيله في CMake لا يثبت أن الاختبار قد بُني أو نُفّذ بنجاح. يجب تشغيله في بيئة بناء فعلية وتسجيل النتيجة قبل إعلان نجاح الاختبارات.

كما أن هذا الاختبار لا يغطي وحده كل المخصصات أو التزامن أو الضغط أو حالات فشل الذاكرة أو التكامل مع تطبيق خارجي.

---

## 15. حدود التنفيذ الحالي والفجوات المعروفة

حتى لا يبالغ الدليل في وصف قدرات النظام، هذه أهم الحدود:

| المجال | الوضع الحالي |
|---|---|
| Heap allocation | موجود |
| Tracking allocator | موجود |
| Hard byte budget allocator | موجود |
| Governor-backed allocator | موجود |
| Guard regions وquarantine | موجود |
| Fixed-block pool | موجود |
| LinearArena | موجود |
| StackArena وmarker/rewind | موجود |
| ArenaScope | موجود |
| FrameArena | موجود — إعادة ضبط عند بداية إطار جديد |
| DoubleBufferedArena | موجود — تناوب منطقتين؛ مزامنة GPU مسؤولية المستدعي |
| ThreadLocalArena | موجود — يرفض التخصيص وإعادة الضبط من غير خيط المالك |
| Typed generation handles | موجود |
| ResourceRef وWeakResourceRef وResourceLease | موجود — مبني على shared_ptr/weak_ptr القياسيين |
| Resource registry مع shared lifetime pin | موجود |
| MemoryManager للفئات والمسابح | موجود |
| PMR adapter | توجد واجهة قديمة مضمنة في الرأس الجامع |
| FrameArena وDoubleBufferedArena وThreadLocalArena | ليست ضمن التنفيذ الموثق هنا |
| FreeListAllocator وStackAllocator كنوعين مستقلين | ليست ضمن المجموعة الحالية الموثقة |
| WeakResourceRef وResourceLease وControlBlock مستقل | غير مكتمل في التنفيذ الحالي |
| Resource dependency graph | غير موجود في السجل الحالي |
| Resource loader وasync loading | غير موجودين |
| Cache وeviction وstreaming وhot reload | غير موجودة |
| Memory snapshots تاريخية وleak stack traces | ليست جزءاً من التنفيذ الحالي الموثق |
| Resource recovery وإعادة بناء الموارد | غير موجودة |
| GPU memory accounting الفعلي | غير موجود هنا |
| اختبار stress/concurrency/security شامل | لا يثبته الاختبار الأولي الحالي |

### ملاحظة فنية حول LinearArena

التنفيذ الحالي يحسب المحاذاة ويقدم offset وreset، لكن ينبغي استكمال مراجعة overflow في حساب العناوين والحجم قبل اعتباره محصناً ضد كل مدخلات الحجم القصوى. كما أن reset لا يدمر الكائنات المنشأة داخله.

### ملاحظة فنية حول ResourceManager

يعتمد على `std::shared_ptr` و`std::type_index` وmutex. هذا يحقق سجلاً typed بسيطاً مع lifetime pins، لكنه لا يقدم وحده نظام ملكية متقدماً أو سياسة تحميل/تفريغ أصول.

### ملاحظة فنية حول GuardedAllocator

الفحص يعتمد على بقاء الكتل المحررة في quarantine. بعد إخراج كتلة من quarantine وإعادتها للمخصص الأساسي، لا يستطيع هذا الكائن مراقبة تعديلها اللاحق.

---

## 16. خارطة التطوير اللازمة للوصول إلى نظام ذاكرة إنتاجي أشمل

هذه خارطة تطوير مقترحة، وليست ادعاءً بأن العناصر التالية موجودة الآن:

### المرحلة الأولى: استكمال المخصصات
- فصل واجهات المخصصات إلى ملفات عامة صغيرة مع الحفاظ على التوافق.
- إضافة FreeListAllocator وStackAllocator مستقلين عند الحاجة.
- توحيد سياسات المحاذاة والتحقق من overflow.
- توثيق ملكية كل كتلة وعلاقة المخصصات المتداخلة.
- اختبارات فشل التخصيص وdouble-free وinvalid-free.

### المرحلة الثانية: استكمال Arena
- [x] FrameArena مع دورة حياة واضحة للإطار.
- [x] DoubleBufferedArena مع توثيق مسؤولية مزامنة GPU على المستدعي.
- [x] ThreadLocalArena مقيدة بخيط الإنشاء.
- [ ] دعم destructors المنظم للكائنات المنشأة داخل Arena عند الحاجة.
- [ ] توسيع اختبارات حدود السعة والتزامن وعمر المؤشرات وتشغيلها على المنصات المستهدفة.

### المرحلة الثالثة: ملكية الموارد
- [x] Strong/weak resource references وResourceLease؛ تعتمد على control block القياسي لـ `std::shared_ptr`.
- [x] منع ABA عند التفاف generation بتقاعد slot بدلاً من إعادة استخدام جيل قديم.
- [ ] سياسات ملكية وعمر إضافية للموارد ذات القيود الخاصة.
- [ ] اختبارات موسعة للتزامن والحذف أثناء وجود مراجع نشطة وتشغيلها فعلياً.

### المرحلة الرابعة: إدارة دورة حياة الموارد
- ResourceDescriptor وResourceState.
- Registry وFactory وLoader.
- DependencyGraph.
- Cache وEviction policies.
- Reload وVersioning.
- تحميل متزامن وغير متزامن مع إلغاء آمن.

### المرحلة الخامسة: الحوكمة والتشخيص
- Memory snapshots قابلة للمقارنة.
- Allocation tags وcall-site tracking.
- تقارير تسرب مفصلة.
- Memory pressure notifications.
- quotas متعددة المستويات.
- تكامل مع diagnostics وprofiler.

### المرحلة السادسة: التكامل والاسترداد
- واجهات ربط واضحة مع EngineRuntime.
- محاسبة موارد GPU من خلال واجهات backend موثقة، مع عدم الخلط بين تقدير الذاكرة وتخصيص GPU الحقيقي.
- سياسات استعادة الموارد القابلة لإعادة الإنشاء.
- اختبارات integration وstress وfailure recovery.
- اختبارات sanitizer وfuzzing حيث تدعمها بيئة البناء.

### المرحلة السابعة: التحقق الإنتاجي
- بناء المكتبة منفردة.
- تثبيت الحزمة واستهلاكها من مشروع CMake مستقل.
- تشغيل اختبارات الوحدة والتكامل والتزامن.
- تشغيل ASan وUBSan وTSan في إعدادات منفصلة مناسبة.
- قياس الأداء ومقارنته بمخصصات النظام.
- التحقق على المنصات المستهدفة وعدم افتراض تطابق سلوك كل منصة.

---

## 17. الخلاصة

Engine Memory هو أساس لإدارة ذاكرة المحرك: يقدم تخصيصاً أساسياً، وتتبّعاً، وحدود ميزانية، وربطاً بحوكمة الموارد، وحماية تشخيصية بالحواجز وquarantine، ومسابح ثابتة الحجم، وArena مؤقتة، وسجل موارد typed يستخدم generation handles وshared lifetime pins.

القيمة الأساسية للنظام هي جمع هذه المسؤوليات في طبقة مستقلة يمكن لبقية المحرك الاعتماد عليها دون ربطها مباشرة بأنظمة الرسوميات أو الفيزياء أو الصوت.

لكن يجب الحفاظ على التمييز بين **طبقة تخصيص وإدارة ذاكرة موجودة** وبين **منظومة موارد متكاملة**. الثانية تحتاج إلى التحميل والتخزين المؤقت والاعتماديات والبث وإعادة التحميل والاسترداد والتكامل مع GPU، وهي مراحل تطوير مستقلة يجب تنفيذها واختبارها قبل وصفها بأنها مكتملة.

---

## 18. مراجع المصدر داخل المستودع

- `Levels/Level_1_Foundation/MemoryResources/CMakeLists.txt`
- `Levels/Level_1_Foundation/MemoryResources/README.md`
- `Levels/Level_1_Foundation/MemoryResources/ARCHITECTURE.md`
- `Levels/Level_1_Foundation/MemoryResources/ARCHITECTURE_FILE_MAP.md`
- `Levels/Level_1_Foundation/MemoryResources/include/Levels/Level_1_Foundation/MemoryResources/Memory.hpp`
- `Levels/Level_1_Foundation/MemoryResources/include/Levels/Level_1_Foundation/MemoryResources/Arena/StackArena.hpp`
- `Levels/Level_1_Foundation/MemoryResources/include/Levels/Level_1_Foundation/MemoryResources/Arena/ArenaScope.hpp`
- `Levels/Level_1_Foundation/MemoryResources/include/Levels/Level_1_Foundation/MemoryResources/Arena/FrameArena.hpp`
- `Levels/Level_1_Foundation/MemoryResources/include/Levels/Level_1_Foundation/MemoryResources/Arena/DoubleBufferedArena.hpp`
- `Levels/Level_1_Foundation/MemoryResources/include/Levels/Level_1_Foundation/MemoryResources/Arena/ThreadLocalArena.hpp`
- `Levels/Level_1_Foundation/MemoryResources/include/Levels/Level_1_Foundation/MemoryResources/Ownership/ResourceHandle.hpp`
- `Levels/Level_1_Foundation/MemoryResources/include/Levels/Level_1_Foundation/MemoryResources/Ownership/ResourceRef.hpp`
- `Levels/Level_1_Foundation/MemoryResources/include/Levels/Level_1_Foundation/MemoryResources/Resources/ResourceManager.hpp`
- `Levels/Level_1_Foundation/MemoryResources/include/Levels/Level_1_Foundation/MemoryResources/Allocator.hpp`
- `Levels/Level_1_Foundation/MemoryResources/src/Memory/Allocator.cpp`
- `Levels/Level_1_Foundation/MemoryResources/include/Levels/Level_1_Foundation/MemoryResources/MemoryManager.hpp`
- `Levels/Level_1_Foundation/MemoryResources/src/Memory/MemoryManager.cpp`
- `Levels/Level_1_Foundation/MemoryResources/include/Levels/Level_1_Foundation/MemoryResources/LinearArena.hpp`
- `Levels/Level_1_Foundation/MemoryResources/src/Memory/LinearArena.cpp`
- `Levels/Level_1_Foundation/MemoryResources/Tests/Unit/MemoryModuleTests.cpp`

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
