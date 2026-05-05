# Fluidics Current Test Baseline - 2026-05-05

Этот файл является короткой точкой входа перед началом нового тестового цикла. Он нужен, чтобы восстановить состояние проекта без истории чата.

## 1. Зафиксированная точка проекта

Текущий проект: `STM32F103_pumps_valves`.

База перед фиксацией этого документа:

- ветка `main`;
- исходный checkpoint: `0fc0e57 wip: fluidics run-duration refactor before hardware check`;
- рабочее дерево содержит только целевые изменения CubeMX/FreeRTOS:
  - `configTOTAL_HEAP_SIZE = 10240`;
  - `task_dispatcher` stack `256 * 4`;
  - `task_can_handle`, `task_pump_contr`, `task_watchdog` без дополнительных изменений;
  - CAN pins/timing сохранены: `PA11=CAN_RX`, `PA12=CAN_TX`, `Prescaler=2`, `BS1=11TQ`, `BS2=4TQ`, `TransmitFifoPriority=ENABLE`.

Сборка текущей версии:

```text
make -C Debug all -j4
text=35160, data=96, bss=16208
```

RAM по ELF-секциям:

```text
.data=96, .bss=14672, ._user_heap_stack=1536
RAM used = 16304 / 20480 bytes
RAM spare ~= 4176 bytes
```

## 2. Проверенный стендовый факт

После устранения плохого контакта на макетке и полной очистки Flash плата Fluidics отвечает на broadcast `GET_DEVICE_INFO`.

Фактический smoke-test после уменьшения RTOS heap/stack:

```text
TX 00001000 [8] 01 F0 00 00 00 00 00 00
RX 05103000 [8] 01 F0 00 00 00 00 00 00
RX 07103000 [8] 02 80 03 01 01 10 0C 22
RX 07103000 [8] 02 80 07 14 52 16 30 30
RX 07103000 [8] 02 80 30 30 30 32 00 00
RX 07103000 [8] 01 01 F0 00 00 00 00 00
```

Вывод: старт прошивки, CAN transport, NodeID `0x30`, DeviceType `0x03`, strict DLC=8 и порядок `ACK -> DATA -> DONE` на `F001` подтверждены без нагрузок.

Повторная проверка в текущем no-load цикле:

```text
(000.000000) TX 00001000 [8] 01 F0 00 00 00 00 00 00
(000.000385) RX 05103000 [8] 01 F0 00 00 00 00 00 00
(000.000411) RX 07103000 [8] 02 80 03 01 01 10 0C 22
(000.000659) RX 07103000 [8] 02 80 07 14 52 16 30 30
(000.000688) RX 07103000 [8] 02 80 30 30 30 32 00 00
(000.000963) RX 07103000 [8] 01 01 F0 00 00 00 00 00
```

Вывод повторной проверки: broadcast `GET_DEVICE_INFO` проходит; UID-фрагменты совпадают с текущим baseline; NodeID `0x30`, DeviceType `0x03`, FW `1.1`, `channels=16`, strict `DLC=8` и порядок `ACK -> DATA -> DONE` подтверждены.

## 3. Текущий контракт `PUMP_RUN_DURATION`

Команды верхнего уровня `Host -> Conductor` не меняются. Дирижер обязан парсить их по `Commands_API/User_Commands`, затем через recipe/translator/calibrator переводить пользовательскую величину, например объем, в физический параметр исполнителя.

Для насосов рецептный primitive:

```text
PUMP_RUN_DURATION(ch_idx, duration_ms)
```

Обязательная семантика:

- `ACK` отправляет Dispatcher после принятия валидного executor-фрейма;
- насос включается только после успешного старта one-shot timer;
- по истечении `duration_ms` executor выключает насос;
- `DONE` по `0x0201` отправляется только после выключения насоса;
- `duration_ms=0` должен дать `ACK + NACK INVALID_PARAM (0x0006)`, без включения выхода;
- повторная команда на занятый канал должна дать `ACK + NACK DEVICE_BUSY (0x0003)`;
- аварийный safe-state, watchdog recovery и fault path не отправляют штатный `DONE`.

`PUMP_START` и `PUMP_STOP` остаются state/service/manual командами. Их `DONE` означает достижение запрошенного состояния, а не окончание Host-рецепта.

## 4. Минимальный no-load тест перед нагрузками

Окно 1:

```bash
candump -tz -x can0
```

Окно 2:

```bash
cansend can0 00001000#01F0000000000000
```

Ожидание: `ACK -> 3 DATA -> DONE` от `0x30`.

Проверка finite `PUMP_RUN_DURATION` на 2000 ms без нагрузок:

```bash
cansend can0 00301000#010200D007000000
```

Ожидание: `ACK` сразу, затем `DONE` примерно после 2000 ms. На тесте без нагрузок оцениваем протокольное время и отсутствие reset; физическое включение не подтверждается.

Фактическая no-load приемка:

```text
(185.162688) TX 00301000 [8] 01 02 00 D0 07 00 00 00
(185.163149) RX 05103000 [8] 01 02 00 00 00 00 00 00
(187.157585) RX 07103000 [8] 01 01 02 00 00 00 00 00
```

Вывод: `ACK` пришел через ~0.46 ms, `DONE` пришел через ~1994.9 ms от TX. Быстрого `DONE` сразу после `ACK` нет, `NACK` нет, strict `DLC=8` сохранен. Новая finite-семантика `PUMP_RUN_DURATION 2000 ms -> delayed DONE after duration/off` подтверждена без нагрузок.

Проверка нулевой длительности:

```bash
cansend can0 00301000#0102000000000000
```

Ожидание: `ACK + NACK 0x0006`, без `DONE`.

Фактическая no-load приемка:

```text
(392.407985) TX 00301000 [8] 01 02 00 00 00 00 00 00
(392.408282) RX 05103000 [8] 01 02 00 00 00 00 00 00
(392.408468) RX 06103000 [8] 01 02 06 00 00 00 00 00
```

Вывод: транспортно валидная команда получила `ACK`, затем прикладный отказ `NACK INVALID_PARAM (0x0006)`. `ACK` пришел через ~0.30 ms, `NACK` через ~0.48 ms от TX; штатный `DONE` в отказном сценарии не отправляется.

Проверка busy:

```bash
cansend can0 00301000#0102008813000000
cansend can0 00301000#010200D007000000
```

Ожидание: первая команда получает `ACK`, вторая на тот же канал получает `ACK + NACK 0x0003`; первая команда завершится своим `DONE` после 5000 ms, если не была прервана recovery/stop.

Нецелевая попытка busy-проверки:

```text
(689.212440) TX 00301000 [8] 01 02 00 88 13 00 00 00
(689.212530) RX 05103000 [8] 01 02 00 00 00 00 00 00
(694.200664) RX 07103000 [8] 01 01 02 00 00 00 00 00
(698.229128) TX 00301000 [8] 01 02 00 D0 07 00 00 00
(698.229593) RX 05103000 [8] 01 02 00 00 00 00 00 00
(700.224925) RX 07103000 [8] 01 01 02 00 00 00 00 00
```

Вывод: busy-сценарий не был проверен, потому что вторая команда была отправлена после `DONE` первой. При этом последовательные finite-команды отработали штатно: 5000 ms -> `DONE` примерно через 4988 ms, затем 2000 ms -> `DONE` примерно через 1996 ms.

Фактическая no-load приемка busy-channel:

```text
(791.518357) TX 00301000 [8] 01 02 00 88 13 00 00 00
(791.518720) RX 05103000 [8] 01 02 00 00 00 00 00 00
(791.572839) TX 00301000 [8] 01 02 00 D0 07 00 00 00
(791.573207) RX 05103000 [8] 01 02 00 00 00 00 00 00
(791.573372) RX 06103000 [8] 01 02 03 00 00 00 00 00
(796.505352) RX 07103000 [8] 01 01 02 00 00 00 00 00
```

Вывод: вторая команда была отправлена через ~54.5 ms после первой, пока канал 0 был занят finite-командой 5000 ms. Вторая команда получила `ACK`, затем `NACK DEVICE_BUSY (0x0003)` без штатного `DONE`. Первая команда завершилась своим `DONE` примерно через 4987.0 ms от первого TX. Busy-channel отказ подтвержден без нагрузок.

## 5. Статус no-load цикла перед нагрузками

- [x] `PUMP_RUN_DURATION 2000 ms` с новым отложенным `DONE` подтвержден без нагрузки: `ACK` сразу, `DONE` примерно через 1995 ms.
- [x] `duration_ms=0 -> NACK INVALID_PARAM (0x0006)` подтвержден на шине: `ACK`, затем `NACK`, без штатного `DONE`.
- [x] `busy channel -> NACK DEVICE_BUSY (0x0003)` подтвержден на шине: повторная команда получила `ACK`, затем `NACK`, первая finite-команда завершилась своим `DONE`.
- [x] `GET_STATUS` после finite-command no-load цикла снят как baseline.
- No-load приемка перед следующим переходом к нагрузкам закрыта.

Фактический `GET_STATUS` baseline:

```text
(000.000000) TX 00301000 [8] 07 F0 00 00 00 00 00 00
(000.000333) RX 05103000 [8] 07 F0 00 00 00 00 00 00
(000.000363) RX 07103000 [8] 02 80 01 00 08 00 00 00
(000.000648) RX 07103000 [8] 02 80 02 00 12 00 00 00
(000.000681) RX 07103000 [8] 02 80 03 00 00 00 00 00
(000.000958) RX 07103000 [8] 02 80 04 00 00 00 00 00
(000.000977) RX 07103000 [8] 02 80 05 00 00 00 00 00
(000.001189) RX 07103000 [8] 02 80 06 00 00 00 00 00
(000.001322) RX 07103000 [8] 02 80 07 00 00 00 00 00
(000.001454) RX 07103000 [8] 02 80 08 00 00 00 00 00
(000.001626) RX 07103000 [8] 02 80 09 00 00 00 00 00
(000.001755) RX 07103000 [8] 02 80 0A 00 00 00 00 00
(000.001905) RX 07103000 [8] 02 80 0B 00 00 00 00 00
(000.001932) RX 07103000 [8] 02 80 0C 00 00 00 00 00
(000.002121) RX 07103000 [8] 02 80 0D 00 00 00 00 00
(000.002253) RX 07103000 [8] 02 80 0E 00 00 00 00 00
(000.002386) RX 07103000 [8] 02 80 0F 00 00 00 00 00
(000.002562) RX 07103000 [8] 02 80 10 00 00 00 00 00
(000.002696) RX 07103000 [8] 02 80 11 00 00 00 00 00
(000.002827) RX 07103000 [8] 02 80 12 00 00 00 00 00
(000.002980) RX 07103000 [8] 01 07 F0 00 00 00 00 00
```

Расшифровка baseline:

- `0x0001 RX_TOTAL = 8`.
- `0x0002 TX_TOTAL = 18`.
- `0x0003..0x0012 = 0`: RX/TX/Dispatcher/Application queue overflow, transport drops, TX mailbox timeout, HAL TX error, CAN error callback/warning/passive/bus-off, last HAL error and last ESR are clean.

Вывод: `GET_STATUS` вернул `ACK -> 18 DATA -> DONE`, все кадры `DLC=8`, DATA пришли до `DONE`. Диагностический baseline после no-load finite-command цикла чистый.

## 6. Начало физического прогона каналов

Первый целевой тест после no-load приемки:

```bash
cansend can0 00301000#010202E803000000
```

Фактический CAN результат:

```text
(296.717533) TX 00301000 [8] 01 02 02 E8 03 00 00 00
(296.717884) RX 05103000 [8] 01 02 00 00 00 00 00 00
(297.715791) RX 07103000 [8] 01 01 02 02 00 00 00 00
```

Вывод по CAN: `PUMP_RUN_DURATION ch=2 duration=1000 ms` получил `ACK` через ~0.35 ms и `DONE` через ~998.3 ms от TX. Протокольная finite-семантика для канала `2` подтверждена. Физическое наблюдение и GPIO-to-load соответствие канала `2` еще не зафиксированы.

Физический прогон остановлен перед продолжением: требуется перекоммутация стенда с макетной платы на прототип. До завершения перекоммутации и проверки питания/CAN/нагрузок новые команды на физические каналы не отправлять.

Ограничение текущего прототипного стенда после перекоммутации:

- подключены только две физические нагрузки-вентилятора, имитирующие насосы;
- нагрузка 1 подключена как первый насос: `ch_idx=0` / `PUMP_1`;
- нагрузка 2 подключена как второй насос: `ch_idx=1` / `PUMP_2`;
- насосные каналы `2..12` и клапанные каналы `13..15` без нагрузки;
- команды на `2..15` в этой конфигурации подтверждают только CAN/timing/логический GPIO path, но не физическую работу нагрузки.

Фактический входной тест прототипа с двумя нагрузками:

```text
(000.000000) TX 00301000 [8] 01 02 00 E8 03 00 00 00
(000.000325) RX 05103000 [8] 01 02 00 00 00 00 00 00
(001.001430) RX 07103000 [8] 01 01 02 00 00 00 00 00
(023.687770) TX 00301000 [8] 01 02 01 E8 03 00 00 00
(023.688143) RX 05103000 [8] 01 02 00 00 00 00 00 00
(024.689283) RX 07103000 [8] 01 01 02 01 00 00 00 00
```

Физическое наблюдение: оба вентилятора отработали штатно `ON -> OFF`.

Вывод: на прототипе загруженные каналы `0` и `1` подтверждены физически. Канал `0` получил `ACK` через ~0.33 ms и `DONE` через ~1001.4 ms; канал `1` получил `ACK` через ~0.37 ms и `DONE` через ~1001.5 ms. Оба `DONE` вернули корректный `device_id`.

Совместный тест двух доступных нагрузок:

```text
(000.000000) TX 00301000 [8] 01 02 00 E8 03 00 00 00
(000.000351) RX 05103000 [8] 01 02 00 00 00 00 00 00
(000.054448) TX 00301000 [8] 01 02 01 E8 03 00 00 00
(000.054822) RX 05103000 [8] 01 02 00 00 00 00 00 00
(001.000859) RX 07103000 [8] 01 01 02 00 00 00 00 00
(001.055918) RX 07103000 [8] 01 01 02 01 00 00 00 00
```

Вывод: каналы `0` и `1` могут выполнять finite-команды одновременно. Канал `1` был запущен через ~54.4 ms после канала `0`; оба получили `ACK`, затем отдельные `DONE` с корректными `device_id`. `DONE` канала `0` пришел через ~1000.9 ms от его TX, `DONE` канала `1` через ~1001.5 ms от его TX. Физическое наблюдение подтверждено: оба вентилятора отработали штатно `ON -> OFF`.

Post-load SocketCAN observation:

```text
can state ERROR-WARNING restart-ms 100
re-started=0
bus-errors=0
arbit-lost=0
error-warn=7
error-pass=20
bus-off=0
RX: packets=79 errors=0 dropped=0 missed=0
TX: packets=23 errors=0 dropped=0 carrier=0 collsns=0
```

Вывод: после нагрузки `0/1` шина не находится в полностью чистом `ERROR-ACTIVE`, а перешла/осталась в `ERROR-WARNING`. Критичных счетчиков `bus-errors`, `bus-off`, RX/TX errors и drops нет, но `error-warn=7` и `error-pass=20` требуют проверки динамики и сопоставления с `GET_STATUS` исполнителя. До выяснения, растут ли эти счетчики при дальнейших командах, физические тесты не расширять.

Post-load `GET_STATUS` исполнителя:

```text
(193.843097) TX 00301000 [8] 07 F0 00 00 00 00 00 00
(193.843508) RX 05103000 [8] 07 F0 00 00 00 00 00 00
(193.843527) RX 07103000 [8] 02 80 01 00 07 00 00 00
(193.843684) RX 07103000 [8] 02 80 02 00 0D 00 00 00
...
(193.845919) RX 07103000 [8] 02 80 12 00 00 00 00 00
(193.846097) RX 07103000 [8] 01 07 F0 00 00 00 00 00
```

Расшифровка:

- `0x0001 RX_TOTAL = 7`.
- `0x0002 TX_TOTAL = 13`.
- `0x0003..0x0012 = 0`: queue overflow, transport drops, TX mailbox timeout, HAL TX error, CAN error callback/warning/passive/bus-off, last HAL error, last ESR and app queue overflow are clean.

Вывод: исполнитель не фиксирует внутренних CAN fault/drop/overflow. Остается сравнить повторный `ip -details -statistics link show can0`, чтобы понять, продолжают ли расти `error-warn/error-pass` на стороне SocketCAN/CANable.

Повторный SocketCAN status после `GET_STATUS`:

```text
can state ERROR-WARNING restart-ms 100
re-started=0
bus-errors=0
arbit-lost=0
error-warn=8
error-pass=20
bus-off=0
RX: packets=100 errors=0 dropped=0 missed=0
TX: packets=24 errors=0 dropped=0 carrier=0 collsns=0
```

Вывод: `error-warn` вырос `7 -> 8` на диагностическом обмене, значит warning-счетчик CANable/SocketCAN не является только старым следом. При этом `bus-errors`, `bus-off`, RX/TX errors и drops остаются нулевыми, а исполнительский `GET_STATUS` чистый. До проверки физического уровня CAN нагрузочные тесты не расширять.

SocketCAN reset через `ip link set can0 down/up`:

```text
can state ERROR-ACTIVE restart-ms 100
re-started=0
bus-errors=0
arbit-lost=0
error-warn=8
error-pass=20
bus-off=0
RX: packets=100 errors=0 dropped=0 missed=0
TX: packets=24 errors=0 dropped=0
```

Вывод: после перезапуска интерфейса текущее состояние шины вернулось в `ERROR-ACTIVE`. Исторические счетчики `error-warn=8` и `error-pass=20` не обнулились на `down/up`, поэтому дальше оцениваем только их динамику после новых обменов.

Service exchange после SocketCAN reset:

```text
(000.000000) TX 00001000 [8] 01 F0 00 00 00 00 00 00
(000.000297) RX 05103000 [8] 01 F0 00 00 00 00 00 00
(000.000314) RX 07103000 [8] 02 80 03 01 01 10 48 FF
(000.000632) RX 07103000 [8] 02 80 6A 06 49 85 70 54
(000.000659) RX 07103000 [8] 02 80 25 58 15 67 00 00
(000.000844) RX 07103000 [8] 01 01 F0 00 00 00 00 00
```

SocketCAN status после service exchange:

```text
can state ERROR-WARNING restart-ms 100
re-started=0
bus-errors=0
arbit-lost=0
error-warn=9
error-pass=20
bus-off=0
RX: packets=106 errors=0 dropped=0 missed=0
TX: packets=25 errors=0 dropped=0
```

Вывод: `GET_DEVICE_INFO` протокольно проходит, но один service-обмен снова переводит/оставляет адаптер в `ERROR-WARNING`, а `error-warn` растет `8 -> 9`. Это подтверждает динамическую проблему на физическом уровне CAN или стороне CANable/подключения. До проверки терминаторов, CANH/CANL, GND и проводки нагрузочные команды не отправлять.

Повторная проверка после `can0 down/up`:

```text
До обмена:
can state ERROR-ACTIVE
error-warn=9
error-pass=20
bus-errors=0
bus-off=0
RX errors=0
TX errors=0

После одного cansend 00001000#01F0000000000000:
can state ERROR-PASSIVE
error-warn=9
error-pass=23
bus-errors=0
bus-off=0
RX errors=0
TX errors=0
RX packets: 106 -> 112
TX packets: 25 -> 26
```

Вывод: один service-frame переводит CANable/SocketCAN из `ERROR-ACTIVE` в `ERROR-PASSIVE`, `error-pass` растет `20 -> 23`. При этом RX packets растут, то есть ответы на шине есть. Это подтверждает физический/адаптерный CAN blocker; нагрузочные тесты остановлены до проверки терминаторов, общего GND, CANH/CANL, проводки и влияния программатора/земель.

Проверка терминации на обесточенной шине:

```text
CANH-CANL = 59.4..59.6 Ом
```

Вывод: два терминатора по 120 Ом видны корректно, обрыва линии или лишней терминации по измерению CANH-CANL нет. CAN blocker не объясняется терминацией; дальше проверять общий GND, полярность CANH/CANL и уровни CAN относительно земли.

Проверка общего GND на обесточенной шине:

```text
GND CANable <-> GND CAN transceiver/prototype ~= 0.6 Ом
GND CANable <-> GND CAN bus ~= 0.6 Ом
```

Вывод: общий GND между CANable и прототипом присутствует; измеренное значение похоже на сопротивление проводов/щупов. CAN blocker не объясняется отсутствием общей земли.

Причина CAN-blocker найдена: замялся контакт в разъеме. После исправления контакта CANable поднят штатным helper-скриптом:

```bash
./App_users/can_fluidics_test.sh setup
```

Состояние сразу после setup:

```text
can state ERROR-ACTIVE restart-ms 100
re-started=0
bus-errors=0
arbit-lost=0
error-warn=0
error-pass=0
bus-off=0
RX: packets=0 errors=0 dropped=0 missed=0
TX: packets=0 errors=0 dropped=0
```

Контрольный service-frame:

```bash
cansend can0 00001000#01F0000000000000
```

Состояние после service-frame:

```text
can state ERROR-ACTIVE restart-ms 100
re-started=0
bus-errors=0
arbit-lost=0
error-warn=0
error-pass=0
bus-off=0
RX: packets=6 errors=0 dropped=0 missed=0
TX: packets=1 errors=0 dropped=0
```

Вывод: после исправления контакта разъема CAN-шина снова чистая на service-обмене. Предыдущие `ERROR-WARNING/ERROR-PASSIVE` относились к дефекту контакта, а не к настройкам CANable или прошивке. Нагрузочные тесты можно продолжать только с обязательной проверкой SocketCAN counters после каждого блока.

Повторный нагрузочный тест после исправления разъема (`ch_idx=0 + ch_idx=1`, 1000 ms):

```text
(286.281015) TX 00301000 [8] 01 02 00 E8 03 00 00 00
(286.281396) RX 05103000 [8] 01 02 00 00 00 00 00 00
(286.335476) TX 00301000 [8] 01 02 01 E8 03 00 00 00
(286.335833) RX 05103000 [8] 01 02 00 00 00 00 00 00
(287.282487) RX 07103000 [8] 01 01 02 00 00 00 00 00
(287.336652) RX 07103000 [8] 01 01 02 01 00 00 00 00
```

SocketCAN до нагрузки:

```text
can state ERROR-ACTIVE restart-ms 100
re-started=0
bus-errors=0
arbit-lost=0
error-warn=0
error-pass=0
bus-off=0
RX: packets=6 errors=0 dropped=0 missed=0
TX: packets=1 errors=0 dropped=0
```

SocketCAN после нагрузки:

```text
can state ERROR-ACTIVE restart-ms 100
re-started=0
bus-errors=0
arbit-lost=0
error-warn=0
error-pass=0
bus-off=0
RX: packets=12 errors=0 dropped=0 missed=0
TX: packets=3 errors=0 dropped=0
```

Post-load `GET_STATUS`:

```text
(287.644022) TX 00301000 [8] 07 F0 00 00 00 00 00 00
(287.644370) RX 05103000 [8] 07 F0 00 00 00 00 00 00
(287.644423) RX 07103000 [8] 02 80 01 00 05 00 00 00
(287.644583) RX 07103000 [8] 02 80 02 00 0F 00 00 00
...
(287.646841) RX 07103000 [8] 02 80 12 00 00 00 00 00
(287.646983) RX 07103000 [8] 01 07 F0 00 00 00 00 00
```

Расшифровка post-fix `GET_STATUS`:

- `0x0001 RX_TOTAL = 5`.
- `0x0002 TX_TOTAL = 15`.
- `0x0003..0x0012 = 0`: queue overflow, transport drops, TX mailbox timeout, HAL TX error, CAN error callback/warning/passive/bus-off, last HAL error, last ESR and app queue overflow are clean.

SocketCAN после `GET_STATUS`:

```text
can state ERROR-ACTIVE restart-ms 100
re-started=0
bus-errors=0
arbit-lost=0
error-warn=0
error-pass=0
bus-off=0
RX: packets=33 errors=0 dropped=0 missed=0
TX: packets=4 errors=0 dropped=0
```

Вывод: повторный нагрузочный тест после ремонта разъема PASS. Канал `1` запущен через ~54.5 ms после канала `0`; оба канала получили быстрый `ACK`, затем отдельный `DONE` с корректным `device_id`. `DONE ch0` пришел через ~1001.47 ms от TX, `DONE ch1` через ~1001.18 ms от TX. SocketCAN оставался `ERROR-ACTIVE` до нагрузки, после нагрузки и после `GET_STATUS`; все error counters остались нулевыми.

Нагрузочный busy-channel тест после исправления разъема (`ch_idx=0`, 3000 ms + повторная 1000 ms через ~104 ms):

```text
(000.000000) TX 00301000 [8] 01 02 00 B8 0B 00 00 00
(000.000391) RX 05103000 [8] 01 02 00 00 00 00 00 00
(000.104347) TX 00301000 [8] 01 02 00 E8 03 00 00 00
(000.104725) RX 05103000 [8] 01 02 00 00 00 00 00 00
(000.104906) RX 06103000 [8] 01 02 03 00 00 00 00 00
(003.002781) RX 07103000 [8] 01 01 02 00 00 00 00 00
```

SocketCAN до busy-теста:

```text
can state ERROR-ACTIVE restart-ms 100
re-started=0
bus-errors=0
arbit-lost=0
error-warn=0
error-pass=0
bus-off=0
RX: packets=33 errors=0 dropped=0 missed=0
TX: packets=4 errors=0 dropped=0
```

SocketCAN после busy-теста:

```text
can state ERROR-ACTIVE restart-ms 100
re-started=0
bus-errors=0
arbit-lost=0
error-warn=0
error-pass=0
bus-off=0
RX: packets=39 errors=0 dropped=0 missed=0
TX: packets=6 errors=0 dropped=0
```

Вывод: loaded busy-channel защита PASS. Первая команда `ch0 3000 ms` получила `ACK`; повторная команда на тот же занятый канал через ~104.3 ms получила `ACK`, затем `NACK DEVICE_BUSY (0x0003)` без отдельного `DONE`. Первая команда завершилась единственным штатным `DONE` через ~3002.8 ms от первого TX. SocketCAN оставался `ERROR-ACTIVE`, все error counters остались нулевыми.

Зеркальный нагрузочный busy-channel тест второго реального канала (`ch_idx=1`, 3000 ms + повторная 1000 ms через ~104 ms):

```text
(205.436387) TX 00301000 [8] 01 02 01 B8 0B 00 00 00
(205.436766) RX 05103000 [8] 01 02 00 00 00 00 00 00
(205.540762) TX 00301000 [8] 01 02 01 E8 03 00 00 00
(205.541127) RX 05103000 [8] 01 02 00 00 00 00 00 00
(205.541326) RX 06103000 [8] 01 02 03 00 00 00 00 00
(208.438891) RX 07103000 [8] 01 01 02 01 00 00 00 00
```

SocketCAN до busy-теста `ch1`:

```text
can state ERROR-ACTIVE restart-ms 100
re-started=0
bus-errors=0
arbit-lost=0
error-warn=0
error-pass=0
bus-off=0
RX: packets=42 errors=0 dropped=0 missed=0
TX: packets=7 errors=0 dropped=0
```

SocketCAN после busy-теста `ch1`:

```text
can state ERROR-ACTIVE restart-ms 100
re-started=0
bus-errors=0
arbit-lost=0
error-warn=0
error-pass=0
bus-off=0
RX: packets=48 errors=0 dropped=0 missed=0
TX: packets=9 errors=0 dropped=0
```

Физическое наблюдение: второй вентилятор работал во время первой finite-команды и выключился штатно.

Вывод: loaded busy-channel защита второго реального канала PASS. Первая команда `ch1 3000 ms` получила `ACK`; повторная команда на тот же занятый канал через ~104.4 ms получила `ACK`, затем `NACK DEVICE_BUSY (0x0003)` без отдельного `DONE`. Первая команда завершилась единственным штатным `DONE` через ~3002.5 ms от первого TX, `device_id=1`. Второй вентилятор физически подтвердил цикл `ON -> OFF`. SocketCAN оставался `ERROR-ACTIVE`, все error counters остались нулевыми.

Нагрузочный invalid-duration safety test после исправления разъема (`ch_idx=0`, `duration_ms=0`):

```text
(000.000000) TX 00301000 [8] 01 02 00 00 00 00 00 00
(000.000371) RX 05103000 [8] 01 02 00 00 00 00 00 00
(000.000399) RX 06103000 [8] 01 02 06 00 00 00 00 00
```

Физическое наблюдение: нагрузка осталась без движения, вентилятор `ch0` не включался даже кратковременно.

SocketCAN до invalid-duration теста:

```text
can state ERROR-ACTIVE restart-ms 100
re-started=0
bus-errors=0
arbit-lost=0
error-warn=0
error-pass=0
bus-off=0
RX: packets=39 errors=0 dropped=0 missed=0
TX: packets=6 errors=0 dropped=0
```

SocketCAN после invalid-duration теста:

```text
can state ERROR-ACTIVE restart-ms 100
re-started=0
bus-errors=0
arbit-lost=0
error-warn=0
error-pass=0
bus-off=0
RX: packets=42 errors=0 dropped=0 missed=0
TX: packets=7 errors=0 dropped=0
```

Вывод: loaded invalid-duration safety PASS. Транспортно валидная команда получила `ACK` через ~0.37 ms, затем `NACK INVALID_PARAM (0x0006)` через ~0.40 ms от TX. Штатный `DONE` не отправлялся, выход не включался, нагрузка физически не двигалась. SocketCAN оставался `ERROR-ACTIVE`, все error counters остались нулевыми.

Зеркальный invalid-duration safety test второго реального канала (`ch_idx=1`, `duration_ms=0`):

```text
(000.000000) TX 00301000 [8] 01 02 01 00 00 00 00 00
(000.000379) RX 05103000 [8] 01 02 00 00 00 00 00 00
(000.000408) RX 06103000 [8] 01 02 06 00 00 00 00 00
```

Физическое наблюдение: второй вентилятор остался без движения.

SocketCAN до invalid-duration теста `ch1`:

```text
can state ERROR-ACTIVE restart-ms 100
re-started=0
bus-errors=0
arbit-lost=0
error-warn=0
error-pass=0
bus-off=0
RX: packets=48 errors=0 dropped=0 missed=0
TX: packets=9 errors=0 dropped=0
```

SocketCAN после invalid-duration теста `ch1`:

```text
can state ERROR-ACTIVE restart-ms 100
re-started=0
bus-errors=0
arbit-lost=0
error-warn=0
error-pass=0
bus-off=0
RX: packets=51 errors=0 dropped=0 missed=0
TX: packets=10 errors=0 dropped=0
```

Вывод: loaded invalid-duration safety второго реального канала PASS. Транспортно валидная команда получила `ACK` через ~0.38 ms, затем `NACK INVALID_PARAM (0x0006)` через ~0.41 ms от TX. Штатный `DONE` не отправлялся, выход не включался, второй вентилятор физически не двигался. SocketCAN оставался `ERROR-ACTIVE`, все error counters остались нулевыми.

Финальный `GET_STATUS` после всей серии нагрузочных и safety-тестов `ch_idx=0/1`:

```text
(233.524508) TX 00301000 [8] 07 F0 00 00 00 00 00 00
(233.524796) RX 05103000 [8] 07 F0 00 00 00 00 00 00
(233.524821) RX 07103000 [8] 02 80 01 00 0C 00 00 00
(233.525098) RX 07103000 [8] 02 80 02 00 2F 00 00 00
(233.525125) RX 07103000 [8] 02 80 03 00 00 00 00 00
(233.525397) RX 07103000 [8] 02 80 04 00 00 00 00 00
(233.525424) RX 07103000 [8] 02 80 05 00 00 00 00 00
(233.525619) RX 07103000 [8] 02 80 06 00 00 00 00 00
(233.525763) RX 07103000 [8] 02 80 07 00 00 00 00 00
(233.525920) RX 07103000 [8] 02 80 08 00 00 00 00 00
(233.526297) RX 07103000 [8] 02 80 09 00 00 00 00 00
(233.526306) RX 07103000 [8] 02 80 0A 00 00 00 00 00
(233.526333) RX 07103000 [8] 02 80 0B 00 00 00 00 00
(233.526532) RX 07103000 [8] 02 80 0C 00 00 00 00 00
(233.526551) RX 07103000 [8] 02 80 0D 00 00 00 00 00
(233.526713) RX 07103000 [8] 02 80 0E 00 00 00 00 00
(233.526862) RX 07103000 [8] 02 80 0F 00 00 00 00 00
(233.527012) RX 07103000 [8] 02 80 10 00 00 00 00 00
(233.527138) RX 07103000 [8] 02 80 11 00 00 00 00 00
(233.527336) RX 07103000 [8] 02 80 12 00 00 00 00 00
(233.527437) RX 07103000 [8] 01 07 F0 00 00 00 00 00
```

Расшифровка финального `GET_STATUS`:

- `0x0001 RX_TOTAL = 12`.
- `0x0002 TX_TOTAL = 47`.
- `0x0003..0x0012 = 0`: queue overflow, transport drops, TX mailbox timeout, HAL TX error, CAN error callback/warning/passive/bus-off, last HAL error, last ESR and app queue overflow are clean.

SocketCAN до финального `GET_STATUS`:

```text
can state ERROR-ACTIVE restart-ms 100
re-started=0
bus-errors=0
arbit-lost=0
error-warn=0
error-pass=0
bus-off=0
RX: packets=51 errors=0 dropped=0 missed=0
TX: packets=10 errors=0 dropped=0
```

SocketCAN после финального `GET_STATUS`:

```text
can state ERROR-ACTIVE restart-ms 100
re-started=0
bus-errors=0
arbit-lost=0
error-warn=0
error-pass=0
bus-off=0
RX: packets=72 errors=0 dropped=0 missed=0
TX: packets=11 errors=0 dropped=0
```

Вывод: финальный post-load/post-safety диагностический baseline PASS. После всей серии на двух реальных нагрузках исполнитель не зафиксировал queue overflow, transport drops, CAN warning/passive/bus-off, HAL TX errors или app queue overflow. SocketCAN до и после финального `GET_STATUS` остался `ERROR-ACTIVE`, все error counters нулевые.

## 7. Важные аппаратные замечания

- Текущий тест ведется через CAN adapter/CANable.
- Fluidics CAN pins: `PA11=CAN_RX`, `PA12=CAN_TX`.
- Motion project на этой же макетке может использовать другие CAN/RTOS настройки; перед сравнением прошивок проверять пины и фактическую схему.
- Недавняя причина "тишины" была плохим контактом на макетке, а не подтвержденным дефектом прошивки.
- Полная очистка Flash допустима как диагностический шаг, но нормальная перепрошивка тоже обновляет application region; config page защищена linker-ограничением `FLASH LENGTH = 63K`.
