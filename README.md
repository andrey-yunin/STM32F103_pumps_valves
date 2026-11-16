# DDS-240 Fluidics Executor (Pump & Valve Controller)

![Platform: STM32F103](https://img.shields.io/badge/Platform-STM32F103C8T6-blue)
![RTOS: FreeRTOS](https://img.shields.io/badge/RTOS-FreeRTOS%20v10.3-green)
![Standard: DDS--240](https://img.shields.io/badge/Standard-DDS--240%20Compliant-orange)
![Directive: 2.0](https://img.shields.io/badge/Directive-2.0%20(Strict%20DLC=8)-red)

Firmware for the Fluidics Executor of the **DDS-240** ecosystem. The board controls 13 pumps and 3 valves over CAN and implements the industrial executor pattern validated on STM32F103: strict CAN transport, service diagnostics, RTOS resource checks, safe-state handling and IWDG supervision.

---

## Current Status

Initial 2026-05-05 test baseline is recorded before the next hardware pass.

Verified for the current generated project:

- Build passes with `text=35160`, `data=96`, `bss=16208`.
- FreeRTOS baseline is `configTOTAL_HEAP_SIZE=10240`.
- CANable / SocketCAN smoke-test at `1 Mbit/s` passes; after connector repair the bus stays `ERROR-ACTIVE` with zero error counters through service and loaded checks.
- Strict `DLC=8`, 29-bit Extended ID, broadcast `GET_DEVICE_INFO`, NodeID `0x30`, DeviceType `0x03`.
- bxCAN timing is preserved: `PA11=CAN_RX`, `PA12=CAN_TX`, `Prescaler=2`, `BS1=11TQ`, `BS2=4TQ`, `TransmitFifoPriority=ENABLE`.
- No-load `PUMP_RUN_DURATION 2000 ms` passes: `ACK` immediately, delayed `DONE` after approximately 1995 ms.
- No-load `duration_ms=0` rejection passes: `ACK` followed by `NACK INVALID_PARAM (0x0006)`.
- No-load busy-channel rejection passes: second `PUMP_RUN_DURATION` returns `ACK + NACK DEVICE_BUSY (0x0003)`.
- Local `can_protocol.h` uses the common executor NACK namespace:
  `INVALID_DEVICE_ID (0x0002)`, `DEVICE_BUSY (0x0003)`,
  `INVALID_PARAM (0x0006)`.
- Fresh `GET_STATUS` baseline after the finite-command pass is clean: no queue overflows, transport drops, CAN faults or HAL TX errors.
- Safe-state, IWDG, service diagnostics and physical channel `0/1` prototype load checks remain documented as the industrial reference.

Current migration focus:

- `PUMP_RUN_DURATION (0x0201)` is a finite atomic command: `ACK` after acceptance, pump ON only after timer start, pump OFF at `duration_ms`, then `DONE`.
- `PUMP_START` / `PUMP_STOP` remain state/service/manual commands.
- Host-level commands are not changed; Conductor translates Host values through recipe/calibrator/device mapping into executor `duration_ms`.

No-load acceptance and the post-connector-repair load pass are complete. Current prototype stand has only two fan loads:

- Fan load 1: pump channel `0` / `PUMP_1`.
- Fan load 2: pump channel `1` / `PUMP_2`.
- Pump channels `2..12` and valve channels `13..15` currently have no physical load connected.

Current hardware acceptance status:

- Loaded pump channels `0` and `1` were re-checked on the prototype: both fan loads switched ON/OFF with `PUMP_RUN_DURATION 1000 ms`.
- Concurrent `0+1` post-fix load test passed: both channels returned `DONE` at approximately 1001 ms and SocketCAN stayed `ERROR-ACTIVE` before/after `GET_STATUS`.
- Loaded busy-channel protection passed on `ch0` and `ch1`: a second command during an active 3000 ms run returns `ACK + NACK DEVICE_BUSY (0x0003)`, while the first run finishes with one `DONE`.
- Loaded invalid-duration protection passed on `ch0` and `ch1`: `duration_ms=0` returns `ACK + NACK INVALID_PARAM (0x0006)`, sends no `DONE`, and does not energize the fan load.
- Final post-load/post-safety `GET_STATUS` is clean: `RX_TOTAL=12`, `TX_TOTAL=47`, metrics `0x0003..0x0012 = 0`, SocketCAN remains `ERROR-ACTIVE` with zero error counters.
- Treat channels `2..15` as CAN/GPIO-only until loads are connected.
- Final GPIO-to-load mapping confirmation when the full harness is available.

Current load-pass note:

- Pump channel `2` finite-command CAN timing passed at `1000 ms` before load-pass clarification; no physical load is connected there on the current prototype stand.
- Concurrent pump channels `0+1` finite-command test passed at `1000 ms`: both fan loads switched ON/OFF.

---

## Hardware

| Parameter | Value |
|:---------|:---------|
| **MCU**  | STM32F103C8T6 (64KB Flash, 20KB RAM) |
| **Clock**| 64 MHz (PLL from HSI) |
| **CAN**  | bxCAN, 1 Mbit/s, 29-bit Extended ID |
| **GPIO** | 16 High-Speed Outputs (Pumps 0-12, Valves 13-15) |

---

## CAN Protocol

Default Fluidics `NodeID = 0x30` and Conductor `NodeID = 0x10`.

| Component | Local Indices (ch_idx) | Supported Commands |
|:----------|:---------------------------|:--------|
| **Pumps** | `0 - 12`                   | `RUN_DURATION (0x0201)`, `START (0x0202)`, `STOP (0x0203)` |
| **Valves**| `13 - 15`                  | `OPEN (0x0204)`, `CLOSE (0x0205)` |

Rules:

- `Conductor <-> Executor` always uses strict `DLC=8`.
- `Host -> Conductor` may still use command-specific dynamic DLC.
- Command payload is little-endian.
- Fluidics timeout is `uint32_t LE` in payload bytes `3..6`.
- `DONE` confirms an atomic action, not the end of a recipe interval.

---

## Documentation

Primary ecosystem documentation is kept in the shared workspace tree. The local
`readme/` directory contains only a pointer to those documents:

- [Local documentation pointer](readme/README.md)
- [DDS-240 Ecosystem Standard](../DDS-240_readme/DDS-240_eko_system/DDS-240_ECOSYSTEM_STANDARD.md)
- [Conductor Integration Guide](../DDS-240_readme/DDS-240_eko_system/Conductor/CONDUCTOR_INTEGRATION_GUIDE.md)
- [Executor Industrialization Playbook](../DDS-240_readme/DDS-240_eko_system/EXECUTOR_INDUSTRIALIZATION_PLAYBOOK.md)
- [Global Ecosystem Config](../DDS-240_readme/DDS-240_eko_system/dds240_global_config.h)
- [Current Fluidics Test Baseline 2026-05-05](../DDS-240_readme/DDS-240_eko_system/Fluid/FLUIDICS_CURRENT_TEST_BASELINE_20260505.md)

Local Linux/CAN test helper:

- [can_fluidics_test.sh](App_users/can_fluidics_test.sh)

---

## Build And Test

Developed using **STM32CubeIDE 1.19.0**.

1. Clone the repository.
2. Import the project into STM32CubeIDE.
3. Build the project.
4. Flash via ST-Link.
5. Configure SocketCAN and run the initial no-load smoke-test:

```bash
./App_users/can_fluidics_test.sh setup
./App_users/can_fluidics_test.sh info
cansend can0 00301000#010200D007000000
```

Expected result: `ACK -> DATA -> DONE` for `GET_DEVICE_INFO`; for `PUMP_RUN_DURATION 2000 ms`, `ACK` immediately and `DONE` only after the executor finishes the 2000 ms atomic command.

---

## 2026-11-13 — RTOS resources: unused newlib disabled

- `configUSE_NEWLIB_REENTRANT` set `1 -> 0` through the CubeMX project (`.ioc`
  and the generated `FreeRTOSConfig.h` kept in sync, GUI not run). No newlib
  usage exists in `App/` or `Core/Src`, while each TCB paid 324 extra bytes
  (416 -> 92, verified from DWARF), i.e. 1944 bytes saved across six tasks.
- `configTOTAL_HEAP_SIZE` stays `10240`: estimated demand falls from ~10.1 KB
  to ~8.2 KB, so the former ~100-byte margin becomes ~2 KB without growing it.
- `CAN_TX_QUEUE_LEN` is already 32, matching `DDS-240_ECOSYSTEM_STANDARD.md` §1.3.
- Debug: 0 errors, 0 warnings; `text=36896 / data=16 / bss=15960`.
- Real heap margin must be measured on the board with `xPortGetFreeHeapSize()`.

---
© 2026 DDS-240 Ecosystem | Senior Embedded Engineering Team

## 2026-11-13 — CAN transport: bus-off recovery and RX overrun accounting

Ecosystem rollout of the LLD reference implementation (DDS-240_ECOSYSTEM_STANDARD 2.6):

- `app_config.h`: `FLAG_CAN_BUSOFF 0x04`.
- `task_can_handler.c`: `CAN_RecoverFromBusOff()` — 100 ms settle, restart limit 3 per 10 s, `HAL_CAN_Stop` → bank0/bank1 restore → `HAL_CAN_Start` → notifications re-armed; queues preserved. The bus-off flag is handled before RX/TX.
- `stm32f1xx_it.c`: `HAL_CAN_ErrorCallback` signals the task on `HAL_CAN_ERROR_BOF`, accounts `HAL_CAN_ERROR_RX_FOV0` into `rx_queue_overflow`, and clears `hcan->ErrorCode` (HAL clears it only in Init/Start, so latched error bits would otherwise re-trigger on every later interrupt).
- Same pass: unified `CAN_ConfigureFilterBank(bank, destination, msg_type)` signature.

Debug build PASS: text 37280 / data 16 / bss 15968, 0 warnings. BENCH NOT RUN (bus-off injection, overrun flood).

## 2026-11-13 — Watchdog aligned to the shared profile (WD-01)

- Header moved: `App/inc/app_watchdog.h` → `App/inc/tasks/task_watchdog.h` (same location as the
  other Executors), with the Thermo R03 test interface preserved.
- Supervisor period 500 → **1000 ms**, `APP_WATCHDOG_MAX_MISSED_CHECKS` removed; idle timeout stays
  500 ms.
- `task_watchdog.c`: `AppWatchdog_AllClientsHealthy(previous, missed)` replaced by
  `AppWatchdog_AllClientsProgressed(previous)` — every client must advance in every period,
  `missed[]` removed; on loss of progress `Error_Handler()` runs the terminal path.
- Supervisor priority was already `osPriorityRealtime` (48), above CAN (40).

Debug build PASS: text 37248 / data 16 / bss 15968, 0 warnings. BENCH NOT RUN (watchdog progress loss).

## 2026-11-13 — Reset cause capture (LU-04.4, scope A)

`RCC->CSR` is captured at boot into `volatile uint32_t g_app_reset_csr` (USER CODE PV) and the sticky reset flags are cleared before `HAL_Init()`, matching the Heater/Cooler pattern. The value is available to the debugger only; exporting it over CAN is backlog. Build PASS: text 37264 / data 16 / bss 15976, 0 warnings.

## 2026-11-16 — Семейный диапазон NodeID в F005

Адресация приведена к канону `dds240_global_config.h`: границы семейства заданы в
`App/inc/app_config.h` как `CAN_NODE_ID / CAN_NODE_ID_MIN / CAN_NODE_ID_MAX`, макросы
`CAN_DYNAMIC_NODE_ID_MIN/MAX` удалены из `can_protocol.h`. Валидация F005 (SET_NODE_ID) и
`AppConfig_IsValidNodeId` сравнивают только с границами семейства — прежняя форма
«0x02..0x7F, кроме 0x10» устарела и не отражала фактическое разбиение адресов по платам.

Debug-сборка PASS: text 37264 / data 16 / bss 15976, 0 ошибок, 0 предупреждений.
Прошивка не выполнялась, BENCH NOT RUN (приёмка F005 не перепроверялась на железе).
