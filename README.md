# WP6003 → MQTT (ESP32-C3 Super Mini)

Скетч `read1.ino` читает данные с BLE-датчика **WP6003** (Sensirion SGP30 внутри)
и публикует их в MQTT. Плата — **ESP32-C3 Super Mini**, библиотеки — **NimBLE-Arduino 2.x**
и **PubSubClient**.

## Возможности

- Подключение к датчику по BLE (по MAC-адресу или по имени).
- Периодический опрос датчика командой `0xAB` каждые 10 с.
- Публикация данных в MQTT раз в 10 с:
  - JSON в `ESPBLE/<MAC>/data`;
  - отдельные значения в `ESPBLE/<MAC>/temp`, `/tvoc`, `/hcho`, `/eco2`, `/rssi`, `/uptime`;
  - человекочитаемая строка в `ESPBLE/<MAC>/text`;
  - статус в `ESPBLE/<MAC>/status` (`online` / `offline` / `warmup` / `stale`).
- Автоматическое переподключение Wi-Fi, MQTT и BLE.
- LWT (Last Will and Testament): при потере связи брокер публикует `offline`.

## Аппаратная часть

- **ESP32-C3 Super Mini** (ESP32-C3, BLE 5, Wi-Fi).
- **WP6003** — BLE-датчик качества воздуха (температура, TVOC, HCHO, eCO2).
- Питание ESP32 — от USB. Датчик питается автономно (батарейки).

## Как найти датчик и прописать MAC

1. Прошейте скетч с **пустым** `SENSOR_MAC` (или с любым значением — главное, чтобы
   в Serial был включён вывод сканирования):

   ```cpp
   static const char* SENSOR_MAC = "";   // поиск по имени
   static const char* SENSOR_NAME_PREFIX = "6003#";
   ```

2. Откройте монитор порта на **115200** и дождитесь строки `BLE: сканирование 5 с...`.
   В логе появится список всех BLE-устройств, например:

   ```
   [0] MAC=e2:bb:9e:70:ad:90  RSSI=-80  имя='L3250 Series'
   [1] MAC=60:03:03:94:4f:33  RSSI=-50  имя='6003#0600303944F33'
   [2] MAC=03:28:50:9e:83:72  RSSI=-91  имя=''
   ```

3. Найдите строку, где имя начинается с `6003#` — это и есть ваш датчик.
   Запишите его **MAC** (в примере — `60:03:03:94:4f:33`).

4. Пропишите MAC в скетче:

   ```cpp
   static const char* SENSOR_MAC = "60:03:03:94:4F:33";
   ```

5. Прошейте скетч заново. Теперь поиск по имени не используется — ESP32
   подключается сразу по адресу, что быстрее и надёжнее.

> **Важно:** имя датчика может отличаться от `WP6003#...`. В реальности
> WP6003 отдаёт имя вида `6003#<часть MAC>`, поэтому префикс в коде —
> `"6003#"`, а не `"WP6003#"`.

## Настройка Wi-Fi и MQTT

В начале `read1.ino`:

```cpp
static const char* WIFI_SSID = "KamazX";
static const char* WIFI_PASS = "...";

static const char* MQTT_HOST = "mqtt.k240.ru";
static const uint16_t MQTT_PORT = 1883;
static const char* MQTT_USER = "";
static const char* MQTT_PASS = "";
static const char* MQTT_CLIENT_ID = "wp6003-c3";
```

## Топики MQTT

Базовый префикс формируется автоматически из **BLE-адреса ESP32** (без двоеточий,
в верхнем регистре): `ESPBLE/<MAC>`.

| Топик | Что публикуется |
|-------|-----------------|
| `ESPBLE/<MAC>/data` | JSON со всеми значениями |
| `ESPBLE/<MAC>/status` | online / offline / warmup / stale (LWT) |
| `ESPBLE/<MAC>/temp` | температура, °C |
| `ESPBLE/<MAC>/tvoc` | TVOC, мг/м³ (делится на 1000) |
| `ESPBLE/<MAC>/hcho` | HCHO, мг/м³ (делится на 1000) |
| `ESPBLE/<MAC>/eco2` | eCO2, ppm |
| `ESPBLE/<MAC>/rssi` | RSSI Wi-Fi, dBm |
| `ESPBLE/<MAC>/uptime` | время работы, с |
| `ESPBLE/<MAC>/text` | человекочитаемая строка |

### Пример сообщений

```
ESPBLE/<MAC>/data   → {"temp":24.0,"tvoc":1.259,"hcho":0.200,"eco2":804,"rssi":-43,"uptime":180}
ESPBLE/<MAC>/temp   → 24.0
ESPBLE/<MAC>/tvoc   → 1.259
ESPBLE/<MAC>/hcho   → 0.200
ESPBLE/<MAC>/eco2   → 804
ESPBLE/<MAC>/rssi   → -43
ESPBLE/<MAC>/uptime → 180
ESPBLE/<MAC>/text   → temp=24.0 tvoc=1.259 hcho=0.200 eco2=804 rssi=-43 uptime=180
ESPBLE/<MAC>/status → online
```

## Протокол BLE

- Сервис: `FFF0`
- TX (запись): `FFF1` — **write without response**
- RX (уведомления): `FFF4` — notify

Команды:

| Команда | Назначение |
|---------|------------|
| `0xAB` | запрос текущих показаний |
| `0xEE` | магическая инициализация (как в `wp6003_probe.py`) |
| `0xAE 0x01 0x05` | магическая инициализация (продолжение) |
| `0xAA <год> <мес> <день> <час> <мин> <сек>` | синхронизация времени (NTP) |

Ответ датчика — пакет длиной **18 байт**, первый байт `0x0A`. Разбор:

| Байты | Поле |
|-------|------|
| 1 | год (2000 + значение) |
| 2 | месяц |
| 3 | день |
| 4 | час |
| 5 | минута |
| 6–7 | температура × 10 (int16, big-endian) |
| 8–9 | u1 (служебное) |
| 10–11 | TVOC (делится на 1000) |
| 12–13 | HCHO (делится на 1000) |
| 14–15 | u2 (служебное) |
| 16–17 | eCO2, ppm |

Если TVOC или HCHO равны `16383` (или eCO2 = 0), датчик ещё **греется** —
публикуется статус `warmup`.

## Сборка и прошивка

```cmd
compc3
uplc3 COM19
serial COM19
```

Или вручную:

```cmd
arduino-cli compile --fqbn esp32:esp32:esp32c3:CDCOnBoot=cdc read1
arduino-cli upload -p COM19 --fqbn esp32:esp32:esp32c3:CDCOnBoot=cdc read1
```

## Известные особенности

- **USB Serial/JTAG на ESP32-C3** может терять связь при активной работе Wi-Fi/BLE.
  Рекомендуется снизить мощность TX (`NimBLEDevice::setPower(8)` и
  `esp_wifi_set_max_tx_power(WIFI_POWER_8_5dBm)`) и использовать качественный
  USB-кабель с достаточным питанием.
- **Калибровки у WP6003 нет.** Внутри стоит SGP30, который самокалибруется
  по базовой линии. Дайте датчику «подышать» чистым воздухом несколько часов
  после первого включения — он запомнит фон и будет точнее.
- **Retain:** числовые топики публикуются с `retain=true`, JSON и текст — с
  `retain=false`. Статус — `retain=true` (LWT).

## Структура файлов

```
read1.ino   — основной скетч
gen.py          — этот генератор README
README.md       — сгенерированная документация
```

---

_Сгенерировано 2026-12-14 12:12 скриптом `gen.py`._
