# دليل Android Emulator: التكامل والاختبار الإنتاجي لألعاب GPlatform

## 1. الغرض والنطاق

يحدد هذا الدليل كيفية إدخال Android Emulator في منظومة تطوير وتصدير ألعاب GPlatform، وكيفية تحويله من أداة تشغيل يدوية إلى هدف اختبار افتراضي قابل للإدارة والتكرار والقياس والتكامل مع بقية المنصة.

المقصود ليس مجرد تشغيل نافذة هاتف افتراضي. التكامل الإنتاجي يجب أن يتيح:

- اكتشاف Emulator وSDK components المطلوبة والتحقق منها.
- إنشاء وإدارة Android Virtual Devices (AVDs) وصور النظام بطريقة مضبوطة وقابلة لإعادة الإنتاج.
- تشغيل الأجهزة الافتراضية وإيقافها وإعادة تهيئتها ومراقبة جاهزيتها.
- تثبيت APK أو APK set وتشغيل لعبة GPlatform والتحقق من أن Runtime وصل فعلاً إلى حالة الجاهزية.
- اختبار API levels وABIs وأحجام الشاشات والكثافات والاتجاهات وحالات الشبكة والحساسات والطاقة.
- اختبار Android lifecycle وinput وsurface وaudio وasset loading وrendering.
- جمع Logcat وcrash diagnostics ونتائج smoke tests وقياسات الأداء مع ربطها بإصدار اللعبة وإعداد الجهاز.
- العمل من Android Studio ومن CLI ومن بيئة اختبار آلية، دون جعل واجهة IDE شرطاً للتشغيل.
- التمييز الصريح بين ما يمكن إثباته بالمحاكي وما يحتاج إلى هاتف فعلي.

**حدود مهمة:** Android Emulator جهاز Android افتراضي يعمل على جهاز المضيف، وليس محاكاة كاملة لكل هاتف أو لكل GPU أو firmware أو driver أو modem أو audio path. نجاح الاختبار الافتراضي لا يثبت وحده التوافق على الأجهزة الفعلية أو جاهزية النشر.

## 2. مكانه في معمارية GPlatform

الموضع الوثائقي لهذا التكامل داخل Level 2 لأن Level 2 يملك أدوات Android export/toolchain/device orchestration. لكن ملكية المحاكي لا تنقل إليه مسؤوليات Runtime أو Renderer أو Audio.

| الجزء | المسؤولية المتعلقة بالمحاكي |
|---|---|
| Level 2: AssetCooking / Android Exporter | تجهيز الأصول، إنشاء مشروع Gradle، وصف artifact، toolchain validation، توفير أوامر الاختبار ونتائجها |
| Level 2: Android Toolchain Resolver | اكتشاف SDK وEmulator وsystem images وPlatform-Tools والتحقق من الإصدارات والمسارات |
| Level 2: Emulator/Device Orchestrator | تعريف أهداف الاختبار، تشغيل AVD، انتظار boot readiness، اختيار serial، تثبيت الحزمة، جمع الأدلة، التنظيف |
| Level 5: Rendering and 3D Engine | Vulkan/GLES backends، shaders، GPU resource lifecycle، renderer capability negotiation، قياسات الإطارات |
| Level 6: Game Runtime and Execution | GameActivity/Activity، lifecycle، native library loading، surface، input، runtime readiness، crash boundaries |
| Level 7: Audio | Android audio backend، focus، routing، interruption، latency وstream lifecycle |
| Level 10: Studio UI | اختيار AVD، عرض التوافق، بدء/إلغاء جلسة الاختبار، عرض السجل والتقارير وفتح Android Studio |
| Android Studio | Device Manager، AVD UI، تشغيل Debugger/Profiler/Logcat، واجهة تطوير وتشخيص |
| Gradle/AGP/NDK/CMake | بناء التطبيق والمكتبات الأصلية؛ لا يدير Emulator نفسه |

يجب أن يكون الربط بين المستويات عبر عقود عامة وإصدارات واضحة. لا يجوز أن يعتمد Level 2 على تفاصيل داخلية خاصة بـ Renderer أو Runtime أو Audio، ولا أن ينسخ تنفيذها إلى مجلد IDE.

## 3. دورة العمل الكاملة

المسار المرجعي المقترح:

1. ينشئ المطور مشروع اللعبة داخل GPlatform.
2. يختار Android target وإعدادات التصدير في Level 10.
3. يحضر Level 2 الأصول ويولد مشروع Android وملف export manifest.
4. يبني Gradle/AGP التطبيق، ويستدعي NDK/CMake للمكونات الأصلية.
5. يتحقق Artifact Validator من APK/APK set وpackage ID وversion وsigning وABIs والمكتبات.
6. يطلب Test Orchestrator هدف اختبار افتراضياً من Emulator Profile Catalog.
7. يتحقق Toolchain Resolver من Emulator executable وsystem image وADB وvirtualization support.
8. يشغل Orchestrator الـ AVD المحدد أو يعيد استخدام جلسة مسموح بها.
9. ينتظر boot completion ثم يتحقق من ADB state وAndroid API وABI والخصائص المتوقعة.
10. يثبت artifact المحدد على serial صريح، لا على أول جهاز متاح.
11. يشغل Activity المعلنة في export manifest.
12. ينتظر Runtime readiness signal من Level 6، لا مجرد ظهور process.
13. ينفذ smoke tests واختبارات المشهد والأصول والإدخال والصوت والرسوميات.
14. يجمع logs وcrashes وtest events والقياسات.
15. يوقف التطبيق وينظف الموارد المؤقتة وفق سياسة الجلسة.
16. يصدر تقريراً يربط commit/export/build/artifact/AVD/system image/test suite.
17. يعرض Level 10 النتيجة والقيود والتحذيرات دون تحويل NOT RUN إلى PASS.

يجب أن تكون لكل مرحلة حالة منفصلة، حتى يمكن تحديد إن كان الفشل في toolchain أو boot أو install أو launch أو runtime أو test أو cleanup.

## 4. مكونات Android Emulator التي يجب فهمها

### 4.1 Android Emulator binary

برنامج المحاكاة الذي يشغل صورة Android الافتراضية ويعرض أجهزة الإدخال والشاشة والحساسات والشبكة الافتراضية. يجب اكتشافه من Android SDK المعتمد، والتحقق من نسخته وقدرته على تشغيل AVD المطلوب.

لا تثبت نسخة Emulator داخل مستودع GPlatform ولا تضع binary في مجلد DOC أو القالب.

### 4.2 Android Virtual Device (AVD)

AVD هو تعريف جهاز افتراضي يحدد مجموعة خصائص الجهاز وصورة النظام وملفات الإعداد والتخزين الافتراضي. ليس هو صورة النظام نفسها، وليس APK، وليس Android Studio project.

يجب أن يتضمن تعريف AVD أو profile المرتبط به معلومات مثل:

- اسم منطقي ثابت للملف التعريفي.
- نوع/فئة الجهاز الافتراضي وحجم الشاشة.
- Resolution وdensity وorientation defaults.
- Android API level وsystem image package.
- ABI الخاص بصورة النظام.
- Google APIs أو Google Play image عند الحاجة الفعلية.
- RAM وVM heap وinternal storage وفق حدود المضيف.
- إعدادات الرسوميات والكاميرا والحساسات.
- سياسة snapshots وبيانات المستخدم.
- تصنيف الهدف: functional، compatibility، graphics، audio، performance، CI.

لا تربط الاختبارات باسم AVD اعتباطي أنشأه مطور محلياً. استخدم profile ID وخصائص مطلوبة، ثم resolve إلى AVD موجود أو أنشئ واحداً بطريقة مضبوطة.

### 4.3 System Image

صورة النظام تحدد نظام Android الذي يقلع داخل AVD. اختيارها يحدد API level وABI وبعض خصائص الخدمات المتاحة.

أنواع الصور قد تشمل صور AOSP أو Google APIs أو Google Play بحسب الحزم المتاحة لكل API/ABI. لا تفترض أن كل صورة تحتوي Google Play أو أن جميع الخدمات متاحة في كل صورة.

يجب التحقق من:

- package identifier الدقيق لصورة النظام.
- API level وrevision.
- ABI.
- نوع الصورة ومصدرها.
- توافقها مع Emulator version.
- قبول الترخيص وتوفر الحزمة.
- hash أو metadata موثوقة عند بناء cache داخلي.
- مساحة التخزين المطلوبة.

لا تعتمد على تنزيل system image غير مثبتة أو متغيرة في منتصف جلسة الاختبار. اجعل إعداد الصورة خطوة toolchain provisioning منفصلة عن تنفيذ الاختبار.

### 4.4 Hypervisor / VM acceleration

يستفيد Emulator من إمكانات المعالج الافتراضي للمضيف لتسريع تنفيذ النظام الضيف. تختلف الآلية حسب نظام التشغيل والمعالج وإعدادات BIOS/UEFI وميزات virtualization المتاحة.

على Toolchain Resolver أن يكتشف الدعم الفعلي ويعرض سبب التعذر. لا تفترض أن تفعيل خيار BIOS وحده كافٍ، ولا تفرض تغييرات على إعدادات المضيف تلقائياً.

يجب التفريق بين:
- VM acceleration: تسريع تنفيذ CPU/system guest.
- Graphics acceleration: تسريع عرض الرسوميات عبر GPU أو backend برمجي.

نجاح أحدهما لا يعني نجاح الآخر.

### 4.5 ADB

يظهر Emulator عادة كجهاز ADB مستقل له serial خاص. يستخدم ADB للتثبيت والتشغيل وقراءة Logcat والتحكم ببعض حالات الجهاز.

يجب أن ينسق Emulator Orchestrator مع ADB Orchestrator الموجود في دليل ADB رقم 16، وألا ينشئ server ownership متعارضاً أو يفترض serial ثابتاً.

## 5. تثبيت الأدوات وتجهيز محطة المطور

من Android Studio افتح SDK Manager وتحقق من تثبيت الحزم اللازمة وفق Compatibility Set الخاص بالمشروع:

- Android SDK Command-line Tools عند الحاجة إلى إدارة الحزم من CLI.
- Android SDK Platform للـ API المطلوب.
- Android SDK Platform-Tools، بما فيها ADB.
- Android Emulator.
- System image واحدة أو أكثر للأهداف المعتمدة.
- Build Tools وNDK وCMake بحسب متطلبات البناء.
- Android Studio Device Manager لإدارة AVDs بصرياً.

Android Studio ليس شرطاً لتشغيل اختبار CLI بعد توفير SDK وEmulator وAVD. يجب أن يستطيع Orchestrator العمل دون فتح IDE.

### 5.1 قواعد تثبيت آمنة

- استخدم SDK Manager أو آلية provisioning موثوقة ومراجعة.
- لا تخزن SDK أو system images أو AVD user data في Git.
- لا تنسخ مجلد AVD من جهاز إلى آخر كآلية توزيع مضمونة؛ قد يعتمد على host paths أو GPU أو إعدادات محلية.
- لا تستخدم `latest` في وصف متطلبات الاختبار.
- سجل الإصدارات الفعلية وpackage IDs وsystem image revision.
- لا تقم بتحديث Emulator أو system image أثناء جلسة اختبار نشطة.
- لا تنزل حزم النظام تلقائياً دون موافقة/سياسة واضحة من المستخدم أو مسؤول الجهاز.

روابط التثبيت الرسمية:
- https://developer.android.com/studio/install
- https://developer.android.com/studio/intro/update
- https://developer.android.com/studio/run/managing-avds
- https://developer.android.com/studio/run/emulator

## 6. إنشاء AVD من Android Studio

المسار العام:

1. افتح Android Studio.
2. افتح Device Manager من قائمة Tools أو من نافذة Running Devices وفق إصدار IDE.
3. اختر إنشاء Virtual Device.
4. اختر فئة/تعريف الجهاز المناسب لحجم الشاشة وخصائصه.
5. اختر System Image مطابقة لـ API level وABI المطلوبين.
6. نزّل الصورة إن لم تكن مثبتة، بعد التحقق من الحزمة والمساحة والترخيص.
7. راجع إعدادات الجهاز المتقدمة.
8. اضبط Graphics acceleration على Auto كبداية، ثم اختبر backend المعتمد على محطة التطوير.
9. اضبط RAM وStorage دون استنزاف موارد المضيف.
10. سمّ AVD باسم يعكس profile/API/ABI لا باسم شخصي أو غامض.
11. شغّل AVD وتحقق من اكتمال الإقلاع.
12. سجل metadata في ملف تعريف اختبار خارج AVD نفسه.

لا تجعل خطوات GUI هي المصدر الوحيد لتعريف مصفوفة الاختبار. يجب أن يكون لكل profile تمثيل قابل للقراءة والتحقق في Test Profile Catalog حتى يمكن إعادة إنشائه على محطة أخرى.

## 7. إدارة AVD من سطر الأوامر

توفر Android SDK أدوات لإدارة وتشغيل المحاكي من CLI. تتغير واجهات CLI مع إصدارات Android tooling؛ لذلك يجب على Resolver فحص الأدوات المتاحة ونسخها وhelp output قبل اختيار مسار التنفيذ.

توضح وثائق Android الحالية مسار `emulator` التقليدي، كما توثق Android CLI أحدث لإدارة emulator عبر أوامر مثل create/start/stop/list. لا تفترض أن الأمر الجديد متوفر على كل تثبيت، ولا تعتبر الأمر التقليدي متاحاً بلا تحقق. اعتمد Adapter يختار backend المدعوم فعلياً ويصدر ذلك في التقرير.

أمثلة شائعة للأداة التقليدية، بعد التحقق من المسار والإصدار:

```bash
emulator -list-avds
emulator -avd GPlatform_Phone_API_35
adb devices -l
```

بدء تشغيل AVD بخيارات محددة قد يكون بالشكل التالي:

```bash
emulator -avd GPlatform_Phone_API_35 -gpu auto
```

وفي بيئة بلا شاشة يمكن تشغيل نمط headless إذا كان إصدار Emulator المثبت يدعمه، مع اختبار الوصول عبر ADB. لا تنسخ هذه الأوامر حرفياً إلى كل host؛ يجب أن يبني Process Runner الوسائط كقائمة arguments منفصلة، لا كسلسلة shell قابلة للحقن.

### 7.1 التعامل مع تعدد الأجهزة

قد يكون متصلاً في الوقت نفسه:
- هاتف USB.
- هاتف Wi-Fi debugging.
- Emulator واحد أو أكثر.
- أجهزة افتراضية من جلسات مطورين آخرين.

لذلك يجب أن يكون اختيار الهدف صريحاً باستخدام serial الذي أعاده ADB بعد بدء الجهاز. لا تستخدم `adb install` دون `-s <serial>` عندما يكون تعدد الأجهزة ممكناً.

أمثلة تشخيصية:

```bash
adb devices -l
adb -s emulator-5554 shell getprop ro.build.version.sdk
adb -s emulator-5554 shell getprop ro.product.cpu.abi
adb -s emulator-5554 shell getprop sys.boot_completed
```

هذه الأوامر أمثلة توضيحية. يجب التحقق من exit code وstdout وstderr والمهلة الزمنية، وعدم الاعتماد على نص واحد إذا تغير سلوك النظام.

## 8. Emulator Profiles ومصفوفة الأجهزة

لا تنشئ AVD لكل تركيبة ممكنة من كل الخصائص. ذلك يضاعف وقت provisioning والتخزين والصيانة دون قيمة متناسبة. استخدم مصفوفة تمثل مخاطر المنتج.

مصفوفة ابتدائية مقترحة:

| Profile | الغرض | ما يجب تغطيته |
|---|---|---|
| Phone-Min-API | الحد الأدنى المدعوم | minSdk، الذاكرة، التوافق الأساسي |
| Phone-Current-API | API حديث | السلوك الافتراضي وقيود النظام الحديثة |
| Phone-Large-Screen | اختلاف الأبعاد | layout، viewport، density، input |
| Tablet | شاشة كبيرة | aspect ratio، UI scaling، rendering |
| x86_64-Dev | تطوير سريع على المضيف | دورة البناء والتشخيص |
| arm64-Target | صورة افتراضية ARM عند توفرها | توافق ABI والاعتماديات |
| Graphics-Validation | قدرات رسومية محددة | GLES/Vulkan حسب دعم الصورة والمضيف |
| CI-Headless | اختبارات آلية | boot/install/test/log collection دون واجهة |
| Google-Services | تكامل يحتاج خدمات Google | اختبار الخدمات فقط عند اعتمادها كمتطلب |

هذه أسماء/أدوار profiles مقترحة وليست قائمة AVDs موجودة فعلياً في المستودع. يجب تثبيت الدعم الفعلي حسب الصور المتاحة وقيود Emulator.

### 8.1 لا تخلط ABI المضيف مع ABI الضيف

قد يعمل Emulator على مضيف x86_64 ويشغل صورة x86_64، بينما artifact الذي يراد اختباره موجه إلى arm64-v8a. لا تفترض أن وجود صورة x86_64 يثبت صحة مكتبات arm64-v8a أو العكس.

يجب أن يسجل التقرير:
- Host architecture.
- Emulator binary architecture.
- Guest system image ABI.
- ABI الفعلي الذي اختاره Android لتحميل التطبيق.
- ABI entries الموجودة داخل APK أو APK set.
- ABI للمكتبات الأصلية المحملة.

اختبار ترجمة/ABI قد يتطلب صورة مناسبة أو جهازاً فعلياً. لا تعتبر ترجمة التطبيق أو وجود ملف .so اختبار تحميل ناجحاً.

## 9. إعدادات CPU والذاكرة والتخزين

AVD يستهلك موارد من جهاز المطور أو CI runner. ضبط الموارد المبالغ فيه قد يخفض الأداء الكلي أو يسبب فشل تشغيل أجهزة متعددة.

سياسة مقترحة:

- ابدأ بإعدادات AVD الافتراضية المتوافقة مع صورة النظام.
- قس استهلاك RAM وCPU على host خلال boot وtest.
- لا تخصص كل أنوية المضيف للمحاكي.
- احتفظ بهامش موارد لنظام التشغيل وGradle وCMake وAndroid Studio.
- راقب مساحة AVD userdata وcache.
- استخدم ملفات بيانات مستقلة لاختبارات التدمير وإعادة التهيئة.
- لا تشارك AVD واحداً بين جلسات متوازية تكتب على userdata نفسها.
- ضع حدوداً للعدد المتزامن من Emulator instances وفق موارد host.

اختبارات الذاكرة داخل Android guest لا تعادل قياس استهلاك الذاكرة على هاتف فعلي؛ توجد تكلفة افتراضية وذاكرة إضافية للمضيف والمحاكي.

## 10. تسريع الرسوميات واختيار GPU backend

هذه النقطة حاسمة لألعاب GPlatform ثلاثية الأبعاد.

يمكن للمحاكي استخدام GPU المضيف أو renderer برمجي. الخيارات الفعلية تختلف مع إصدار Emulator والمنصة والصورة. تتضمن الأوضاع الموثقة في الإصدارات الحديثة auto وhost وsoftware، وقد توجد backends برمجية مثل SwiftShader أو غيرها بحسب الإصدار.

### 10.1 سياسة الاختيار

- استخدم Auto كبداية عامة لأنه يختار وفق قدرات المضيف والتوافق.
- استخدم Host عندما تريد الاستفادة من GPU المضيف وتكون تعريفاته مستقرة ومدعومة.
- استخدم Software عندما يكون GPU backend غير متوافق أو عند الحاجة إلى بيئة CI أكثر قابلية للتنبؤ، مع إدراك أن الأداء ليس ممثلاً لهاتف حقيقي.
- لا تفرض backend بعينه لكل المطورين أو كل CI hosts.
- سجل backend المختار والفعلي، وليس المطلوب فقط.
- عند ظهور rendering corruption أو crash لا تغيّر backend بصمت؛ اجمع diagnostics أولاً ثم أعد الاختبار بمقارنة مضبوطة.

أمثلة تشغيل تقليدية:

```bash
emulator -avd GPlatform_Graphics_API_35 -gpu auto
emulator -avd GPlatform_Graphics_API_35 -gpu host
emulator -avd GPlatform_Graphics_API_35 -gpu software
```

تحقق من `emulator -help-gpu` أو help المتاح في النسخة المثبتة. بعض الخيارات القديمة أزيلت أو أصبحت deprecated، فلا تعتمد على أسماء قديمة مثل guest أو angle أو غيرها دون فحص النسخة.

### 10.2 ما الذي يثبته اختبار GPU على Emulator؟

يمكنه المساعدة في:
- اكتشاف أخطاء shader compilation/linking.
- اختبار إنشاء EGL/Vulkan instance/device عند دعم البيئة.
- اختبار resource creation/destruction.
- التحقق من render graph وتسلسل frame.
- كشف أخطاء synchronization وlifecycle.
- اختبار صور المشاهد وقراءة pixels في اختبارات مرئية مضبوطة.
- اكتشاف crash أو validation errors.
- مقارنة regressions ضمن نفس host/backend/profile.

لكنه لا يثبت:
- الأداء الحراري أو استهلاك الطاقة لهاتف حقيقي.
- جودة تعريف GPU الخاص بكل OEM.
- سلوك كل امتداد Vulkan/GLES على كل هاتف.
- دقة قياسات FPS/latency بالنسبة لهاتف فعلي.
- صحة مسارات العرض التي لا تدعمها صورة النظام أو backend.

### 10.3 فصل Emulator graphics عن Renderer capabilities

على Level 5 أن يقرأ capabilities الفعلية من runtime، لا من اسم AVD فقط. يجب أن يسجل:
- API graphics الفعلي.
- Vendor/renderer/version strings عند توفرها.
- Vulkan API version وextensions وfeatures المتاحة.
- GLES version/extensions.
- Surface format وpresent mode عند انطباق Vulkan.
- حدود texture/image والـ limits المهمة.
- أسباب اختيار Vulkan أو GLES fallback.

لا تفترض أن Emulator يدعم Vulkan لمجرد أن الهاتف الافتراضي حديث، ولا تفترض أن دعم Vulkan في المحاكي يطابق GPU هاتف بعينه.

## 11. Vulkan وOpenGL ES داخل Emulator

### 11.1 اختبار Vulkan

يجب أن تكون اختبارات Vulkan مشروطة بوجود Vulkan runtime/driver support فعلي داخل صورة النظام وEmulator backend.

خطة Level 5:
1. اكتشاف Vulkan loader/runtime.
2. إنشاء instance والتحقق من layers/extensions المتاحة.
3. تعداد physical devices الافتراضية.
4. فحص features وlimits المطلوبة.
5. إنشاء logical device وqueues.
6. إنشاء surface/swapchain إن كان المسار مدعوماً.
7. اختبار submit/present وsynchronization.
8. اختبار resize/recreate وsurface lost/recreated.
9. اختبار device lost/error recovery حيث يمكن تمثيله.
10. تسجيل backend metadata مع كل نتيجة.

لا تضع Vulkan test على أنه PASS إذا تم تخطيه لغياب الدعم؛ الحالة الصحيحة SKIPPED مع سبب واضح، أو BLOCKED إذا كان Vulkan شرطاً للـ profile.

### 11.2 اختبار OpenGL ES

اختبر:
- EGL display/context/config selection.
- GLES version الفعلية.
- shader compile/link.
- texture formats وrender targets.
- depth/stencil/blending.
- framebuffer completeness.
- surface recreation.
- context loss/recreation حيث يمكن اختباره.
- fallback من Vulkan إلى GLES وفق policy معلنة.

لا تجعل fallback يخفي عطل Vulkan بصمت. يجب أن يظهر في التقرير backend المطلوب والفعلي وسبب الانتقال.

### 11.3 اختبار الصور

استخدم deterministic scenes وcamera transforms وseed ثابتة وإعدادات rendering معروفة. قارن screenshots أو image metrics ضمن tolerance مناسب.

لا تقارن pixel-perfect بين GPUs/backends مختلفة دون normalization؛ قد تختلف الدقة وprecision وdriver behavior. صنف الاختبارات:
- Golden image على profile/backend ثابت.
- Perceptual comparison عبر بيئات مختلفة.
- Structural assertions مثل عدد objects أو bounds أو resource states.
- Runtime telemetry مثل frame time وdraw calls.

## 12. إعدادات الشاشة واللمس والإدخال

يجب أن تغطي Profiles:
- portrait وlandscape.
- دقات وكثافات مختلفة.
- نسب أبعاد عادية وطويلة وعريضة.
- safe areas وcutout simulation عند توفرها.
- multi-touch.
- mouse/keyboard input حيث يستخدمه المطور.
- game controller عند توفر دعم المحاكي.
- تدوير الشاشة وتغيير الحجم.
- keyboard visibility وtext input عند استخدامهما.
- pointer capture أو hover إن كانت اللعبة تدعمهما.

Level 6 مسؤول عن ترجمة Android input events إلى عقود GPlatform. Emulator يرسل أحداثاً افتراضية، لذلك يجب اختبار mapping وordering وfocus وcancel events، مع اختبار فعلي للمس على جهاز حقيقي قبل اعتماد جودة التحكم.

اختبارات مطلوبة:
- touch down/move/up/cancel.
- أصابع متعددة وتداخل pointer IDs.
- فقدان focus أثناء gesture.
- rotation أثناء اللمس.
- keyboard show/hide.
- gamepad connect/disconnect عند توفر المسار.
- إعادة توجيه الإدخال بعد resume.

## 13. الحساسات والكاميرا والموقع

يوفر Emulator واجهات تحكم لبعض الحساسات والموقع والكاميرا، لكن مستوى المحاكاة محدود ويتغير حسب الإصدار والصورة.

اختبر فقط ما توفره البيئة فعلياً:
- location وroute playback.
- orientation/rotation.
- accelerometer/gyroscope إن كانا مدعومين.
- proximity/light sensors عند توفرهما.
- camera virtual scene أو webcam passthrough حسب الإعداد.
- تغيرات الاتجاه والسرعة والموقع.

لا تعتبر sensor API success دليلاً على دقة sensor أو calibration أو jitter في هاتف فعلي. ولا تختبر camera quality أو autofocus أو ISP أو camera latency على Emulator كبديل للهاتف.

يجب أن يتعامل Runtime مع غياب sensor أو permission denial كحالة متوقعة، لا crash.

## 14. الشبكة والاتصال

يمكن للمحاكي محاكاة بعض خصائص الشبكة وإعدادات proxy والسرعة والتأخير عبر واجهته وأدواته المتاحة. استخدم ذلك لاختبار:
- انقطاع الشبكة وعودتها.
- latency وpacket loss عند دعم وسيلة الاختبار.
- تبديل الاتصال.
- DNS/proxy configuration.
- timeout/retry behavior.
- تنزيل الأصول أو المحتوى.
- multiplayer reconnect/session recovery.

لا تعتبر شبكة Emulator ممثلة لشبكات الهاتف الخلوي أو Wi-Fi الواقعية، ولا تثبت جودة multiplayer أو NAT traversal أو carrier behavior. يلزم اختبار على شبكات وأجهزة فعلية.

يجب ألا تتضمن سجلات الاختبار tokens أو credentials أو بيانات مستخدم حساسة. استخدم test accounts وبيانات مصطنعة.

## 15. الصوت وقيود الاختبار الافتراضي

Emulator يمكنه تقديم مسارات صوت افتراضية، لكن latency وrouting وmicrophone input قد تختلف عن جهاز حقيقي وإعدادات المضيف. بعض إصدارات Emulator تتطلب تمكين host audio صراحة، وقد لا يحتفظ الخيار بحالته بعد restart.

Level 7 يجب أن يختبر:
- إنشاء audio device/stream.
- بدء وإيقاف playback.
- focus gain/loss.
- interruption/resume.
- mute/volume changes.
- background/foreground.
- عدم تسرب الموارد بعد إعادة إنشاء Activity.
- error handling عند غياب input/output device.

لا تستخدم Emulator وحده لقياس audio latency أو جودة الصوت أو Bluetooth routing. هذه اختبارات جهاز فعلي. إذا كان host audio معطلاً أو غير مدعوم، سجل AUDIO_INPUT_UNAVAILABLE أو SKIPPED ولا تعلن نجاح microphone test.

## 16. Lifecycle وGameActivity وRuntime readiness

هذه من أهم مسؤوليات Level 6.

يجب أن يختبر Emulator الانتقالات التالية:
- cold launch.
- warm launch.
- pause/resume.
- home ثم العودة.
- قفل/فتح الشاشة.
- rotation/configuration change.
- Activity recreation.
- process death/restart.
- low-memory callback عند إمكان تمثيله.
- surface destroyed/recreated.
- app background/foreground.
- install/upgrade launch.
- permission grant/deny/revoke.

لا تعتمد على `adb shell pidof` أو ظهور Activity وحده لإثبات أن اللعبة تعمل. يجب أن يوفر Level 6 readiness contract واضحاً، مثلاً event أو local test endpoint يثبت:
- تحميل native runtime.
- تهيئة scene.
- إنشاء renderer أو fallback.
- تحميل الحد الأدنى من الأصول المطلوبة.
- جاهزية input/audio حسب متطلبات الاختبار.
- بدء frame loop.
- أول frame صالح أو علامة startup milestone.

يجب أن يكون لكل readiness signal timeout وسبب فشل. لا تستخدم sleep ثابتاً كبديل عن readiness.

إذا كان المشروع يستخدم GameActivity، يجب اختبار الربط مع lifecycle/input/surface وnative library. لا تعتبر AVD أو Android Studio هو من ينشئ lifecycle integration؛ ذلك تنفيذ Level 6.

## 17. تثبيت APK وAPK sets وتشغيل اللعبة

يجب أن يأتي artifact من Build Pipeline مع metadata موثوقة. لا تثبت ملفاً عشوائياً من مجلد build دون ربطه بـ build ID وhash.

المسار:
1. تحقق من artifact type.
2. تحقق من package name وversion.
3. تحقق من signature.
4. تحقق من ABI splits/splits configuration.
5. اختر AVD serial صراحة.
6. ثبت APK أو APK set باستخدام مسار التثبيت الصحيح.
7. تحقق من package/version بعد التثبيت.
8. شغل Activity المعلنة من export manifest.
9. انتظر Runtime readiness.
10. نفذ test suite.
11. احفظ exit codes والـ logs والنتائج.

مثال APK واحد:

```bash
adb -s emulator-5554 install -r path/to/game-debug.apk
```

مثال تشغيل component معروف:

```bash
adb -s emulator-5554 shell am start -n com.example.game/.GameActivity
```

لا تستخدم package/component تجريبياً في الإنتاج. يجب أن يصدرهما Android Exporter في manifest. إذا كان الناتج AAB فلا تثبته مباشرة؛ أنشئ APK set مناسباً عبر bundletool وفق دليل Build Tools رقم 14.

### 17.1 بيانات التطبيق

اختبارات التثبيت والترقية قد تحتاج حالات مختلفة:
- تثبيت نظيف.
- ترقية فوق نسخة سابقة.
- downgrade ممنوع أو مدعوم وفق سياسة المنتج.
- clear app data.
- uninstall/reinstall.
- الاحتفاظ بملفات المستخدم أو حذفها.

لا تستخدم `-wipe-data` على AVD مشترك أو يحتوي بيانات يحتاجها مطور. استخدم AVD test disposable أو نسخة بيانات مخصصة للاختبار.

## 18. الاختبارات الوظيفية والآلية

قسّم الاختبارات إلى طبقات:

### 18.1 Smoke tests

- التطبيق يثبت.
- Activity تبدأ.
- native libraries تحمل.
- Runtime readiness يتحقق.
- المشهد الأول يظهر.
- أول frame صالح ينتج.
- input أساسي يستجيب.
- لا يوجد fatal crash.
- التطبيق يغلق أو يعود للخلف وفق السلوك المتوقع.

### 18.2 Runtime integration tests

- lifecycle transitions.
- scene load/unload.
- asset package validation.
- renderer initialization/fallback.
- audio initialization.
- input mapping.
- resource cleanup.
- error recovery.

### 18.3 Visual tests

- تحميل مشهد ثابت.
- كاميرا معروفة.
- إضاءة ومواد معروفة.
- لقطة شاشة بعد readiness.
- تحليل الصورة ضمن thresholds.
- حفظ screenshot وmetadata.

### 18.4 Stability tests

- تشغيل متكرر.
- انتقالات foreground/background.
- تبديل orientation.
- تحميل/تفريغ مشاهد.
- ضغط ذاكرة.
- انقطاع شبكة.
- تكرار install/launch.
- التأكد من عدم تراكم processes أو ملفات مؤقتة.

### 18.5 Performance tests

يمكن جمع CPU/memory/frame-time telemetry على Emulator لأغراض regression داخل بيئة ثابتة، لكن لا تستخدم النتائج كأرقام أداء نهائية للهاتف. سجل host CPU/GPU والـ backend وAVD image وEmulator version حتى تكون المقارنة ذات معنى.

## 19. تشغيل Emulator في CI وبيئات Headless

يجب أن يدعم Test Orchestrator بيئة CI، لكن هذا يتطلب host قادر على virtualization أو headless configuration متوافقة مع إصدار Emulator. لا تفترض أن كل Docker runner أو hosted runner يدعم nested virtualization أو KVM أو Hypervisor المطلوب.

المتطلبات:
- SDK/Emulator/System Image مثبتة ومثبتة الإصدار.
- صلاحيات virtualization متاحة ومتحقق منها.
- موارد CPU/RAM/Disk كافية.
- AVD profile محدد.
- ADB serial isolation.
- عدم مشاركة userdata بين jobs.
- timeouts لكل مرحلة.
- logs وartifacts محفوظة.
- cleanup حتى عند cancellation أو timeout.
- عدم اعتماد الاختبار على نافذة GUI أو تفاعل بشري.

قد تتوفر إصدارات حديثة من Emulator بخيار headless مخصص. استخدمه فقط بعد اكتشاف دعمه في النسخة المثبتة. خيار `-no-window` التقليدي موثق أيضاً لبعض البيئات، لكنه ليس مرادفاً دائماً لكل خصائص headless builds الحديثة.

### 19.1 التوازي والعزل

- خصص AVD/data directory أو instance مستقلاً لكل job.
- لا تشغل عمليتين تتحكمان في نفس AVD userdata.
- لا تعتمد على serial افتراضي ثابت دون قراءته من ADB.
- استخدم lock لكل Emulator instance.
- امنع تثبيت حزمتين متعارضتين على نفس الجهاز بالتزامن.
- أوقف الجهاز الذي أنشأته الجلسة فقط، ولا توقف أجهزة مطورين آخرين.
- لا تقتل ADB server العالمي إذا لم تكن الجلسة تملكه.
- نفذ cleanup في finally-equivalent path حتى بعد فشل الاختبار.

### 19.2 Snapshots

Quick Boot/Snapshots تقلل زمن بدء الجهاز، لكنها تحفظ حالة النظام والبيانات. قد تؤدي إعادة snapshot إلى استعادة بيانات قديمة أو إعدادات غير مرغوبة.

استخدم snapshots فقط عندما:
- يكون profile معروفاً.
- تكون حالة baseline موثقة.
- لا تحتوي بيانات حساسة.
- تكون الصورة متوافقة مع إصدار Emulator.
- يتم التحقق من readiness بعد الاستعادة.

استخدم cold boot أو تعطيل snapshot load/save للاختبارات التي تتطلب إثبات سلوك الإقلاع النظيف. لا تجعل snapshot وسيلة لإخفاء فشل boot أو لتجاوز provisioning غير مكتمل.

## 20. تصميم Emulator Orchestrator في Level 2

ينبغي أن يكون التنفيذ خدمة/مكوناً واضح المسؤوليات، لا مجموعة أوامر shell مبعثرة في UI.

واجهات منطقية مقترحة، والأسماء هنا عقود تصميم وليست ادعاء بوجود classes حالياً:

- `EmulatorToolchainResolver`: يكتشف الأدوات والحزم والإصدارات.
- `SystemImageCatalog`: يقرأ الصور المثبتة ويتحقق من خصائصها.
- `EmulatorProfileCatalog`: يعرّف ملفات اختبار مطلوبة.
- `AvdProvisioner`: ينشئ أو يتحقق من AVD.
- `EmulatorProcessManager`: يبدأ ويوقف العملية ويراقبها.
- `EmulatorReadinessProbe`: ينتظر ADB وboot وخصائص النظام.
- `EmulatorDeviceAdapter`: يوفر واجهة موحدة لـ ADB.
- `AndroidArtifactInstaller`: يثبت APK/APK set.
- `GameLaunchCoordinator`: يشغل Activity ويتحقق من Runtime readiness.
- `EmulatorTestRunner`: ينفذ suites ويربطها بجلسة.
- `DiagnosticsCollector`: يجمع logs/screenshots/crash artifacts.
- `EmulatorSessionCleaner`: ينظف موارد الجلسة.
- `EmulatorReportBuilder`: يصدر التقرير النهائي.

### 20.1 Process execution

يجب أن يستخدم Process Runner:
- executable path موثوقاً تم حله.
- argument vector منفصل.
- working directory مضبوطاً.
- environment allowlist.
- timeout.
- cancellation.
- stdout/stderr منفصلين.
- exit code.
- process tree handling.
- output redaction.

لا تبنِ shell command بدمج مسارات أو أسماء AVD أو package names من إدخال المستخدم. لا تنفذ نصاً قادماً من project manifest كأمر shell.

### 20.2 State machine

حالات مقترحة:

```text
Unresolved
  -> ToolchainValidated
  -> ProfileResolved
  -> AvdReady
  -> EmulatorStarting
  -> EmulatorBooting
  -> DeviceOnline
  -> GuestReady
  -> ArtifactValidated
  -> Installing
  -> Installed
  -> Launching
  -> RuntimeReady
  -> Testing
  -> CollectingDiagnostics
  -> Cleaning
  -> Completed | Failed | Cancelled
```

كل انتقال له:
- preconditions.
- timeout.
- operation ID.
- retry policy.
- structured error.
- telemetry.
- cleanup compensation عند الحاجة.

لا تنتقل إلى Completed إذا كانت مرحلة مطلوبة لم تنفذ أو فشل cleanup حرج.

## 21. العقود والبيانات المطلوبة

### 21.1 Emulator Profile

يجب أن يصف profile:
- schemaVersion.
- profileId.
- purpose.
- required API/min API.
- system image package/revision.
- guest ABI.
- device profile/screen dimensions/density.
- graphics backend policy.
- required Vulkan/GLES capability level.
- memory/storage constraints.
- sensor/network/audio features required.
- snapshot policy.
- execution mode: interactive/headless.
- host requirements.
- test suite references.

### 21.2 Test Session

يجب أن يتضمن:
- sessionId.
- projectId/exportId/buildId.
- source revision/commit.
- artifact SHA-256.
- package/version/signature fingerprint.
- toolchain lock/version set.
- host OS/architecture/CPU/GPU/driver metadata.
- Emulator version.
- AVD/profile ID.
- system image package/revision/API/ABI.
- ADB serial and transport.
- graphics backend.
- start/end timestamps.
- test suite version.
- per-stage result.
- logs/screenshots/crash references.
- cleanup status.

### 21.3 حالات النتيجة

استخدم حالات مميزة:
- PASS: نفذ الاختبار واكتملت assertions.
- FAIL: نفذ الاختبار وفشلت assertion أو حدث خطأ.
- BLOCKED: لم يمكن بدء الاختبار بسبب متطلب مفقود.
- SKIPPED: غير مطلوب لهذا profile أو غير مدعوم مع سبب معلن.
- NOT_RUN: لم ينفذ.
- INFRA_ERROR: تعطل host/tooling أو Emulator infrastructure.
- CANCELLED: ألغيت الجلسة.

لا تجمع SKIPPED وNOT_RUN مع PASS في إحصاء النجاح.

## 22. التفاعل مع Level 5: Renderer

يجب أن يمد Level 5 الاختبارات بوسائل قابلة للقياس:
- renderer selected/actual.
- GPU API/version.
- device/driver metadata.
- shader compile/link status.
- validation layer output عند توفره.
- frame lifecycle markers.
- device/surface lost/recreated events.
- resource allocation failures.
- frame time samples.

يستخدم Emulator لاكتشاف bugs وتكرارها ضمن profile معروف. يجب أن يظل الاختبار الفعلي على أجهزة Vulkan/GLES متعددة شرطاً لقبول backend للإنتاج.

## 23. التفاعل مع Level 6: Runtime

يجب أن يزود Level 6 Orchestrator بعقد اختبار واضح:
- launch component.
- startup milestone events.
- runtime readiness.
- lifecycle event stream.
- scene loaded ID.
- first frame rendered.
- fatal/nonfatal error events.
- shutdown completion.

يجب أن تكون readiness قابلة للاستعلام أو الإرسال عبر قناة اختبار آمنة في Debug/Test builds. لا تفتح منفذ تحكم عام في Release builds ولا تترك test hooks حساسة في المنتج النهائي.

## 24. التفاعل مع Level 7: Audio

يجب أن يوفر Level 7:
- audio backend/device identity.
- initialization result.
- focus events.
- stream lifecycle.
- underrun/error counters عند توفرها.
- interruption/resume events.
- output/input availability.

اختبارات Emulator مفيدة للتحقق من state transitions وerror handling، لكنها لا تغني عن قياس latency وجودة الصوت والميكروفون والسماعات وBluetooth على أجهزة حقيقية.

## 25. التفاعل مع Level 10: واجهة Android Export/Test

يجب أن تقدم الواجهة تجربة مفهومة:
- قائمة profiles المعتمدة لا قائمة AVDs عشوائية فقط.
- إظهار AVD المتاح أو سبب عدم توفره.
- API/ABI وgraphics backend والقدرات المطلوبة.
- خيار تشغيل تفاعلي أو headless وفق صلاحيات المستخدم.
- artifact/build المراد اختباره.
- suites المطلوبة.
- progress لكل مرحلة.
- زر إلغاء فعلي يرسل cancellation إلى العملية.
- logs مباشرة مع redaction.
- screenshots وcrash reports.
- تقرير PASS/FAIL/BLOCKED/SKIPPED/NOT_RUN.
- فتح المشروع في Android Studio أو فتح Logcat عند الحاجة.

يجب أن تعرض الواجهة الفرق بين:
- Emulator booted.
- App installed.
- Activity launched.
- Runtime ready.
- Test suite passed.

هذه ليست حالة واحدة.

## 26. الأمن والخصوصية

- لا تضع signing keys أو passwords أو tokens في AVD أو test reports.
- استخدم test accounts وبيانات اصطناعية.
- لا تحفظ بيانات شخصية داخل snapshots.
- افصل بيانات الاختبار عن بيانات المطور.
- احذف أو اعزل userdata بعد الاختبارات الحساسة.
- احجب serials أو identifiers في التقارير المنشورة وفق سياسة الخصوصية.
- لا تعرض محتوى Logcat الحساس دون redaction.
- لا تسمح لملف مشروع غير موثوق بتحديد executable أو host path أو shell arguments.
- لا تفتح ADB TCP أو منافذ Emulator console على الشبكة دون حاجة وسياسة أمان صريحة.
- لا تشارك snapshots عبر مستودع عام أو artifact store غير محمي.
- حدّد retention للـ logs/screenshots/crash dumps.

## 27. الأخطاء الشائعة والتشخيص

### Emulator لا يقلع

افحص:
- system image موجودة وسليمة.
- Emulator version متوافق.
- virtualization متاحة.
- مساحة disk وRAM.
- AVD config.
- snapshot corruption.
- host GPU/driver.
- صلاحيات الملفات.

جرّب cold boot أو snapshot-free session على نسخة AVD مخصصة، ولا تمسح بيانات AVD المستخدم دون موافقته.

### ADB لا يرى الجهاز

افحص:
- Emulator process alive.
- ADB server state.
- serial الظاهر في `adb devices -l`.
- حالة offline/unauthorized.
- توافق adb executable المستخدم مع IDE/SDK.
- منافذ emulator/console إذا كان هناك تعارض.
- وجود أكثر من SDK أو adb binary في PATH.

### شاشة سوداء أو rendering corruption

اجمع:
- Emulator version.
- System image/API/ABI.
- host GPU/driver.
- selected/actual graphics backend.
- GLES/Vulkan capability logs.
- Renderer logs وshader diagnostics.
ثم أعد الاختبار بbackend بديل على نفس profile للمقارنة. لا تعتبر تغيير backend إصلاحاً جذرياً قبل معرفة السبب.

### الأداء بطيء

افصل بين:
- guest CPU bottleneck.
- host CPU contention.
- VM acceleration disabled.
- software graphics.
- Gradle/build workload.
- insufficient RAM.
- disk I/O.
- thermal throttling للمضيف.

لا تستخدم FPS Emulator كرقم أداء الهاتف.

### اختبار يتذبذب

- أزل sleeps الثابتة واستعمل readiness/event probes.
- ثبّت profile وsystem image وbackend.
- اعزل userdata وADB serial.
- قلل التوازي.
- اجمع logs لكل محاولة.
- سجل seed وtest inputs.
- افصل infrastructure flakes عن product failures.
- لا تعاود الاختبار إلى ما لا نهاية حتى ينجح؛ ضع retry budget وسجل كل محاولة.

## 28. الاختبارات المطلوبة لتكامل Emulator نفسه

يجب أن تغطي اختبارات Orchestrator:

1. اكتشاف Emulator executable.
2. اكتشاف system images.
3. profile resolution.
4. AVD exists/create/invalid config.
5. start وstop.
6. timeout أثناء boot.
7. ADB device discovery.
8. serial selection مع أجهزة متعددة.
9. boot readiness.
10. API/ABI verification.
11. artifact install.
12. split APK install.
13. launch component validation.
14. Runtime readiness timeout.
15. test cancellation.
16. crash/log collection.
17. cleanup بعد PASS.
18. cleanup بعد FAIL.
19. cleanup بعد timeout.
20. عدم إيقاف جهاز لم تنشئه الجلسة.
21. عدم حذف userdata غير مملوك للجلسة.
22. parallel sessions isolation.
23. headless mode capability detection.
24. graphics backend capability reporting.
25. missing system image error.
26. unsupported host virtualization error.
27. report schema validation.
28. redaction/security tests.

استخدم fake process/ADB adapters لاختبارات الوحدة، ثم اختبارات integration على Emulator حقيقي مثبت في بيئة اختبار. لا تدّعِ أن الاختبارات الافتراضية نفذت لمجرد كتابة test cases.

## 29. استراتيجية الاختبار عبر Emulator والأجهزة الفعلية

| مجال الاختبار | Emulator | جهاز فعلي |
|---|---|---|
| install/launch/package | مناسب جداً | مطلوب لعينة فعلية |
| API behavior الأساسي | مناسب | تحقق ممثل |
| lifecycle الأساسي | مناسب | مطلوب للتحقق النهائي |
| input mapping | مناسب جزئياً | ضروري للمس والتحكم الحقيقي |
| scene/assets loading | مناسب | ضروري للتوافق الفعلي |
| shader compilation | مفيد | ضروري عبر GPUs متنوعة |
| Vulkan/GLES correctness | حسب الدعم | إلزامي على أجهزة مستهدفة |
| GPU performance | regression داخل profile فقط | إلزامي |
| thermal/power | غير ممثل | إلزامي |
| audio state transitions | مفيد | إلزامي لجودة الصوت والlatency |
| microphone/camera quality | محدود | إلزامي |
| cellular/Wi-Fi behavior | محدود | إلزامي |
| ABI/device OEM coverage | جزئي | إلزامي |
| memory pressure | جزئي | إلزامي على أجهزة حقيقية |

القاعدة: Emulator يوسع التغطية ويخفض تكلفة التكرار، لكنه لا يستبدل device lab.

## 30. خطة التنفيذ داخل GPlatform

### المرحلة A: Inventory

- فحص Android Toolchain Resolver الحالي.
- فحص ADB Orchestrator الحالي.
- تحديد أي abstraction للأجهزة والـ processes.
- جرد Android Exporter وexport manifest.
- تحديد launch/readiness contract في Level 6.
- جرد renderer/audio telemetry.

**بوابة القبول:** تقرير gap analysis يستند إلى تنفيذ حقيقي، لا إلى أسماء أو وثائق فقط.

### المرحلة B: Toolchain & Profile Catalog

- اكتشاف Emulator وsystem images.
- إصدار compatibility report.
- تعريف profiles versioned.
- التحقق من host virtualization والرسوميات.
- provisioning موثوق دون تعديل صامت للنظام.

**بوابة القبول:** يمكن حل profile إلى AVD وصورة نظام متوافقة مع تقرير دقيق.

### المرحلة C: Emulator Lifecycle

- start/stop.
- boot readiness.
- serial discovery.
- timeout/cancellation.
- session ownership.
- cleanup آمن.

**بوابة القبول:** تشغيل وإيقاف AVD مخصص دون التأثير على أجهزة أخرى أو جلسات مطورين.

### المرحلة D: Game Deployment & Runtime

- artifact validation.
- APK/APK set install.
- launch contract.
- Level 6 readiness.
- smoke test لمشهد GPlatform.

**بوابة القبول:** لعبة GPlatform حقيقية تثبت وتبدأ وتصل إلى أول frame وRuntime ready على AVD محدد.

### المرحلة E: Rendering/Audio/Input

- Vulkan/GLES probes.
- lifecycle/input.
- audio state transitions.
- screenshot validation.
- diagnostics collection.

**بوابة القبول:** نتائج مثبتة لكل capability، مع SKIPPED صريح لما لا تدعمه الصورة أو المضيف.

### المرحلة F: CI & Level 10

- headless support.
- parallel isolation.
- report schema.
- UI progress/cancel/results.
- retention/redaction.
- device lab follow-up.

**بوابة القبول:** اختبار آلي قابل للتكرار مع artifacts وتقارير وcleanup موثقة.

## 31. Definition of Done: متى يصبح Android Emulator إنتاجياً؟

- [ ] Emulator Resolver يكتشف binary والإصدار والمسار.
- [ ] System Image Catalog يتحقق من API/ABI/revision/type.
- [ ] Compatibility Set يثبت التوافق بين Studio/SDK/Emulator/ADB.
- [ ] Profiles versioned ومراجعة.
- [ ] AVD provisioning قابل للتكرار.
- [ ] host virtualization capability مكتشفة.
- [ ] graphics backend الفعلي مسجل.
- [ ] تشغيل وإيقاف AVD يعملان مع ownership واضح.
- [ ] boot readiness لا يعتمد على sleep ثابت.
- [ ] serial selection صريح وآمن.
- [ ] تثبيت APK/APK set والتحقق من package/version/signature يعمل.
- [ ] Activity launch contract يأتي من Exporter.
- [ ] Level 6 يقدم Runtime readiness حقيقية.
- [ ] لعبة ثلاثية الأبعاد حقيقية من GPlatform تصل إلى أول frame.
- [ ] اختبارات lifecycle/input تنفذ وتصدر أدلة.
- [ ] Level 5 يسجل Vulkan/GLES capabilities الفعلية.
- [ ] Level 7 يختبر audio lifecycle مع توضيح حدود المحاكاة.
- [ ] Logcat/crash/screenshots مرتبطة بجلسة الاختبار.
- [ ] headless/CI يعملان على host مدعوم.
- [ ] التوازي معزول ولا يتشارك userdata.
- [ ] cancellation/timeout/cleanup موثقة ومختبرة.
- [ ] التقارير تميز PASS/FAIL/BLOCKED/SKIPPED/NOT_RUN/INFRA_ERROR.
- [ ] لا توجد أسرار أو بيانات حساسة في AVD أو artifacts.
- [ ] اختبارات الأجهزة الفعلية تكمل مصفوفة القبول.
- [ ] لا يتم الادعاء بأن Emulator performance يساوي أداء هاتف حقيقي.

وجود AVD في Device Manager أو نجاح `adb devices` لا يحقق Definition of Done. الإنتاجية تعني دورة اختبار متكاملة، قابلة للتكرار، ذات أدلة، ومتصلة فعلياً بلعبة GPlatform.

## 32. القرارات المعمارية التي يجب تثبيتها

1. إصدارات Emulator وSDK/Platform-Tools المدعومة.
2. مصدر system images وإصداراتها.
3. AVD profiles الرسمية ومصفوفة API/ABI.
4. host virtualization policy.
5. graphics backend policy لكل بيئة.
6. headless/CI support matrix.
7. snapshot lifecycle policy.
8. ADB server ownership وdevice serial policy.
9. artifact install policy وAAB/bundletool handling.
10. Level 6 Runtime readiness contract.
11. Level 5 graphics capability/report schema.
12. Level 7 audio test contract.
13. test suite taxonomy وseverity.
14. session isolation/concurrency limits.
15. report schema وretention/redaction.
16. physical device coverage المطلوبة قبل release.

## 33. مراجع Android الرسمية

- [Android Emulator overview](https://developer.android.com/studio/run/emulator)
- [Create and manage virtual devices](https://developer.android.com/studio/run/managing-avds)
- [Run apps on the Android Emulator](https://developer.android.com/studio/run/emulator)
- [Start the emulator from the command line](https://developer.android.com/studio/run/emulator-commandline)
- [Configure hardware acceleration](https://developer.android.com/studio/run/emulator-acceleration)
- [Extended controls, settings, and help](https://developer.android.com/studio/run/emulator-extended-controls)
- [Troubleshoot known issues](https://developer.android.com/studio/run/emulator-troubleshooting)
- [Emulator release notes](https://developer.android.com/studio/releases/emulator)
- [Android Debug Bridge](https://developer.android.com/tools/adb)
- [Android GameActivity](https://developer.android.com/games/agdk/game-activity)
- [Build your app from the command line](https://developer.android.com/build/building-cmdline)
- [bundletool](https://developer.android.com/tools/bundletool)

تتغير خصائص CLI وGPU backends والصور المتاحة بمرور الوقت. يجب أن يكتشف GPlatform القدرات الفعلية من الأدوات المثبتة وألا يثبت خيارات قديمة أو يفترض دعماً غير موجود.

## 34. الخلاصة

Android Emulator هدف اختبار افتراضي تديره منظومة Level 2، وتستفيد منه بقية المستويات لإثبات التكامل والسلوك. Android Studio يقدم واجهة إدارة وتشخيص، لكنه ليس مالك المحاكي ولا بديل Orchestrator. Gradle/AGP يبنيان التطبيق، وNDK/CMake يبنيان المكونات الأصلية، وADB ينفذ الاتصال والتثبيت والتشغيل، بينما Level 5 و6 و7 يملكون صحة الرسوميات والـ Runtime والصوت.

النتيجة المطلوبة ليست نافذة هاتف افتراضي تعمل، بل اختبار يمكن إعادة تشغيله على profile معروف، باستخدام artifact معلوم، مع إثبات boot/install/launch/runtime readiness، وفحوص اللعبة الفعلية، وتقارير قابلة للتدقيق، وتنظيف آمن. ويظل اختبار الأجهزة الحقيقية شرطاً مستقلاً لإثبات توافق وأداء لعبة Android في الإنتاج.
