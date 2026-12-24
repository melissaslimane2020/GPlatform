# ConfigurationDeserializer.hpp — العقد المعماري ومعايير التصميم

> **نوع الوثيقة:** مواصفة تصميم وعقد هندسي مستهدف للترويسة `ConfigurationDeserializer.hpp`.
>
> **النطاق:** تعريف مسؤولية محلّل بيانات الإعدادات، وحدود واجهته، وصيغ الإدخال المدعومة، وضمانات الصحة والأمان والتوافق والأداء والاختبار والتكامل.
>
> **قاعدة تفسير:** هذه الوثيقة تصف ما يجب أن يكون عليه المكوّن المكتمل. ذكر قدرة هنا لا يعني أن التنفيذ الحالي يحققها؛ يجب إثبات كل ضمان باختبار وتنفيذ فعليين قبل إعلان اكتماله.

---

## 1. الغرض والمسؤولية

يمثل `ConfigurationDeserializer` حدّ التحويل من تمثيل إعدادات خارجي موثوق الصياغة إلى نموذج بيانات داخلي typed هو `ConfigurationValue::Object`. يجب أن يحول بايتات المستند إلى شجرة قيم محددة الأنواع، مع رفض أي إدخال غير صالح أو ملتبس أو يتجاوز حدود الموارد، ودون تعديل حالة الخدمة أو التخزين أو البيئة أثناء التحليل.

المحلّل مسؤول عن:

1. التعرف الصريح على إصدار التنسيق وبصمته (magic/header).
2. تحليل التمثيل البنيوي والقيم primitive والحاويات المتداخلة.
3. التحقق من سلامة الترميز النحوي والحدود العددية والطولية.
4. رفض المفاتيح المكررة والبيانات الزائدة والاقتطاع وأي صياغة غير قانونية.
5. تطبيق حدود موارد معلنة وقابلة للاختبار قبل تخصيص ذاكرة كبيرة أو التعمق في recursion.
6. تقديم تشخيص فشل آمن ومفيد دون تضمين محتوى إعداد أو سر في رسالة الخطأ.
7. دعم صيغ التوافق المعلنة فقط، مع مسارات ترحيل غير فاقدة ومقيدة أمنياً.
8. إعادة نتيجة مستقلة لا تنشر تلقائياً إلى `ConfigurationService` ولا تحفظ إلى القرص.

ليس المحلّل مسؤولاً عن:

- اختيار القيم الافتراضية أو دمج طبقات الإعدادات أو تحديد الأولوية.
- التحقق من قواعد المجال أو schema أو سياق application/environment/platform.
- المصادقة على هوية المستخدم أو تفويضه لكشف الأسرار.
- فك تشفير الأسرار أو إنشاء مفاتيح الحماية أو إدارة DPAPI/Android Keystore.
- التحقق من HMAC أو checksum الخاص بحاوية التخزين الخارجية.
- تنفيذ ترحيل schema دلالي يتطلب معرفة قواعد العمل.
- حفظ الملف أو استبداله ذرياً أو إنشاء النسخ الاحتياطية أو استعادة snapshots.
- نشر أحداث التغيير أو استدعاء callbacks أو تعديل حالة Runtime.

هذه الحدود تمنع الخلط بين **التحليل النحوي** و**التحقق الدلالي** و**سلامة التخزين** و**التفويض الأمني**.

## 2. مكان الترويسة ضمن الوحدة

الموقع القانوني:

`Levels/Level_1_Foundation/Configuration/include/GPlatform/Configuration/ConfigurationDeserializer.hpp`

المسار التنفيذي المقابل:

`Levels/Level_1_Foundation/Configuration/src/Serialization/ConfigurationSerializer.cpp`

الترويسة جزء من واجهة المكتبة العامة وتُثبت مع بقية ترويسات Configuration. يجب أن تبقى مستقلة عن تفاصيل parser الداخلية، وألا تكشف أنواعاً أو دوالاً خاصة بالتنفيذ لا يحتاجها المستهلك.

الملفات والعقود المحيطة ذات الصلة:

| المكوّن | علاقته بالمحلّل |
|---|---|
| `ConfigurationValue.hpp` | النموذج typed الذي تُبنى فيه نتيجة التحليل. |
| `ConfigurationResult.hpp` و`ConfigurationError.hpp` | قناة النجاح والفشل المعيارية. |
| `ConfigurationSerializer.hpp` | الطرف المقابل الذي ينتج تمثيلاً قابلاً لإعادة التحليل. |
| `ConfigurationSchema.hpp` | يعرّف القيود الدلالية؛ لا ينبغي نسخها إلى parser. |
| `ConfigurationValidator.hpp` | يتحقق من القيم بعد التحليل وبحسب schema/context. |
| `ConfigurationStore.hpp` | يحدد حد التخزين الذي يحمّل snapshot ويتعامل مع envelope. |
| `FileConfigurationStore.cpp` | مسؤول عن غلاف snapshot، سلامة الملف، الحماية، الاستعادة والحفظ. |
| `ConfigurationService.hpp` | ينسق Load والتحقق والنشر والتفويض ودورة الحياة. |
| `ConfigurationMigration.hpp` | يختص بترحيل الإصدارات الدلالية/التشغيلية بعد قراءة البيانات. |
| `ConfigurationSecretValue.hpp` | يحدد حد التعامل مع قيمة سرية بعد التفويض؛ ليس جزءاً من صيغة parser. |

يجب ألا ينشأ اعتماد دائري بين هذه الطبقات. ويجب أن تظل واجهة parser قابلة للاستخدام في اختبارات مستقلة دون إنشاء ConfigurationService أو ملف فعلي.

## 3. الواجهة العامة والعقد

الواجهة العامة الحالية المقصودة هي واجهة صغيرة ذات عملية تحليل ثابتة:

```cpp
#pragma once

#include "ConfigurationResult.hpp"
#include "ConfigurationValue.hpp"

#include <string_view>

namespace GPlatform::Configuration {

class ConfigurationDeserializer {
public:
    ConfigurationResult<ConfigurationValue::Object>
    Deserialize(std::string_view data) const;
};

} // namespace GPlatform::Configuration
```

### 3.1 معنى التوقيع

- `std::string_view`: يستقبل نطاق بايتات للقراءة فقط؛ لا يمتلك الذاكرة ولا يحتفظ بالمرجع بعد عودة الدالة.
- `const`: لا يغير الحالة المنطقية للمحلّل. يجب أن يكون قابلاً لإعادة الاستخدام بالتوازي إذا لم توجد حالة mutable مشتركة.
- `ConfigurationResult<ConfigurationValue::Object>`: يعيد إما كائن الجذر كاملاً أو خطأً واضحاً؛ لا توجد نتيجة جزئية قابلة للاستخدام عند الفشل.
- الجذر Object إلزامي: لا يجوز قبول scalar أو array كجذر لملف إعدادات الخدمة.
- يجب أن تكون العملية حتمية: نفس البايتات ونفس خيارات التنسيق تنتج نفس الشجرة أو نفس فئة الخطأ.

لا يحتفظ الكائن بذاكرة الإدخال ولا ينفذ عمليات I/O ولا يقرأ متغيرات بيئة ولا يعتمد على الوقت أو locale أو حالة global.

### 3.2 حدود التطوير المتوافقة

يمكن إضافة خيارات تحليل مستقبلية فقط عند وجود حاجة موثقة، مثل `ConfigurationDeserializationOptions` بحدود موارد وصيغ توافق صريحة. لا ينبغي إضافة flags عامة غير محددة أو خيارات تتجاوز تحقق الأمان. يجب أن تكون القيم الافتراضية آمنة، وأن يكون قبول الصيغ القديمة opt-in عندما لا تكون جزءاً من عقد التوافق الرسمي.

إذا احتاج التشخيص إلى معلومات إضافية، فالأفضل توسيع نموذج الخطأ بشكل متوافق (مثل byte offset وformat version وerror category) بدلاً من تسريب parser internals إلى الواجهة العامة.

## 4. نموذج البيانات المقبول

يجب أن يطابق المحلّل أنواع `ConfigurationValue::Storage` دون فقد نوع أو تحويل ضمني:

| النوع الداخلي | الدلالة |
|---|---|
| `std::monostate` | قيمة null صريحة. |
| `bool` | true أو false فقط. |
| `std::int64_t` | عدد صحيح موقّع ضمن المجال الكامل للنوع. |
| `double` | عدد عشري finite فقط؛ NaN وInfinity مرفوضان. |
| `std::string` | سلسلة بايتات وفق سياسة UTF-8 موثقة وصارمة. |
| `ConfigurationValue::Array` | قائمة مرتبة من قيم ConfigurationValue. |
| `ConfigurationValue::Object` | خريطة مفاتيح إلى قيم، بترتيب حتمي وفق comparator الخاص بالنموذج. |

يجب ألا يتحول integer إلى double أو string لمجرد تسهيل التحليل. ويجب ألا تتحول قيمة غير معروفة إلى null أو قيمة افتراضية. لا يسمح بتطبيع صامت للمفاتيح، أو إسقاط حقول، أو تجاهل قيم غير مدعومة.

### 4.1 المفاتيح والسلاسل

- يجب توثيق سياسة UTF-8 وتطبيقها على المفاتيح والقيم النصية معاً.
- تُرفض السلاسل غير الصالحة إذا كانت الصيغة تعلن UTF-8.
- لا يجوز إزالة whitespace أو تغيير Unicode normalization أو حالة الأحرف أثناء التحليل.
- يجب الحفاظ على النص كما ورد وفق قواعد escaping الخاصة بالتنسيق.
- المفتاح الفارغ يرفض إذا كان عقد ConfigurationPath/schema يمنعه؛ أما قواعد الصيغة العامة فيجب أن تكون صريحة ومتسقة.
- لا يُسمح بمفتاح مكرر، حتى إذا كان المفتاحان يختلفان في طريقة escaping ثم ينتجان النص نفسه بعد فك الترميز.

## 5. صيغ المستند وإدارة الإصدارات

يجب أن يكون التنسيق محدداً بإصدار واضح، لا بتخمين المحتوى أو محاولة parsers متعددة حتى ينجح أحدها.

### 5.1 التنسيق الحالي typed

التنسيق typed الحالي يبدأ بالعلامة:

`GPC2\n`

ثم يتبعها ترميز typed للقيم والحاويات. يجب أن يظل تفسير العلامات وأطوال السلاسل وأعداد عناصر الحاويات متطابقاً بين serializer وdeserializer.

المبدأ الأساسي هو round-trip:

`Deserialize(Serialize(object)) == object`

لكل شجرة مسموحة ضمن حدود الموارد، مع مراعاة دقة double المعرّفة في العقد.

### 5.2 تنسيقات التوافق

توجد في التنفيذ الحالي مسارات قراءة تاريخية تشمل:

- `# GPlatform Configuration v1\n`: صيغة typed تاريخية ذات escaping وقيم محددة.
- صيغة key/value نصية تاريخية: تُقبل فقط وفق قواعد التوافق المعروفة، ولا يجوز توسيعها إلى parser عام فضفاض.

يجب الحفاظ على كل صيغة قديمة باعتبارها عقداً منفصلاً له:
- بصمة header أو قاعدة تعرف لا لبس فيها.
- قواعد grammar موثقة.
- جدول أنواع واضح.
- escaping محدد.
- سياسة duplicate keys.
- سياسة secrets.
- حدود حجم وعدد عناصر.
- اختبارات fixtures ثابتة.
- قرار deprecation وإصدار إزالة معلن إن تقرر إيقافها.

لا يجوز اعتبار ملف عادي يبدأ بمحتوى غير معروف ملف key/value صالحاً لمجرد عدم تطابقه مع GPC2. يجب أن تكون قاعدة التعرف على الصيغة التاريخية دقيقة حتى لا يتحول الملف التالف أو المهاجم إلى صيغة أضعف قبولاً.

### 5.3 الفصل بين payload وsnapshot envelope

صيغة `GPC2` هي payload typed التي يعالجها ConfigurationDeserializer. أما أغلفة التخزين مثل `GPCS1` و`GPCS2` و`GPCS3` وما يرتبط بها من revision وformat metadata وchecksum/HMAC فهي مسؤولية FileConfigurationStore.

لا ينبغي أن يحاول ConfigurationDeserializer فك envelope التخزين أو تجاوز تحقق المصادقة. التسلسل الصحيح هو:
1. قراءة envelope والتحقق من حدوده وسلامته ومصادقته في طبقة التخزين.
2. استخراج payload بعد التحقق.
3. تمرير payload إلى ConfigurationDeserializer.
4. التحقق من schema والسياق والترحيل الدلالي في طبقة الخدمة/الترحيل.
5. نشر snapshot بعد نجاح جميع الخطوات.

## 6. خوارزمية التحليل المتوقعة

يجب أن تكون مراحل التحليل واضحة ويمكن اختبار كل منها:

1. **Preflight:** تحقق من حجم الإدخال قبل أي تخصيص كبير.
2. **Format detection:** تحديد الإصدار عبر header/marker محدد؛ رفض الصيغة المجهولة.
3. **Token parsing:** قراءة العلامة الحالية والتحقق من وجود البيانات اللازمة قبل كل قراءة.
4. **Scalar decoding:** parsing للأعداد باستخدام عمليات locale-independent، والتحقق من overflow وfinite.
5. **String decoding:** التحقق من الطول قبل النسخ، ثم فك escaping والتحقق من UTF-8.
6. **Container decoding:** التحقق من count وحدود العمق قبل reserve أو recursion.
7. **Object insertion:** إدراج المفتاح والتحقق من عدم التكرار بعد فك المفتاح.
8. **Root validation:** التحقق من أن القيمة العليا Object.
9. **End-of-input:** رفض أي trailing bytes أو token إضافي.
10. **Commit result:** إعادة Object كاملاً بعد نجاح كل الخطوات فقط.

كل دالة قراءة داخلية يجب أن تضمن عدم تجاوز نهاية الإدخال، وألا تحسب `position + length` بطريقة قد تسبب integer overflow. يجب استخدام المقارنات الآمنة مثل التحقق من `length <= remaining` قبل الجمع أو النسخ.

يجب أن تكون حالات parser داخلية، محلية لكل استدعاء، وألا تشارك buffer أو cursor بين استدعاءات متزامنة.

## 7. حدود الموارد ومقاومة DoS

يجب أن تفرض الحدود قبل التخصيص أو recursion، وأن تكون موحدة أو مشتقة من خيارات واضحة. الحدود التالية مرجع تصميمي أولي؛ أي تغيير لها يجب أن يكون قراراً موثقاً واختباراً لا تعديلاً عشوائياً:

| المورد | الحد المرجعي |
|---|---:|
| الحجم الإجمالي للمستند | 16 MiB |
| عدد عناصر كل array/object | 100,000 |
| عمق البنية المتداخلة | 64 |
| طول string/key | لا يتجاوز حجم المستند وحدود السياسة |
| عدد عناصر الجذر | لا يتجاوز حد الحاوية |
| عدد عمليات/عناصر التوافق | لا يتجاوز الحد نفسه أو حداً أصغر معلناً |

المتطلبات:

- رفض مبكر لحجم الإدخال الكبير.
- رفض العدد الضخم قبل `reserve` أو إنشاء loop طويل.
- منع stack exhaustion عبر حد recursion، أو استخدام parser iterative عند الحاجة.
- منع integer overflow في الأطوال والعدادات والمواضع.
- منع تضخم الذاكرة عبر نسخ متعددة غير ضرورية.
- عدم تخصيص بناءً على رقم غير موثوق قبل التأكد من أنه ضمن الحدود.
- رفض double غير finite.
- عدم استخدام locale-dependent parsing.
- عدم قبول trailing garbage أو truncation.

يجب أن تكون الحدود جزءاً من اختبارات boundary: الحد، والحد + 1، والصفر، وأكبر عدد ممكن، وأرقام ضخمة تتجاوز `size_t` أو `int64_t`.

## 8. أخطاء التحليل والتشخيص

كل فشل يجب أن يرجع `ConfigurationResult` بقيمة `ConfigurationErrorCode` مناسبة. الاستخدام المتوقع:

- `Parse`: malformed syntax، token غير معروف، اقتطاع، طول غير صالح، trailing data، duplicate key.
- `Unsupported`: إصدار أو نوع تنسيق معروف أنه غير مدعوم.
- `InvalidArgument`: خيار تحليل غير صالح أو مدخل يخالف precondition موثق.
- `Security`: اكتشاف بيانات سرية غير محمية في صيغة توافق حيث يفرض العقد رفضها.
- `Corrupt`: يظل غالباً من مسؤولية طبقة التخزين عند تلف envelope/checksum، لا خطأ grammar عادي.

ينبغي أن يتضمن التشخيص، عند دعم نموذج الخطأ لذلك، موضع البايت أو رقم السطر/العمود، وإصدار التنسيق، وفئة السبب، ومسار المفتاح إن أمكن تحديده بأمان.

رسائل الخطأ لا تحتوي على:
- قيمة الإعداد الفعلية.
- محتوى string أو secret.
- نص الملف الكامل.
- مفتاح مصادقة أو ciphertext.
- أي بيانات شخصية غير لازمة.

يجب أن تكون رسائل الخطأ مستقرة بما يكفي للاختبار، لكن لا ينبغي جعل نص الرسالة هو API الوحيد لاتخاذ القرار؛ على المستهلكين استخدام `code` والحقول البنيوية.

لا يجوز إعادة Object جزئي أو تجاهل بقية الملف بعد خطأ. الفشل ذري على مستوى نتيجة التحليل: إما شجرة كاملة، أو لا شجرة.

## 9. قواعد الأسرار والخصوصية

المحلّل لا يملك صلاحية كشف الأسرار ولا يعرف هوية المستدعي. لذلك:

- لا يفك تشفير DPAPI أو Android Keystore.
- لا يمرر plaintext إلى logger أو diagnostics.
- لا يكتب أي قيمة إلى stdout/stderr.
- لا ينشئ `ConfigurationSecretValue`؛ هذا النوع يصدر من ConfigurationService بعد authorization.
- لا يضع secret metadata في خطأ أو trace.
- يجب أن ترفض صيغ التوافق التي قد تُدخل plaintext secret إلى generic store عندما تكون سياسة التوافق تتطلب حماية مسبقة.
- لا ينبغي الاعتماد على قائمة كلمات حساسة وحدها باعتبارها تصنيفاً أمنياً كاملاً؛ التصنيف الموثوق يأتي من schema/metadata وسياق الخدمة.
- إذا كانت الصيغة تحتوي envelope مشفراً أو token محمياً، ففك الحماية يتم عبر المكوّن المخصص وبعد التحقق من التفويض والسياسة، وليس في parser العام.

يجب أن يكون التعامل مع البيانات المؤقتة الحساسة محدود العمر. عند الحاجة إلى buffers خاصة بالأسرار، يجب تحديد مسؤولية مسحها واختبار ذلك؛ لا يُفترض أن `std::string` يمسح نسخ الذاكرة تلقائياً.

## 10. العلاقة مع Schema وValidation وMigration

التحليل لا يعني أن الإعداد صالح للتطبيق.

بعد نجاح Deserialize يجب على المستهلك:
1. معرفة format version وsnapshot revision من metadata الموثوقة.
2. تطبيق migrations المسموح بها بترتيب حتمي، إن لزم.
3. التحقق من schema الحالي وcontract version وminimum reader version.
4. التحقق من الأنواع والحدود والقيم المسموحة والمفاتيح المجهولة والقيود المتقاطعة.
5. تطبيق context: application/environment/profile/platform/project/user/organization وما يلزم من policy scope.
6. التحقق من صلاحيات secrets قبل كشف أي قيمة.
7. إنشاء snapshot مرشح ثم نشره ذرياً بعد اجتياز شروط الخدمة.

يجب ألا يقوم Deserialize بإضافة `ConfigurationRule::default_value` أو إسقاط مفتاح unknown أو تطبيق precedence. هذه مسؤوليات schema/service/resolver.

عند وجود schema migration، لا تُجرى migration صامتة داخل parser. يجب أن تكون migration معرفة بمعرف وإصدار مصدر وهدف، قابلة للاختبار، وألا تفقد البيانات دون قرار صريح. يجب رفض reader version غير متوافق بدلاً من تخمين طريقة القراءة.

## 11. الثبات، التزامن، وإدارة الذاكرة

- لا حالة mutable مشتركة بين استدعاءات Deserialize.
- لا يحتفظ المحلّل بـ`string_view` بعد انتهاء الاستدعاء.
- النتيجة تملك بياناتها بالكامل.
- يجب أن تكون إعادة الاستخدام المتزامنة آمنة أو أن يُعلن بوضوح خلاف ذلك؛ التصميم المفضل هو stateless/thread-safe.
- يجب أن يكون الاستثناء من تخصيص الذاكرة محصوراً وفق سياسة المكتبة؛ إذا أمكن أن ترمي allocations، فإما أن تترك الاستثناءات تتبع سياسة المكتبة العامة أو تُحوّل إلى خطأ موحد دون إخفاء `bad_alloc` بطريقة غير آمنة.
- يجب أن تكون جميع المسارات ذات cleanup سليم عند الفشل.
- لا callbacks أو locks أو I/O داخل parser.
- يجب ألا تتأثر النتيجة بترتيب thread scheduling أو ترتيب locale.

## 12. متطلبات التوافق مع Serializer

يجب أن يحقق الزوج `ConfigurationSerializer` / `ConfigurationDeserializer` الخصائص التالية:

- round-trip لجميع أنواع ConfigurationValue المسموح بها.
- الحفاظ على نوع integer/double/null/bool/string/array/object.
- حفظ ترتيب array.
- التعامل الحتمي مع object keys.
- رفض non-finite doubles من الطرفين.
- رفض الحاويات والعمق والحجم خارج الحدود.
- escaping وفك escaping متعاكسان بدقة.
- رفض duplicate keys في الإدخال حتى لو كان serializer لا ينتجها.
- لا يضيف serializer صيغة لا يستطيع deserializer قراءتها.
- كل إصدار format جديد له fixtures واختبارات توافق مستقلة.
- التغيير الكاسر في grammar يتطلب إصداراً جديداً ولا يجوز إعادة تفسير bytes القديمة بصمت.

ينبغي أن تكون هناك مجموعة property-based أو fuzz tests تحقق:
`Deserialize(Serialize(x)) == x`
لكل شجرة مولدة ضمن حدود الصيغة، وأن كل إدخال malformed ينتهي بفشل مضبوط دون crash أو hang.

## 13. عقد التكامل مع ConfigurationStore وConfigurationService

المسار المتوقع للتحميل:

```text
ConfigurationService::Load
  -> ConfigurationStore::Load / LoadWithReport
     -> FileConfigurationStore
        -> read bounded file
        -> validate snapshot envelope/version
        -> verify checksum/HMAC when configured/required
        -> extract serialized payload
        -> ConfigurationDeserializer::Deserialize
        -> reconstruct snapshot metadata
     -> ConfigurationService
        -> run format/schema migrations
        -> validate schema + context + policy
        -> publish state/revision atomically
        -> report diagnostics without values
```

المحلّل لا يقرر ما إذا كان الملف primary أو backup أو recovery candidate. ولا يقرر أي candidate يفوز. FileConfigurationStore/Recovery هي التي تفعل ذلك وتعيد تقريراً واضحاً.

يجب ألا تسمح أي طبقة خارجية باستدعاء parser ثم تجاوز schema validation ونشر النتيجة إلى الخدمة. كل مسار تحميل إنتاجي يجب أن يمر من pipeline الرسمي نفسه.

## 14. واجهة الأخطاء المستقبلية

إذا تطورت الأخطاء، فينبغي أن تكون قابلة للقراءة آلياً، على سبيل المثال:

```cpp
struct ConfigurationParseDiagnostic {
    ConfigurationErrorCode code;
    std::size_t byte_offset;
    std::optional<std::uint32_t> line;
    std::optional<std::uint32_t> column;
    std::string format_id;
    std::string path; // path only when safe and available
    std::string message; // redacted, value-free
};
```

هذا نموذج توضيحي للعقد المستقبلي، وليس ادعاءً بأن النوع موجود حالياً. يجب ألا يضاف إلى الواجهة العامة إلا إذا كانت الحاجة التشغيلية واضحة وكانت سياسة ABI/API تسمح بذلك.

## 15. مصفوفة الاختبارات المطلوبة

ينبغي أن تتضمن الاختبارات المباشرة للمحلّل، إلى جانب اختبارات تكامل FileConfigurationStore/ConfigurationService، المجموعات التالية:

### 15.1 Unit — الصيغ والقيم

- GPC2 valid object مع جميع الأنواع السبعة.
- empty object وempty array وempty string.
- nested arrays/objects بعمق مسموح.
- signed integers: صفر، موجب، سالب، INT64_MIN، INT64_MAX.
- doubles: exponent، precision، الصفر السالب إن كان مدعوماً، وأرقام صغيرة/كبيرة finite.
- رفض NaN وInfinity وoverflow.
- escaping: delimiter، newline، backslash، null byte إن كان مسموحاً في string، وUnicode.
- الحفاظ على نوع القيمة وعدم التحويل الصامت.
- root scalar/root array مرفوضان.

### 15.2 Negative — فساد النحو

- empty input وheader ناقص أو غير معروف.
- token غير معروف.
- truncation عند كل boundary مهم.
- طول string ناقص/مبتور/غير رقمي/أكبر من المتبقي.
- container count ناقص أو ضخم.
- malformed integer/double/boolean.
- duplicate keys بعد فك escaping.
- object key ليس string.
- trailing bytes أو أكثر من root.
- UTF-8 غير صالح وفق السياسة.
- legacy escape ناقص أو hex غير صالح.
- صيغة legacy تحتوي نوعاً غير مدعوم.

### 15.3 Boundary — الموارد

- حجم المستند عند الحد وفوقه ببايت.
- عدد عناصر الحاوية عند الحد وفوقه.
- العمق عند الحد وفوقه.
- key/string بطول الحد وبطول أكبر.
- أرقام length/count عند SIZE_MAX أو أكبر صياغة ممكنة.
- nested adversarial input يثبت عدم stack overflow.
- آلاف حالات malformed متتابعة دون تسرب أو تدهور غير مقبول.

### 15.4 Security — الأسرار والتسريب

- رفض plaintext secrets في مسارات التوافق التي تحظرها السياسة.
- عدم ظهور أي قيمة سرية في error.message أو logs أو diagnostics.
- عدم قبول header مزور لصيغة أضعف.
- عدم تخطي HMAC/envelope validation عبر استدعاء parser مباشرة من مسار التخزين.
- التحقق من عدم إسقاط/تحويل بيانات حساسة أثناء التوافق.
- اختبار بيانات مشوهة مصممة لاستهلاك CPU أو الذاكرة.

### 15.5 Compatibility — ترحيل التنسيقات

- fixtures ثابتة لكل إصدار تاريخي مدعوم.
- round-trip بعد استيراد الملف القديم إلى التنسيق الحالي.
- رفض الملفات ذات secrets غير المحمية.
- رفض checksum/envelope الفاسد في طبقة التخزين.
- اختبار أن إصداراً غير مدعوم لا يُفسر كتخطيط legacy آخر.
- عدم تغيير قيمة أو نوع أو مفتاح في migration.
- إعادة تحميل snapshot الناتج ومقارنة القيم والـrevision والـformat metadata.

### 15.6 Concurrency وFuzzing

- استدعاءات متوازية على نفس instance وعلى instances مختلفة.
- تأكيد عدم وجود shared cursor أو data race.
- fuzzing للـheaders والtokens والأطوال والـnesting والـescaping.
- sanitizers حيث تتوفر: ASan/UBSan/TSan.
- timeout وmemory budget لاختبارات fuzz regression.
- كل crash أو hang أو input يؤدي إلى تجاوز حدود الموارد يتحول إلى regression fixture.

### 15.7 Integration

- FileConfigurationStore يرفض envelope غير سليم قبل Deserialize.
- FileConfigurationStore يمرر payload الصحيح فقط.
- ConfigurationService::Load لا ينشر state عند فشل parse أو schema validation.
- فشل التحميل لا يمحو الحالة الصحيحة السابقة ولا يغير revision.
- legacy load ثم atomic save ثم reload يحافظ على القيم.
- package consumer يستطيع تضمين الترويسة واستخدام API بعد التثبيت.

## 16. معايير القبول Definition of Done

لا يعتبر المكوّن مكتملاً إلا عند تحقق جميع البنود:

- [ ] API عامة صغيرة وواضحة وموثقة.
- [ ] كل صيغة مدعومة محددة بإصدار وقواعد grammar موثقة.
- [ ] لا يوجد format guessing أو fallback غير محدد.
- [ ] root Object إلزامي.
- [ ] كل الأنواع typed محفوظة دون loss.
- [ ] duplicate keys وtrailing bytes والـtruncation مرفوضة.
- [ ] كل حدود الموارد تطبق قبل التخصيص/recursion.
- [ ] الأخطاء منظمة ولا تحتوي على قيم أو أسرار.
- [ ] parser لا يقوم بـI/O أو crypto أو authorization أو schema mutation.
- [ ] serializer/deserializer round-trip متوافقان.
- [ ] legacy compatibility موثقة ومغطاة بـfixtures.
- [ ] تحميل الملف يمر من envelope verification قبل payload parsing.
- [ ] schema/context validation تحدث قبل نشر snapshot.
- [ ] اختبارات Unit/Negative/Boundary/Security/Compatibility/Concurrency/Fuzz/Integration مسجلة فعلياً في CMake/CTest حيث ينطبق.
- [ ] توثيق الاختبارات يميز بين المصدر الموجود والاختبار المبني والمنفذ والنتيجة المثبتة.
- [ ] الترويسة مثبتة ضمن package consumer ولا تعتمد على include path داخلي.
- [ ] لا توجد ادعاءات عن نجاح اختبار لم يُشغّل.

## 17. ما يجب ألا يصبح عليه هذا المكوّن

يجب رفض التصاميم التالية:

- parser عام يقبل أي صيغة غير معروفة عبر تخمينات متسلسلة.
- parser يقرأ الملفات أو يكتبها بنفسه.
- parser يدمج القيم الافتراضية أو layers أو profiles.
- parser يتجاوز schema validation أو يطبق unknown keys policy بنفسه.
- parser يفك الأسرار أو يطبعها أو يعيدها كـplaintext غير محكوم.
- parser يتجاهل حقولاً غير مفهومة أو يبدل نوعها بصمت.
- parser يقبل duplicate keys ويترك اختيار القيمة لـmap insertion order.
- parser يعيد شجرة جزئية عند الفشل.
- parser يعتمد على locale أو حالة global.
- parser يستخدم recursion بلا حد أو يخصص وفق count غير موثوق.
- parser يخلط payload format مع snapshot envelope.
- parser يعتبر نجاح التحليل دليلاً على سلامة الملف أو صحة الإعدادات أو أحقية المستخدم.

## 18. مراجع الوحدة

- `ConfigurationSerializer.hpp` — الواجهة المقابلة للتسلسل.
- `ConfigurationValue.hpp` — أنواع البيانات الداخلية.
- `ConfigurationResult.hpp` و`ConfigurationError.hpp` — نتيجة العمليات وأخطاءها.
- `ConfigurationSchema.hpp` و`ConfigurationValidator.hpp` — التحقق الدلالي بعد التحليل.
- `ConfigurationStore.hpp` و`src/Persistence/FileConfigurationStore.cpp` — envelope والتخزين والتحقق من السلامة.
- `ConfigurationService.hpp` — orchestration والتحميل والنشر.
- `Documentation/TECHNICAL_CONTRACTS.md` — العقود الفنية وحالة ما ثبت من التنفيذ.
- `Documentation/DECISIONS.md` — قرارات التصميم وحدودها.
- `Tests/TEST_MATRIX.md` — تصنيف مصادر الاختبارات النشطة والمؤرشفة.
- `Tests/Compatibility/ConfigurationFormatMigrationTests.cpp` — اختبارات تكامل صيغ التوافق والتحميل عبر الخدمة.

---

**الخلاصة المعمارية:** ConfigurationDeserializer هو محلّل payload typed محدود الموارد، عديم الحالة، حتمي، لا ينفذ I/O ولا يملك صلاحيات أمنية ولا يقرر صلاحية إعدادات المجال. ينتج شجرة typed كاملة أو خطأً آمناً؛ ثم تتولى طبقات التخزين والتحقق والترحيل والخدمة مسؤولياتها المنفصلة قبل نشر أي إعداد.
