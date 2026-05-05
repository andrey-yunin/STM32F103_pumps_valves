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

Проверка нулевой длительности:

```bash
cansend can0 00301000#0102000000000000
```

Ожидание: `ACK + NACK 0x0006`, без `DONE`.

Проверка busy:

```bash
cansend can0 00301000#0102008813000000
cansend can0 00301000#010200D007000000
```

Ожидание: первая команда получает `ACK`, вторая на тот же канал получает `ACK + NACK 0x0003`; первая команда завершится своим `DONE` после 5000 ms, если не была прервана recovery/stop.

## 5. Что еще не закрыто в новой логике

- `PUMP_RUN_DURATION 2000 ms` с новым отложенным `DONE` еще не проверен после RTOS-регенерации.
- `duration_ms=0 -> NACK INVALID_PARAM` еще не проверен на шине.
- `busy channel -> NACK DEVICE_BUSY` еще не проверен на шине.
- `GET_STATUS` после нового прогона желательно снять как baseline.
- Нагрузки подключать только после no-load подтверждения новой finite-семантики.

## 6. Важные аппаратные замечания

- Текущий тест ведется через CAN adapter/CANable.
- Fluidics CAN pins: `PA11=CAN_RX`, `PA12=CAN_TX`.
- Motion project на этой же макетке может использовать другие CAN/RTOS настройки; перед сравнением прошивок проверять пины и фактическую схему.
- Недавняя причина "тишины" была плохим контактом на макетке, а не подтвержденным дефектом прошивки.
- Полная очистка Flash допустима как диагностический шаг, но нормальная перепрошивка тоже обновляет application region; config page защищена linker-ограничением `FLASH LENGTH = 63K`.
