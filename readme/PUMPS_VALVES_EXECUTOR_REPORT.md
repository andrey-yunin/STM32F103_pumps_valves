# Отчёт: Исполнитель насосов и клапанов (Pump Board, CAN_ADDR=0x30)

## 1. Назначение

Исполнитель управляет 13 насосами и 3 клапанами биохимического анализатора ДДС-240
через GPIO выходы микроконтроллера STM32F103C8T6. Получает команды от дирижера
по CAN-шине и выполняет включение/выключение устройств.

## 2. Аппаратная платформа

| Параметр | Значение |
|:---------|:---------|
| MCU | STM32F103C8T6 (20 КБ RAM, 64 КБ Flash) |
| Тактирование | HSI 8 МГц -> PLL x16 -> SYSCLK 64 МГц |
| APB1 | 32 МГц (для CAN) |
| APB2 | 64 МГц |
| CAN | bxCAN, 1 Мбит/с, 29-bit Extended ID, strict DLC=8 |
| RTOS | FreeRTOS, CMSIS_V2 |

### 2.1. CAN Bit Timing

Текущий профиль синхронизирован с DDS-240 Conductor и остальными исполнителями:

| Параметр | Значение |
|:---------|:---------|
| APB1 CAN clock | 32 МГц |
| Prescaler | 2 |
| BS1 | 11 TQ |
| BS2 | 4 TQ |
| SJW | 1 TQ |
| Расчетная скорость | 1 Мбит/с |
| Sample point | 75% |

## 3. Распиновка GPIO

### 3.1. Насосы (13 шт.)

| Физ. индекс | Метка CubeMX | Пин | Порт |
|:------------|:-------------|:-----|:-----|
| 0 | PUMP_1 | PA0 | GPIOA |
| 1 | PUMP_2 | PA1 | GPIOA |
| 2 | PUMP_3 | PA2 | GPIOA |
| 3 | PUMP_4 | PA3 | GPIOA |
| 4 | PUMP_5 | PA4 | GPIOA |
| 5 | PUMP_6 | PA5 | GPIOA |
| 6 | PUMP_7 | PA6 | GPIOA |
| 7 | PUMP_8 | PA7 | GPIOA |
| 8 | PUMP_9 | PA8 | GPIOA |
| 9 | PUMP_10 | PA9 | GPIOA |
| 10 | PUMP_11 | PA10 | GPIOA |
| 11 | PUMP_12 | PA15 | GPIOA |
| 12 | PUMP_13 | PB0 | GPIOB |

### 3.2. Клапаны (3 шт.)

| Физ. индекс | Метка CubeMX | Пин | Порт |
|:------------|:-------------|:-----|:-----|
| 0 | VALVE_1 | PB1 | GPIOB |
| 1 | VALVE_2 | PB2 | GPIOB |
| 2 | VALVE_3 | PB3 | GPIOB |

### 3.3. CAN

| Сигнал | Пин |
|:-------|:----|
| CAN_RX | PA11 |
| CAN_TX | PA12 |

### 3.4. Прочее

| Сигнал | Пин | Назначение |
|:-------|:----|:-----------|
| GPIO | PC13 | Светодиод на плате (отладка) |

## 4. История разработки

### 4.0. Текущая точка входа перед тестированием (05.05.2026)

Текущая рабочая версия перед новым тестовым циклом зафиксирована в [FLUIDICS_CURRENT_TEST_BASELINE_20260505.md](FLUIDICS_CURRENT_TEST_BASELINE_20260505.md).

Подтверждено:

- проект собирается: `text=35160`, `data=96`, `bss=16208`;
- текущий RTOS baseline после CubeMX regeneration: `configTOTAL_HEAP_SIZE=10240`, `task_dispatcher=256*4`, `task_can_handle=256*4`, `task_pump_contr=256*4`, `task_watchdog=128*4`;
- RAM по ELF-секциям: `.data=96`, `.bss=14672`, `._user_heap_stack=1536`, запас RAM около `4176` байт;
- CAN smoke-test `F001 GET_DEVICE_INFO` после перепрошивки проходит на NodeID `0x30`;
- CAN timing и пины сохранены: `PA11=CAN_RX`, `PA12=CAN_TX`, `Prescaler=2`, `BS1=11TQ`, `BS2=4TQ`, `TransmitFifoPriority=ENABLE`.

Текущая целевая логика:

- `PUMP_RUN_DURATION (0x0201)` является finite atomic-командой: `DONE` отправляется только после истечения `duration_ms` и выключения насоса;
- `PUMP_START/PUMP_STOP` остаются state/service/manual-командами;
- команды верхнего уровня Host не меняются, Дирижер переводит объемы/сценарные параметры через calibrator в executor-level `duration_ms`.

Не закрыто в новом тестовом цикле:

- no-load проверка `PUMP_RUN_DURATION 2000 ms` с отложенным `DONE`;
- `duration_ms=0 -> NACK INVALID_PARAM (0x0006)`;
- busy-channel сценарий `NACK DEVICE_BUSY (0x0003)`;
- новый `GET_STATUS` baseline после finite-command тестов.

### 4.1. Фаза 1: Создание проекта (декабрь 2025)
### 4.2. Фаза 2: Аудит перед интеграцией (06.03.2026)
### 4.3. Фаза 3: Рефакторинг (06.03.2026)
### 4.4. Фаза 4: Синхронизация с экосистемой (07.04.2026)
### 4.5. Фаза 5: Реализация сервисного слоя (07.04.2026)

## 4.6. Фаза 6: Аудит архитектуры и синхронизация с эталоном (08.04.2026)

Проведен глубокий аудит соответствия паттерну `STM32F103_step_motors_refactored`.

**Выполненные исправления:**
1. **Устранено дублирование ACK**: Теперь `ACK` отправляется только в Диспетчере.
2. **Унифицирован маппинг**: Модуль `device_mapping.c` переведен на динамическую работу через `AppConfig`.
3. **Исправлен парсинг timeout**: Диспетчер собирает `timeout_ms` как `uint32_t LE` из payload bytes 3-6; `PUMP_START` и историческая реализация `RUN_DURATION` с ненулевым timeout проверены на физической нагрузке. Новая finite-семантика `PUMP_RUN_DURATION -> DONE after OFF` фиксируется отдельным тестовым циклом 05.05.2026.

**Чек-лист соответствия (Compliance Checklist):**
- [x] **Архитектура**: Имена задач соответствуют стандарту (`task_dispatcher`).
- [x] **Именование IPC**: Очереди переименованы (`dispatcher_queueHandle`, `fluidics_queueHandle`).
- [x] **Идентификация**: Чтение 96-bit MCU UID и ответ на INFO реализованы.
- [x] **Flash-конфиг**: Хранение NodeID на Page 63 с Magic Key и CRC16 реализовано.
- [x] **Транспорт**: Mailbox Guard и Broadcast (ID 0x00) реализованы.
- [x] **Сервисный слой**: Поддержка команд `0xF0xx` в Диспетчере полностью внедрена.
- [x] **Fluidics (Advanced)**: Реализованы защитные таймауты (Safety Timeout) через ПО-таймеры.
- [x] **Fluidics (Advanced)**: Команда `0x0201` (RUN_DURATION) исторически проверена стендовым тестом с timeout `2000 ms`; новая finite-семантика требует повторного no-load подтверждения.
- [x] **Fluidics (Advanced)**: Устранено дублирование ACK в транзакциях.

## 4.7. Фаза 7: Переход на Директиву 2.0 (09.04.2026)
Внедрение строгой унификации для работы в составе единого "организма" DDS-240.

**Ключевые изменения:**
1. **Модель ресурсов**: Отказ от глобальных ID (10-25) в пользу локальных индексов каналов (0-15). Плата теперь является абстрактным пулом насосов (0-12) и клапанов (13-15).
2. **Строгий транспорт**: Переход на фиксированный DLC=8 для всех транзакций. Это повышает предсказуемость шины и упрощает аппаратную фильтрацию.
3. **Payload Alignment**: `timeout_ms` передается в байтах 3-6 кадра (`uint32_t LE`). Исправление исторически проверено кадрами `00301000#020200D007000000` и `00301000#010200D007000000`: нагрузка канала 0 отработала примерно 2 секунды и отключилась автоматически. Для текущей версии `0x0201` должен дополнительно подтвердить отложенный `DONE` после выключения.

## 4.8. Фаза 8: Стендовая верификация CAN с CANable (17.04.2026)

Проведена проверка реальной CAN-связи платы Fluidics через CANable под Linux Mint.

**Выполненные изменения и фиксации:**
1. **Скорость шины синхронизирована с экосистемой**: CAN переведен на 1 Мбит/с (`Prescaler=2`, `BS1=11TQ`, `BS2=4TQ`, APB1=32 МГц).
2. **Вызов `AppConfig_Init()` закреплен в USER CODE-блоке** после `osKernelInitialize()` и до создания задач, чтобы генерация CubeMX не удаляла инициализацию Flash-конфига.
3. **Уточнена фактическая распиновка CAN**: текущая прошивка и стендовая плата используют `PA11=CAN_RX`, `PA12=CAN_TX`.
4. **Добавлен пользовательский тестовый скрипт** `App_users/can_fluidics_test.sh` для проверки CANable/SocketCAN на 1 Мбит/с.

**Подтвержденные транзакции на 1 Мбит/с:**
- `GET_DEVICE_INFO (0xF001)`: получены `ACK`, три `DATA`-кадра и `DONE`.
- `PUMP_START (0x0202), channel 0`: получены `ACK` и `DONE`.
- `PUMP_STOP (0x0203), channel 0`: получены `ACK` и `DONE`.

**Контрольный профиль SocketCAN:**
```bash
ip link set can0 type can bitrate 1000000 sample-point 0.750 restart-ms 100 loopback off
```

**Эталонные команды проверки:**
```bash
./App_users/can_fluidics_test.sh setup
./App_users/can_fluidics_test.sh info
./App_users/can_fluidics_test.sh pump-cycle 0 1
```

## 4.9. Фаза 9: Проверка через CAN-switch и физическую нагрузку (20.04.2026)

Проведена стендовая проверка через пассивный CAN-switch, рассчитанный на подключение до 16 CAN-устройств. Предыдущий отказ связи был локализован на физическом уровне: поврежден разъем кабеля. После устранения дефекта плата стабильно отвечает через switch.

**Топология стенда:**
```text
CANable -> passive CAN switch -> Fluidics executor -> physical loads
```

**Команда проверки нагрузки:**
```bash
./App_users/can_fluidics_test.sh load-cycle 0 1 3 1 0.5
```

**Результат:**
- Выполнено 3 полных цикла.
- Канал 0: `PUMP_START` / `PUMP_STOP`, получены `ACK` и `DONE`, физическая нагрузка включалась и выключалась.
- Канал 1: `PUMP_START` / `PUMP_STOP`, получены `ACK` и `DONE`, физическая нагрузка включалась и выключалась.
- Совместный режим `0+1`: обе нагрузки включались одновременно и штатно останавливались.
- Физическая нагрузка: кулеры, вращение подтверждено визуально.
- После теста шина осталась в состоянии `ERROR-ACTIVE`.
- Новые `bus-errors`, `bus-off`, RX/TX errors не появились.
- Счетчики `error-warn=89` и `error-pass=23` не увеличились после дополнительного обмена; считаются следом прежних экспериментов с поврежденным разъемом.

**Вывод:** базовая работа GPIO-выходов под физической нагрузкой для каналов 0 и 1 подтверждена. CAN-транспорт через пассивный switch на 1 Мбит/с подтвержден для текущей стендовой топологии.

## 4.10. Фаза 10: Логические CAN-тесты без изменения физики (20.04.2026)

Проведены проверки ошибок, адресации и сервисного слоя без подключения дополнительных физических каналов.

**NACK matrix:**
- `PUMP_START (0x0202)` на клапанный индекс `13` -> `ACK` + `NACK 0x0002`.
- `VALVE_OPEN (0x0204)` на насосный индекс `0` -> `ACK` + `NACK 0x0002`.
- `PUMP_START (0x0202)` на индекс `16` вне диапазона -> `ACK` + `NACK 0x0002`.
- Неизвестная команда `0x9999` -> `ACK` + `NACK 0x0001`.
- `REBOOT (0xF002)` с неверным ключом -> `ACK` + `NACK 0x0004`.
- `FACTORY_RESET (0xF006)` с неверным ключом -> `ACK` + `NACK 0x0004`.

**Адресация:**
- Команда `GET_DEVICE_INFO` на чужой `DstAddr=0x20` проигнорирована без ответа.
- Broadcast `DstAddr=0x00` принят; получены `ACK`, три `DATA`-кадра и `DONE` от Fluidics.

**Read-only service:**
- `GET_UID (0xF004)` вернул `ACK`, два `DATA`-кадра и `DONE`.
- UID `48 FF 6A 06 49 85 70 54 25 58 15 67` совпадает с UID-фрагментами из `GET_DEVICE_INFO`.

**SET_NODE_ID без COMMIT:**
- `0x30 -> 0x31`: старый адрес перестал отвечать, новый адрес `0x31` ответил на `GET_DEVICE_INFO`.
- `0x31 -> 0x30`: адрес успешно возвращен, `0x30` снова ответил на `GET_DEVICE_INFO`.
- Особенность текущей реализации: для `SET_NODE_ID` `ACK` отправляется со старого NodeID, а `DONE` уже с нового NodeID.

**Persistence и reset:**
- `REBOOT (0xF002)` с ключом `0x55AA` -> `ACK` + `DONE`; после перезагрузки плата отвечает на `0x30`.
- `COMMIT (0xF003)` -> `ACK` + `DONE`; путь записи Flash завершен без `NACK`.
- `SET_NODE_ID + COMMIT + REBOOT`: адрес `0x30 -> 0x31` сохранен во Flash и пережил перезагрузку.
- Возврат `0x31 -> 0x30` + `COMMIT` + `REBOOT`: default-адрес `0x30` восстановлен и пережил перезагрузку.
- `FACTORY_RESET (0xF006)` с ключом `0xDEAD` -> `ACK` + `DONE`; после reinit плата отвечает на default `0x30`.

**Transport negative tests:**
- `DLC != 8` (`00301000#01F0`) -> silent drop, без `ACK/NACK`.
- Standard 11-bit ID (`123#...`) -> silent drop, без `ACK/NACK`.
- Не `COMMAND` message type (`01301000#...`) -> silent drop, без `ACK/NACK`.
- Недопустимые `SET_NODE_ID` значения `0x00/0x01/0x10/0x80` -> `ACK` + `NACK 0x0001`.

**Non-zero timeout:**
- `PUMP_START (0x0202)` канал `0`, timeout `2000 ms`: `00301000#020200D007000000`.
- Получены `ACK` и `DONE`, физическая нагрузка включилась и автоматически отключилась примерно через 2 секунды.
- Дополнительный `DONE` при safety auto-off не отправляется по текущей логике.

**RUN_DURATION:**
- `RUN_DURATION (0x0201)` канал `0`, timeout `2000 ms`: `00301000#010200D007000000`.
- Исторически получены `ACK` и `DONE`, физическая нагрузка отработала штатно.
- ВАЖНО: эта запись относится к старой семантике 20.04.2026. Текущий контракт DDS-240 требует, чтобы `DONE` по `PUMP_RUN_DURATION` подтверждал не старт GPIO/таймера, а завершение finite-команды: насос уже выключен после `duration_ms`.

**Safety timer start guard:**
- Логика включения нагрузки изменена: GPIO переводится в `ON` только после успешного запуска safety timer.
- Если таймер канала отсутствует или `osTimerStart()` возвращает ошибку, канал принудительно остается/возвращается в `OFF`.
- В отказной ветке отправляется `NACK 0x0003`, `DONE` не отправляется.
- После изменения выполнена регрессия: `GET_DEVICE_INFO`, `PUMP_START/STOP` и `RUN_DURATION 2000 ms` отработали штатно.

**Safe-state hook:**
- Реализован `PumpsValves_AllOff()`: все насосы и клапаны переводятся в `OFF`.
- Hook вызывается после `MX_GPIO_Init()`/`MX_CAN_Init()` в пользовательском блоке CubeMX до создания очередей и старта задач.
- `Error_Handler()` вызывает hook до `__disable_irq()`.
- `NMI`, `HardFault`, `MemManage`, `BusFault`, `UsageFault` вызывают hook через `EnterSafeFaultState()` до входа в аварийный цикл.
- После изменения выполнена регрессия: `PUMP_START/STOP` и `RUN_DURATION 2000 ms` сохранили штатные ответы `ACK/DONE`.
- Controlled fault-injection для входа в fault handlers не выполнялся на рабочей плате.

**Flash safety:**
- Конфигурация хранится на последней странице STM32F103C8 Flash: `0x0800FC00..0x0800FFFF`.
- Linker script ограничивает область приложения до `63K`, поэтому код и `.rodata` не размещаются в странице, которую стирает `COMMIT/FACTORY_RESET`.
- Сборка после изменения прошла: `text=32308`, `data=96`, `bss=9848`.
- Runtime-регрессия после прошивки PASS: `GET_INFO`, `COMMIT`, `REBOOT`, затем повторный `GET_INFO` на NodeID `0x30` с теми же UID-фрагментами.

**Состояние шины после тестов:** `ERROR-ACTIVE`, новые `bus-errors`, `bus-off`, RX/TX errors не появились; `error-warn=89` и `error-pass=23` не увеличились.

## 5. Таблица текущего состояния компонентов

| Component | Status |
|:----------|:-------|
| GPIO насосов/клапанов | ВЫПОЛНЕНО (модуль `pumps_valves_gpio`) |
| Архитектура задач (DDS-240) | ВЫПОЛНЕНО (`task_dispatcher`, `fluidics_queueHandle`) |
| CAN-транспорт (Advanced) | ВЫПОЛНЕНО И ПРОВЕРЕНО (1 Мбит/с, Extended ID, DLC=8, Mailbox Guard, Dynamic ID, passive CAN-switch) |
| Сервисный слой (0xFxxx) | ПРОВЕРЕНО НА СТЕНДЕ (INFO, GET_UID, REBOOT, COMMIT, SET_NODE_ID RAM/PERSISTENCE, FACTORY_RESET, invalid-key NACK) |
| Унификация (Directive 2.0)| ВЫПОЛНЕНО И ПРОВЕРЕНО (0-based ID, DLC=8) |
| Safety timer guard | РЕАЛИЗОВАНО, РЕГРЕССИЯ PASS (нагрузка включается только после успешного запуска таймера; fault-injection отказа таймера еще не выполнен) |
| Safe-state hook | РЕАЛИЗОВАНО, РЕГРЕССИЯ PASS (AllOff при старте, Error_Handler и fault handlers; fault-injection входа в fault handlers еще не выполнен) |
| Flash safety | РЕАЛИЗОВАНО И ПРОВЕРЕНО (config page `0x0800FC00` исключена из linker region; `COMMIT -> REBOOT -> GET_INFO` PASS) |
| Физическая нагрузка | ЧАСТИЧНО ПРОВЕРЕНО (каналы 0 и 1, индивидуально и совместно, 3 цикла) |

## 6. Реестр логических устройств (Device Registry)
(Локальные индексы 0-15, маппинг динамический)

### 6.1. Реестр по Директиве 2.0 (Локальные индексы)
| Логический ID (Index) | Тип | Физический канал |
|:----------------------|:----|:-----------------|
| 0 - 12                | Насос | PUMP_1 - PUMP_13 |
| 13 - 15               | Клапан| VALVE_1 - VALVE_3|

## 7. Архитектура задач FreeRTOS

| Задача | Стек | Приоритет | Назначение |
|:-------|:-----|:----------|:-----------|
| task_can_handle | 256×4 (1024 Б) | High | Транспорт: CAN RX/TX |
| task_dispatcher | 256×4 (1024 Б) | Normal | Прикладная логика, парсинг |
| task_pump_contr | 256×4 (1024 Б) | Normal | Исполнение GPIO, DONE |
| task_watchdog | 128×4 (512 Б) | Normal | IWDG supervisor heartbeat |

Текущий heap baseline после CubeMX regeneration: `configTOTAL_HEAP_SIZE=10240`.

## 8. Очереди FreeRTOS
(can_rx, can_tx, dispatcher_queue, fluidics_queue)

---

## 9. Механизм Safety Timeout (Advanced)

Для обеспечения безопасности оборудования внедрена система автоматического отключения.

### 9.1. Технология: FreeRTOS Software Timers
Используется виртуальный пул программных таймеров ОС:
- **Ресурсы**: 16 независимых таймеров в RAM (задача `Tmr Svc`).
- **Точность**: 1 мс.
- **Zero-Hardware**: Не требует пинов или аппаратных таймеров.

### 9.2. Алгоритм работы
1. **Активация**: При каждой команде `START`, `OPEN` или `PUMP_RUN_DURATION` сначала запускается/перезапускается локальный timer канала, затем включается GPIO.
2. **Таймауты по умолчанию**: Насосы — 60с, Клапаны — 300с.
3. **Авто-выключение**: По истечении времени callback выключает GPIO и передает completion-событие в задачу Fluidics.
4. **Остановка**: При команде `STOP` таймер останавливается штатно.

### 9.3. Транзакционная логика
- При штатной остановке отправляется `DONE`.
- Для `PUMP_RUN_DURATION` истечение timer является штатным completion finite-команды: `DONE` отправляется задачей Fluidics после выключения насоса.
- Для `PUMP_START/VALVE_OPEN` защитное автоотключение не является штатным `DONE` текущей команды; Дирижер видит это через status/recovery или operation timeout.
- При аварийном срабатывании `DONE` не отправляется.
- Если safety timer не может быть запущен, нагрузка не включается, отправляется `NACK 0x0003`, `DONE` не отправляется.

---

**Текущий статус**: "Fluidics Executor имеет промышленный reference history по CAN transport, channel 0/1 physical load, NACK matrix, addressing, service layer, GET_STATUS, IWDG, safe-state/fault-handler и Flash config page reservation. Текущая версия 05.05.2026 собрана с `configTOTAL_HEAP_SIZE=10240` и прошла `GET_DEVICE_INFO` smoke-test. Новая finite-семантика `PUMP_RUN_DURATION -> DONE after duration/off` реализована и ожидает no-load приемки перед подключением нагрузок."

**Industrialization note to Conductor**: Host-level commands are the source of truth and must not be reshaped for executor payloads. For dosing, Conductor must parse Host payload, calculate `duration_ms` through calibrator/device mapping, send one low-level `PUMP_RUN_DURATION`, and wait for executor `DONE` only after the pump is switched off. `PUMP_START/PUMP_STOP` remain service/manual state commands. If executor cannot start its local protection timer, it answers `NACK 0x0003` without `DONE`, and the load remains OFF.

*Документ обновлён: 05.05.2026*
