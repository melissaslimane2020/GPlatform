# دليل Google Play Asset Delivery لنظام Android: التوزيع الديناميكي لأصول الألعاب والتكامل الإنتاجي مع GPlatform

## 1. الهدف والنطاق

يشرح هذا الدليل كيفية تصميم وإضافة Google Play Asset Delivery (PAD) إلى مسار تصدير ألعاب Android في GPlatform، بدءاً من تصنيف الأصول وتقسيمها في AssetCooking، مروراً بتوليد Android App Bundle (AAB) وAsset Packs عبر Gradle/AGP، ووصولاً إلى تنزيل الحزم والتحقق منها وفتح ملفاتها داخل Runtime، وإدارة تحديثاتها وأخطاء الشبكة والتخزين ودورة حياة التطبيق.

PAD ليس نظام ملفات سحابياً عاماً ولا CDN يختاره المحرك بحرية. إنه آلية توزيع مرتبطة بتطبيق منشور عبر Google Play وAndroid App Bundle. يقوم Google Play باستضافة Asset Packs وتوزيعها وفق Delivery Mode. لذلك يجب أن يصمم GPlatform مساراً احتياطياً واضحاً للتشغيل خارج Google Play، وللتطوير المحلي، وللمنصات الأخرى.

**الهدف الإنتاجي:** أن يستطيع GPlatform تصدير لعبة تحتوي Base App صغيرة نسبياً مع Asset Packs منظمة، وأن يتمكن Runtime من طلب الحزم عند الحاجة، وعرض تقدم التنزيل، والتحقق من جاهزية الملفات، وتحميلها بأمان، والتعافي من الإلغاء والانقطاع والتحديث وإزالة البيانات، دون تجميد اللعبة أو تشغيلها بموارد ناقصة.

هذا الدليل وثيقة تصميم وتنفيذ. إضافته إلى المستودع لا تعني أن PAD قد نُفذ فعلياً داخل GPlatform أو أن لعبة منشورة تستخدمه.

## 2. ما الذي يقدمه PAD وما الذي لا يقدمه؟

PAD يمدد Android App Bundle بحزم أصول منفصلة عن Base Module. يمكن أن تحتوي الحزم على محتوى اللعبة غير التنفيذي مثل:
- مستويات ومناطق وعوالم.
- Meshes وAnimations وMaterials.
- Textures وMipmaps وGPU-compressed assets.
- Audio banks وMusic وVoice-over.
- Cinematics وVideo وLocalization resources.
- Navigation data وWorld streaming chunks.
- Shader assets والـ pipeline metadata إذا كانت بيانات غير تنفيذية متوافقة مع سياسة المحرك.

لا تضع داخل Asset Packs:
- ملفات تنفيذية أو native libraries أو DEX/JAR أو Plugins.
- تعليمات أو سكربتات تتحول إلى تنفيذ غير موثوق داخل اللعبة.
- ملفات أساسية يحتاجها التطبيق قبل أن يتمكن من التعامل مع غياب الحزمة.
- أسراراً أو مفاتيح توقيع أو credentials.

يجب أن يبقى الكود التنفيذي داخل Base App أو Dynamic Feature Module المناسب. PAD مخصص لمحتوى الأصول وليس لتوزيع كود اللعبة.

PAD يقدم:
- ثلاث طرق توزيع: install-time وfast-follow وon-demand.
- استضافة وتوزيعاً عبر Google Play.
- تحديثات أصول مرتبطة بتحديث التطبيق، مع delta patching.
- Texture Compression Format Targeting (TCFT) لتسليم صيغة ضغط خامة ملائمة للجهاز عند إعداد الحزمة على النحو الصحيح.
- واجهات لإدارة الطلبات وحالة التنزيل وموقع الملفات.

PAD لا يقدم:
- نظام Asset Database أو dependency graph خاصاً بالمحرك.
- streaming scheduler أو memory budget أو resource lifetime management.
- ضمان وجود الأصول دائماً على القرص.
- ضمان عمل واجهات التنزيل عند تثبيت APK محلياً خارج Google Play.
- بديلاً عن AssetCooking أو Runtime Asset Manager.
- ضماناً بأن الملف صالح دلالياً لمجرد اكتمال تنزيله.

## 3. Delivery Modes واختيارها

يجب اختيار delivery mode لكل Asset Pack بناء على توقيت الحاجة، وحجم الحزمة، وتجربة المستخدم، واحتمال الوصول إليها، والاتصال، ومساحة الجهاز.

| النمط | توقيت التوزيع | هل يمنع بدء التطبيق؟ | الاستخدام الأنسب |
|---|---|---|---|
| install-time | مع تثبيت التطبيق | نعم، ضمن متطلبات التثبيت | موارد الإقلاع والمرحلة الأولى والواجهة الأساسية |
| fast-follow | يبدأ تلقائياً بعد التثبيت | لا، يمكن تشغيل اللعبة أثناء التنزيل | محتوى أساسي قريب الاستخدام لكنه ليس شرطاً لفتح اللعبة |
| on-demand | يطلبه التطبيق عند الحاجة | لا، يجب أن تنتظر الميزة أو تقدم بديلاً | المراحل البعيدة، التوسعات، اللغات الإضافية، محتوى اختياري |

### 3.1 install-time

- تكون الحزمة متاحة عند بدء التطبيق بعد اكتمال التثبيت.
- توزع كجزء من مجموعة APKs التي ينتجها Play.
- لا يحتاج Runtime إلى طلب تنزيل منفصل لهذه الحزمة.
- تحتسب ضمن حجم التنزيل الأولي المعروض للمستخدم.
- لا يستطيع المستخدم حذفها بصورة مستقلة عن التطبيق.
- يجب تقليل حجمها؛ متطلبات المساحة الحرة أثناء التثبيت أكثر تشدداً من fast-follow/on-demand.

استخدمها فقط لما لا يمكن تشغيل التجربة الأولى بدونه: شاشة البداية، واجهة البداية، أول مشهد قابل للعب، الحد الأدنى من الصوت والمواد، وبيانات تعريف الأصول اللازمة لتشغيل اللعبة.

### 3.2 fast-follow

- يبدأ Play تنزيل الحزمة تلقائياً بعد التثبيت.
- لا يتطلب فتح اللعبة لبدء التنزيل.
- لا يمنع المستخدم من فتح التطبيق.
- لا يجوز افتراض اكتماله عند أول تشغيل.
- يجب أن تتوفر تجربة قابلة للعب باستخدام install-time assets أو محتوى بديل أثناء التنزيل.
- يتطلب Runtime مراقبة الحالة والتحقق من الموقع قبل القراءة.

استخدمه للمحتوى المتوقع استخدامه قريباً مثل المنطقة التالية أو حزمة أصوات عامة أو مجموعة خامات للمراحل المبكرة، مع وجود loading/progress experience ملائمة.

### 3.3 on-demand

- لا يبدأ التنزيل إلا بطلب من اللعبة.
- يناسب المراحل والخرائط والتوسعات واللغات أو المحتوى الاختياري.
- يجب عرض الحجم المتوقع والتقدم والحالة للمستخدم.
- يجب ألا تدخل اللعبة مرحلة تحتاج الحزمة قبل وصولها إلى حالة جاهزة.
- وفر cancel/retry وسياسة تنزيل عبر شبكة الهاتف أو Wi-Fi وفق تجربة المنتج وسياسة Google Play الحالية.

### 3.4 مصفوفة القرار

| نوع الأصل | التوصية الأولية | سبب القرار |
|---|---|---|
| Boot/menu essentials | install-time | مطلوب قبل ظهور التجربة |
| First playable level | install-time | لا يجوز أن يتوقف بدء اللعب على تنزيل إضافي |
| Early levels | fast-follow أو install-time | يعتمد على تجربة أول جلسة والحجم |
| Later worlds | on-demand | لا حاجة لتنزيلها لكل اللاعبين |
| Optional language voice | on-demand | حسب اختيار المستخدم |
| High-resolution optional textures | on-demand أو TCFT | حسب الجودة والجهاز |
| Shared common audio | install-time أو fast-follow | حسب ضرورة الصوت عند الإقلاع |
| Seasonal content | on-demand | محتوى اختياري قابل للتغيير |
| Core renderer shaders/metadata | install-time | لا تجعل إنشاء أول frame رهين تنزيل اختياري |

هذه توصيات أولية. يجب حساب dependency closure لكل مشهد ومادة وAudio bank قبل اعتماد التقسيم.

## 4. معمارية PAD داخل GPlatform

| الجزء | المسؤولية |
|---|---|
| Level 2 / AssetCooking | تصنيف الأصول، dependency graph، pack planning، تقدير الأحجام، manifest، validation |
| Level 2 / Android Exporter | توليد asset-pack modules وAAB wiring وربط pack metadata بإصدار اللعبة |
| Level 2 / Gradle Integration | إنشاء وربط مشاريع Asset Pack modules، بناء AAB والتحقق من المخرجات |
| Level 2 / Packaging Validator | فحص pack names وdelivery modes ومحتويات الحزم والـ hashes والتطابق مع manifest |
| Level 2 / Release Validator | فحص AAB وPlay delivery configuration وحالة التوقيع وversion metadata |
| Level 6 / Android Host | تهيئة Play Core Native SDK أو طبقة Android Java/Kotlin، ربط callbacks ودورة حياة التطبيق |
| Level 6 / Asset Delivery Service | إدارة طلبات PAD وحالات التنزيل ومواقع الحزم والأخطاء |
| Level 2 / Asset Runtime Bridge أو Level 6 | توفير abstract file source للمحرك وفق الملكية المعتمدة |
| Level 5 / Asset & Rendering Systems | فتح الموارد من مصادر متعددة، تحميل GPU resources، وإدارة إلغاء/تأخير التحميل |
| Level 7 / Audio Runtime | تحميل Audio banks/streams بعد توفر الحزمة وإدارة الانتقال دون انقطاع |
| Level 10 / UI | اختيار المحتوى، التقدم، رسائل الخطأ، مساحة التخزين، retry/cancel |
| Analytics/Telemetry | قياس التنزيلات والفشل وزمن الانتظار دون جمع بيانات حساسة |

### 4.1 حدود الملكية

- Level 2 يقرر أين توضع الأصول وكيف تتحول إلى Asset Packs في عملية التصدير.
- Level 6 يربط PAD API بدورة حياة Android ويقدم عمليات التنزيل إلى بقية المحرك.
- Level 5 لا يعرف Play Core ولا Gradle؛ يتعامل مع AssetProvider/Virtual File System abstraction.
- Level 7 لا يستدعي PAD مباشرة؛ يطلب Audio resource من asset service.
- Level 10 لا ينفذ عمليات التنزيل؛ يرسل أوامر إلى service ويعرض حالتها.
- لا تضع منطق Google Play في كود Renderer أو AssetCooking العام متعدد المنصات.

## 5. نموذج تقسيم الأصول إلى Packs

التقسيم يجب أن يتبع dependency boundaries وتجربة اللعب، لا مجرد تقسيم الملفات حسب امتدادها أو حجمها.

مثال تنظيمي توضيحي:

    AndroidDelivery/
      Base/
        bootstrap/
        ui/
        first_scene/
        essential_audio/
        asset_catalog/
      AssetPacks/
        CoreWorld/
        RegionForest/
        RegionDesert/
        CinematicsChapter02/
        Voice_en/
        Voice_ar/
        OptionalUltraTextures/

قد يصبح شكل Gradle modules مثلاً:

    app/
    pack_core_world/
    pack_region_forest/
    pack_region_desert/
    pack_chapter02_cinematics/
    pack_voice_en/
    pack_voice_ar/

الأسماء الفعلية يجب أن تتبع قواعد أسماء Asset Packs لدى Google Play، وأن تكون ثابتة عبر الإصدارات. لا تعتمد على أسماء مجلدات عشوائية تتغير مع كل export.

### 5.1 Pack boundaries

لكل Pack:
- اسم ثابت وفريد.
- Delivery Mode واحد محدد.
- مالك محتوى واضح.
- قائمة ملفات مع hashes وأحجام.
- قائمة dependencies على packs أخرى.
- أول نقطة استخدام داخل اللعبة.
- إمكانية عرض loading/progress UI عند الحاجة.
- سياسة الاحتفاظ والإزالة.
- توافق مع Asset Catalog وEngine Asset ABI.
- قواعد تحديث versioning.

تجنب:
- Pack ضخم يجمع اللعبة كلها ويجعل التنزيل on-demand غير مفيد.
- عدد كبير من packs الصغيرة جداً بما يرفع metadata وcomplexity.
- تكرار أصول مشتركة في packs كثيرة دون تحليل تكلفة الحجم.
- وضع ملف يحتاجه Base App داخل pack اختياري.
- circular dependencies بين packs.
- pack لا يمكن تحميله إلا بعد pack آخر دون إعلان dependency صريح.

### 5.2 Dependency closure

لكل مشهد أو ميزة احسب الإغلاق الكامل لاعتمادياته:

    Scene
      -> Materials
      -> Textures
      -> Meshes
      -> Skeletons/Animations
      -> Shader variants / metadata
      -> Audio banks
      -> Localization
      -> Navigation/Physics data

يجب أن تكون كل dependency إما:
1. في Base/Install-time،
2. في pack تم تنزيله والتحقق منه،
3. أو dependency اختيارية لها fallback واضح.

لا تسمح بأن يشير Material إلى Texture داخل pack لم ينزل بعد ثم ينهار Runtime عند محاولة التحميل. أعد dependency plan قبل بناء AAB.

## 6. Android App Bundle وAsset Pack Modules

PAD يتطلب Android App Bundle للنشر عبر Google Play. لا تنتج APK مستقلّاً وتتوقع أن Play Asset Delivery يعمل عليه بنفس طريقة توزيع Play.

تتكون بنية النشر من:
- Base application module الذي يحتوي الكود التنفيذي والموارد الأساسية.
- Asset Pack modules التي تحتوي أصول اللعبة.
- AAB واحد يضم Base وAsset Packs.
- Google Play ينشئ ملفات التوزيع المناسبة للجهاز وسياسة التسليم.

### 6.1 هيكل module

مثال مبسط باستخدام Gradle Groovy:

    pack_region_forest/
      build.gradle
      src/
        main/
          assets/
            worlds/forest/...
            textures/...
            audio/...

مثال ملف `pack_region_forest/build.gradle`:

    plugins {
        id 'com.android.asset-pack'
    }

    assetPack {
        packName = 'region_forest'
        dynamicDelivery {
            deliveryType = 'on-demand'
        }
    }

مثال ربط pack في app module:

    android {
        // Existing Android configuration...
        assetPacks = [':pack_region_forest', ':pack_region_desert']
    }

وفي `settings.gradle`:

    include ':app'
    include ':pack_region_forest'
    include ':pack_region_desert'

تختلف صياغة DSL حسب Groovy أو Kotlin DSL وإصدار AGP. يجب أن يولد Exporter الصياغة المتوافقة مع AGP المقفل في Toolchain Lock، وأن يتحقق من Sync/Gradle task دون الاعتماد على تحرير يدوي داخل Android Studio.

### 6.2 Kotlin DSL illustration

مثال توضيحي لملف pack:

    plugins {
        id("com.android.asset-pack")
    }

    assetPack {
        packName.set("region_forest")
        dynamicDelivery {
            deliveryType.set("on-demand")
        }
    }

وفي app module:

    android {
        assetPacks += listOf(":pack_region_forest")
    }

لا تنسخ المثال دون اختبار against AGP version المستخدمة في المشروع. لا تخلط Groovy DSL وKotlin DSL داخل نفس module.

### 6.3 قواعد التوليد

- أسماء packs تبدأ بحرف وتستخدم الأحرف والأرقام والشرطة السفلية وفق قيود Google.
- اسم مجلد module وpackName يجب أن يتطابقا وفق متطلبات AGP.
- لكل pack deliveryType واحد فقط.
- أدرج كل module في settings وapp module.
- ضع المحتوى داخل `src/main/assets`.
- لا تضف ملفات تنفيذية.
- لا تضع بيانات سرية أو developer-only content.
- أنشئ Gradle files من نموذج إصدار مضبوط، لا من نص حر غير متحقق.
- لا تعدل مشروع Android المولد يدوياً دون أن تكون التغييرات ممثلة في Exporter templates/configuration.

## 7. Native C/C++ Integration مع Play Core Native SDK

GPlatform محرك أصلي C++، لذلك يجب أن يكون Native integration هو المسار المرجعي، مع إبقاء Android Java/Kotlin bridge مسؤولاً عن السياق والواجهات عند الحاجة.

يوفر Play Core Native SDK واجهة C عبر header مثل:

    #include "play/asset_pack.h"

تتضمن الوظائف مفاهيم مثل:
- تهيئة Asset Pack Manager.
- طلب تنزيل pack.
- الاستعلام عن حالة التنزيل.
- استلام معلومات progress/status.
- الحصول على AssetPackLocation.
- معرفة طريقة التخزين.
- إلغاء الطلب.
- طلب إزالة pack عند الحاجة.
- تحرير الكائنات والـ handles حسب API contract.

### 7.1 Dependency وCMake

توزيع Play Core Native SDK منفصل عن Android NDK نفسه. يجب:
- تثبيت نسخة SDK محددة ومصدر موثوق.
- حفظ metadata/lock عن النسخة والترخيص والـ hashes.
- عدم نسخ SDK binaries إلى Git إذا كانت سياسة المستودع تمنع vendor binaries.
- جعل Toolchain Resolver يكتشف موقع SDK ويتحقق منه.
- بناء/ربط المكتبة لكل ABI مدعوم.
- استخدام CMake package/include/library paths الموثقة في نسخة SDK.
- ضبط STL policy بما يتفق مع بقية native dependencies.
- التحقق من جميع shared-library dependencies النهائية.
- عدم ربط desktop Play/Vulkan libraries داخل Android.

قد توفر حزمة Native SDK ملف CMake مساعداً مثل playcore CMake integration؛ لا تفترض اسم الملف أو طريقة الربط عبر كل إصدار. اقرأ ملفات README وCMake config الخاصة بالنسخة المثبتة، واختبرها على ABI حقيقي.

### 7.2 Android Context وJNI

تهيئة Play Core Native API تحتاج JavaVM وAndroid Context في المسار الأصلي. يجب أن يوفر Android Host هذه القيم من نقطة lifecycle موثوقة:
- لا تخزن JNI local references بعد انتهاء JNI call.
- استخدم global references عند الحاجة وحررها بشكل صحيح.
- لا تمرر Activity context من thread غير آمن.
- لا تنفذ JNI callbacks على thread غير معروف.
- لا تحتفظ بمؤشر إلى NativeActivity/Activity بعد انتهاء lifecycle.
- لا تجعل PAD service يعتمد على نافذة أو Surface.

### 7.3 Lifecycle

يجب ربط callbacks المطلوبة من Native SDK بأحداث Android المناسبة. توثيق Play Core Native يطلب معالجة onPause/onResume عبر الدوال المقابلة في API. يجب اتباع متطلبات النسخة المحددة، وتجنب استدعاء manager قبل التهيئة أو بعد shutdown.

### 7.4 Install-time access

Install-time packs يمكن الوصول إليها كـ APK-backed assets عبر Android AssetManager/AAssetManager. يجب أن يستخدم GPlatform مسار القراءة المناسب للـ APK assets بدلاً من افتراض وجود مجلد عادي قابل للكتابة.

مثال C++ توضيحي باستخدام NDK Asset Manager:

    AAssetManager* manager = androidApp->activity->assetManager;
    AAsset* asset = AAssetManager_open(
        manager,
        "worlds/bootstrap/scene.bin",
        AASSET_MODE_BUFFER
    );

    if (asset != nullptr) {
        const off_t length = AAsset_getLength(asset);
        // Read using AAsset_read and close the asset.
        AAsset_close(asset);
    }

المثال يوضح الوصول إلى asset داخل APK؛ لا تستخدمه باعتباره API لتنزيل on-demand pack.

### 7.5 Fast-follow وOn-demand access

بعد وصول طلب pack إلى الحالة المكتملة، استخدم AssetPackManager_getAssetPackLocation للحصول على الموقع. ثم اقرأ Storage Method:
- ASSET_PACK_STORAGE_APK: أصول متاحة كـ APK-backed assets.
- ASSET_PACK_STORAGE_FILES: أصول في مجلد ملفات داخلي، ويؤخذ المسار من AssetPackLocation_getAssetsPath.

لا تعدل الملفات التي يديرها PAD في storage files path. تعامل معها كملفات read-only لأن آلية تحديث/patching تعتمد على سلامة محتوياتها.

لا تخزن asset pack locations بين جلسات التطبيق. أعد الاستعلام عند كل launch لأن المواقع قد تصبح غير صالحة بعد تحديث التطبيق أو مسح بياناته أو تغير حالة pack.

## 8. Asset Delivery Service API داخل GPlatform

الأسماء التالية واجهات تصميمية مقترحة وليست ادعاءً بأنها موجودة حالياً في المستودع.

    AssetPackId
    AssetPackDescriptor
    AssetPackRequest
    AssetPackState
    AssetPackLocation
    AssetDeliveryError
    AssetDeliveryService

واجهات منطقية مقترحة:

    Initialize(androidContext)
    QueryPackStates(packIds)
    RequestDownload(packId, requestOptions)
    CancelDownload(packId)
    RequestRemoval(packId)
    GetPackLocation(packId)
    OpenAsset(packId, relativePath)
    ObservePackState(packId, callback)
    Shutdown()

يجب أن تكون الواجهة غير متزامنة. لا تجعل RequestDownload تنتظر حتى اكتمال التنزيل على Game Thread.

### 8.1 State machine

حالات GPlatform الموحدة يجب أن تغطي على الأقل:

    Unknown
      -> NotInstalled
      -> Pending
      -> Downloading
      -> Transferring
      -> Completed
      -> Available
      -> Failed
      -> Canceled
      -> WaitingForWifi
      -> RequiresUserConfirmation
      -> UpdatePending
      -> Removed

قد تختلف أسماء الحالات الخام التي ترجعها SDK. حوّلها إلى state model داخلي مع الاحتفاظ بالـ raw error/status لأغراض التشخيص.

### 8.2 Progress

اعرض:
- bytes downloaded إن وفرتها API.
- total bytes إن كانت معروفة.
- نسبة progress فقط عندما يكون المقام معروفاً وصالحاً.
- pack name/label.
- network/waiting status.
- state وETA إذا أمكن تقديره بثقة.

لا تعرض 100% قبل اكتمال transfer والتحقق من توفر location. ولا تعتبر حالة download completed وحدها دليلاً على صلاحية ملفات اللعبة؛ يجب تنفيذ asset manifest/integrity checks الخاصة بالمحرك.

## 9. Runtime Asset Provider وVirtual File System

لا تجعل أنظمة Level 5 وLevel 7 تفتح مسارات PAD مباشرة. قدم abstraction موحداً:

    IAssetSource
      OpenRead(assetId)
      Exists(assetId)
      GetMetadata(assetId)
      GetAvailability(assetId)
      ResolveDependencies(assetId)

تنفيذات ممكنة:
- EmbeddedAssetSource: موارد Base APK.
- InstallTimeAssetSource: موارد install-time.
- PlayAssetPackSource: fast-follow/on-demand.
- DevelopmentDirectorySource: موارد محلية في Editor/Development.
- TestFixtureSource: موارد اختبارات.
- OptionalRemoteSource: CDN خاص إن كان المشروع يحتاجه، مستقل عن PAD.

### 9.1 Asset Catalog

كل asset record يحتاج:
- assetId ثابت.
- logical path.
- packId أو sourceId.
- content hash.
- size.
- type/importer version.
- dependency IDs.
- compression/encoding metadata.
- engine asset ABI version.
- availability policy.
- fallback asset ID إن وجد.
- minimum runtime version.

يجب أن يطابق Catalog الموجود في Base App الـ packs التي وصلت إلى Play. إذا حدث mismatch بين manifest والـ bundle، يجب رفض asset set وإظهار diagnostic بدلاً من تحميل محتوى غير متوافق.

### 9.2 Safe path resolution

- اسم الملف داخل pack مسار نسبي فقط.
- ارفض absolute paths وpath traversal وnull bytes.
- لا تبنِ path من نص user input دون canonicalization.
- تحقق من وجود الملف ضمن catalog.
- لا تسمح بفتح ملفات خارج root الخاص بالـ pack.
- لا تفترض أن storage path ثابت.
- لا تنسخ pack files إلى مجلد قابل للتعديل دون حاجة؛ إذا لزم staging/cache، انسخ إلى مساحة GPlatform مع integrity verification وسياسة مساحة واضحة.

## 10. Download UX وNetwork Policy

يجب أن يقرر المنتج متى يطلب التنزيل وكيف يعرضه:
- عند اختيار مستوى on-demand.
- عند فتح قائمة عالم/توسعة.
- في شاشة التحضير قبل اللعب.
- في الخلفية عندما تكون الحزمة لازمة قريباً.
- عند استعادة جلسة بعد انقطاع.

### 10.1 Mobile data وWi-Fi

تعامل مع حالات تتطلب موافقة المستخدم أو انتظار Wi-Fi وفق سلوك Play API والسياسات الحالية. لا تحاول تجاوز قيود Play أو بدء تنزيلات خفية كبيرة عبر شبكة الهاتف.

واجهة Level 10 يجب أن تعرض:
- اسم المحتوى وحجمه المتوقع.
- Wi-Fi only أو السماح بالبيانات الخلوية إذا كانت API/السياسة تدعم ذلك.
- زر retry.
- زر cancel.
- سبب الانتظار أو طلب تأكيد المستخدم.
- تحذير مساحة التخزين عندما يمكن حسابها.
- زر متابعة اللعب إذا كان fallback متاحاً.

### 10.2 لا تحجب Game Thread

- جميع API requests غير متزامنة.
- callbacks تنقل إلى task queue آمنة.
- disk I/O وhash verification خارج Game Thread.
- فك الضغط وتحميل الأصول يستخدم worker pool بحدود.
- لا تنفذ Audio bank loading داخل audio callback.
- لا تنفذ GPU upload الثقيل في render-critical section دون budget/scheduling.
- progress updates تخفف وتدمج لتجنب UI spam.

## 11. Update Semantics وAsset Versioning

تحديث التطبيق قد يبطل الحزم المحملة سابقاً أو يغير مواقعها أثناء تطبيق patch. قد يبدأ المستخدم التطبيق في حالة يكون فيها Base App قد حدث بينما لا تزال أصول fast-follow/on-demand في طور التحديث المحلي.

لذلك:
- أعد Query لحالة الحزم في كل launch.
- لا تحتفظ بمسارات قديمة عبر process sessions.
- اربط asset catalog بـ app version وasset schema version.
- تحقق من أن كل pack version متوافقة مع Base App.
- إذا كانت الأصول غير جاهزة، اعرض Update in progress أو استخدم fallback.
- لا تخلط pack من إصدار قديم مع catalog جديد.
- أوقف فتح asset handles التي أصبحت invalid بعد update.
- نفذ retry/requery وفق API contract.
- لا تنفذ تحديثاً يدوياً لملفات PAD managed storage.
- استخدم Play-managed delta updates بدلاً من كتابة patcher خاص داخل مجلد PAD.

### 11.1 Content compatibility

ضع حقولاً مثل:
- appVersionCode/buildId.
- assetCatalogVersion.
- assetSchemaVersion.
- minimumEngineVersion.
- packContentRevision.
- contentHashSet.

إذا لم يتوافق schema أو Engine Asset ABI، يجب أن يفشل فتح pack برسالة واضحة. لا تحاول تفسير binary assets من نسخة غير متوافقة.

## 12. Storage Budget وRemoval Policy

الأصول الكبيرة تستهلك مساحة جهاز المستخدم حتى بعد انتهاء التنزيل. يجب أن يملك GPlatform سياسة:
- تقدير حجم كل pack قبل الطلب.
- إظهار المساحة اللازمة عند الإمكان.
- عدم طلب كل packs عند أول تشغيل.
- إزالة المحتوى الاختياري الذي لم يعد مطلوباً وفق API المسموح.
- عدم إزالة install-time content كأنه pack قابل للحذف.
- التعامل مع مساحة غير كافية كحالة متوقعة.
- إعادة تنزيل pack عند حذفه أو فقدانه.
- عدم افتراض أن المستخدم لن يمسح بيانات التطبيق.

استخدم RequestRemoval فقط وفق API وقيود pack المعنية. لا تحذف ملفات PAD يدوياً. اجعل removal policy aware of active asset handles وstreaming jobs، وأغلق الموارد قبل طلب إزالة pack.

## 13. Texture Compression Format Targeting والتكامل مع وثيقة الضغط

يمكن ربط PAD مع Texture Compression Format Targeting (TCFT) لتوزيع نسخة خامات ملائمة لقدرات الجهاز بدلاً من تنزيل كل الصيغ.

مثال مفهوم تنظيمي:

    textures/
      albedo.ktx2
      albedo#tcf_astc.ktx2
      albedo#tcf_etc2.ktx2

يجب أن تتبع أسماء المجلدات وقواعد suffix الخاصة بـ TCFT التوثيق الرسمي الحالي؛ المثال يوضح الفكرة وليس وصفاً كاملاً لقواعد التسمية.

التفاعل مع وثيقة 23:
- Level 2 يضغط الخامات إلى ASTC/ETC2 أو صيغة fallback وفق device coverage.
- Pack planner يضع variants في بنية TCFT المدعومة.
- AAB يعلن إعداد TCFT الصحيح.
- Google Play يختار الصيغة المناسبة للجهاز وفق آلية targeting.
- Level 5 يقرأ metadata الفعلية ويؤكد format compatibility قبل GPU upload.
- لا تفترض أن كل جهاز يختار ASTC.
- لا تكرر نفس الخامات في packs مستقلة إذا كان TCFT أو pack design يحقق الهدف بكفاءة أفضل.

يجب أن تكون fallback format موجودة وفق السياسة المعتمدة حتى لا تصبح الأجهزة غير المدعومة بلا خامات.

## 14. Shader Assets وPAD

التكامل مع وثيقة 24:
- ضع Shader source أو SPIR-V/GLSL ES artifacts المطلوبة في Base أو install-time pack إذا كانت ضرورية لأول frame.
- لا تجعل Renderer الأساسي ينتظر on-demand pack لإنشاء أول pipeline.
- يمكن توزيع shader variants الخاصة بمنطقة اختيارية مع pack تلك المنطقة إذا كان ذلك مدعوماً بعقد Asset Catalog.
- يجب أن يطابق Shader manifest وEngine Shader ABI نسخة Runtime.
- لا تضع compiler tools أو executables داخل packs.
- عند غياب variant اختياري استخدم fallback صحيحاً أو امنع تحميل المشهد.
- pipeline cache على الجهاز مستقلة عن تنزيل shader assets.

## 15. التكامل مع بقية مستويات GPlatform

### Level 2: Project Asset Content Management / AssetCooking

**يتأثر بـ:**
- project asset references.
- scene/material/audio dependencies.
- Android delivery profile.
- pack delivery mode.
- size budgets وtexture compression variants.
- app version وasset schema.

**يؤثر في:**
- asset cooking graph.
- تقسيم الأصول إلى packs.
- AAB modules وGradle settings.
- build time/cache.
- package size وdownload size.
- release validation وPlay Console metadata.

يجب أن ينتج Level 2 Pack Plan وAsset Catalog وpack manifests قابلة للتحقق، لا مجرد نقل مجلدات إلى Gradle modules.

### Level 5: Rendering and 3D Engine

**يتأثر بـ:**
- توفر Mesh/Texture/Material/Shader dependencies.
- selected texture format.
- pack availability state.
- asset schema وshader ABI.

**يؤثر في:**
- resource loading scheduling.
- streaming residency.
- GPU upload.
- placeholder/fallback resources.
- scene readiness.
- memory budgets وframe pacing.

Level 5 يطلب Asset IDs من Asset Provider؛ لا يستدعي Play Core مباشرة.

### Level 6: Game Runtime and Execution

**يتأثر بـ:**
- Android Activity lifecycle.
- JavaVM/Context availability.
- network and storage state.
- Play Core initialization and callbacks.
- app update and pack invalidation.

**يؤثر في:**
- download orchestration.
- pause/resume integration.
- state notifications.
- startup and loading flow.
- recovery after process recreation.

Level 6 هو موضع Android-specific PAD adapter. يجب ألا تتسرب JNI/Play Core types إلى المستويات العامة.

### Level 7: Audio

- تحميل Audio banks من packs بعد تحقق availability.
- عدم تشغيل stream من pack غير جاهز.
- prefetch للحزم الصوتية اللازمة للمشهد التالي.
- الحفاظ على audio callback real-time.
- fallback أو silence/placeholder عند فقدان محتوى اختياري.
- إغلاق file handles قبل pack removal/update.

### Level 10: Editor/Export UI وRuntime UI

في Editor/Export:
- إنشاء pack profiles.
- ربط الأصول بـ pack.
- اختيار delivery mode.
- عرض dependency conflicts.
- إظهار pack sizes وBase install size.
- منع export عند missing dependencies أو invalid names.

في Runtime:
- تنزيل المحتوى.
- progress/retry/cancel.
- Wi-Fi/mobile-data prompts.
- update in progress.
- storage error.
- pack missing/available.
- اختيار اللغة/التوسعة.

### Gradle/AGP/Android Studio

- Gradle ينشئ Asset Pack modules ويجمعها مع app module.
- AGP ينسق AAB packaging.
- Android Studio يعرض modules وGradle tasks وBuild output.
- CLI Gradle Wrapper يجب أن يبني المشروع دون IDE.
- لا تخزن Play Console credentials أو upload keys داخل asset pack modules.
- لا تعتبر نجاح Gradle build دليلاً على أن Play Store delivery/runtime API يعمل.

### ADB وTesting

- ADB مفيد للتثبيت وجمع logs وفحص الملفات ضمن صلاحيات النظام.
- تثبيت APK محلياً لا يحاكي تلقائياً Google Play PAD delivery.
- يجب استخدام Play Internal Testing/Closed Testing أو أدوات local testing الرسمية للحالات المدعومة.
- سجل مصدر التثبيت في test report.

## 16. Error Handling وRecovery

تعامل مع الحالات التالية صراحة:
- Play Store unavailable.
- Play Core initialization failure.
- app not installed through Google Play.
- pack name unknown.
- pack not found/not downloaded.
- download pending or paused.
- waiting for Wi-Fi/user confirmation.
- network lost.
- download canceled.
- insufficient storage.
- API/service error.
- location unavailable.
- stale location after update.
- asset file missing.
- manifest/hash mismatch.
- app/asset schema mismatch.
- pack removal requested while assets are open.

قواعد التعافي:
1. احتفظ بآخر حالة معروفة لأغراض UI فقط، ولا تستخدمها لإثبات توفر الملفات.
2. أعد query من SDK قبل فتح pack.
3. لا تفتح الملفات حتى اكتمال الحالة والحصول على location صالح.
4. عند network error وفر retry محدوداً مع backoff.
5. عند insufficient storage لا تكرر الطلب تلقائياً.
6. عند cancellation لا تعرضها كـ fatal error.
7. عند hash/schema mismatch اعزل pack وارفض تحميله.
8. عند تحديث التطبيق أعد فحص catalog والـ locations.
9. عند عدم توفر Play API استخدم development source أو رسالة unsupported distribution mode، لا fake success.
10. لا تدخل في retry loop لا نهائية.

## 17. Security وIntegrity وPrivacy

- تعامل مع pack files كمدخلات خارجية رغم أنها توزع عبر Play.
- تحقق من hashes من manifest الخاص بالمحرك.
- تحقق من schema/version قبل deserialization.
- لا تستخدم serialization غير آمن أو تحميل كود من الأصول.
- امنع path traversal.
- لا تسمح للمستخدم بتعديل PAD managed files.
- لا تسجل محتوى المستخدم أو المسارات الخاصة في telemetry.
- لا تجمع بيانات أكثر من اللازم عن الشبكة والجهاز.
- احمِ Play Console service account credentials خارج المستودع.
- افصل upload key عن runtime assets.
- راجع Play Core Native SDK data collection disclosures والسياسات ذات الصلة.
- احتفظ بسجل tool/library versions وlicenses/SBOM.
- لا تضع مفاتيح توقيع أو secrets في Gradle files أو asset packs.

## 18. Testing Strategy

### 18.1 Unit Tests

- pack plan generation.
- asset-to-pack assignment.
- dependency closure.
- duplicate asset detection.
- invalid pack names.
- circular pack dependencies.
- missing dependencies.
- size budget enforcement.
- manifest schema/hash validation.
- asset path traversal rejection.
- version compatibility checks.

### 18.2 Build/Packaging Tests

- AAB مع Base وinstall-time وfast-follow وon-demand.
- Gradle Groovy DSL وKotlin DSL إذا كان كلاهما مدعوماً.
- multiple ABIs.
- multiple texture compression formats وTCFT.
- pack names وdelivery types.
- verify AAB module contents.
- verify no executable code in packs.
- verify no stale assets or duplicated files.
- verify Base contains bootstrap dependency closure.
- compare manifest with actual AAB contents.
- clean build and incremental build.

### 18.3 Runtime Tests

- install-time assets readable at first launch.
- fast-follow not ready at launch.
- on-demand request and progress.
- download completion and location retrieval.
- cancel and retry.
- network loss/resume.
- Wi-Fi confirmation state.
- insufficient storage.
- app pause/resume during download.
- process death/relaunch.
- app update invalidates old locations.
- pack missing after data clear.
- request removal and re-download.
- Play Store unavailable/sideloaded install.
- invalid manifest/hash.
- Level 5 scene load while a dependency pack is pending.
- Level 7 audio bank request during scene transition.

### 18.4 Play Distribution Tests

يجب اختبار مسارين منفصلين:
1. Local testing باستخدام bundletool أو مسار local testing الرسمي المدعوم لإصدار الأدوات.
2. توزيع حقيقي عبر Google Play Internal Testing track.

اختبر على جهاز Android فعلي:
- install من Play track.
- first launch قبل اكتمال fast-follow.
- طلب on-demand.
- العودة بعد إغلاق التطبيق.
- update من version إلى version.
- network interruption.
- storage pressure.
- أجهزة بقدرات GPU مختلفة عند استخدام TCFT.

لا تعتبر sideloaded APK اختباراً كاملاً لـ PAD. وثق source of install لكل test run.

## 19. Observability وMetrics

اجمع metrics تشغيلية تساعد في تحسين تجربة التنزيل:
- packId وdeliveryMode.
- requestedAt/startAt/completedAt.
- download duration.
- bytes expected/downloaded إن كانت متاحة.
- retry/cancel count.
- error category.
- waiting-for-Wi-Fi duration.
- asset open latency.
- manifest validation result.
- pack availability at first scene.
- fallback activation count.
- scene blocked time بسبب asset dependency.
- storage-related failures.

لا تسجل raw user identifiers أو محتوى الأصول أو بيانات اعتماد Play. استخدم aggregate metrics وretention/privacy policy واضحة.

## 20. Release Pipeline وPlay Console

قبل إصدار AAB:
- تحقق من package/application ID.
- تحقق من versionCode/versionName.
- تحقق من Asset Pack names وdelivery modes.
- تحقق من asset dependencies وBase bootstrap closure.
- تحقق من pack manifests وhashes.
- تحقق من عدم وجود executable code داخل packs.
- تحقق من AAB structure.
- تحقق من texture targeting config.
- تحقق من حجم Base وكل pack ومجموع التوزيع.
- تحقق من upload signing configuration.
- احتفظ بمخرجات build provenance.

بعد الرفع إلى Play Console:
- افحص App Bundle Explorer/Latest releases and bundles.
- راجع ما أنشأه Google Play من delivery artifacts.
- افحص delivery configuration لكل جهاز تجريبي.
- اختبر Internal Testing track.
- لا تنشر Production قبل اجتياز runtime tests.

لا تضع Play Console service account أو نشر production داخل GPlatform Exporter دون نظام صلاحيات وموافقة صريح. إنشاء AAB لا يعني نشره تلقائياً.

## 21. حدود الحجم وسياسات Google Play

تتغير حدود أحجام AAB وAsset Packs وقواعد Play Console بمرور الوقت وبحسب نوع التطبيق والحساب وسياسات المتجر. لا تثبت أرقاماً قديمة في الكود أو الوثيقة كحقائق دائمة.

التنفيذ الإنتاجي يجب أن:
- يقرأ الحدود الحالية من وثائق Google Play الرسمية وقت الإصدار.
- يطبقها كـ configurable policy/versioned validation rules.
- يميز بين compressed download size وinstalled size وfree-space requirement.
- يحسب حجم Base وinstall-time وfast-follow وon-demand بصورة منفصلة.
- يمنع تجاوز الحدود قبل رفع AAB.
- يعرض للمطور تحذيرات مبكرة.
- يسجل مصدر policy وتاريخ التحقق.

تقليل install-time packs مهم لأن متطلبات مساحة التثبيت قد تكون أعلى من fast-follow/on-demand. لا تنقل كل المحتوى إلى install-time لمجرد تجنب كتابة download UX.

## 22. واجهات مقترحة بين المستويات

هذه نماذج عقود وليست APIs موجودة بالضرورة:

    AssetPackBuildPlan
      appVersion
      catalogVersion
      packs[]
      baseAssets[]
      dependencies[]
      deliveryPolicies[]

    AssetPackBuildEntry
      packId
      gradleModuleName
      deliveryMode
      assetIds[]
      totalBytes
      contentHash
      requiredEngineVersion

    AssetPackRuntimeState
      packId
      state
      downloadedBytes
      totalBytes
      errorCode
      updatedAt

    AssetAvailabilityResult
      assetId
      availability
      source
      resolvedLocation
      contentHash
      schemaVersion

    AssetDeliveryEvent
      packId
      previousState
      currentState
      progress
      error

قواعد:
- استخدم stable IDs.
- لا تمرر Android Context أو JNI objects إلى Level 5.
- لا تمرر Gradle module names إلى Runtime.
- لا تعتبر file path وحده هوية asset.
- اجعل requests idempotent حيث يمكن.
- وفر cancellation وtimeout وstructured diagnostics.
- اجعل callbacks thread-safe ولا تستدعِ Game UI مباشرة من SDK callback thread.

## 23. خطة التنفيذ المرحلية

### المرحلة A: Repository and Runtime Discovery
- فحص Android Exporter الحالي.
- فحص AssetCooking dependency graph وAsset Catalog.
- فحص Runtime Asset Manager وVFS.
- فحص Android Host وGameActivity/NativeActivity integration.
- فحص Gradle/AGP version lock وCMake/NDK ABI policy.
- فحص audio/renderer asset loading contracts.

**القبول:** خريطة ملكية واضحة ومسار أصل من المشروع حتى Runtime.

### المرحلة B: Pack Planner
- تعريف pack schema.
- تعريف delivery profiles.
- بناء dependency closure.
- size estimation وduplicate analysis.
- base bootstrap validation.
- asset catalog وmanifest versioning.

**القبول:** كل أصل له source/pack واضح، ولا توجد dependencies غير محلولة.

### المرحلة C: Gradle/AAB Generation
- توليد asset-pack modules.
- ربطها في settings وapp module.
- ضبط delivery modes.
- إدراج الملفات في src/main/assets.
- بناء AAB من CLI.
- فحص module outputs.

**القبول:** AAB يحتوي packs المتوقعة وmetadata صحيحة.

### المرحلة D: Native PAD Adapter
- تثبيت/resolve Play Core Native SDK.
- دمج CMake/NDK لكل ABI.
- تهيئة manager من Android Host.
- ربط lifecycle.
- implement query/request/cancel/location/removal.
- تحويل statuses إلى state machine داخلية.

**القبول:** يمكن طلب pack ومراقبة الحالة واسترجاع location من بيئة Play testing.

### المرحلة E: Asset Provider Integration
- دمج Embedded/InstallTime/PlayAssetPack sources.
- manifest/hash validation.
- async file opening.
- cache and handle lifetime.
- update invalidation.
- fallback behavior.

**القبول:** Level 5 وLevel 7 يفتحان Asset IDs دون معرفة PAD internals.

### المرحلة F: UI and Release QA
- download UI.
- network/storage recovery.
- Play Internal Testing.
- update tests.
- multi-device tests.
- metrics and privacy review.
- Play Console artifact inspection.

**القبول:** إصدار تجريبي يثبت تنزيل الأصول وتشغيل مشاهد تعتمد عليها دون توقف غير مبرر أو ملفات ناقصة.

## 24. Definition of Done

- [ ] PAD محدد كخيار نشر Android App Bundle فقط.
- [ ] Base App تحتوي الحد الأدنى اللازم لبدء اللعبة.
- [ ] Asset Pack schema وnaming policy موثقان.
- [ ] كل pack له delivery mode واحد.
- [ ] dependency closure لا يحتوي مراجع غير متاحة.
- [ ] Pack Planner يوازن حجم Base وinstall-time وfast-follow وon-demand.
- [ ] Gradle modules تتولد آلياً من Exporter.
- [ ] AAB يبنى من CLI دون Android Studio.
- [ ] Native Play Core SDK version مثبتة ومتحقق منها.
- [ ] ABI/STL/CMake integration صحيح.
- [ ] PAD initialization وlifecycle integration مكتملان.
- [ ] install-time assets تفتح عبر APK asset access.
- [ ] fast-follow/on-demand لا تفتح قبل اكتمالها.
- [ ] locations يعاد الاستعلام عنها عند كل launch.
- [ ] PAD managed files لا تعدل.
- [ ] Runtime Asset Provider يخفي تفاصيل Android عن Level 5/7.
- [ ] manifest/hash/schema validation قبل deserialization.
- [ ] network loss/cancel/retry/storage errors معالجة.
- [ ] UI لا تحجب Game Thread.
- [ ] app update وpack invalidation يعالجان.
- [ ] removal policy لا تكسر assets قيد الاستخدام.
- [ ] TCFT integration مختبر عند تفعيله.
- [ ] Shader/Audio/Scene dependencies موزعة وفق availability.
- [ ] لا توجد executable code داخل Asset Packs.
- [ ] Local testing وGoogle Play Internal Testing ناجحان.
- [ ] AAB contents وPlay delivery outputs جرى فحصها.
- [ ] أجهزة فعلية اختبرت install-time/fast-follow/on-demand.
- [ ] لا يعلن الإنتاج قبل ثبوت تنزيل pack وفتح محتواه وتشغيل مشهد يعتمد عليه.

## 25. المراجع الرسمية

- [Play Asset Delivery overview](https://developer.android.com/guide/playcore/asset-delivery)
- [Integrate Play Asset Delivery: Native C/C++](https://developer.android.com/guide/playcore/asset-delivery/integrate-native)
- [Integrate Play Asset Delivery: Kotlin and Java](https://developer.android.com/guide/playcore/asset-delivery/integrate-java)
- [Test asset delivery](https://developer.android.com/guide/playcore/asset-delivery/test)
- [Android game asset delivery guidance](https://developer.android.com/games/develop/custom/deliver-assets)
- [Play as you Download best practices](https://developer.android.com/google/play/play-as-you-download/best-practices)
- [Android App Bundle and Play Console release inspection](https://support.google.com/googleplay/android-developer/answer/9844279)
- [Play Core Native SDK sample / Codelab](https://developer.android.com/codelabs/native-gamepad)

النقاط التنفيذية الأساسية المستندة إلى المراجع:
- Asset Packs توزع أصولاً غير تنفيذية، ويختار المطور delivery mode.
- Native API يوفر manager/location للوصول إلى ملفات fast-follow/on-demand بعد اكتمال التنزيل.
- install-time يستخدم Android AssetManager/AAssetManager.
- لا تعتمد على تخزين location بين جلسات التطبيق.
- تعامل مع ملفات PAD كبيانات read-only.
- يجب اختبار التسليم محلياً وعبر Google Play، لأن sideloading وحده لا يثبت تكامل المتجر.
- استخدم أحدث وثائق Google Play عند التحقق من حدود الأحجام وقيود الإصدار.

## 26. الخلاصة

PAD يجعل توزيع محتوى الألعاب الكبيرة جزءاً من Android App Bundle بدلاً من حشر كل الأصول في Base APK أو إدارة OBB/CDN يدوياً. لكنه ينجح فقط عندما يخطط GPlatform للحزم وفق اعتماديات المشاهد وتجربة اللاعب، ويولد Asset Pack modules صحيحة، ويبني AAB قابلاً للنشر، ثم يدير التنزيل والجاهزية والتحديث والإزالة عبر خدمة Runtime غير متزامنة.

التقسيم الإنتاجي المقترح هو: Level 2 يخطط ويطبخ ويولد الحزم، Level 6 يدمج Play Core Native ويدير دورة الحياة والتنزيل، Level 5 يستهلك Asset IDs عبر provider abstraction، Level 7 يطلب الصوت من المصدر نفسه، وLevel 10 يعرض التقدم والتعافي. لا يصبح التكامل إنتاجياً إلا بعد اختبار AAB عبر Google Play Internal Testing على أجهزة فعلية وإثبات أن الحزم تصل وتفتح وأن اللعبة تتعامل بشكل صحيح مع غيابها وتحديثها.
