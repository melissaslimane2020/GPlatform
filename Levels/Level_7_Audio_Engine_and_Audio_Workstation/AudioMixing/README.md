# Production Audio Mixing

نظام المكساج مملوك للمستوى السابع ويدعم مسارات Track وGroup وAux Return وMaster، وإرساليات مستقلة قبل الخافض وبعده، ونقاط إرسال قابلة للضبط قبل الخافض، وبعد الخافض وقبل التحريك، وبعد الخافض والتحريك. تقبل ناقلات الإرجاع المساعدة عدة مصادر، ويمكن توجيه الإرساليات بين جميع أنواع الناقلات مع منع الدورات والتحقق من وصول كل ناقل إلى Master.

تُحافظ ناقلات Track وGroup وAuxReturn على Floating-Point Headroom أثناء التجميع، ولا يحدث قص الإشارة إلا عند حد خرج Master. تشمل القياسات Peak وRMS وTrue Peak وعدادات clipping عند خرج Master والقيم غير الصالحة. يدعم النظام Sidechain مع Threshold وRatio وAttack وRelease، وAutomation modes: Off وRead وTouch وLatch وWrite. يهيئ mastering chain من Compressor اختياري وLimiter باستخدام AudioDspChain. يصدر WAV بصيغ PCM16 وPCM24 وFloat32 مع TPDF dither للصيغ الصحيحة. ProcessBlock يستخدم مخازن interleaved مستقلة يملكها المستدعي ولا يخصص ذاكرة أو يستخدم أقفالاً؛ عمليات الملفات Offline ولا تستدعى من Audio Callback. السعة الثابتة: 32 حافلة و96 إرسالاً و8 قنوات.

## مخطط التوجيه الرسمي والتحديثات الذرية

يقدم `AudioMixingGraphExchange.hpp` إعداداً مرشحاً غير قابل للتعديل بعد تجهيزه، مع التحقق من جميع الحافلات والإرسالات واعتماد مخطط كامل عند حد كتلة صوتية واحد. يجري كشف الدورات عبر علاقات الإرسال والـSidechain معاً، بينما يفرض التحقق وجود مسار صوتي من كل حافلة غير Master إلى Master. التحديثات تستخدم خانة نشر ذرية واحدة وطابور استعادة محدوداً؛ لا يحذف callback المخططات ولا ينتظر ولا يخصص ذاكرة. عند امتلاء الخانة أو طابور الاستعادة تُطبق backpressure مع الاحتفاظ بملكية المخطط لدى الطرف المناسب.

المواصفة التشغيلية: [Formal Audio Routing Graph](../DOC/AUDIO_ROUTING_GRAPH.md). اختبارات CTest: `GPlatform.AudioMixing` و`GPlatform.AudioMixing.GraphExchange`.

## حدود القياس والتصدير الحالية

لا يدّعي هذا التنفيذ قياس LUFS/LRA أو تطبيق EBU R128 أو ITU-R BS.1770 أو loudness normalization. كما أن Writer الحالي يكتب WAV فقط ولا يضيف BWF/iXML أو metadata ولا يرمّز MP3/AAC/FLAC. لا تُعلن هذه الوظائف مكتملة قبل إضافة محلل جهارة مستقل، وواجهات ترميز إضافية، واختبارات مرجعية للملفات الناتجة.
