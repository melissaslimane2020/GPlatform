# المواصفات الهندسية وخطة الارتقاء الاحترافية — TransactionalSceneSave

> **نوع الوثيقة:** تدقيق معماري ومواصفات هدف وخطة تنفيذ  
> **المستوى:** Level 3 — 3D World and Scenes  
> **الوحدة المالكة:** Levels/Level_3_3D_World_and_Scenes/TransactionalSceneSave/  
> **الحالة:** وثيقة تخطيط ومراجعة؛ لا تعني أن المتطلبات المستقبلية منفذة.

---

## 1. الملخص التنفيذي

يجب أن يكون **TransactionalSceneSave** حدّ المعاملة الموثوق الذي يحوّل حفظ المشهد من عملية كتابة ملف عادية إلى عملية ذات نتيجة محددة وقابلة للتحقق والاسترداد. لا يكفي أن تنجح دالة الكتابة؛ يجب أن نعرف أي جيل من المشهد أصبح معتمداً، وهل بقي الجيل السابق سليماً، وهل يمكن استعادة الحالة بعد انقطاع التطبيق أو امتلاء القرص أو تلف البيانات أو فشل التحقق.

الهدف النهائي: ألا يفقد المستخدم آخر نسخة صحيحة بسبب محاولة حفظ فاشلة، وأن يعني كل نجاح معلن أن الملف الجديد كُتب وثُبّت وتحقق منه، وأن ينتج عن كل فشل تقرير واضح وحالة قابلة للاسترداد.

**التوصية المعمارية:** الإبقاء على هذه الوحدة باعتبارها المالك الوحيد لمنطق المعاملات، مع فصل orchestration عن serialization وfilesystem وrecovery history. تطويرها تدريجياً من آلية Windows الحالية التي تعتمد على ملف احتياطي واحد وقفل داخل العملية إلى بروتوكول حفظ موثق، متعدد المنصات، قابل للاسترداد بعد crash، قابل للاختبار بحقن الأعطال، ومتوافق مع الحفظ المتزامن وغير المتزامن.

لا توجد تقنية تجعل التخزين آمناً بصورة مطلقة على كل جهاز ونظام ملفات. يجب وصف الضمانات بدقة وفق قدرات نظام الملفات، وعدم الادعاء بمتانة لم يتم التحقق منها.

## 2. ما يحتويه المستوى حالياً — حسب فحص ملفات main

تحتوي الوحدة حالياً على:

| العنصر | الموجود حالياً | التقييم |
|---|---|---|
| include/GPlatform/Scene/TransactionalSceneStore.hpp | واجهة TransactionalSceneStore وتقرير TransactionalSceneSaveReport | موجود؛ التنفيذ inline داخل header |
| README.md | الملكية، العقد، المستهلكون، الحدود والمنصة | موجود |
| docs/TRANSACTIONAL_SCENE_SAVE.md | خطوات المعاملة والضمانات وحدودها | موجود |
| tests/TransactionalSceneStoreTests.cpp | اختبارات commit والنسخة السابقة وفشل serialization، مع حالات أمنية إضافية | موجود؛ ليس كل الاختبارات مستدعياً من main |
| CMakeLists.txt | هدف GPlatform::TransactionalSceneSave وتسجيل اختبار مستقل عند تفعيل الاختبارات | موجود |

### 2.1 السلوك الموجود في التنفيذ الحالي

1. يستخدم std::mutex ثابتاً لتسلسل عمليات الحفظ داخل العملية الحالية.
2. ينشئ مجلد الوجهة عند الحاجة.
3. إذا كان الملف موجوداً، يحاول تحميله أولاً؛ ويرفض الكتابة فوق ملف لا يمكن قراءته.
4. ينسخ الجيل السابق إلى ملف مرحلي مجاور للوجهة، ثم يقرأ النسخة المرحلية للتحقق منها.
5. ينقل النسخة المرحلية إلى .txn.bak باستخدام MoveFileExW مع MOVEFILE_REPLACE_EXISTING وMOVEFILE_WRITE_THROUGH.
6. يطلب من SceneSerializer كتابة المشهد الجديد.
7. يعيد قراءة الملف الجديد ويتحقق من تطابق scene.id قبل إعلان النجاح.
8. عند فشل التحقق بعد الكتابة، يحاول استعادة النسخة الاحتياطية والتحقق منها.
9. في أول حفظ، يحاول حذف الملف الجديد غير الصالح إذا فشل التحقق.
10. يعيد تقريراً يتضمن الوجهة والنسخة الاحتياطية وحالة الحفظ والاستعادة ورسالة الخطأ.

### 2.2 ما الذي لا يقدمه حالياً

- لا يقدم قفل ملفات بين العمليات أو بين نسختين مستقلتين من التطبيق.
- لا يقدم سجلاً دائماً للمعاملات (journal) يتيح إعادة بناء القرار بعد انهيار التطبيق في منتصف العملية.
- لا يقدم تاريخ نسخ احتياطية متعدد الأجيال؛ .txn.bak يمثل الجيل السابق المباشر فقط.
- لا يقدم سياسة موحدة متعددة المنصات؛ التنفيذ الحالي يعتمد صراحة على Win32 وMSVC.
- لا يقدم في التقرير حالة تفصيلية كافية لكل مرحلة، أو معرف معاملة، أو checksum وحجم وزمن وسبب فشل مصنف.
- لا تظهر في العقد الحالي سياسة صريحة للتعارض بين حفظين مبنيين على نسختين مختلفتين من المشهد.
- لا تظهر آلية معلنة لتنظيف الملفات المرحلية القديمة بعد crash.
- لا توجد في الملفات التي فُحصت اختبارات معلنة لتوقف العملية عند كل نقطة حرجة، أو امتلاء القرص، أو فشل flush، أو التنافس بين عمليتين.
- لا يوجد في هذه الوحدة وحدها ما يثبت توافقها مع Android أو Linux أو macOS.
- لا يثبت وجود header أو اختبار وحده أن كل مسار تشغيل أو مستهلك فعلي يمر عبر الوحدة؛ يجب تدقيق مسارات الاستدعاء الفعلية عند التنفيذ.

## 3. ملاحظات تدقيق مهمة قبل اعتبار النظام مكتملاً

هذه ملاحظات على الملفات التي تمت مراجعتها، وليست ادعاءً بأن جميع مشكلات المستودع قد حُصرت:

### 3.1 الاختبارات غير المستدعاة

تحتوي TransactionalSceneStoreTests.cpp على الدالة TestMalformedAndOversizedArchivesAreRejectedBeforeCommit، لكن main() الحالي يستدعي اختبار commit واختبار فشل المعاملة فقط. لذلك وجود الدالة لا يعني أنها تعمل ضمن الاختبار المسجل. يجب إضافة استدعائها، وتقسيم الاختبارات إلى حالات مستقلة أو إبقاء runner يستدعيها كلها، والتحقق من ظهورها فعلياً في تقرير الاختبارات.

### 3.2 حدود القفل

القفل الحالي يحمي الاستدعاءات التي تستخدم نفس static mutex داخل العملية الواحدة فقط. لا يمنع تطبيقاً آخر أو نسخة ثانية من GPlatform من تعديل الملف نفسه. يجب إضافة قفل بين العمليات أو آلية optimistic concurrency تعتمد على generation/revision token، وفق المنصة.

### 3.3 نافذة الانهيار بين المراحل

تسلسل النسخ والكتابة والاستعادة مفيد ضد بعض أخطاء الكتابة، لكنه لا يكفي وحده لإثبات التعافي بعد crash في كل نقطة. مثال: قد تتوقف العملية بعد ترقية النسخة الاحتياطية وقبل اكتمال الملف الجديد. يجب أن يستطيع التشغيل التالي فحص transaction journal والملفات المرحلية وتحديد الجيل الصحيح دون تخمين أو حذف متسرع.

### 3.4 سلامة الملف ليست سلامة الهوية وحدها

مطابقة scene.id شرط ضروري لكنها ليست كافية. ينبغي التحقق من schema version وrevision وchecksum وعدد الكيانات والروابط المرجعية والمكونات المطلوبة والحدود القصوى للحجم وعدم وجود معرفات مكررة أو بيانات غير صالحة.

### 3.5 التقرير ونتيجة rollback

إذا فشلت الاستعادة، يجب ألا يقتصر الأمر على نص خطأ. يلزم status صريح مثل RollbackFailed، ومسارات كل الملفات الباقية، وهل الجيل السابق ما زال موجوداً، وما الإجراء الآمن التالي. لا تحذف النسخة الاحتياطية الوحيدة السليمة تلقائياً.

### 3.6 قابلية الاختبار

التنفيذ الحالي يستدعي Win32 مباشرة داخل منطق المعاملة؛ وهذا يجعل محاكاة أخطاء filesystem صعبة. يجب إدخال واجهة filesystem صغيرة قابلة للحقن، حتى يمكن للاختبارات فرض فشل copy/rename/flush/read/lock في أي خطوة دون الاعتماد على ظروف جهاز عشوائية.

### 3.7 اتساق ملفات التوثيق

يجب إبقاء README والوثيقة التقنية متوافقين مع التنفيذ الفعلي. أي ضمان لم يُختبر أو لا تدعمه المنصة يجب أن يوصف كهدف أو قيد، لا كضمان منجز.

## 4. المسؤولية الدقيقة وحدود الملكية

### 4.1 ما تملكه هذه الوحدة

- إدارة lifecycle لمعاملة حفظ واحدة.
- التحقق من الجيل السابق قبل استبداله.
- إنشاء generation جديد بطريقة آمنة.
- إدارة ملفات staging وbackup وjournal التابعة لمعاملة الحفظ.
- التحقق بعد الكتابة وقبل إعلان النجاح.
- rollback/recovery الخاص بالمعاملة الجارية.
- قفل/تنسيق الكتابات إلى الوجهة وفق المنصة.
- تقرير نتيجة المعاملة وأسباب الفشل.
- اختبارات المعاملات وfault injection وعقد التكامل الخاص بهذه الوحدة.

### 4.2 ما لا تملكه هذه الوحدة

| المسؤولية | المالك المقترح |
|---|---|
| تحويل كائن Scene إلى bytes والعكس | SceneSerializer |
| التحقق البنيوي والدلالي من المشهد | SceneIntegrity / Scene validation contract |
| إنشاء snapshot immutable من world حي | المستهلك/طبقة scene snapshot |
| توقيت الحفظ وSave/Save As وإدارة current scene | SceneManager |
| queue وworker وcancellation للحفظ غير المتزامن | AsyncSceneSaver |
| تاريخ نقاط الاستعادة الطويل | SceneRecovery |
| ضغط/تحميل أجزاء العالم | WorldStreaming وما يملكه من بيانات |
| توزيع المشهد على الأجهزة أو الشبكة | نظام المزامنة المختص |
| اختيار واجهة المستخدم ومؤشرات التقدم | طبقة Editor/UI |

**قاعدة حاسمة:** لا تنشئ SceneManager أو AsyncSceneSaver أو SceneRecovery نسخة ثانية من transaction logic. يجب أن تستدعي هذه الوحدة عبر API عام واحد.

## 5. التصميم المستهدف

### 5.1 طبقات النظام

المخطط المعماري المقترح:

- Editor / Game / SceneManager / AsyncSceneSaver
- Immutable Scene Snapshot
- TransactionalSceneStore
- Transaction Coordinator / State Machine
- Validation + Journal + Concurrency
- SceneSerializer / SceneIntegrity
- ISceneFileSystem
- Backends: Win32 / POSIX / Android / منصات أخرى مدعومة
- Local durable storage

المسؤوليات:
- **Consumers:** تقرر متى تحفظ، وتجهز snapshot ثابتاً؛ لا تنفذ عمليات الملفات الحرجة بنفسها.
- **Transaction Coordinator:** يفرض انتقالات الحالات وترتيبها، ويمنع إعلان نجاح مبكر.
- **Serializer:** مسؤول عن format/version والقراءة والكتابة إلى stream أو buffer؛ لا يدير backup أو rollback.
- **Validator:** يتحقق من سلامة البايتات والبنية والمعنى والروابط.
- **Journal:** يسجل intent ومراحل المعاملة كي يمكن استكمال recovery بعد crash.
- **Concurrency:** يمنع lost updates والتنافس على الوجهة.
- **Filesystem adapter:** ينفذ العمليات الذرية والـflush والـlock وفق المنصة ويعلن ما يدعمه فعلياً.

### 5.2 نموذج حالات المعاملة

يجب أن يكون لكل معاملة معرف فريد وانتقالات صريحة:

Created → SnapshotCaptured → Validated → Staged → PreviousGenerationProtected → JournalPrepared → NewGenerationWritten → Flushed → ReadBackVerified → Committed

مسارات الفشل:
- ValidationFailed: لم تتغير الوجهة.
- StageFailed: لم تتغير الوجهة، والملفات المؤقتة تنظف بأمان.
- WriteFailed: يبقى الجيل السابق صالحاً.
- FlushFailed: لا يعلن نجاح؛ يستمر recovery وفق ما يمكن إثباته.
- ReadBackFailed: استعادة الجيل السابق والتحقق منه.
- RollbackFailed: حالة حرجة؛ الاحتفاظ بكل الأدلة والنسخ المتاحة.
- RecoveryRequired: اكتشاف journal/ملفات مرحلية بعد restart يتطلب قرار recovery آلياً محافظاً أو تقريراً للمستخدم.

لا يسمح بالانتقال من NewGenerationWritten إلى Committed إلا بعد استكمال التثبيت والتحقق المطلوبين.

### 5.3 بروتوكول commit المقترح

1. التحقق من المسار والوجهة والصلاحيات والمساحة المتاحة بقدر ما تسمح به المنصة.
2. أخذ snapshot immutable من العالم على thread المالك؛ لا تقرأ mutable ECS/world structures عشوائياً من worker.
3. التحقق المسبق من scene identity وschema والمرجعيات والحدود.
4. الحصول على lock للوجهة أو التأكد من expected revision لمنع الكتابة فوق تحديث أحدث.
5. إنشاء transaction ID وكتابة journal intent.
6. كتابة generation جديد إلى ملف مرحلي فريد في نفس volume/partition متى كان ذلك مطلوباً للذرية.
7. flush للملف المرحلي وفق ضمانات المنصة، ثم إغلاقه.
8. قراءة الملف المرحلي والتحقق من checksum وschema وscene ID والـrevision والعلاقات.
9. حماية الجيل السابق: إما generation immutable باسم revision، أو backup موثق، دون إتلاف آخر نسخة صحيحة.
10. ترقية generation الجديد إلى الاسم المعتمد بعملية ذرية مدعومة من المنصة، أو تحديث manifest/pointer ذري.
11. flush للبيانات والـdirectory metadata عندما تدعم المنصة ذلك، وتوثيق حدود الضمان.
12. إعادة قراءة الوجهة المعتمدة والتحقق منها.
13. كتابة journal commit marker وتثبيته.
14. تحديث التقرير وإطلاق event نجاح واحد فقط.
15. تنظيف الملفات القديمة وفق retention policy؛ لا تنظف أي ملف مطلوب لإتمام recovery.

**ملاحظة:** لا تفترض أن rename ذري أو durable بالطريقة نفسها على كل أنظمة الملفات. يجب أن يعرّف كل backend قدراته وأن تكون سياسة fallback صريحة.

### 5.4 نموذج التخزين الموصى به

على المدى المتوسط، الأفضل اعتماد generations غير قابلة للتعديل مع manifest صغير يحدد الجيل الحالي، بدلاً من الاعتماد على ملف أساسي واحد ونسخة backup واحدة فقط.

هيكل توضيحي:

    Scenes/
      <scene-guid>/
        manifest
        generations/
          <revision-000041>.scene
          <revision-000042>.scene
        transactions/
          <transaction-id>.journal
        staging/
          <transaction-id>.tmp
        recovery/
          <recovery-point-id>.scene

- لا تعِد استخدام generation ID.
- لا تحذف generation الذي يشير إليه manifest الحالي.
- لا تحذف آخر generation معروف صالح.
- اجعل manifest قابلاً للتحقق ويحتوي scene GUID وrevision وschema version وcontent hash.
- لا تجعل أسماء الملفات وحدها دليلاً على صلاحيتها؛ تحقق من المحتوى.
- لا تعتبر هذا التخطيط مطبقاً حالياً؛ إنه التصميم المستهدف.

## 6. ملفات ومكونات موصى بإضافتها

الأسماء التالية مقترحة، ويجب فحص الملفات والواجهات الموجودة في المستودع قبل إنشاء أي ملف حتى لا تتكرر المسؤولية أو ينشأ مصدر حقيقة ثانٍ.

| الملف المقترح | المسؤولية |
|---|---|
| src/TransactionalSceneStore.cpp | نقل التنفيذ من header إلى implementation واضح |
| include/GPlatform/Scene/SceneSaveTransaction.hpp | نموذج المعاملة وحالاتها ونتيجتها |
| include/GPlatform/Scene/SceneSaveOptions.hpp | خيارات الحفظ وسياسة التحقق والاحتفاظ |
| include/GPlatform/Scene/ISceneFileSystem.hpp | واجهة عمليات الملفات والـflush والـlocks |
| include/GPlatform/Scene/ISceneFileLock.hpp | عقد القفل بين العمليات |
| include/GPlatform/Scene/SceneTransactionJournal.hpp | صيغة journal وإصداراتها |
| include/GPlatform/Scene/SceneGenerationManifest.hpp | manifest للجيل الحالي والإصدارات |
| include/GPlatform/Scene/SceneSaveResult.hpp | نتيجة typed مستقلة عن النصوص |
| src/SceneTransactionRecovery.cpp | استعادة المعاملة غير المكتملة بعد restart |
| src/SceneSaveDiagnostics.cpp | تشخيص أسباب الفشل ومقاييس الحفظ |
| platform/windows/WindowsSceneFileSystem.cpp | backend Windows |
| platform/posix/PosixSceneFileSystem.cpp | backend POSIX إن كان ضمن منصات الدعم |
| platform/android/AndroidSceneFileSystem.cpp | backend Android وفق sandbox وواجهات التخزين المعتمدة |
| tests/SceneTransactionFaultInjectionTests.cpp | فرض الفشل في كل نقطة حرجة |
| tests/SceneTransactionCrashRecoveryTests.cpp | محاكاة restart/recovery |
| tests/SceneTransactionConcurrencyTests.cpp | التنافس داخل العملية وبين العمليات |
| tests/SceneTransactionPropertyTests.cpp | خصائص invariants ومدخلات عشوائية |
| docs/TRANSACTION_FORMAT_AND_COMPATIBILITY.md | schema evolution والتوافق والترحيل |
| docs/FAILURE_MATRIX_AND_RECOVERY.md | جدول الأعطال وقرارات recovery |
| docs/PLATFORM_DURABILITY_MATRIX.md | ضمانات كل backend ونظام ملفات |
| docs/SECURITY_AND_THREAT_MODEL.md | حدود الثقة والملفات غير الموثوقة |
| docs/PERFORMANCE_BENCHMARKS.md | قياس الأداء والذاكرة والأحجام |

لا تضف كل هذه الملفات دفعة واحدة لمجرد استكمال القائمة. أنشئ الملف عندما توجد مسؤولية حقيقية، implementation فعلي، واختبار يثبتها. إذا كانت واجهة مناسبة موجودة في نظام آخر، استورد عقدها ولا تنسخها.

## 7. متطلبات الجودة الوظيفية

### 7.1 سلامة البيانات

- لا تستبدل ملفاً موجوداً غير قابل للتحقق.
- لا تعلن نجاحاً قبل read-back verification.
- حافظ على آخر generation معروف صالح طوال المعاملة.
- لا تترك live Scene في حالة نصف محملة عند فشل deserialize.
- تحقق من checksum/hash وschema version وscene GUID وrevision وأحجام البيانات.
- تحقق من الكيانات والمكونات والروابط المرجعية ومعرفات الأصول.
- ارفض الأرقام غير المحدودة أو غير الصالحة، القيم خارج الحدود، والتكرارات غير المسموحة.
- استخدم حدوداً للملف والسجلات والـstrings وعدد الكيانات قبل allocations الكبيرة.
- لا تسمح بمرجع asset غير موجود أن يتحول إلى pointer غير صالح؛ استخدم unresolved-reference report أو policy موثقة.

### 7.2 التزامن

- snapshot ثابت لا يتغير أثناء serialization.
- منع lost update باستخدام expected revision أو compare-and-swap للـmanifest.
- قفل cross-process عند الحاجة، مع timeout وowner metadata.
- تعريف سلوك cancellation: قبل commit يمكن الإلغاء؛ بعد نقطة commit الحرجة لا يجوز الإبلاغ عن إلغاء يوحي بأن الملف لم يتغير.
- ترتيب عمليات الحفظ لنفس scene GUID.
- دعم حفظ مشهدين مختلفين بالتوازي إذا كان backend يسمح بذلك، بدلاً من mutex عالمي يقيّد كل المشاهد.

### 7.3 Recovery

- اكتشاف journal غير مكتمل عند بدء التشغيل.
- التمييز بين staged generation صالح، committed generation، وملف مؤقت تالف.
- recovery idempotent: تكرار recovery لا يفسد الحالة.
- عدم حذف أي generation قبل التأكد من وجود بديل صالح.
- تسجيل قرار recovery وسببه ونتيجته.
- توفير وضع dry-run لتقرير ما سيحدث قبل تنفيذ تنظيف أو استعادة حساسة.
- السماح باستعادة نسخة محددة من SceneRecovery دون خلط تاريخها مع backup الفوري للمعاملة.

### 7.4 التقارير والمراقبة

يجب أن يتضمن SceneSaveResult على الأقل:
- transactionId وsceneGuid وtargetRevision وpreviousRevision.
- status typed enum، وليس boolean فقط.
- committed وpreviousGenerationPreserved وrollbackAttempted وrollbackVerified.
- destination وstagingPath وbackupPath وjournalPath.
- bytesWritten وserializationDuration وflushDuration وverificationDuration.
- errorCode وfailedStage وdiagnosticMessage.
- platformBackend وdurability capabilities المستخدمة.

لا تضع بيانات حساسة أو محتوى المشهد الكامل في logs. استخدم IDs ومسارات آمنة ومقاييس.

## 8. التوافق مع أنظمة Level 3

| النظام | عقد التكامل الصحيح |
|---|---|
| SceneManager | يطلب Save/Save As، يأخذ snapshot، يعرض النتيجة؛ لا ينفذ backup/rollback |
| AsyncSceneSaver | يلتقط snapshot على thread المالك، ثم يرسل immutable snapshot إلى نفس TransactionalSceneStore |
| SceneRecovery | يدير نقاط استعادة متعددة الأجيال؛ يستخدم تنسيق generation والتحقق المتفق عليه |
| DifferentialSceneSnapshots | يوفر snapshots/deltas إن كان مناسباً؛ يجب أن يكون generation الناتج قابلاً للتحقق قبل commit |
| SceneSerializer | يملك serialization format وversioning؛ لا يملك سياسة transaction |
| SceneIntegrity | يملك checksum والتحقق من حدود الملف والبيانات |
| WorldPersistence | يحدد ما يدخل في persistent world state؛ لا يكرر transaction protocol |
| WorldStateSynchronization | يحدد revisions/conflict policy عند مشاركة حالة العالم |
| AsyncSceneLoading | يقرأ generation مكتملاً ومتحققاً منه فقط، ولا يقرأ staging غير معتمد |

**مبدأ التكامل:** TransactionalSceneSave لا يصبح مخزناً عاماً لكل أنواع بيانات GPlatform. نطاقه هو معاملة حفظ ملفات المشاهد؛ تخزين الأصول والإعدادات والفيديو وبيانات المستخدم تبقى في أنظمتها المالكة.

## 9. الأمن والمتانة

يجب اعتبار ملفات المشاهد المستوردة أو المستعادة مدخلات غير موثوقة، حتى لو كانت داخل مجلد المشروع.

- تحقق من magic/header وversion قبل parsing.
- ضع سقفاً للحجم الكلي وحجم كل record وعدد العناصر والعمق.
- امنع integer overflow وallocation bombs وpath traversal.
- لا تتبع symlinks أو reparse points بشكل يسمح باستبدال ملف خارج مجلد المشاهد دون سياسة صريحة.
- طبّق صلاحيات الملفات المناسبة ولا تكتب إلى مسارات غير موثوقة.
- استخدم checksum لاكتشاف التلف العرضي؛ وإذا كان نموذج التهديد يتضمن التلاعب المتعمد، فـhash غير المفتاحي لا يثبت الأصالة، ويجب تقييم توقيع/MAC وإدارة المفاتيح.
- لا تستخدم checksum وحده بديلاً عن schema validation.
- لا تحذف ملفات recovery عند خطأ غير مفهوم.
- لا تعرض تفاصيل داخلية حساسة في رسائل المستخدم.

## 10. الأداء وقابلية التوسع

- قياس زمن snapshot وserialization والكتابة والـflush والقراءة والتحقق كل على حدة.
- تجنب نسخ المشهد عدة مرات في الذاكرة.
- دعم streaming serialization للمشاهد الكبيرة إذا كان format يسمح.
- يمكن استخدام compression اختياري مع تحديد الخوارزمية والإصدار والتحقق من الحجم بعد فك الضغط.
- لا تستخدم delta save كبديل عن full verified generation؛ يجب وجود checkpoint كامل صالح.
- اجعل retention قابلاً للضبط مع حماية آخر عدد محدد من generations.
- لا تجعل الحفظ غير المتزامن يقرأ world mutable من worker.
- اختبر مشاهد صغيرة ومتوسطة وكبيرة جداً وقياس peak memory.
- لا تضع أرقام أداء مستهدفة قبل جمع baseline على أجهزة Desktop وAndroid فعلية.

## 11. خطة التنفيذ ذات الأولوية

### المرحلة 0 — تثبيت العقد وإغلاق الثغرات الحالية

- توحيد README والوثيقة التقنية مع التنفيذ.
- إضافة استدعاء اختبار malformed/oversized إلى runner أو تحويله لاختبار مستقل.
- التحقق من تسجيل الاختبارات وتشغيلها فعلياً في بيئة Windows مدعومة.
- تدقيق SceneSerializer وSceneIntegrity وSceneManager وAsyncSceneSaver ومسارات الاستدعاء.
- إضافة اختبارات للوجهة الفارغة، المجلد غير القابل للكتابة، الملف السابق التالف، backup موجود، فشل copy/rename، وفشل read-back.
- توثيق Windows-only الحالي بوضوح في مستوى التكامل الأعلى.

**بوابة الخروج:** كل اختبار مسجل يعمل ويثبت invariant محدداً؛ لا ادعاء بتغطية غير موجودة.

### المرحلة 1 — فصل التنفيذ وحقن filesystem

- نقل implementation إلى src/ مع إبقاء public header صغيراً.
- إنشاء ISceneFileSystem وbackend Windows مطابق للسلوك الحالي.
- إدخال fake filesystem للاختبارات.
- استبدال boolean-only API بنتيجة typed مع الحفاظ على compatibility adapter عند الحاجة.
- إضافة transaction ID وstage/error code.

**بوابة الخروج:** كل عمليات الملفات تمر عبر adapter واحد، والاختبارات تستطيع فرض فشل كل عملية.

### المرحلة 2 — Crash consistency وjournal

- تعريف journal versioned.
- تسجيل intent وstaging وverified وcommit marker.
- تنفيذ startup recovery idempotent.
- تعريف سياسة الملفات اليتيمة والتنظيف الآمن.
- اختبار الانقطاع بعد كل انتقال من انتقالات المعاملة.

**بوابة الخروج:** كل نقطة crash تنتج إما الجيل القديم المعتمد أو الجيل الجديد المعتمد أو حالة recovery واضحة بلا فقدان آخر generation صالح.

### المرحلة 3 — Concurrency وgeneration manifest

- قفل بين العمليات أو expected-revision protocol.
- manifest ذري ومتحقق منه.
- منع stale writer من استبدال revision أحدث.
- اختبار عمليتين وعمليات حفظ متزامنة للمشهد نفسه ومشاهد مختلفة.

**بوابة الخروج:** لا lost update صامت ولا فساد عند التنافس.

### المرحلة 4 — منصات إضافية

- تحديد قائمة المنصات المدعومة رسمياً.
- backend لكل منصة مع durability capability matrix.
- عدم استخدام Win32 داخل core transaction coordinator.
- اختبارات على أنظمة الملفات والمنصات المستهدفة.
- Android: احترام app sandbox وscoped storage وقيود lifecycle، وعدم افتراض أن desktop path semantics تنطبق.

**بوابة الخروج:** كل منصة مدعومة لديها backend واختبارات موثقة؛ المنصة غير المدعومة تفشل برسالة صريحة لا بمحاكاة نجاح.

### المرحلة 5 — الإنتاجية والمراقبة

- fault injection وproperty-based tests.
- fuzzing لمدخلات serializer/journal/manifest.
- benchmarks وmemory profiling.
- diagnostics وتقرير recovery للمستخدم.
- توثيق migration من الصيغة الحالية إلى generation manifest.
- اختبار رجوع compatibility مع ملفات المشاهد القديمة.

**بوابة الخروج:** موافقة على معايير القبول أدناه، مع أدلة تشغيل فعلية.

## 12. مصفوفة الاختبارات المطلوبة

| الفئة | الحالات الأساسية |
|---|---|
| Commit | أول حفظ، استبدال مشهد موجود، Save As، ملف كبير |
| Validation | scene ID خاطئ، schema غير مدعوم، checksum خاطئ، مرجع مفقود |
| Filesystem | disk full، permission denied، path missing، rename failure، copy failure، flush failure |
| Crash | توقف بعد journal intent، أثناء staging، بعد backup، بعد write، بعد flush، بعد manifest switch، قبل commit marker |
| Rollback | backup صالح، backup تالف، فشل restore، تحقق restore فاشل |
| Concurrency | threadان، عمليتان، stale revision، save لنفس الوجهة، save لوجهتين |
| Security | path traversal، symlink/reparse point، oversized file/record، integer overflow، malformed journal |
| Recovery | journal مكتمل، journal مبتور، stage صالح، stage تالف، manifest تالف، recovery مكرر |
| Compatibility | ملفات schema قديمة، ترقية schema، رفض version أحدث بوضوح |
| Performance | مشهد صغير/متوسط/ضخم، peak memory، زمن flush والتحقق |

يجب أن يكون لكل اختبار اسم واضح ونتيجة قابلة للتكرار، وأن ينظف ملفاته المؤقتة حتى عند الفشل. استخدم مجلد اختبار فريداً لكل test لتجنب تعارض أسماء الملفات الثابتة عند التشغيل المتوازي.

## 13. معايير القبول النهائية

لا يصنف النظام Production-Ready حتى تتحقق جميع الشروط التالية:

- [ ] لا يمكن لعملية save فاشلة إتلاف آخر generation صالح.
- [ ] النجاح يعني أن generation المعتمد اجتاز read-back verification.
- [ ] كل مرحلة حرجة لها failure path واختبار.
- [ ] recovery بعد crash موثق وidempotent.
- [ ] يوجد منع مثبت لـlost updates بين العمليات.
- [ ] serializer والtransaction coordinator والfilesystem مفصولة المسؤوليات.
- [ ] platform capabilities موثقة ولا توجد ادعاءات ذرية/متانة غير مثبتة.
- [ ] schema/version migration مدعوم ومختبر.
- [ ] التقارير typed وتحدد موضع الفشل ومسارات recovery.
- [ ] الاختبارات الأمنية والحدود والحالات العدائية مسجلة وتعمل.
- [ ] اختبارات التكامل تثبت أن SceneManager وAsyncSceneSaver يستعملان نفس API.
- [ ] SceneRecovery يحتفظ بتاريخ طويل دون تضارب مع rollback الفوري.
- [ ] لا توجد ملفات مكررة أو منطق transaction موازٍ خارج الوحدة.
- [ ] الأداء والذاكرة مقاسان على المنصات المعتمدة.
- [ ] README والوثائق وCMake والتطبيق الفعلي متوافقة.

## 14. قواعد التنفيذ داخل مستودع GPlatform

1. المستودع الرسمي: https://github.com/melissaslimane2020/GPlatform.
2. جميع التعديلات مباشرة على main فقط؛ يمنع إنشاء فرع أو الانتقال إلى فرع آخر.
3. بعد أي push/commit لا تشغّل أو تعِد تشغيل أو تحفّز GitHub Actions أو أي workflow بأي وسيلة. تشغيل workflows متروك للمستخدم يدوياً.
4. لا تنقل ملكية الوحدة ولا تنشئ نسخة موازية من TransactionalSceneSave.
5. لا تعدّل أنظمة أعلى أو أدنى المستوى دون عقد تكامل واضح واحترام اتجاه الاعتماد.
6. لا تعلن أن ميزة نُفذت إلا إذا كانت متصلة بمسار الاستخدام الحقيقي.
7. لا تدّعِ نجاح build أو tests أو runtime أو platform verification إلا بعد تشغيلها فعلياً وتسجيل النتيجة.
8. عند تعذر اختبار منصة، اذكر ذلك بوضوح وحدد ما تم فحصه وما لم يتم.
9. كل commit يجب أن يكون محدود النطاق، واضح الرسالة، ويحافظ على قابلية مراجعة التغيير.
10. لا تستبدل أو تحذف بيانات أو generations سليمة أثناء migration أو cleanup.

## 15. التوصية النهائية

الأفضل لـGPlatform ليس إضافة عشرات الملفات بسرعة، بل بناء **بروتوكول معاملات واحد** واضح وقابل للاختبار. الأولوية العملية هي: إصلاح تغطية الاختبارات الحالية، تدقيق تكامل المستهلكين، فصل filesystem، ثم journal وcrash recovery، ثم cross-process concurrency وgeneration manifest، وبعدها backends للمنصات والأداء.

أقوى معيار نجاح لهذا النظام بسيط: **بعد أي فشل يمكن إثباته، يجب أن يبقى لدينا مشهد صالح معروف، أو تقرير recovery صريح يحافظ على كل النسخ الممكنة دون تخمين أو حذف.** كل تصميم أو تحسين يجب أن يخدم هذا المعيار.

---

## 16. سجل المراجعة وحدود هذا التدقيق

استند هذا التقييم إلى الملفات التي تمت قراءتها في main ضمن الوحدة: README.md وCMakeLists.txt وTransactionalSceneStore.hpp وTRANSACTIONAL_SCENE_SAVE.md وTransactionalSceneStoreTests.cpp، وإلى قائمة محتويات المجلدات ذات الصلة.

لم يتم ضمن إعداد هذه الوثيقة تشغيل build أو test أو محاكاة crash أو اختبار منصة. كما أن وجود مستند يذكر تكامل SceneManager وAsyncSceneSaver لا يغني عن تتبع كل call site والتحقق من التنفيذ الفعلي. لذلك فإن هذه الوثيقة **مواصفات وتدقيق ساكن محدود النطاق** وليست شهادة اعتماد إنتاجي.
