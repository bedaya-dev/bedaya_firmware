<div dir="rtl">

# Bedaya بيشتغل إزاي؟

الملف ده بيشرح المشروع كله: الـ board (المشروع ده `bedaya_firmware`)، والـ broker
اللي في النص، والـ app (الـ Dart package `bedaya_mqtt`). الرسومات والكود
بالإنجليزي، والشرح بالعربي.

> المرجع الرسمي هو الـ contract: `../bedaya_mqtt/contract/contract.yaml`. لو حاجة هنا
> اختلفت عنه، الـ contract هو الصح.

## 1. الصورة الكبيرة

فيه 3 أجزاء. الـ board والـ app **عمرهم ما بيكلموا بعض مباشرة**. الاتنين بيكلموا
الـ broker، والـ broker هو اللي بيوصّل الرسايل.

</div>

```
 ┌──────────────────────┐         ┌──────────────────────┐         ┌──────────────────────┐
 │   ESP32  (the board) │         │   MQTT broker        │         │   App  (Dart/Flutter)│
 │                      │  Wi-Fi  │   Mosquitto          │   LAN / │                      │
 │  bedaya_firmware     │ ──────► │   (docker on laptop) │ ◄────── │  bedaya_mqtt         │
 │  (C++ / Arduino)     │ ◄────── │   192.168.1.25:1883  │ ──────► │  (controller)        │
 │                      │         │                      │ internet│                      │
 │  publishes:          │         │  keeps the last      │         │  subscribes:         │
 │   status, state,     │         │  "retained" message  │         │   status, state,     │
 │   telemetry, ack     │         │  per topic           │         │   telemetry, ack     │
 │  subscribes:         │         │                      │         │  publishes:          │
 │   command            │         │                      │         │   command            │
 └──────────────────────┘         └──────────────────────┘         └──────────────────────┘
```

<div dir="rtl">

- **الـ board** بتقول: أنا online، الـ state بتاعتي كذا، الحرارة كذا، والأمر اتنفذ.
- **الـ app** بيقول: شغّل الـ relay.
- **الـ broker** زي مكتب البريد: كل رسالة ليها عنوان اسمه **topic**، واللي عامل
  **subscribe** على العنوان ده بيستلمها.

## 2. الـ topics (العناوين)

كل العناوين بتبدأ بـ `{prefix}/{id}/`. الـ prefix الافتراضي `bedaya`، والـ id اسم
الجهاز (في الـ spike: `spike1`).

| الـ topic | مين بيبعت | QoS | retained | الشكل | ليه كده |
|---|---|---|---|---|---|
| `status` | الـ board (أو الـ broker بالنيابة عنها) | 1 | أيوه | `{"online":true,"v":1,"fw":"spike-0.2"}` | أي app يفتح يعرف فورًا الجهاز online ولا لأ |
| `state` | الـ board | 1 | أيوه | `{"relay":false}` (الـ state **كلها**) | أي app يفتح يعرف الوضع الحالي فورًا |
| `telemetry` | الـ board | 0 | لأ | `{"uptime":120,"heap":231636,"rssi":-50}` | قراية قديمة ملهاش لازمة، فمفيش retained ولا queue |
| `command` | الـ app | 1 | لأ | `{"id":"t1","name":"relay","params":{"on":true}}` | الأمر لازم يوصل |
| `command/ack` | الـ board | 1 | لأ | `{"id":"t1","ok":true}` أو `{"id":"t2","ok":false,"error":"..."}` | الـ app يعرف الأمر اتنفذ ولا لأ |

**مين بيختار الأسماء؟**
الـ library مسؤولة عن **الشكل**، وصاحب الجهاز مسؤول عن **المعنى**.

- **ثابت (من الـ contract):** كلمات الـ topics (`status`، `state`، ...) وحقول الـ JSON
  (`online`، `v`، `fw`، `id`، `name`، `params`، `ok`، `error`). الـ library بتكتبها لوحدها.
- **حر:** اسم الجهاز (`lamp`، من غير `/` `+` `#`)، ومفاتيح الـ telemetry والـ state،
  وأسماء الـ commands والـ params بتاعتها. والـ prefix كمان، بشرط يبقى نفس الاسم في الـ app.
- **اسم محجوز اختياري: `relay`.** مش كل جهاز فيه relay (حساس الحرارة مثلًا). اللي فيه
  relay لازم يسميه `relay` بالشكل ده (`{"on":true}` في الـ command، و`"relay":true` في
  الـ state)، علشان أي app يعرض زرار on/off من غير ما يعرف نوع الجهاز. واللي مفيهوش
  ميبعتش `relay` في الـ state، ويرد على الـ command بـ `ok:false`. (اتغير في الـ contract
  يوم 2026-12-09، وكان قبلها إجباري؛ الـ version لسه 1.)

## 3. المفاهيم الأساسية

**QoS (Quality of Service)**
- **QoS 0**: ابعت ومتستناش رد. ممكن تضيع. بنستخدمها للـ telemetry.
- **QoS 1**: ابعت واستنى الـ broker يقول "استلمت" (PUBACK). مضمون يوصل، بس **ممكن يوصل
  مرتين**. علشان كده الـ board لازم تفتكر آخر كام `id` وتتجاهل المكرر.

**Retained**
الـ broker بيحتفظ بآخر رسالة retained على كل topic. أي حد يعمل subscribe بعدين بياخدها
على طول. من غيرها الـ app اللي فتح متأخر هيفضل مش عارف حاجة لحد ما الـ board تبعت تاني.

**Last Will (الوصية)**
وهي بتتصل، الـ board بتسيب رسالة عند الـ broker: "لو اختفيت فجأة، انشر
`{"online":false,...}` على الـ status بتاعي". الـ broker بيعرف إنها اختفت لما ميسمعش
منها حاجة لمدة 1.5 × keepAlive، يعني حوالي **45 ثانية** (keepAlive = 30 ثانية).

**keepAlive**
لو الـ board ساكتة، بتبعت ping كل 30 ثانية علشان الـ broker يعرف إنها لسه موجودة.

**Clean session**
مع كل اتصال جديد بنبدأ من الصفر: مفيش subscriptions ولا رسايل قديمة محفوظة. علشان كده
بعد كل reconnect الـ board بتعمل subscribe تاني وتبعت الـ status والـ state تاني.

**Client id**
اسم الاتصال عند الـ broker، ولازم يكون **مختلف في كل اتصال**
(`bedaya-spike1-6f921da5`). لو اتصالين ليهم نفس الاسم، الـ broker يطرد واحد منهم.

## 4. الـ board لما تشتغل (من أول ما تتوصل بالكهربا)

</div>

```
 ESP32                                   Broker
   │                                        │
   │  1. Wi-Fi connect (GTS-SYS)            │
   │                                        │
   │  2. CONNECT  clientId=bedaya-spike1-xx │
   │     will = status {"online":false}     │
   │ ─────────────────────────────────────► │   broker stores the will
   │ ◄───────────────────────────────────── │   CONNACK
   │                                        │
   │  3. PUBLISH status {"online":true}     │   QoS 1, retained
   │ ─────────────────────────────────────► │
   │  4. PUBLISH state {"relay":false}      │   QoS 1, retained
   │ ─────────────────────────────────────► │
   │  5. SUBSCRIBE command                  │
   │  6. SUBSCRIBE status   (stale-will fix)│
   │ ─────────────────────────────────────► │
   │                                        │
   │  7. every 2 s: PUBLISH telemetry       │   QoS 0
   │ ─────────────────────────────────────► │
   │  every 30 s if quiet: PINGREQ          │
```

<div dir="rtl">

## 5. الأمر (command) والرد (ack)

ده أهم مسار. القاعدة: **الـ state الأول، وبعدين الـ ack.** كده لما الـ app يسمع "ok"
يكون الـ state الصح وصله خلاص.

</div>

```
 App (controller)               Broker                    ESP32
      │                            │                         │
      │ command {"id":"t1",        │                         │
      │  "name":"relay",           │                         │
      │  "params":{"on":true}}     │                         │
      │ ─────────────────────────► │ ──────────────────────► │  callback: COPY only
      │                            │                         │  (no publish here!)
      │                            │                         │
      │                            │                         │  loop(): handleCommand
      │                            │                         │   - relay = ON
      │                            │   state {"relay":true}  │
      │ ◄───────────────────────── │ ◄────────────────────── │   1) state first
      │                            │   ack {"id":"t1",       │
      │                            │        "ok":true}       │
      │ ◄───────────────────────── │ ◄────────────────────── │   2) then the ack
      │                            │                         │
      │ send() returns ok          │                         │
      │ (gives up after timeout:   │                         │
      │  10 s default, 3 s in the  │                         │
      │  example controller)       │                         │
```

<div dir="rtl">

**ليه الـ callback بينسخ بس؟** مكتبة `arduino-mqtt` بتقول إن عمل publish بـ QoS 1 جوه
الـ callback ممكن يعمل **deadlock**: الـ publish بيستنى PUBACK، والـ PUBACK محتاج نفس
الـ loop اللي إحنا واقفين جواه. علشان كده الـ callback بيحفظ الأمر بس، و`loop()` هو اللي
بينفذه ويبعت.

**أمر مش معروف** (مثلًا `fan`): برضه بياخد ack، بس `"ok":false` ومعاه `"error"`. **كل
أمر لازم ياخد ack.**

## 6. لما الـ board تقع، والمشكلة اللي لقيناها (stale Last Will)

**الحالة العادية:** الـ board اتشالت من الكهربا وفضلت مقفولة.

</div>

```
 time ──────────────────────────────────────────────────────────►
 board:   online ──────X (power off)
 broker:                 ... 45 s silence ...  publishes will: {"online":false}
 app:                                           shows OFFLINE  ✅ correct
```

<div dir="rtl">

**المشكلة:** الـ board عملت reset ورجعت بسرعة (watchdog، كهربا رعشت، OTA، أو فتح الـ
serial). الاتصال الجديد ليه client id جديد، فالـ broker ميعرفش إنه بيحل محل القديم.

</div>

```
 time ──────────────────────────────────────────────────────────►
 old connection:  online ──X (reset)
 new connection:              online ✅ ───────────────────────────────
 broker:                                 ~45 s later: old will {"online":false}
 retained status:   online      online         OFFLINE  ❌ wrong! board is up
```

<div dir="rtl">

**الحل (اتجرب على الـ board يوم 2026-12-03 ونجح):** الـ board بتعمل subscribe على الـ
`status` بتاعها هي. لو شافت `"online":false` وهي متصلة، ترجع تنشر `"online":true`.
(الـ callback بيرفع flag بس، و`loop()` هو اللي بيعمل publish، نفس قاعدة الـ deadlock.)

</div>

```
 broker:            ... old will {"online":false}
 board (subscribed to its own status) sees it → flag
 board loop():      publish {"online":true}      (~0.5 s later)
 retained status:   online ✅
```

<div dir="rtl">

النتيجة الحقيقية من الـ broker:

</div>

```
12:52:12  status {"online":false,"fw":"spike-0.2"}   <- will of the connection that just died
12:52:12  status {"online":true, "fw":"spike-0.2"}   <- board fixed it
12:52:22  status {"online":false,"fw":"spike-0.1"}   <- will of the old firmware
12:52:22  status {"online":true, "fw":"spike-0.2"}   <- fixed again
```

<div dir="rtl">

**لازم يتعمل في الـ library (step 3):** قبل `bedaya.end()` (الخروج النضيف) الـ board
تعمل unsubscribe من الـ status الأول، وإلا هتلاقي الـ `offline` بتاعها هي وترجع "تصلحه".

## 7. تركيب المشروعين

### الـ board: `bedaya_firmware` (المشروع ده)

دلوقتي فيه **spikes** بس (تجارب سريعة). الـ library نفسها لسه هتتكتب بالشكل ده:

</div>

```
 user sketch (.ino)                    ← the user writes this; owns Wi-Fi
        │  Bedaya bedaya(net, "lamp");
        ▼
 ┌──────────────────────────────────┐
 │ src/Bedaya.h / Bedaya.cpp        │  Arduino adapter (thin):
 │                                  │  Client&, millis(), MQTTClient (arduino-mqtt)
 └───────────────┬──────────────────┘
                 │ uses
                 ▼
 ┌──────────────────────────────────┐
 │ src/core/   (NO Arduino.h)       │  plain C++, tested on the PC:
 │   topics    payloads (JSON)      │  pio test -e native
 │   backoff   seen_ids             │
 └──────────────────────────────────┘
                 │ later the same core can serve
                 ▼
          ESP-IDF adapter, other boards
```

<div dir="rtl">

- **الـ library مش بتلمس الـ Wi-Fi خالص.** الـ sketch بيوصّل الشبكة وبيدي الـ library
  `Client&` (زي `WiFiClient` أو `WiFiClientSecure`). ده اللي بيخليها تشتغل على أي board.
- **`bedaya.loop()` عمرها ما تقف** (مفيش `delay()`). الـ spike حاليًا فيه
  `connectWiFi()` بتقف لو مفيش شبكة، ودي غلطة معروفة مش هتتنقل للـ library.

| الملف | بيعمل إيه |
|---|---|
| `spikes/blink/` | step 0: اختبار إن الـ board بتتبرمج (LED على GPIO 2) |
| `spikes/mqtt/src/main.cpp` | step 1: جهاز Bedaya مكتوب بالإيد، فيه كل الـ contract + حل الـ stale will |
| `spikes/mqtt/src/secrets.h` | اسم الـ Wi-Fi والباسورد وIP الـ broker (**مش بيترفع على git**) |
| `tool/broker.sh` | تشغيل Mosquitto في docker على IP الـ LAN |
| `CLAUDE.md` | القرارات وخطة البناء |

### الـ app: `bedaya_mqtt` (الجزء التاني، Dart)

</div>

```
 your Flutter / Dart app
        │
        ▼
 BedayaClient ─── ClientConfig(host, port, topicPrefix, TLS ...)
   │   ├── reconnect/   backoff 1 s → 30 s + jitter, re-subscribe everything
   │   ├── queue/       offline queue (per topic: queue / drop / fail)
   │   └── transport/   mqtt_client (real) or memory_transport (tests)
   │
   ├── client.device("spike1")  →  Device  (the "remote" for one board)
   │       .status     stream of DeviceStatus  (online, v, fw)
   │       .on(BedayaTopics.telemetry / state)
   │       .send(Command.relay(on: true))  → Future<CommandAck>
   │
   └── contract/   BedayaTopics + messages (Command, CommandAck,
                   DeviceStatus, DeviceState, Telemetry)
```

<div dir="rtl">

| الملف | بيعمل إيه |
|---|---|
| `contract/contract.yaml` | **الـ spec**: الاتنين (Dart وC++) لازم يمشوا عليه |
| `lib/src/client/bedaya_client.dart` | الاتصال بالـ broker |
| `lib/src/device/device.dart` | الـ remote بتاع جهاز واحد، و`send()` بيستنى الـ ack |
| `example/controller.dart` | بيراقب جهاز ويقلب الـ relay كل 5 ثواني |
| `example/simulated_device.dart` | جهاز وهمي بـ Dart (نفس دور الـ ESP32 من غير hardware) |
| `tool/mosquitto.sh` | broker للتيستات، على localhost بس |

**الفرق بين الـ broker-ين:** `bedaya_mqtt/tool/mosquitto.sh` على `localhost:18830` بس،
فالـ ESP32 مش هتوصله. علشان كده عملنا `bedaya_firmware/tool/broker.sh` على IP الـ LAN
(`192.168.1.25:1883`).

## 8. جرّب بنفسك (3 terminals)

**Terminal 1: الـ broker (كل اللي بيعدي)**

</div>

```bash
cd ~/Documents/projects/bedaya_firmware
./tool/broker.sh start      # only if it is not running
./tool/broker.sh watch      # subscribe to bedaya/# and print everything
```

<div dir="rtl">

**Terminal 2: الـ board (الـ serial)**. فتحه ممكن يعمل reset للـ board، وده عادي، وهتشوف
حل الـ stale will بيشتغل.

</div>

```bash
cd ~/Documents/projects/bedaya_firmware/spikes/mqtt
sg dialout -c "pio device monitor -b 115200"     # Ctrl+C to exit
```

<div dir="rtl">

**Terminal 3: الـ app**

</div>

```bash
cd ~/Documents/projects/bedaya_mqtt
dart run example/controller.dart spike1 bedaya 192.168.1.25:1883
```

<div dir="rtl">

**ابعت أمر بإيدك** وشوف الـ state وبعدها الـ ack في Terminal 1:

</div>

```bash
docker exec bedaya-firmware-broker mosquitto_pub -q 1 -t bedaya/spike1/command \
  -m '{"id":"t1","name":"relay","params":{"on":true}}'

# unknown command → ack with ok:false and an error
docker exec bedaya-firmware-broker mosquitto_pub -q 1 -t bedaya/spike1/command \
  -m '{"id":"t2","name":"fan","params":{}}'

# what is retained right now?
docker exec bedaya-firmware-broker mosquitto_sub -v -t 'bedaya/spike1/#' --retained-only -W 2
```

<div dir="rtl">

**حاجة هتلاحظها:** لو بعت نفس الـ `id` مرتين، الـ spike هينفذه مرتين. الـ library هتمنع
ده (`seen_ids`).

## 9. مشاكل حصلت وحلها

| المشكلة | السبب | الحل |
|---|---|---|
| الـ board واقفة عند `connecting to your-wifi-name...` | الـ upload القديم فشل، والـ firmware القديم لسه على الـ board | `pio run -t upload` تاني |
| `connect -> FAILED (err -3)` | الـ broker مش شغال (TCP refused) | `tool/broker.sh start` |
| الـ app شايف الجهاز `offline` وهو شغال | stale Last Will (القسم 6) | الـ board تراقب الـ status بتاعها |
| `could not open port /dev/ttyUSB0: Input/output error`، وفي الـ kernel `status: -71` | الكابل أو الوصلة USB ضعيفة (الـ board كمان عملت restart لوحدها 12:05) | شيل الكابل ورجعه، ولو اتكررت جرب كابل تاني |
| `Failed to start stub flasher` | بتحصل أحيانًا | اعمل upload تاني |
| `Permission denied` على `/dev/ttyUSB0` | الـ session لسه ما خدتش جروب `dialout` | `sg dialout -c "..."` لحد ما تعمل reboot |

## 10. المشروع الكامل: إيه اللي محتاجه نظام IoT حقيقي؟

### الأجزاء الأساسية (مينفعش من غيرها)

١. **الجهاز (الـ board):** الـ ESP32 والـ firmware.

٢. **الـ broker:** الوسيط اللي بيوصّل الرسايل (Mosquitto، HiveMQ، EMQX).

٣. **الـ app:** Flutter على الموبايل أو صفحة ويب.

بالتلاتة دول بس عندك نظام شغال، وده اللي Bedaya بيعمله دلوقتي: الـ app بيكلم الـ broker
مباشرة، ومفيش backend.

### الـ backend: إمتى تحتاجه؟

مش لازم في الأول. بتحتاجه لما تحتاج حاجة من دول:

١. **حسابات مستخدمين:** مين يملك أنهي جهاز، ومين مسموحله يتحكم فيه.

٢. **التاريخ (history):** تخزين الـ telemetry في database علشان ترسم graph لآخر أسبوع.
الـ broker مبيحفظش غير آخر رسالة retained.

٣. **الأتمتة والـ app مقفول:** زي "لو الحرارة عدت 30 شغّل المروحة"، أو push notification.

٤. **إدارة الأجهزة:** تسجيل جهاز جديد، وإصدار username وpassword ليه للـ broker، وتحديثات OTA.

الـ backend بيتصل بالـ broker كـ client عادي (مثلًا subscribe على `bedaya/+/telemetry`
ويخزن في الـ database)، وبيكلم الـ app بـ HTTP/REST. وبما إن `bedaya_mqtt` مكتوب Dart عادي،
ينفع يتستخدم في backend مكتوب بـ Dart كمان.

### الصورة الكاملة

</div>

```
                         ┌───────────────────────────── cloud ─────────────────────────────┐
                         │                                                                 │
 ┌─────────┐  MQTT/TLS   │  ┌──────────────┐   MQTT    ┌──────────────┐   SQL  ┌────────┐  │
 │ ESP32   │ ──────────────►│   broker     │◄─────────►│   backend    │◄──────►│   DB   │  │
 │ firmware│ ◄──────────────│ HiveMQ/EMQX/ │           │ accounts,    │        │history │  │
 └─────────┘             │  │ Mosquitto    │           │ rules, OTA,  │        └────────┘  │
      ▲                  │  └──────▲───────┘           │ push notif.  │                    │
      │ Wi-Fi            │         │                   └──────▲───────┘                    │
 ┌─────────┐             │         │ MQTT/TLS (live)          │ HTTPS (login, history)     │
 │ home    │             └─────────┼──────────────────────────┼────────────────────────────┘
 │ router  │                       │                          │
 └─────────┘                 ┌─────┴──────────────────────────┴─────┐
                             │        app (Flutter / web)           │
                             └──────────────────────────────────────┘
```

<div dir="rtl">

الحاجات الـ live (الـ status والأوامر) بتمشي على MQTT مباشرة. الـ login والـ history
بيمشوا على HTTP مع الـ backend.

### أجزاء ناقصة ناس كتير بتنساها

١. **الـ provisioning:** أول مرة الجهاز مبيعرفش الـ Wi-Fi بتاع البيت. الحلول:
**Wi-Fi Manager** (الجهاز يعمل access point والمستخدم يكتب الـ Wi-Fi من الموبايل)، أو
**BLE provisioning** (الـ app يبعت الـ Wi-Fi بالـ Bluetooth). دلوقتي إحنا حاطّينه في
`secrets.h`، وده للتجربة بس.

٢. **هوية الجهاز والأمان:** كل جهاز ليه username وpassword (أو certificate) لوحده، ومعاه
TLS (step 5). والـ broker فيه ACL: الجهاز ميكتبش غير على الـ topics بتاعته.

٣. **الـ OTA:** تحديث الـ firmware من بعيد، ولازم يكون موقّع (signed).

### راوتر البيت: ينفع؟

الراوتر دوره يوصّل الأجهزة ببعض وبالإنترنت بس. هو مش broker، وراوتر البيت العادي
مبيشغّلش Mosquitto (راوترات OpenWrt تقدر، بس دي حالة نادرة).

نظام البيت الذكي عادةً بيحط الـ broker على جهاز صغير جوه البيت (Raspberry Pi أو PC).
ده اللي إحنا عاملينه دلوقتي على اللابتوب (`192.168.1.25`)، وهي فكرة Home Assistant.

عندك 3 اختيارات:

</div>

```
 A) local only                 B) cloud                      C) hybrid (best of both)

 board ─► home broker ◄─ app   board ─► cloud broker ◄─ app   board ─► home broker ◄─ app (home)
          (Raspberry Pi)                (HiveMQ Cloud)                   │ bridge
                                                                         ▼
                                                                  cloud broker ◄─ app (outside)
```

<div dir="rtl">

| الاختيار | المميزات | العيوب |
|---|---|---|
| A: محلي بس | سريع جدًا، الداتا مبتخرجش من البيت، شغال والنت قاطع | مش هتوصل له من برة البيت إلا بـ VPN (زي Tailscale). **متعملش port forwarding للـ broker**، ده خطر |
| B: cloud | توصل له من أي مكان، مناسب لمنتج هيتباع لناس كتير | لو النت قطع، الأجهزة اللي في البيت مش هتكلم الـ app |
| C: hybrid | broker في البيت متوصل بـ bridge على broker في الـ cloud: جوه البيت شغال والنت قاطع، ومن برة عن طريق الـ cloud | إعداد أكتر (Mosquitto بيدعم الـ bridge جاهز) |

### الخطة لـ Bedaya

الـ library والـ Dart package مش فارق معاهم الـ broker فين: الـ board بتاخد `host` و`port`
بس، فالتلات اختيارات هيشتغلوا من غير تغيير في الكود.

١. **دلوقتي:** الاختيار A (الـ broker على اللابتوب) لحد ما الـ library تخلص.

٢. **في step 5:** TLS وتجربة على HiveMQ Cloud (الاختيار B).

٣. **بعدين:** الـ backend والـ provisioning، لما نحتاج حسابات أو history.

## 11. الـ board بتوصل للشبكة إزاي؟ (Wi-Fi، شريحة، Ethernet)

الـ ESP32 مش محتاج "إنترنت" في حد ذاته. محتاج **يوصل للـ broker**، والشبكة بتتحدد حسب
مكان الـ broker.

</div>

```
 broker on the LAN (like now, laptop 192.168.1.25)
   board ──Wi-Fi──► same home router ──► laptop broker        no internet needed

 broker in the cloud (HiveMQ Cloud, VPS ...)
   board ──Wi-Fi──► any router with internet ──► internet ──► cloud broker
   board ──4G/LTE──► mobile network ──► internet ──► cloud broker
```

<div dir="rtl">

١. **الـ broker على اللابتوب (زي دلوقتي):** لازم الـ board على نفس الراوتر. لو النت قاطع،
الاتنين هيكلموا بعض عادي.

٢. **الـ broker في الـ cloud:** أي Wi-Fi فيه إنترنت، أو شريحة موبايل.

### الـ Wi-Fi

الـ ESP32 مبيدورش لوحده على شبكة مفتوحة. بيتصل بالشبكة اللي بتديله اسمها والباسورد
(دلوقتي في `secrets.h`، وبعدين بالـ provisioning، القسم 10). وتقدر تديله كذا شبكة بـ
`WiFiMulti`.

قيود لازم تعرفها:

١. **‏2.4 GHz بس**، مش 5 GHz.

٢. شبكات الفنادق والكافيهات اللي فيها صفحة login (captive portal) مش هتشتغل بسهولة.

٣. شبكات الشركات (WPA2-Enterprise) محتاجة إعداد خاص.

### الشريحة (SIM)

الـ ESP32 معندوش modem موبايل، فلازم تضيف module:

| الموديول | النوع | مناسب لـ |
|---|---|---|
| SIM7600 / A7670 | ‏4G LTE Cat-1 | الاختيار العام الكويس |
| SIM7080G | ‏LTE-M / NB-IoT | البطاريات (كهربا قليلة جدًا). اتأكد إن شركة الاتصالات بتدعمه |
| بوردات LilyGO T-SIM | ‏ESP32 والـ modem على بورد واحدة | التجربة السريعة |
| SIM800 | ‏2G | **ابعد عنه**: شبكات 2G بتتقفل في دول كتير |

**الـ library بتاعتنا هتشتغل من غير تعديل.** القرار رقم 3: الـ library بتاخد `Client&`
بس. مكتبة TinyGSM بتديك `TinyGsmClient`، وده `Client` عادي زي `WiFiClient`:

</div>

```cpp
TinyGsm modem(SerialAT);
TinyGsmClient net(modem);        // instead of WiFiClient
Bedaya bedaya(net, "pump-1");    // same library, same code
```

<div dir="rtl">

ونفس الكلام على الـ **Ethernet** (موديول W5500 مع `EthernetClient`).

### الـ eSIM

ينفع، بس مش زي الموبايل: في IoT الـ eSIM غالبًا شريحة صغيرة متلحمة على البورد (MFF2)
من شركات IoT connectivity. نزول الـ profile بـ QR code زي الموبايل مش سهل على الموديولات
دي، والمعيار الجديد للـ IoT eSIM لسه بادئ. **للتجربة والمنتج الأول: nano SIM عادية
عليها باقة داتا.**

### حاجات تحسبها مع الشريحة

١. **الـ broker لازم في الـ cloud:** الـ board على شبكة الموبايل مش هتشوف اللابتوب اللي
في البيت (إلا بـ VPN).

٢. **الداتا ليها تمن:** telemetry كل 2 ثانية حوالي 150 byte للرسالة، يعني تقريبًا
6 MB في اليوم (حوالي 200 MB في الشهر). للشريحة خلّيها كل دقيقة مثلًا.

٣. **الكهربا:** الـ modem بيسحب لحظيًا لحد 2 أمبير، فلازم مصدر قوي أو بطارية وكاباستور.

٤. **الـ NAT:** شبكة الموبايل بتحط الجهاز ورا NAT، فمحدش يقدر يتصل بيه من برة. ده مش
مشكلة: في MQTT الجهاز هو اللي بيفتح الاتصال، والـ keepAlive (30 ثانية) بيحافظ عليه
مفتوح.

### الـ Pi كسيرفر: مين يقدر يوصله؟

الـ Pi نفسه سهل يفضل شغال طول الوقت. المشكلة إن **الأجهزة اللي برة البيت توصله**.

**القاعدة (الـ NAT):** أي جهاز ورا راوتر بيت أو شريحة يقدر **يتصل لبرة**، بس **محدش من برة
يقدر يتصل بيه** إلا بترتيب خاص. والشريحة أصعب: شركات الموبايل بتحط الأجهزة ورا NAT كبير
عندها (CGNAT)، فالـ Pi اللي على شريحة مينفعش يبقى سيرفر حد بيتصل بيه.

</div>

```
 1) everything at home                         ✅ works
    ESP32 ──Wi-Fi──► home router ──► Pi broker ◄── phone (home Wi-Fi)

 2) device or phone outside, Pi at home        ❌ blocked by NAT
    ESP32 (SIM, far away) ──► internet ──X home router ──► Pi
    phone (4G)            ──► internet ──X

 3) Pi on a SIM                                ❌ nobody can reach it (CGNAT)
    anything ──► internet ──X mobile network ──► Pi
```

<div dir="rtl">

**الحلول:**

١. **‏port forwarding وDynamic DNS:** بس لو شركة النت مدياك public IP، ومش على شريحة. والـ
broker هيبقى مكشوف للإنترنت كله. **مش بنصح بيه.**

٢. **نقطة لقاء في الـ cloud (الحل الصح):** broker في الـ cloud، وكل حاجة بتتصل **لبرة** ليه
(الـ ESP32 والموبايل والـ Pi)، فالـ NAT والـ CGNAT مش فارقين، Wi-Fi أو شريحة.

</div>

```
                         ┌───────────────────┐
                         │ cloud broker      │   public address, reachable by everyone
                         │ (VPS / HiveMQ)    │
                         └──▲─────▲──────▲───┘
            outgoing only   │     │      │   outgoing only
  ESP32 (Wi-Fi or SIM) ─────┘     │      └───── phone (Wi-Fi or 4G)
                                  │ bridge (outgoing)
                         Pi at home: local broker + backend + SQLite
                         home keeps working when the internet is down
```

<div dir="rtl">

٣. **‏VPN زي Tailscale:** ممتاز لموبايلك ولابتوبك، بس الـ ESP32 مبيشغلوش بسهولة.

**‏"شغال طول الوقت":** الـ Pi ممكن يبقى على Ethernet أو Wi-Fi ومعاه 4G dongle احتياطي،
ولينكس بيبدّل لوحده. ده بيضمن إنه **يتصل لبرة**، مش إن حد **يوصله**. ومحتاج كمان: UPS أو
power bank، وSSD بدل كارت SD (الكروت بتبوظ من الكتابة)، وEthernet لو تقدر.

**الخلاصة:** لنفسك في بيتك: Pi وTailscale. لمنتج لناس كتير: broker في الـ cloud نقطة
اللقاء، والـ Pi في كل بيت اختياري بـ bridge.

## 12. أفكار لبعدين (مش هتتبني دلوقتي)

### الـ WebSocket

الـ broker بيترجم بين الطرفين: الـ board تفضل على TCP، والـ app (أو المتصفح) يدخل بـ
WebSocket، والاتنين بيشوفوا نفس الـ topics.

</div>

```
 ESP32 ──TCP / TLS (1883 / 8883)──►  broker  ◄──WebSocket (wss, 443 / 8884)── app / browser
                                      same topics, same messages
```

<div dir="rtl">

١. **الـ Dart جاهز:** `bedaya_mqtt` على الويب بيستخدم WebSocket دايمًا، وعلى الموبايل
بـ `useWebSocket: true`.

٢. **الـ board مش هتتغير.**

٣. **الناقص:** listener للـ WebSocket في `tool/mosquitto-lan.conf` (HiveMQ Cloud فيه جاهز).

٤. **ميزة زيادة:** ‏wss على بورت 443 بيعدي من أي firewall، و1883/8883 ساعات بيتقفلوا.

### الـ app في الـ background

**مفيش نظام موبايل بيسيب اتصال MQTT مفتوح والـ app في الخلفية.** الـ iOS بيوقف الـ app
بعد ثواني. الـ Android بيقطع النت عن الـ app اللي في الخلفية (أحيانًا بعد نص دقيقة).
فيه foreground service على Android بإشعار ثابت، بس بيصرف بطارية، وجوجل متشددة فيه،
ومش موجود على iOS.

الحل اللي التطبيقات الحقيقية بتعمله: **في الخلفية مفيش MQTT، فيه push notifications**
من الـ backend.

</div>

```
 FOREGROUND (app open)
   app ◄══ MQTT live (WebSocket or TCP) ══► broker ◄══► ESP32

 BACKGROUND / CLOSED (app sleeping)
   ESP32 ──► broker ──► backend (always connected, subscribes bedaya/+/...)
                           │  "pump-1 went offline" / "temp > 30"
                           ▼
                      FCM / APNs  (Google / Apple push service)
                           │
                           ▼
                      phone shows a notification ──tap──► app opens ──► MQTT reconnects
                                                                         retained gives
                                                                         status + state now

 ACTION FROM A NOTIFICATION (button "turn off" without opening the app)
   phone ──HTTPS──► backend ──command──► broker ──► ESP32
                    backend waits for the ack, then answers the phone
```

<div dir="rtl">

لما الـ app يرجع للـ foreground: `reconnectNow()` (موجود في الـ README بتاع
`bedaya_mqtt`)، والـ retained بيدي الـ status والـ state فورًا.

### الـ backend الصغير: سيرفر صغير ولا Cloud Functions؟

**الـ traffic صغير جدًا:** جهاز بيبعت telemetry كل دقيقة حوالي 216 KB في اليوم. الـ
status والتنبيهات أقل من كده بكتير. والـ push عن طريق FCM مجاني.

**المشكلة في الـ Cloud Functions:** الـ function بتصحى لما يجيلها request وتنام بعده
بثواني. مينفعش تفضل عاملة subscribe على الـ broker، فمش هتعرف لوحدها إن جهاز وقع.

</div>

```
 job                                   always-on small service      cloud function
 ─────────────────────────────────     ───────────────────────     ─────────────────────────────
 listen to the broker (alerts, push)   ✅ stays subscribed          ❌ sleeps between requests
                                                                    ✅ only if the broker calls it
                                                                       (webhook / rule engine)
 phone → "turn off" → command + ack    ✅                           ✅ connect, publish, wait ack,
                                                                       disconnect (a few seconds)
 store history                         ✅ SQLite on the same box    needs a separate database
```

<div dir="rtl">

**الاختيارات:**

١. **سيرفر صغير شغال على طول (الأبسط):** process صغيرة بـ Dart أو Node، بتاخد عشرات
الـ MB من الـ RAM بس. تتحط على Raspberry Pi في البيت، أو VPS صغير، أو الـ free tier
بتاع Google Cloud (‏e2-micro). وممكن الـ broker والـ backend وSQLite يبقوا على نفس
السيرفر.

٢. **Cloud Functions:** بتنفع بس لو الـ broker نفسه بيعرف ينادي URL لما توصله رسالة
(rule engine أو webhook، موجود في بعض الـ brokers المُدارة زي EMQX، ولازم نتأكد من
الخطة). Mosquitto معندوش ده.

٣. **Cloud Run:** لازم instance واحدة على الأقل شغالة طول الوقت، والـ CPU يفضل متاح بين
الـ requests، وده بفلوس، فمش أرخص من VPS صغير.

**الخطة المقترحة:** نبدأ بسيرفر صغير واحد عليه الـ broker والـ backend الصغير. ولو
استخدمنا broker مُدار فيه webhooks بعدين، نقسم الشغل على functions.

### packages بلغات تانية (npm و.NET)

الـ contract مش مربوط بلغة، فأي لغة تمشي عليه تكلم أي board فيها Bedaya.

</div>

```
                    contract.yaml  (the spec, one source of truth)
                           │
     ┌─────────────┬───────┴───────┬──────────────┬──────────────┐
     ▼             ▼               ▼              ▼              ▼
 bedaya_firmware  bedaya_mqtt   bedaya (npm)   Bedaya (NuGet)   ...
 C++ / Arduino    Dart          TypeScript     C# / .NET
 board side       app + server  Node backend   .NET backend
   (now)          (done)        + web frontend
```

<div dir="rtl">

١. **الأول الـ firmware** (steps 2 لحد 5). ولو محتاج backend قريب: `bedaya_mqtt` Dart عادي
وينفع على السيرفر.

٢. **أول لغة جديدة: npm (TypeScript)** فوق `mqtt.js`: بيخدم الـ Node backend وواجهات الويب.

٣. **‏.NET (NuGet)** فوق `MQTTnet` لو حد طلبه.

٤. **قبل أي لغة تانية:** أمثلة JSON للاختبار (test vectors) جنب الـ contract، وكل package
يتختبر عليها.

### جهاز صاحب (companion) بـ AI

الـ ESP32 هو **الجسم** (مايك، سماعة، شاشة للعيون، LEDs، حساسات)، و**العقل** في الـ backend.

</div>

```
 companion device (ESP32-S3)                 backend (the small server)            AI model
 ┌────────────────────────┐   audio stream   ┌──────────────────────────┐
 │ mic ── wake word       │ ──WebSocket────► │ speech → text  (STT)     │
 │ speaker                │ ◄────────────────│ text → speech  (TTS)     │
 │ screen: face / eyes    │                  │                          │  text   ┌──────────┐
 │ LEDs, sensors          │   MQTT (Bedaya)  │ conversation + memory    │ ──────► │  Claude  │
 │                        │ ◄──command─────  │                          │ ◄────── │  (API)   │
 │  {"name":"face",       │   say, face      │  tools = Bedaya commands │  reply  └──────────┘
 │   "params":{"mood":    │ ──state────────► │  relay, read temp ...    │  + mood
 │   "happy"}}            │                  │                          │  + tool calls
 └────────────────────────┘                  └────────────┬─────────────┘
                                                          │ command / ack (MQTT)
                                                          ▼
                                             other Bedaya devices (lamp, pump, fan)
```

<div dir="rtl">

١. **الصوت:** الـ wake word يتسمع على الجهاز نفسه، وبعده بس الصوت يطلع للسيرفر (STT، ثم
الـ AI، ثم TTS). الصوت على WebSocket، والـ MQTT للتحكم بس.

٢. **الشخصية:** model جاهز بالـ API (مش هنبني model). الشخصية في الـ system prompt، وذاكرة
بسيطة في السيرفر.

٣. **الانفعالات:** الـ AI يرجّع مع الرد `mood` (بـ structured outputs)، والجهاز يغيّر العيون
والـ LEDs. ولو الـ mood جزء من الـ `state`، أي app يعرف مزاجه.

٤. **المهام (tool use):** كل Bedaya command يبقى tool. "طفّي النور" تبقى `relay`، والسيرفر
يستنى الـ **ack**، والـ AI ميقولش "طفيته" غير لو `ok:true`.

**الـ hardware:** للصوت الحقيقي ESP32-S3 فيه PSRAM (wake word بـ ESP-SR)، ومايك I2S
(INMP441)، وأمبليفاير I2S (MAX98357A)، وشاشة صغيرة. مشروع open source للدراسة:
xiaozhi-esp32.

**الـ model:** الافتراضي Claude Opus 5.5 (`claude-opus-5-5`)، وفيه Sonnet 5.5 وHaiku 5.5
لو حبينا أرخص أو أسرع. القرار وقت البناء. الـ streaming بيقلل التأخير في الكلام.

**حاجات لازم تتراعى:** "المشاعر" محاكاة ولازم يكون واضح إنه برنامج (خصوصًا للأطفال). الخصوصية:
مفيش صوت يطلع قبل الـ wake word، وLED بيوضح إنه بيسمع. الحاجات الخطيرة (باب، سخان) تتأكد
بسؤال. والتكلفة بالـ tokens محتاجة حدود.

### الغرائز (instincts): 3 طبقات زي المخ

</div>

```
 layer            where           speed        needs internet   example
 ───────────────  ──────────────  ───────────  ───────────────  ─────────────────────────────────
 1 reflex         ESP32 itself    instant      no               loud noise → startled eyes
 (instinct)                       (< 50 ms)                     touched → happy face
                                                                room dark → sleepy eyes
                                                                too hot → fan ON (safety)

 2 habit          backend rules   ~1 s         yes (to the      every day 7:00 you turn the light on
                                                backend)        → it starts doing it, or asks first

 3 thinking       backend + AI    2-5 s        yes              "you've been sitting 3 hours,
 (initiative)                                                    want me to remind you to stretch?"
```

<div dir="rtl">

الردود الغريزية في الـ sketch على الجهاز (مش في الـ library)، وشغالة والنت قاطع. والطبقة
التالتة محتاجة حدود: ساعات هدوء، وعدد مرات، وسؤال قبل أي حاجة خطيرة.

### الوصول من المحادثات (زي Instinct)

‏**Instinct** مساعد AI بتكلمه من WhatsApp أو SMS أو مكالمة من غير app (لسه beta بدعوة،
ديسمبر 2026). نعمل فكرة شبهه لـ Bedaya:

</div>

```
 you on WhatsApp / Telegram                backend (our small server)               devices
 ┌──────────────────────────┐  message    ┌───────────────────────────┐  command   ┌─────────┐
 │ "turn off the pump"      │ ──────────► │ AI (Claude) + tools       │ ─────────► │ ESP32   │
 │                          │             │ tools = Bedaya commands   │ ◄───ack─── │ pump-1  │
 │ "done ✅ pump is OFF"     │ ◄────────── │ answers only after ack    │            └─────────┘
 │                          │             │                           │  status    ┌─────────┐
 │ "⚠️ pump-1 went offline"  │ ◄────────── │ watches the broker 24/7   │ ◄───────── │ ESP32   │
 └──────────────────────────┘  alert      └───────────────────────────┘            └─────────┘
```

<div dir="rtl">

رسالة WhatsApp بتوصل من غير app، فده **بديل سهل للـ push notifications**.

| القناة | الملاحظات |
|---|---|
| Telegram bot | مجاني وسهل، أحسن بداية |
| WhatsApp | ‏WhatsApp Business Platform (Meta): business account، ورسايل معتمدة (templates) لو إنت اللي بتبدأ بعد 24 ساعة، وبيتحاسب بالرسالة |
| SMS | مزود خدمة، بفلوس |
| مكالمة صوتية | الأصعب والأغلى، لبعدين |

### أبواب كتير لعقل واحد: Siri وGoogle وMatter

</div>

```
                 ┌──────────── doors (how the user reaches it) ────────────┐
  our app (Flutter)   Telegram / WhatsApp   "Hey Siri ..."   "Hey Google ..."   Alexa
        │                    │                    │                 │              │
        │ MQTT live          │ message            │ App Intent      │ Google Home  │
        │                    │                    │ (HTTPS)         │ (Matter or   │
        ▼                    ▼                    ▼                 ▼  cloud)      ▼
  ┌─────────────────────────────────────────────────────────────────────────────────────┐
  │                 backend: AI (Claude) + tools + Matter bridge                       │
  └──────────────────────────────────────┬──────────────────────────────────────────────┘
                                         │ Bedaya command / ack  (MQTT)
                                         ▼
                                  ESP32 devices (unchanged)
```

<div dir="rtl">

١. **‏Siri:** الـ app يعرّف **App Intents** ("طفّي {الجهاز}")، وSiri ينفّذها **من غير ما يفتح
الـ app**: request للـ backend، يستنى الـ ack، ويرد "Done". وبتظهر في Shortcuts.

٢. **‏Google:** ‏Gemini بيحل محل Google Assistant (المصادر مختلفة على التواريخ، ومفيش توثيق
رسمي لقيناه عن مصير App Actions، ديسمبر 2026). **مش هنبني على App Actions.** الطريق الثابت:
أجهزتنا تظهر جوه **Google Home**.

٣. **‏Matter:** معيار مشترك (Apple Home وGoogle Home وAlexa وSmartThings). طريقتين:
**الـ ESP32 نفسه** (تقيل على الـ flash، وأوامره أنواع ثابتة، ولازم نتأكد من البورد)، أو
**‏Matter bridge في الـ backend (المقترح):** الـ ESP32 يفضل على MQTT، والـ bridge يقدّم أجهزة
Bedaya كأجهزة Matter.

**الحد:** ‏Siri وGoogle بـ Matter بيعرفوا أوامر بسيطة (شغّل، طفّي، الحرارة كام). الأسئلة
الذكية للـ AI بتاعنا (الـ app أو WhatsApp أو Telegram). الاتنين بيكملوا بعض.

**الترتيب (كله بعد الـ firmware):** ١. الـ backend وTelegram bot بـ AI وtools. ٢. ‏App
Intents لـ Siri. ٣. ‏Matter bridge. ٤. ‏WhatsApp لما يبقى منتج.

**الـ board والـ contract مش هيتغيروا في أي حاجة من دول.**

## 13. الـ TLS: القفل اللي على الرسايل

### المشكلة من غير TLS

على port 1883 الرسايل بتمشي **نص مكشوف**. أي حد في السكة بين الـ board والـ broker
(حد على نفس الـ Wi-Fi، الراوتر، شركة النت، أي سيرفر في النص) يقدر يعمل حاجتين:

١. **يقرا** كل حاجة: الحرارة، الـ state، الأوامر، وكمان الـ username والـ password
بتوع الـ broker لو بتستخدمهم.

٢. **يعمل نفسه الـ broker**: الـ board تتصل بيه وهي فاكراه الـ broker الحقيقي، وهو
يبعتلها `relay on` وقت ما يحب.

### الـ TLS بيدّي 3 حاجات

١. **تشفير:** اللي في السكة يشوف بيانات ملخبطة مش مفهومة.

٢. **التأكد من الـ broker:** الـ board تتأكد إنها بتكلم الـ broker الحقيقي، مش حد
عامل نفسه هو. ودي **أهم** من التشفير.

٣. **محدش يغيّر الرسالة في السكة:** لو اتغيّر byte واحد، الطرف التاني يكتشف.

### الشهادة (certificate) والـ CA

الـ broker معاه **شهادة**: زي البطاقة الشخصية. مكتوب فيها اسمه (الدومين أو الـ IP)
ومفتاحه العام، وعليها **إمضا** من جهة موثوقة اسمها **CA** (Certificate Authority)، زي
السجل المدني اللي بيطلّع البطاقة.

الـ board مش بتعرف الـ broker، بس بتعرف الـ CA: إحنا حاطين **شهادة الـ CA** جوه الـ
sketch (`setCACert`). لما الـ broker يوريها بطاقته، الـ board بتسأل:

١. الإمضا دي من الـ CA اللي أنا عارفاه؟

٢. الاسم اللي في البطاقة هو نفس اللي أنا بتصل بيه؟

لو الاتنين أيوه، تكمّل. لو لأ، تقفل الاتصال.

**المفتاح السري** بتاع الـ CA هو اللي بيمضي. اللي معاه يقدر يطلّع بطاقة لأي حد،
علشان كده بيفضل مستخبي ومبيتحطش على أي board. اللي بيتحط على الـ board هو الشهادة
العامة بس، ودي مش سر.

### الـ handshake: أول ثانية من الاتصال

</div>

```
 ESP32 (WiFiClientSecure)                         broker (port 8883)
   │                                                    │
   │ ── TCP connect ──────────────────────────────────► │
   │ ── "hello, I speak TLS 1.2/1.3" ─────────────────► │
   │ ◄─ "hello" + my certificate (signed by the CA) ─── │
   │                                                    │
   │  check: signed by the CA I know?  name matches?    │
   │  no  → close (the sketch sees err -3)              │
   │  yes ↓                                             │
   │ ◄═══ agree on a session key (key exchange) ══════► │
   │                                                    │
   │ ══ MQTT CONNECT, PUBLISH, ... (encrypted) ═══════► │
```

<div dir="rtl">

ده اللي بياخد ~1.15 ثانية على الـ LAN و~2 ثانية على الإنترنت: حسابات تقيلة على الـ
ESP32 (وهي أكبر حاجة في الـ 36 KB heap).

### فين الـ TLS في Bedaya؟

الـ library **مبتعرفش** إن فيه TLS أصلًا. كل طبقة بتكلم اللي تحتها بس:

</div>

```
  Bedaya            topics, JSON, acks, backoff        (same code, TLS or not)
    │
  MQTTClient        MQTT packets
    │  writes bytes to a Client&
  WiFiClientSecure  encrypts / decrypts, checks the certificate   ◄── TLS is here
    │
  TCP / Wi-Fi       moves the (encrypted) bytes
```

<div dir="rtl">

لو بعتّ `WiFiClient`، الـ bytes بتنزل مكشوفة. لو بعتّ `WiFiClientSecure`، بتتشفّر
قبل ما تنزل. ده نتيجة القرار ٣ (الـ library بتاخد `Client&`)، وعلشان كده مكانش فيه
أي تعديل في الـ library.

### الشهادات بتاعتنا للتجربة

`tool/tls/make-certs.sh` بيعمل "سجل مدني" صغير بتاعنا:

</div>

```
tool/tls/out/   (git-ignored)
  ca.key        the CA's secret key: signs, stays on the laptop, NEVER on a board
  ca.crt        the CA's public certificate: goes into the sketch (ca_cert.h)
  server.key    the broker's secret key: stays with Mosquitto
  server.crt    the broker's certificate: name = 192.168.1.25, signed by ca.key
```

<div dir="rtl">

الـ IP جوه الشهادة لأن الـ board بتتصل بـ `192.168.1.25`، فبتدوّر على الاسم ده جواها.
لو الـ IP اتغيّر، شغّل السكريبت تاني.

مع broker عام زي HiveMQ، الشهادة متمضية من CA معروفة (Amazon Root CA 1)، فإحنا
بنحط شهادة الـ CA دي في الـ sketch.

### اللي جرّبناه

| التجربة | النتيجة |
|---|---|
| CA صح، broker محلي | اتصل (~1.15 ثانية handshake) |
| CA غلط | اترفض كل مرة، عمره ما اتصل |
| HiveMQ على الإنترنت | اتصل (~2 ثانية)، relay، state، ack |
| heap | TLS بياخد ~36 KB، أقل حاجة فاضية 168 KB |
| flash | 82% بدل 75% |

**الـ CA الغلط هو أهم تجربة:** لو كان اتصل، كان معناه إن التشفير شغال بس من غير ما
يتأكد مين على الطرف التاني، وده نص الحماية بس.

### حاجتين لازم تفتكرهم

١. **`setHandshakeTimeout(10)`:** الافتراضي في الـ ESP32 **120 ثانية**. لو الـ broker
وقف في نص الـ handshake، الـ `loop()` يقف دقيقتين.

٢. **متستخدمش `setInsecure()`:** بيشفّر بس مش بيتأكد من الشهادة، يعني أي حد يقدر
يعمل نفسه الـ broker.

### اللي الـ TLS مش بيعمله

الـ TLS بيخلّي **الـ board** تتأكد من **الـ broker**. لكن مش بيخلّي **الـ broker** يتأكد
من **الـ board**: أي حد يقدر يتصل بالـ broker بتاعنا (هو anonymous) ويبعت أوامر. ده
محتاج حاجة تانية: username/password لكل جهاز (`setCredentials`) وACL عند الـ broker
(مين يقرا ويكتب على أنهي topic)، أو شهادة لكل جهاز (client certificate). دي جزء من
الـ backend بعدين.

## 14. قاموس صغير

| الكلمة | المعنى |
|---|---|
| broker | السيرفر اللي في النص، بيوصّل الرسايل |
| topic | عنوان الرسالة |
| publish / subscribe | تبعت على عنوان / تستلم من عنوان |
| retained | الـ broker يحتفظ بآخر رسالة للي هييجي بعدين |
| QoS 0 / 1 | من غير ضمان / مضمون (بس ممكن يتكرر) |
| Last Will | رسالة الـ broker ينشرها لو الجهاز اختفى فجأة |
| keepAlive | كل قد إيه الجهاز يثبت إنه موجود |
| ack | الرد على الأمر: اتنفذ ولا لأ |
| spike | تجربة سريعة علشان نتأكد من فكرة قبل ما نبني عليها |
| contract | الاتفاق المكتوب على شكل الرسايل بين الطرفين |
| core / adapter | كود عادي يتجرب على الـ PC / كود رفيع بيربطه بالـ Arduino |
| backend | سيرفر للحسابات والـ history والأتمتة، بيتصل بالـ broker كـ client |
| provisioning | إدخال الـ Wi-Fi وبيانات الجهاز أول مرة |
| ACL | قواعد عند الـ broker: مين يقرا ويكتب على أنهي topic |
| bridge | broker متوصل بـ broker تاني وبيبادلوا الرسايل |
| OTA | تحديث الـ firmware من بعيد (Over The Air) |
| modem | الموديول اللي بيوصّل الجهاز بشبكة الموبايل (فيه الشريحة) |
| LTE-M / NB-IoT | أنواع شبكات موبايل للـ IoT، كهربا قليلة وسرعة قليلة |
| TinyGSM | مكتبة Arduino بتحوّل الـ modem لـ `Client` عادي |
| NAT | الراوتر أو شبكة الموبايل بتخبي الجهاز، فهو يتصل بره بس محدش يتصل بيه |
| WebSocket | طريقة تانية لنقل MQTT، بيستخدمها المتصفح وبتعدي من الـ firewalls |
| push notification | إشعار بيوصل الموبايل والـ app نايم، عن طريق FCM (Google) أو APNs (Apple) |
| foreground service | طريقة على Android تخلي الـ app عايش في الخلفية بإشعار ثابت |
| Cloud Function | كود صغير بيصحى مع كل request وينام بعده (serverless) |
| webhook | الـ broker أو أي سيرفر ينادي URL لما يحصل حدث |
| CGNAT | NAT كبير عند شركة النت أو الموبايل، محدش يوصل للجهاز من برة خالص |
| wake word | الكلمة اللي بتصحّي المساعد ("يا صاحبي")، بتتسمع على الجهاز نفسه |
| STT / TTS | تحويل الكلام لنص / النص لكلام |
| tool use | الـ AI يطلب ينفّذ أداة (زي Bedaya command) ويستنى نتيجتها |
| App Intents | طريقة iOS علشان Siri ينفّذ أوامر الـ app من غير ما يفتحه |
| Matter | معيار مشترك لأجهزة البيت الذكي بين Apple وGoogle وAmazon |
| Matter bridge | سيرفر بيقدّم أجهزة مش Matter كأنها أجهزة Matter |
| TLS | قفل على الاتصال: تشفير + التأكد من الـ broker (port 8883) |
| certificate | بطاقة الـ broker: اسمه ومفتاحه العام، وعليها إمضا الـ CA |
| CA | الجهة اللي بتمضي الشهادات، والـ board بتثق فيها |
| handshake | أول خطوة في TLS: الشهادة بتتفحص ويتفقوا على مفتاح |

</div>
