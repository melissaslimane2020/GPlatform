# Production Audio Mixing

نظام مكساج مملوك للمستوى السابع: مسارات Track وGroup وAux Return وMaster، وإرسال Pre-Fader وPost-Fader، وSidechain مع Threshold وRatio وAttack وRelease، وفحص طوبولوجي للدورات ووصول كل مسار إلى Master. القياس يشمل Peak وRMS وTrue Peak وعدادات clipping والقيم غير المنتهية. يدعم Automation modes: Off وRead وTouch وLatch وWrite. يهيئ mastering chain من Compressor اختياري وLimiter باستخدام AudioDspChain. يصدر WAV بصيغ PCM16 وPCM24 وFloat32 مع TPDF dither للصيغ الصحيحة. ProcessBlock يستخدم مخازن interleaved مستقلة يملكها المستدعي ولا يخصص ذاكرة أو يستخدم أقفالاً؛ عمليات الملفات Offline ولا تستدعى من Audio Callback. السعة الثابتة: 32 حافلة و96 إرسالاً و8 قنوات.

## مخطط التوجيه الرسمي والتحديثات الذرية

يقدم `AudioMixingGraphExchange.hpp` إعداداً مرشحاً غير قابل للتعديل بعد تجهيزه، مع التحقق من جميع الحافلات والإرسالات واعتماد مخطط كامل عند حد كتلة صوتية واحد. يجري كشف الدورات عبر علاقات الإرسال والـSidechain معاً، بينما يفرض التحقق وجود مسار صوتي من كل حافلة غير Master إلى Master. التحديثات تستخدم خانة نشر ذرية واحدة وطابور استعادة محدوداً؛ لا يحذف callback المخططات ولا ينتظر ولا يخصص ذاكرة. عند امتلاء الخانة أو طابور الاستعادة تُطبق backpressure مع الاحتفاظ بملكية المخطط لدى الطرف المناسب.

المواصفة التشغيلية: [Formal Audio Routing Graph](../DOC/AUDIO_ROUTING_GRAPH.md). اختبار CTest: `GPlatform.AudioMixing.GraphExchange`.

## حدود القياس والتصدير الحالية

لا يدّعي هذا التنفيذ قياس LUFS/LRA أو تطبيق EBU R128 أو ITU-R BS.1770 أو loudness normalization. كما أن Writer الحالي يكتب WAV فقط ولا يضيف BWF/iXML أو metadata ولا يرمّز MP3/AAC/FLAC. لا تُعلن هذه الوظائف مكتملة قبل إضافة محلل جهارة مستقل، وواجهات ترميز إضافية، واختبارات مرجعية للملفات الناتجة.
