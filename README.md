# Parking Курсова робота

ESP32 + 2× HC-SR04 + Wi-Fi + Adafruit IO. Два незалежні паркомісця (`park-1`,
`park-2`), кожне зі своїм ультразвуковим сенсором, визначають зайнятість за
асиметричним правилом гістерезису і публікують телеметрію та стан на
дашборд Adafruit IO; дашборд може надсилати команди назад на пристрій.

Архітектуру й послідовність обміну див. у [`docs/architecture.svg`](docs/architecture.svg)
та [`docs/sequence.svg`](docs/sequence.svg).

## Апаратна частина

| Сигнал | GPIO |
|---|---|
| Sonar 1 — Trigger | задається в `PZIR-course-work.c` (`GPIO_SONAR_1_TRIGGER`) |
| Sonar 1 — Echo | `GPIO_SONAR_1_ECHO` |
| Sonar 2 — Trigger | `GPIO_SONAR_2_TRIGGER` |
| Sonar 2 — Echo | `GPIO_SONAR_2_ECHO` |

Обидва сенсори живляться від одного ESP32; HC-SR04 ping серіалізовано через м'ютекс з мінімальним інтервалом
`PING_SETTLE_MS` між вимірюваннями (деталі — у коментарях `PZIR-course-work.c`).

## Структура проєкту

```
main/
  PZIR-course-work.c       точка входу, FreeRTOS-задачі, MQTT-контракт
  include/ src/
    hc-sr04.*               драйвер ультразвукового сенсора
    occupancy_rule.*         правило гістерезису (без ESP-IDF, юніт-тестоване окремо)
    wifi.*                   Wi-Fi з безкінечним перепідключенням
    aio_mqtt.*               MQTT-клієнт Adafruit IO
  Kconfig.projbuild          Wi-Fi SSID/пароль, Adafruit IO username/key
tests/
  test_occupancy_rule.c      автономні юніт-тести правила (без апаратури, plain gcc)
  test_matrix.md             повний тестовий протокол (§7 методички) з доказами
docs/
  architecture.svg           компонентна схема
  sequence.svg                діаграма послідовності телеметрії й команди
```

## Налаштування

Облікові дані Wi-Fi та Adafruit IO **не** зберігаються в коді — задаються
через `idf.py menuconfig` (записуються в `sdkconfig`, який не комітиться):

```bash
idf.py menuconfig
# → PZIR Course Work Configuration →
#     Wi-Fi SSID / Wi-Fi Password / Adafruit IO Username / Adafruit IO Key
```

## Збирання та прошивка

```bash
idf.py build
idf.py -p /dev/ttyUSB0 flash monitor
```

## MQTT-контракт (Adafruit IO feeds)

Для кожного паркомісця `N` (1, 2):

| Feed | Напрям | Призначення |
|---|---|---|
| `park-N-telemetry` | пристрій → дашборд | JSON: `schema_version, event_id, device_id, observed_at, metric, value, unit, state, source` |
| `park-N-state` | пристрій → дашборд | лише слово `occupied`/`free`, публікується тільки на реальному переході (для Indicator-блоку) |
| `park-N-cmd` | дашборд → пристрій | команда: JSON `{"command_id", "expires_at"}` або просте значення Toggle-блоку (`1`/`0`/`on`/`off`) |
| `park-N-ack` | пристрій → дашборд | підтвердження: `{"command_id", "status": "applied"/"expired"/"rejected", "ack_at"}` |

Правило зайнятості (`occupancy_rule.c`): два послідовних виміри `<40 см` →
`occupied`; один вимір `>60 см` → `free`; 40–60 см — мертва зона, що зберігає
попередній стан.

## Тестування

- Модульні тести правила (без апаратури):
  ```bash
  cd tests
  gcc -std=c11 -Wall -I ../main/include ../main/src/occupancy_rule.c test_occupancy_rule.c -o test_occupancy_rule
  ./test_occupancy_rule
  ```
- Повний тестовий протокол із фактичними результатами та посиланнями на
  докази — [`tests/test_matrix.md`](tests/test_matrix.md).

## Відомі обмеження

- Лічильник серії вимірювань і логічний стан правила зберігаються лише в
  оперативній пам'яті — скидаються при перезавантаженні пристрою.
- Дедуплікація за `event_id` реалізована лише для команд (`command_id`);
  для телеметрії окремого сховища подій немає (Adafruit IO цього не робить).


