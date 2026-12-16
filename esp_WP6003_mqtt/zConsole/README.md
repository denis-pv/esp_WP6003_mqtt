# zConsole

Лёгкая последовательная консоль для ESP32 (Arduino core) с таблицей переменных, правами доступа, диапазонами, командами-функциями, экспортом/импортом настроек и неблокирующим `tick()`.

## Возможности

- Переменные типов `int`, `float`, `String`, `bool`
- Права `rw` / `ro` (запись в `ro` запрещена)
- Проверка диапазона `min..max` для `int`/`float`
- Комментарий к каждой переменной
- Команды-функции (`addCommand`) с приоритетом над переменными
- Неблокирующий `tick(Stream&)` — вызывается из `loop()`
- Встроенные команды: `help`, `vars`, `export`, `import`
- Поддержка строк с пробелами и кавычек

## Установка

Скопируйте `zConsole.h` и `zConsole.cpp` в папку скетча (рядом с `.ino`) или в `libraries/zConsole/` Arduino IDE.

## Быстрый старт

```cpp
#include "zConsole.h"

zConsole con;
int interval = 1000;
float threshold = 25.5f;
String ssid = "MyWiFi";
bool led = false;

void cmdReboot(const String&) { ESP.restart(); }

void setup() {
  Serial.begin(115200);
  con.addInt("ut", &interval, VP_RW, 100, 60000, "update interval ms");
  con.addFloat("thr", &threshold, VP_RW, 0.0f, 100.0f, "threshold");
  con.addString("ssid", &ssid, VP_RW, "WiFi SSID");
  con.addBool("led", &led, VP_RW, "LED state");
  con.addCommand("reboot", "restart ESP32", cmdReboot);
}

void loop() {
  con.tick(Serial);
}
```

## API

| Метод | Описание |
|---|---|
| `void addInt(const char* name, int* p, VarPerm perm, int minV = 0, int maxV = 0, const char* comment = "")` | зарегистрировать int-переменную (`min`, `max`, `comment`) |
| `void addFloat(const char* name, float* p, VarPerm perm, float minV = 0, float maxV = 0, const char* comment = "")` | зарегистрировать float-переменную (`min`, `max`, `comment`) |
| `void addString(const char* name, String* p, VarPerm perm, const char* comment = "")` | зарегистрировать String-переменную (`comment`) |
| `void addBool(const char* name, bool* p, VarPerm perm, const char* comment = "")` | зарегистрировать bool-переменную (`comment`) |
| `void addCommand(const char* name, const char* desc, CmdFn fn)` | зарегистрировать функцию-команду (`name`, `desc`, `fn`) |
| `void tick(Stream& io)` | неблокирующая обработка ввода; вызывать из `loop()` |

### Сигнатуры

```cpp
void addInt(const char* name, int* p, VarPerm perm, int minV = 0, int maxV = 0, const char* comment = "");
void addFloat(const char* name, float* p, VarPerm perm, float minV = 0, float maxV = 0, const char* comment = "");
void addString(const char* name, String* p, VarPerm perm, const char* comment = "");
void addBool(const char* name, bool* p, VarPerm perm, const char* comment = "");
void addCommand(const char* name, const char* desc, CmdFn fn);
void tick(Stream& io);
```

## Типы и права

| Перечисление | Значение | Описание |
|---|---|---|
| `VarType::VT_INT` | `VT_INT` | целое число |
| `VarType::VT_FLOAT` | `VT_FLOAT` | число с плавающей точкой |
| `VarType::VT_STRING` | `VT_STRING` | строка (String) |
| `VarType::VT_BOOL` | `VT_BOOL` | логическое значение |
| `VarPerm::VP_RW` | `VP_RW` | чтение/запись |
| `VarPerm::VP_RO` | `VP_RO` | только чтение |

## Встроенные команды консоли

| Команда | Описание |
|---|---|
| `help` | список команд и их описаний |
| `vars` | все переменные в формате `name=value` |
| `export` | выгрузить все `rw`-переменные как `name=value` |
| `import` | загрузить строки `name=value` до строки `end` |
| `<var>` | прочитать значение переменной |
| `<var>=<value>` | записать значение (`rw` only) |
| `<var>?` | подробности: тип, права, диапазон, значение, комментарий |

## Формат значений

- `int` — целое число, проверяется `min..max`
- `float` — число с плавающей точкой, проверяется `min..max`
- `bool` — `1`/`0`, `true`/`false`, `on`/`off`
- `String` — строка; пробелы допускаются, кавычки по краям снимаются

Примеры:

```text
ut=2000
thr=30.5
led=on
ssid="My WiFi"
ssid=My WiFi
```

## Импорт / экспорт

```text
export
→ ut=1000
→ thr=25.500
→ ssid="MyWiFi"
→ led=false

import
ut=2000
ssid=Other
end
→ OK: ut=2000
→ OK: ssid="Other"
→ IMPORT done
```

## Структуры

### `VarEntry`

| Поле | Тип |
|---|---|
| `name` | `String` |
| `type` | `VarType` |
| `perm` | `VarPerm` |
| `minVal` | `double` |
| `maxVal` | `double` |
| `comment` | `String` |
| `hasRange` | `bool` |

### `CmdEntry`

| Поле | Тип |
|---|---|
| `name` | `String` |
| `desc` | `String` |
| `fn` | `CmdFn` |

## Примечания

- `tick(Stream&)` не блокирует `loop()`; `import` реализован конечным автоматом
- Команды-функции ищутся раньше переменных — имя команды не конфликтует с переменной
- В `VarEntry.hasRange` диапазон считается заданным, если `min != 0 || max != 0`
- `setValue` для `String` снимает обрамляющие кавычки, если они есть
- Максимальная длина строки ввода — 256 символов
