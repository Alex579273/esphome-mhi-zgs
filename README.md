# mhi_zgs — универсальный ИК-драйвер кондиционеров Mitsubishi Heavy SRK20ZG-S/SRC20ZG-S для ESPHome (имитация пульта RKX502A001C)

Платформенный компонент `climate` для управления кондиционерами Mitsubishi Heavy Industries ZG-S по **88-битному ИК-протоколу** (11-байтовый кадр, сигнатура `52 AE C3 26`).

Компонент — **чистый драйвер**: он умеет кодировать/декодировать кадр, передавать его через `remote_transmitter` и принимать через `remote_receiver`. 
Он ничего не знает о MQTT, JSON, дисплеях, топиках, глобальных переменных и конкретной плате. Вся прикладная логика живёт в YAML пользователя.

## Возможности

- Передача состояния кондиционера по ИК (несущая 38 кГц).
- Приём и декодирование кадров с физического пульта через нативный `RemoteReceiverListener` — состояние компонента синхронизируется с реальностью.
- Стандартная сущность `climate`: режимы, уставка, скорость вентилятора, **preset** (Eco / Boost) и **swing**.
- Расширенные возможности протокола, недоступные в стандартном `climate`: 5 фиксированных положений вертикальных жалюзи, 8 горизонтальных зон, режим 3D AUTO, сервисные режимы CLEAN и ALLERGEN, смещение AUTO-режима, сохранение флагов таймера/сна.
- Триггер `on_remote_state` — событие «принята валидная команда с пульта» для внешней логики.
- Строгая валидация входящих кадров и исходящих команд.
- Детерминированность: без `delay()`, без блокировок, без динамических аллокаций в горячем пути приёма.

## Границы ответственности

| Компонент делает                              | Компонент НЕ делает                       |
|-----------------------------------------------|-------------------------------------------|
| Кодирование/декодирование кадра MHI-88        | Не публикует MQTT                         |
| ИК-передача и приём                           | Не парсит JSON                            |
| Хранение модели состояния                     | Не рисует UI                              |
| Валидация, дедупликация, защита от эха        | Не знает топиков и имён сущностей         |
| Публикация через `publish_state()` и триггеры | Не восстанавливает состояние после ребута |

Зависимости: **`climate` + `remote_base`**. Всё.

---

## Установка

### Локальная установка в проект

```
your_project/
├─ device.yaml
└─ components/
   └─ mhi_zgs/
      ├─ __init__.py
      ├─ climate.py
      ├─ automation.h
      ├─ mhi_zgs.h
      └─ mhi_zgs.cpp
```

```yaml
external_components:
  - source:
      type: local
      path: components
```

### Подключение напрямую из GitHub (рекомендуется)

```yaml
external_components:
  - source:
      type: git
      url: https://github.com/Alex579273/esphome-mhi-zgs
    components: [mhi_zgs]
```

---

## Минимальная конфигурация

```yaml
remote_transmitter:
  id: ir_tx
  pin: GPIO7
  carrier_duty_percent: 50%
  non_blocking: true          # ESP32: передача не блокирует loop

remote_receiver:
  id: ir_rx
  pin:
    number: GPIO16
    inverted: true            # выход TSOP активен по низкому уровню
    mode: INPUT_PULLUP
  filter: 50us

climate:
  - platform: mhi_zgs
    id: mhi_ac
    name: "MHI AC"
    transmitter_id: ir_tx
    receiver_id: ir_rx        # опционально
```

Этого достаточно: сущность появится в Home Assistant / web_server, а нажатия на штатный пульт будут подхватываться и обновлять состояние.

### Параметры конфигурации

| Ключ                                                            | Тип                     | Обяз. | Описание                                          |
|-----------------------------------------------------------------|-------------------------|-------|---------------------------------------------------|
| `transmitter_id`                                                | ID `remote_transmitter` | да    | Передатчик ИК                                     |
| `receiver_id`                                                   | ID `remote_receiver`    | нет   | Приёмник ИК. Без него работа только «на передачу» |
| `on_remote_state`                                               | Automation              | нет   | Триггер: принят и применён валидный кадр с пульта |
| `name`, `id`, `internal`, `visual`, `on_state`, `on_control`, … | —                       | —     | Стандартные ключи платформы `climate`             |

### Что заявляет сущность (traits)

| Свойство            | Значения                                         |
|---------------------|--------------------------------------------------|
| Режимы              | `OFF`, `COOL`, `HEAT`, `DRY`, `FAN_ONLY`, `AUTO` |
| Вентилятор          | `AUTO`, `LOW`, `MEDIUM`, `HIGH`                  |
| Preset              | `NONE`, `ECO`, `BOOST`                           |
| Swing               | `OFF`, `VERTICAL`, `HORIZONTAL`, `BOTH`          |
| Уставка             | 18…30 °C, шаг 1 °C                               |
| Текущая температура | поддерживается (подаётся извне, см. ниже)        |

---

## Как это работает

### Модель состояния

Кондиционер по ИК — **односторонний канал**: обратной связи от блока нет. Компонент хранит модель состояния и считает её достоверной, 
если она получена из валидного ИК-кадра (с пульта) или подтверждена собственной передачей.

Флаг `get_state_known()` = `false` после загрузки до первого валидного обмена. Прикладной логике рекомендуется показывать прочерки, а не выдуманные значения. 
Автоматического восстановления состояния после ребута нет — это сделано намеренно, чтобы не выдавать предположение за факт.

### Приём (RX)

`remote_receiver` вызывает `on_receive()` **в контексте основного loop**, не в прерывании. Обработчик:

1. Ищет заголовок в окне mark 2400…4000 мкс, space 1100…2100 мкс.
2. Декодирует 88 бит, LSB-first, с проверкой окон: mark 150…900 мкс, space 200…1800 мкс; порог «единицы» — `mark + space > 1100` мкс.
3. Проверяет сигнатуру `52 AE C3 26` и четыре пары «байт / инверсия» (3↔4, 5↔6, 7↔8, 9↔10).
4. Отбрасывает повтор в окне **400 мс** (подавление дребезга пульта и собственного ИК-эха).
5. Валидирует поля: коды режима/вентилятора/жалюзи, температура 18…30 °C, смещение AUTO −6…+6. Невалидный кадр отбрасывается целиком.
6. Применяет состояние → `publish_state()` → вызов `on_remote_state`.

Никаких аллокаций кучи: только стековые массивы `uint8_t[11]`.

### Передача (TX)

`send_command()` — единая атомарная точка входа:

```
валидация → кодирование кадра → RMT-передача → запись last_frame
          → подавление эха → применение состояния → publish_state()
```

Промежуточных кадров не бывает: одна команда = один кадр. 
Буфер `RemoteTransmitData` резервируется на 179 длительностей, поэтому повторных аллокаций при передаче нет.

### Отображение расширенных возможностей на стандартный climate

| В протоколе                     | В стандартном `climate`               |
|---------------------------------|---------------------------------------|
| Fan code `6` (Hi-Power)         | `preset: BOOST`, `fan_mode: HIGH`     |
| Fan code `7` (Economy)          | `preset: ECO`, `fan_mode: LOW`        |
| Вертикаль = SWING               | `swing_mode: VERTICAL` (или `BOTH`)   |
| Горизонталь = SWING или 3D AUTO | `swing_mode: HORIZONTAL` (или `BOTH`) |
| Фиксированные положения жалюзи  | только через расширенный API          |

Компонент запоминает **последнюю обычную скорость вентилятора**, поэтому `preset: NONE` корректно возвращает её, а не оставляет кондиционер в Hi-Power.

---

## Протокол MHI-88

Кадр: 11 байт, 88 бит, LSB-first, несущая 38 кГц.

| Байт   | Содержимое              |
|--------|-------------------------|
| 0…3    | Сигнатура `52 AE C3 26` |
| 4      | `D9` (инверсия байта 3) |
| 5 / 6  | `~air_reg` / `air_reg`  |
| 7 / 8  | `~fan_reg` / `fan_reg`  |
| 9 / 10 | `b9` / `~b9`            |

**`air_reg` (байт 6)**

| Биты   | Значение              |
|--------|-----------------------|
| `0x10` | ALLERGEN              |
| `0x20` | CLEAN                 |
| `0x02` | вертикаль, бит 2      |
| `0x0C` | горизонталь, биты 2–3 |
| `0xC0` | горизонталь, биты 0–1 |

**`fan_reg` (байт 8)**

| Биты   | Значение                      |
|--------|-------------------------------|
| `0xE0` | код вентилятора (0/2/3/4/6/7) |
| `0x18` | вертикаль, биты 0–1           |
| `0x07` | режим таймера / сна (0…5)     |

**`b9` (байт 9)**

| Биты   | Значение                                            |
|--------|-----------------------------------------------------|
| `0x08` | 1 = питание OFF                                     |
| `0x07` | код режима (3 heat, 4 fan, 5 dry, 6 cool, 7 auto)   |
| `0xF0` | COOL/HEAT/DRY: `32 − T`; AUTO: `8 − offset`; FAN: 0 |

**Тайминги (мкс):** заголовок 3200/1600, бит-mark 400, space 400 (ноль) / 1200 (единица), стоп-mark 400.

> В кадре OFF байты режима и вентилятора обнуляются, но биты CLEAN/ALLERGEN сохраняются — сервисная очистка выполняется на выключенном блоке.

**Таймер и сон (байт 8, биты 0…2):**

Поле `b8 & 0x07` — перечисление взведённого режима таймера/сна, а не набор флагов. 
Подтверждено на SRK20ZG-S / SRC20ZG-S с пультом RKX502A001C.

| Код | Константа       | Комбинация  |
|-----|-----------------|-------------|
| 0   | `kTimerNone`    | нет таймера |
| 1   | `kTimerSleep`   | SLEEP       |
| 2   | `kTimerOn`      | ON-таймер   |
| 3   | `kTimerOnSleep` | ON + SLEEP  |
| 4   | `kTimerOnOff`   | ON + OFF    |
| 5   | `kTimerOff`     | OFF-таймер  |

Значения 6 и 7 пультом не порождает. 
Комбинации SLEEP+OFF и ON+OFF+SLEEP недопустимы. Приём сохраняет сырое значение (для 6/7 timer_mode_to_str() вернёт "UNKNOWN"), передача разрешает только 0…5.

**Правила пульта: **

ON сбрасывает SLEEP и сохраняет OFF; 
OFF сбрасывает SLEEP и сохраняет ON; 
SLEEP сбрасывает OFF и сохраняет ON; 
CANCEL обнуляет поле. 
Порядок установки пары ON/OFF на код не влияет.

**Длительность в кадр не входит.** 
Проверено эмпирически: шаг 10 минут в ON/OFF и шаг 1 час в SLEEP код не меняют. 
Это согласуется с бюджетом свободных битов (3 бита в b8 + 1 в b6, на 1…24 ч нужно ≥5). 
Отсчёт ведёт пульт, а по истечении присылает обычный кадр ON/OFF — приёмник его поймает и синхронизирует модель. 
Код нужен блоку только чтобы знать взведённый режим и вести собственную логику (для SLEEP — плавный сдвиг уставки).

Компонент сохраняет это поле. Любая команда строится от get_command(), поэтому взведённый режим не сбрасывается сторонними командами со шлюза. 
До появления этого поля драйвер обнулял младшие биты fan_reg при каждой передаче и молча снимал сон/таймер.
  Важно: Не взводите таймер со шлюза. Длительность живёт в пульте: если отправить timer_mode = kTimerOn, блок увидит «таймер взведён» и зажжёт индикацию, 
  но команду включения никто не пришлёт — отсчитывать некому. Кнопки ON/OFF-таймера на панели дают ложное ожидание. Поле следует читать и сохранять, 
  а реальные отложенные сценарии строить на стороне YAML.
  Исключение — SLEEP: флаг запускает собственную логику блока, поэтому его можно комбинировать со своим отложенным выключением:

script:
  - id: ac_sleep_2h
    mode: restart          # повторный запуск перезадает таймер
    then:
      - lambda: |-
          auto *ac = id(mhi_ac);
          auto cmd = ac->get_command();
          cmd.timer_mode = mhi_zgs::MHIZGSClimate::kTimerSleep;
          ac->send_command(cmd);
      - delay: 2h
      - lambda: |-
          auto *ac = id(mhi_ac);
          auto cmd = ac->get_command();
          cmd.power_on   = false;
          cmd.timer_mode = mhi_zgs::MHIZGSClimate::kTimerNone;
          ac->send_command(cmd);

  - id: ac_timer_cancel
    then:
      - script.stop: ac_sleep_2h
      - lambda: |-
          auto *ac = id(mhi_ac);
          auto cmd = ac->get_command();
          cmd.timer_mode = mhi_zgs::MHIZGSClimate::kTimerNone;
          ac->send_command(cmd);

В JSON-контракте поле одно: "timer": "NONE" | "SLEEP" | "ON" | "ON_SLEEP" | "ON_OFF" | "OFF".

---

## Программный API (C++)

### Доступ из лямбд YAML

`id()` в вашей конфигурации возвращает **указатель**. Правильная форма:

```cpp
auto *ac = id(mhi_ac);
ac->send_command(cmd);
```

Прямая форма `id(mhi_ac).method()` тоже работает (кодогенератор ESPHome разворачивает её сам), 
но **нельзя** писать `auto &ac = id(mhi_ac);` — получится ссылка на указатель, и `ac.method()` не скомпилируется.

### Структура команды

```cpp
struct MHIZGSClimate::Command {
  bool    power_on;
  uint8_t mode_code;       // kModeCool / kModeHeat / kModeDry / kModeFan / kModeAuto
  uint8_t temperature_c;   // 18..30, клампится автоматически
  uint8_t fan_code;        // kFanAuto / Low / Medium / High / HiPower / Economy
  uint8_t vert_code;       // kVertOff / kVertSwing / kVertPos1..5
  uint8_t hor_code;        // kHorOff / kHorSwing / ... / kHor3dAuto
  int8_t  auto_offset;     // -6..+6, используется только в режиме AUTO
  bool    clean;
  bool    allergen;
  uint8_t timer_mode;      // kTimerNone / kTimerSleep / kTimerOn / kTimerOnSleep / kTimerOnOff / kTimerOff
};
```

### Основные методы

| Метод                                                      | Назначение                                                                                                       |
|------------------------------------------------------------|------------------------------------------------------------------------------------------------------------------|
| `Command get_command() const`                              | Снимок текущего состояния                                                                                        |
| `bool send_command(const Command &)`                       | Валидация → ИК TX → обновление → `publish_state()`. `false` при невалидных параметрах или отсутствии передатчика |
| `bool set_current_temperature(float)`                      | Подача показаний внешнего датчика. Отбраковывает `NaN/Inf` и выход за −40…60 °C                                  |
| `void add_on_remote_state_callback(std::function<void()>)` | Подписка на событие приёма с пульта                                                                              |

### Геттеры

get_power_on(), get_state_known(), get_mode_code(), 
get_fan_code(), get_vert_code(), get_hor_code(), 
get_auto_offset(), get_clean(), get_allergen(), 
get_timer_mode(), get_last_frame() (указатель на 11 байт), get_last_frame_valid().

Плюс публичные поля базового `climate`: `mode`, `target_temperature`, `current_temperature`, `fan_mode`, `preset`, `swing_mode`.

### Строковые конвертеры (без аллокаций)

```cpp
static const char *mode_code_to_str(uint8_t);   // "cool","heat","dry","fan_only","auto","off"
static const char *fan_code_to_str(uint8_t);    // "auto","low","medium","high","turbo","eco"
static const char *vert_code_to_str(uint8_t);   // "OFF","SWING","HORIZ","75","50","25","VERT"
static const char *hor_code_to_str(uint8_t);    // "OFF","SWING","BOTH_LEFT",...,"3D_AUTO"

static bool mode_from_string(const char *, uint8_t &);
static bool fan_from_string (const char *, uint8_t &);   // принимает также "med","hi"
static bool vert_from_string(const char *, uint8_t &);
static bool hor_from_string (const char *, uint8_t &);
static bool timer_mode_from_string(const char *, uint8_t &);
```

Все коды протокола доступны как публичные константы: `mhi_zgs::MHIZGSClimate::kFanHiPower` и т. д.

---

## Примеры

### 1. Управление через стандартный `climate.control`

```yaml
script:
  - id: ac_night_mode
    then:
      - climate.control:
          id: mhi_ac
          mode: COOL
          target_temperature: 24
          fan_mode: LOW
          preset: ECO
          swing_mode: OFF
```

### 2. Расширенная команда из лямбды

Кнопка «3D AUTO + комфортная уставка»:

```yaml
button:
  - platform: template
    name: "AC Comfort 3D"
    on_press:
      - lambda: |-
          auto *ac = id(mhi_ac);
          auto cmd = ac->get_command();
          cmd.power_on      = true;
          cmd.mode_code     = mhi_zgs::MHIZGSClimate::kModeCool;
          cmd.temperature_c = 24;
          cmd.fan_code      = mhi_zgs::MHIZGSClimate::kFanAuto;
          cmd.hor_code      = mhi_zgs::MHIZGSClimate::kHor3dAuto;
          cmd.vert_code     = mhi_zgs::MHIZGSClimate::kVertSwing;
          if (!ac->send_command(cmd)) {
            ESP_LOGW("app", "AC command rejected");
          }
```

### 3. Смещение AUTO-режима

В AUTO уставка задаётся не температурой, а смещением −6…+6:

```yaml
- lambda: |-
    auto *ac = id(mhi_ac);
    auto cmd = ac->get_command();
    cmd.power_on    = true;
    cmd.mode_code   = mhi_zgs::MHIZGSClimate::kModeAuto;
    cmd.auto_offset = -2;
    ac->send_command(cmd);
```

### 4. Реакция на пульт и на изменение состояния

```yaml
climate:
  - platform: mhi_zgs
    id: mhi_ac
    transmitter_id: ir_tx
    receiver_id: ir_rx
    on_state:
      then:
        - logger.log: "AC state changed"
        # здесь — публикация в MQTT, обновление UI и т.п.
    on_remote_state:
      then:
        - logger.log: "Command received from physical IR remote"
```

### 5. Внешний датчик комнатной температуры

```yaml
i2c:
  - id: bus_i2c
    sda: GPIO4
    scl: GPIO6

sensor:
  - platform: sht3xd
    i2c_id: bus_i2c
    address: 0x44
    update_interval: 30s
    temperature:
      name: "Room Temperature"
      filters:
        - offset: -1.5        # компенсация самонагрева платы
      on_value:
        then:
          - lambda: |-
              auto *ac = id(mhi_ac);
              ac->set_current_temperature(x);
```

### 6. MQTT-мост (прикладной уровень, вне компонента)

Компонент не знает про MQTT — мост строится в YAML.

**Публикация состояния по `on_state`:**

```yaml
mqtt:
  id: mqtt_client
  broker: !secret mqtt_broker_ip
  username: !secret mqtt_user
  password: !secret mqtt_password
  idf_send_async: true        # ESP32: публикация не блокирует loop

script:
  - id: publish_ac_state
    mode: restart
    then:
      - mqtt.publish_json:
          topic: home/devices/climate/ac01/state
          retain: true
          payload: |-
            auto *ac = id(mhi_ac);
            const bool on = ac->get_power_on();
            const uint8_t f = ac->get_fan_code();
            root["known"]       = ac->get_state_known();
            root["power"]       = on ? "ON" : "OFF";
            root["mode"]        = on ? mhi_zgs::MHIZGSClimate::mode_code_to_str(ac->get_mode_code()) : "off";
            root["target_temp"] = static_cast<int>(lroundf(ac->target_temperature));
            if (std::isfinite(ac->current_temperature)) {
              root["current_temp"] = roundf(ac->current_temperature * 10.0f) / 10.0f;
            } else {
              root["current_temp"] = nullptr;
            }
            root["fan"]     = mhi_zgs::MHIZGSClimate::fan_code_to_str(f);
            root["swing_v"] = mhi_zgs::MHIZGSClimate::vert_code_to_str(ac->get_vert_code());
            root["swing_h"] = mhi_zgs::MHIZGSClimate::hor_code_to_str(ac->get_hor_code());
            root["turbo"]   = (on && f == mhi_zgs::MHIZGSClimate::kFanHiPower) ? "ON" : "OFF";
            root["eco"]     = (on && f == mhi_zgs::MHIZGSClimate::kFanEconomy) ? "ON" : "OFF";
            root["clean"]   = ac->get_clean() ? "ON" : "OFF";
            root["allergen"]= ac->get_allergen() ? "ON" : "OFF";
			root["timer"]   = mhi_zgs::MHIZGSClimate::timer_mode_to_str(ac->get_timer_mode());
```

**Приём команд:**

```yaml
mqtt:
  # ...
  on_json_message:
    topic: home/devices/climate/ac01/set
    then:
      - lambda: |-
          auto *ac = id(mhi_ac);
          auto cmd = ac->get_command();

          if (x["power"].is<const char *>())
            cmd.power_on = strcmp(x["power"].as<const char *>(), "ON") == 0;

          if (x["mode"].is<const char *>()) {
            const char *m = x["mode"].as<const char *>();
            if (strcmp(m, "off") == 0) {
              cmd.power_on = false;
            } else {
              uint8_t code = 0;
              if (!mhi_zgs::MHIZGSClimate::mode_from_string(m, code)) return;
              cmd.power_on  = true;
              cmd.mode_code = code;
            }
          }

          if (x["target_temp"].is<float>() || x["target_temp"].is<int>()) {
            const float v = x["target_temp"].as<float>();
            if (!std::isfinite(v)) return;
            cmd.temperature_c = static_cast<uint8_t>(lroundf(v));   // клампится в send_command
          }

          if (x["fan"].is<const char *>()) {
            uint8_t code = 0;
            if (!mhi_zgs::MHIZGSClimate::fan_from_string(x["fan"].as<const char *>(), code)) return;
            cmd.fan_code = code;
          }

          ac->send_command(cmd);
```

> **Важно при вызове `publish()` из лямбды.** 
У `MQTTClientComponent::publish` две перегрузки, и вызов с 4 аргументами и литералом `0` неоднозначен. 
Используйте `const char*`-версию с явной длиной — заодно без аллокаций `std::string`:

> ```cpp
> char buf[64];
> std::snprintf(buf, sizeof(buf), "{\"fan\":\"%s\"}", "low");
> id(mqtt_client).publish("home/devices/climate/ac01/set", buf, strlen(buf), 0, false);
> ```

---

## Особенности и ограничения

- **Обратной связи от кондиционера нет.** Если команда не дошла (перекрыт ИК-луч, помеха), компонент об этом не узнает. 
Для критичных сценариев предусматривайте повтор команды на прикладном уровне.
- **Состояние не восстанавливается после ребута.** До первого обмена `get_state_known() == false`.
- **Дедупликация 400 мс.** Повторный идентичный кадр в этом окне игнорируется. Это же подавляет приём собственного ИК-эха.
- **Приёмник не обязателен.** Без `receiver_id` компонент работает только на передачу, но не увидит команд с физического пульта.
- **AUTO-режим** использует смещение, а не уставку. `target_temperature` в этом режиме хранится, но в кадр не кодируется.
- **Режим FAN_ONLY** не кодирует температуру (ниббл = 0).

## Диагностика

**Проверьте, что ваш пульт использует этот протокол.** Включите дамп и нажмите кнопку на пульте:

```yaml
remote_receiver:
  id: ir_rx
  pin: { number: GPIO16, inverted: true, mode: INPUT_PULLUP }
  dump: raw
```

В логе должен быть кадр с заголовком ≈3200/1600 мкс и 88 битами. Первые байты после декодирования — `52 AE C3 26`.

| Симптом                                        | Причина / что проверить                                                                     |
|------------------------------------------------|---------------------------------------------------------------------------------------------|
| `IR transmitter is not configured`             | Не задан `transmitter_id`                                                                   |
| Кондиционер не реагирует                       | Полярность ИК-светодиода, драйвер/транзистор, `carrier_duty_percent: 50%`, направление луча |
| Кадры с пульта не принимаются                  | Инверсия пина TSOP (`inverted: true`), питание 3.3 В, `filter: 50us`                        |
| `Ignoring frame with invalid MHI state fields` | Пульт другой ревизии протокола — сверьте дамп с таблицей кадра выше                         |
| Состояние «---» после старта                   | Норма: `state_known == false` до первого обмена                                             |
| Дублирование команд                            | Проверьте, не принимает ли приёмник собственную передачу — окно 400 мс должно её подавлять  |

## Аппаратные замечания

- ИК-светодиод подключайте **через транзистор/драйвер**, а не напрямую к GPIO: ток импульса 50…100 мА.
- Приёмник — TSOP-серия на 38 кГц (TSOP38238 и аналоги), питание 3.3 В, выход активен по низкому уровню.
- Разносите приёмник и передатчик, чтобы снизить вероятность приёма собственного эха.
- Не размещайте датчик температуры рядом с ИК-светодиодом и дисплеем — самонагрев искажает показания.

## Совместимость

- Целевая версия: **ESPHome 2026.11.0** (проверено).
- `climate.py` поддерживает обе схемы регистрации приёмника: новую (`remote_base.add_listener`, ESPHome 2026.x) и старую (`register_listener`).
- `non_blocking: true` у `remote_transmitter` доступно на ESP32; на других платформах ключ уберите.
- Требуется C++17 (стандарт ESPHome).

## Файлы

| Файл           | Назначение                                       |
|----------------|--------------------------------------------------|
| `__init__.py`  | Пространство имён `mhi_zgs`                      |
| `climate.py`   | Схема конфигурации и кодогенерация               |
| `automation.h` | Триггер `RemoteStateTrigger` (`on_remote_state`) |
| `mhi_zgs.h`    | Класс, константы протокола, публичный API        |
| `mhi_zgs.cpp`  | Кодирование, декодирование, валидация, состояние |

## Лицензия

Проект распространяется под лицензией MIT — подробности в файле LICENSE.
