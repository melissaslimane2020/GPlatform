# Production Audio Mixing

نظام مكساج مملوك للمستوى السابع: مسارات Track وGroup وAux Return وMaster، وإرسال Pre-Fader وPost-Fader، وSidechain مع Threshold وRatio وAttack وRelease، وفحص طوبولوجي للدورات ووصول كل مسار إلى Master. القياس يشمل Peak وRMS وTrue Peak وعدادات clipping والقيم غير المنتهية. يدعم Automation modes: Off وRead وTouch وLatch وWrite. يهيئ mastering chain من Compressor اختياري وLimiter باستخدام AudioDspChain. يصدر WAV بصيغ PCM16 وPCM24 وFloat32 مع TPDF dither للصيغ الصحيحة. ProcessBlock يستخدم مخازن interleaved مستقلة يملكها المستدعي ولا يخصص ذاكرة أو يستخدم أقفالاً؛ عمليات الملفات Offline ولا تستدعى من Audio Callback. السعة الثابتة: 32 حافلة و96 إرسالاً و8 قنوات.

## حدود القياس والتصدير الحالية

لا يدّعي هذا التنفيذ قياس LUFS/LRA أو تطبيق EBU R128 أو ITU-R BS.1770 أو loudness normalization. كما أن Writer الحالي يكتب WAV فقط ولا يضيف BWF/iXML أو metadata ولا يرمّز MP3/AAC/FLAC. لا تُعلن هذه الوظائف مكتملة قبل إضافة محلل جهارة مستقل، وواجهات ترميز إضافية، واختبارات مرجعية للملفات الناتجة.
