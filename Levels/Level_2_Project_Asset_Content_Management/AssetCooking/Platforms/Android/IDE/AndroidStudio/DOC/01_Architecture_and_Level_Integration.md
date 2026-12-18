# معمارية Android Studio وحدود التكامل مع مستويات GPlatform

## 1. المبدأ المعماري

Android Studio مستهلك لمشروع Android قياسي، وليس مالكاً لمكونات المحرك. يبقى GPlatform هو مصدر الحقيقة للمشروع والأصول والـ runtime والرسوميات. مشروع Android المولد هو artifact وسيط قابل للبناء والتصحيح والنشر.

## 2. مخطط تدفق المسؤوليات

```text
GPlatform Studio (Level 10)
        |
        | Export request + profile
        v
Android Exporter (Level 2)
        |-- Asset cooking / dependency closure
        |-- Toolchain validation
        |-- Gradle project generation
        |-- Runtime artifact selection
        v
Generated Android Studio Project
        |
        | Gradle Wrapper + AGP
        |-- CMake + NDK --> native .so per ABI
        |-- Kotlin/Java + Manifest
        |-- assets + shaders + resources
        v
APK / AAB
        |
        +--> Emulator / Physical Android device
        |
        +--> Android Studio debugging / profiling
        |
        +--> Build report returned to Level 2 / Level 10
```

## 3. مصفوفة الملكية

| الجزء | المالك | علاقة Android Studio |
|---|---|---|
| مشروع اللعبة والأصول | Level 2 | يعرض مشروع التصدير وملفاته |
| Asset cooking/export | Level 2 | لا ينفذه IDE |
| Toolchain resolver | Level 2 | يكتشف أدوات SDK/NDK ويعرض حالة الإعداد |
| Gradle project generator | Level 2 | يولد مشروعاً يفتحه IDE |
| Android application host | Level 6 | IDE يصحح طبقة Java/Kotlin/C++ |
| Lifecycle/input/surface | Level 6 | IDE يعرض logs وdebugger |
| Vulkan/GLES/shaders | Level 5 | IDE يساعد في بناء native targets وتصحيحها |
| Audio backend | Level 7 | IDE يساعد في profiling وlogs |
| Export UI | Level 10 | زر Open in Android Studio يعرض المشروع المولد |
| Android Studio | IDE | لا يملك game logic أو runtime |

## 4. عقود الربط

ينبغي أن ينتج Level 2 ملف export manifest بإصدار schema واضح، يتضمن:
- معرف المشروع وإصدار التصدير.
- نقطة بدء اللعبة/المشهد.
- hashes للأصول وdependency closure.
- runtime API/version المطلوبة.
- renderer backend والقدرات المطلوبة.
- ABI list.
- min/target/compile SDK policy.
- NDK/CMake/AGP/Gradle/JDK compatibility set.
- native library map لكل ABI.
- shader artifact map.
- ميزات Android والصلاحيات المطلوبة.
- build variant وسياسة التوقيع.

يجب أن يستهلك مولد المشروع هذه البيانات دون استنتاجات خفية من أسماء الملفات.

## 5. حدود الاعتماد

- يمنع أن يعتمد Level 2 على private headers من Level 5 أو Level 6.
- يمنع أن يضع Android Studio SDK installations داخل source tree.
- يمنع أن يكون Android Studio هو الطريقة الوحيدة لبناء المشروع.
- يمنع أن يكتب IDE تغييرات عشوائية إلى ملفات المصدر الأصلية للمحرك.
- يجب أن تكون ملفات المشروع المولد versioned templates وأن تكون نتائج التصدير منفصلة عن template source.

## 6. فتح المشروع من GPlatform

Level 10 يطلب من Level 2 توليد المشروع. بعد نجاح التوليد يمكن لواجهة المستخدم:
- عرض المسار النهائي.
- عرض toolchain readiness.
- فتح المشروع عبر Android Studio المثبت عند المطور، إن تم اكتشافه.
- إظهار تعليمات بديلة إذا لم يوجد IDE.
- عدم تشغيل أمر خارجي إلا بعد موافقة المستخدم وفق سياسة التطبيق.

فشل اكتشاف Android Studio لا يجب أن يمنع CLI build ما دامت SDK/NDK/JDK/Gradle صالحة.

## 7. مصادر رسمية

- Android Studio and AGP: https://developer.android.com/build/releases/about-agp
- GameActivity architecture: https://developer.android.com/games/agdk/game-activity
- Android game development workflow: https://developer.android.com/games/guides
