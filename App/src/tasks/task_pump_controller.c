/*
 * task_pump_controller.c
 *
 *
 * Доменный контроллер насосов и клапанов с поддержкой Safety Timeout.
 * Реализовано на базе программных таймеров FreeRTOS.
 *
 *  Created on: Mar 6, 2026
 *  Updated: Apr 8, 2026 (Safety Timeout Implementation)
 *
 *      Author: andrey
 */

#include "task_pump_controller.h"
#include "cmsis_os.h"
#include "app_queues.h"
#include "app_config.h"
#include "can_protocol.h"
#include "device_mapping.h"
#include "tasks/task_watchdog.h"
#include "pumps_valves_gpio.h"
#include "task_can_handler.h"
#include <string.h>
#include "app_safety.h"
#include "main.h"
#include "FreeRTOS.h"
#include "timers.h"

#if (APP_FAULT_HANDLER_TEST_TRIGGER_AFTER_ON != 0)
#include "stm32f1xx_it.h"
#endif

typedef struct {
	uint8_t timer_idx;
	uint8_t physical_id;
	uint8_t device_type;
} TimerContext_t;

// --- Состояние канала и сохранённая стадия STOP ---
typedef enum {
	FLUIDICS_IDLE, FLUIDICS_RUNNING, FLUIDICS_STOPPING
} FluidicsPhase_t;

typedef enum {
	STOP_QUEUE_COMMAND, STOP_QUEUE_CONFIRMATION, STOP_WAIT_CONFIRMATION
} FluidicsStopStage_t;

typedef struct {
	FluidicsPhase_t phase;
	bool finite_run;
	uint16_t cmd_code;
	uint8_t device_id;
	uint32_t operation_id;
	FluidicsStopStage_t stop_stage;
	bool stop_confirmed;
	uint16_t stop_cmd_code;
	uint8_t stop_device_id;
} FluidicsRuntimeState_t;

static osTimerId_t fluidic_timers[TOTAL_DEVICES];
static TimerContext_t timer_contexts[TOTAL_DEVICES];
static volatile FluidicsRuntimeState_t runtime_state[TOTAL_DEVICES];

static uint8_t Fluidics_GetTimerIndex(uint8_t physical_id, uint8_t device_type) {
	if (device_type == DEVICE_TYPE_PUMP && physical_id < NUM_PUMPS) {
		return physical_id;
	}

	if (device_type == DEVICE_TYPE_VALVE && physical_id < NUM_VALVES) {
		return (uint8_t) (physical_id + NUM_PUMPS);
	}
	return DEVICE_ID_INVALID;
}

// --- Применение выхода с передачей результата в домен ---

/*
 * Выбирает драйвер по типу физического устройства.
 * Результат не теряется: обработчик команды узнаёт,
 * было ли запрошенное действие выполнено.
 */
static bool Fluidics_SetOutput(uint8_t device_type, uint8_t physical_id,
bool active) {
	if (device_type == DEVICE_TYPE_PUMP) {
		return PumpsValves_SetPumpState(physical_id, active);
	}

	if (device_type == DEVICE_TYPE_VALVE) {
		return PumpsValves_SetValveState(physical_id, active);
	}

	return false;
}

// --- Освобождение runtime; номер запуска сохраняется ---
static void Fluidics_ClearRuntimeState(uint8_t timer_idx) {
	const uint32_t saved_primask = __get_PRIMASK();
	__disable_irq();

	runtime_state[timer_idx].phase = FLUIDICS_IDLE;
	runtime_state[timer_idx].finite_run = false;
	runtime_state[timer_idx].cmd_code = 0U;
	runtime_state[timer_idx].device_id = 0U;
	runtime_state[timer_idx].stop_confirmed = false;

	__set_PRIMASK(saved_primask);
}

// --- Согласование доменного состояния с reset ---

/*
 * Вызывается только задачей Fluidics.
 * При подготовке reset отменяет runtime всех операций и пытается
 * остановить их таймеры. Физический OFF уже выполнен модулем safety.
 *
 * Остановка программного таймера не гарантирует отмену callback,
 * который уже подготовлен к выполнению. Поэтому callback отдельно
 * проверяет reset_pending, а GPIO запрещает повторный ON.
 */
static bool Fluidics_SyncResetState(void) {
	if (!AppSafety_IsResetPending()) {
		return false;
	}

	for (uint8_t i = 0U; i < TOTAL_DEVICES; i++) {
		Fluidics_ClearRuntimeState(i);

		if (fluidic_timers[i] != NULL) {
			/*
			 * После reset_pending безопасность не зависит от результата
			 * остановки: callback и повторное включение заблокированы.
			 * Повторный проход задачи повторит попытку.
			 */
			(void) osTimerStop(fluidic_timers[i]);
		}
	}

	return true;
}

// --- Регистрация нового запуска одной неделимой операцией ---
static void Fluidics_SetRuntimeState(uint8_t timer_idx,
		const PumpValveCommand_t *cmd, bool finite_run) {
	const uint32_t saved_primask = __get_PRIMASK();
	__disable_irq();

	runtime_state[timer_idx].operation_id++;
	runtime_state[timer_idx].phase = FLUIDICS_RUNNING;
	runtime_state[timer_idx].finite_run = finite_run;
	runtime_state[timer_idx].cmd_code = cmd->cmd_code;
	runtime_state[timer_idx].device_id = cmd->device_id;

	__set_PRIMASK(saved_primask);
}

// --- Передача снимка завершившейся операции в доменную очередь ---
static void Fluidics_PostTimerExpiredEvent(const TimerContext_t *ctx,
		uint16_t cmd_code, uint8_t device_id, uint32_t operation_id) {
	PumpValveCommand_t event;

	memset(&event, 0, sizeof(event));
	event.msg_type = FLUIDICS_MSG_TIMER_EXPIRED;
	event.cmd_code = cmd_code;
	event.device_id = device_id;
	event.operation_id = operation_id;
	event.physical_id = ctx->physical_id;
	event.device_type = ctx->device_type;
	event.state = false;

	if (osMessageQueuePut(fluidics_queueHandle, &event, 0, 0) != osOK) {
		// Прежняя политика: OFF выполнен, потерянный completion не даёт DONE.
		CAN_Diagnostics_RecordAppQueueOverflow();
	}
}

// --- Завершение по таймеру: OFF и изменение состояния неделимы ---
/*
 * START/OPEN: после защитного OFF освобождаем канал без повторного DONE.
 * RUN_DURATION: передаём снимок операции контроллеру для штатного DONE.
 * После восстановления IRQ callback не обращается к runtime или выходу.
 */
static void AutoOff_Callback(void *argument) {
	const TimerContext_t *ctx = (const TimerContext_t*) argument;
	const uint8_t i = ctx->timer_idx;
	bool post = false;
	uint16_t cmd_code = 0U;
	uint8_t device_id = 0U;
	uint32_t operation_id = 0U;

	const uint32_t saved_primask = __get_PRIMASK();
	__disable_irq();

	if (!AppSafety_IsResetPending()
			&& runtime_state[i].phase == FLUIDICS_RUNNING) {
		(void) Fluidics_SetOutput(ctx->device_type, ctx->physical_id, false);

		if (runtime_state[i].finite_run) {
			cmd_code = runtime_state[i].cmd_code;
			device_id = runtime_state[i].device_id;
			operation_id = runtime_state[i].operation_id;
			post = true;
		} else {
			// START/OPEN: выход выключен, канал освобождается.
			Fluidics_ClearRuntimeState(i);
		}
	}

	__DSB();
	__set_PRIMASK(saved_primask);

	if (post) {
		Fluidics_PostTimerExpiredEvent(ctx, cmd_code, device_id, operation_id);
	}
}

static void Init_FluidicTimers(void) {
	for (uint8_t i = 0; i < TOTAL_DEVICES; i++) {
		timer_contexts[i].timer_idx = i;
		timer_contexts[i].physical_id =
				(i < NUM_PUMPS) ? i : (uint8_t) (i - NUM_PUMPS);
		timer_contexts[i].device_type =
				(i < NUM_PUMPS) ? DEVICE_TYPE_PUMP : DEVICE_TYPE_VALVE;

		Fluidics_ClearRuntimeState(i);
		fluidic_timers[i] = osTimerNew(AutoOff_Callback, osTimerOnce,
				&timer_contexts[i], NULL);
	}
}

static bool IsSafetyTimerFaultInjected(const PumpValveCommand_t *cmd) {
#if (FLUIDICS_TEST_FORCE_TIMER_START_FAIL != 0)
	return (cmd->device_id == FLUIDICS_TEST_FAIL_DEVICE_ID);
	#else
	(void) cmd;
	return false;
#endif
}

static void AppWatchdogTest_StallFluidicsAfterOn(const PumpValveCommand_t *cmd) {
#if (APP_WATCHDOG_TEST_STALL_FLUIDICS_AFTER_ON != 0)
	if (cmd->state && cmd->device_id == APP_WATCHDOG_TEST_STALL_DEVICE_ID) {
		for (;;) {
			osDelay(APP_WATCHDOG_TASK_IDLE_TIMEOUT_MS);
			}
		}
	#else
	(void) cmd;
#endif
}

static void AppFaultHandlerTest_TriggerAfterOn(const PumpValveCommand_t *cmd) {
#if (APP_FAULT_HANDLER_TEST_TRIGGER_AFTER_ON != 0)
	if (cmd->state && cmd->device_id == APP_FAULT_HANDLER_TEST_DEVICE_ID) {
		HardFault_Handler();
		}
	#else
	(void) cmd;
#endif
}

// --- Завершение только той операции, которой принадлежит событие ---
/*
 * Проверка принадлежности, OFF и освобождение выполняются неделимо.
 * CAN вызывается после восстановления IRQ.
 */
static void Fluidics_HandleTimerExpired(const PumpValveCommand_t *cmd) {
	const uint8_t timer_idx = Fluidics_GetTimerIndex(cmd->physical_id,
			cmd->device_type);
	bool completed = false;

	if (timer_idx == DEVICE_ID_INVALID) {
		return;
	}

	const uint32_t saved_primask = __get_PRIMASK();
	__disable_irq();

	if (!AppSafety_IsResetPending()
			&& runtime_state[timer_idx].phase == FLUIDICS_RUNNING
			&& runtime_state[timer_idx].operation_id == cmd->operation_id
			&& runtime_state[timer_idx].finite_run
			&& runtime_state[timer_idx].cmd_code == cmd->cmd_code
			&& runtime_state[timer_idx].device_id == cmd->device_id) {

		if (Fluidics_SetOutput(cmd->device_type, cmd->physical_id, false)) {
			Fluidics_ClearRuntimeState(timer_idx);
			completed = true;
		}
	}

	__DSB();
	__set_PRIMASK(saved_primask);

	if (completed) {
		CAN_SendDone(cmd->cmd_code, cmd->device_id);
	}
}

static void Fluidics_HandleRunDuration(const PumpValveCommand_t *cmd,
		uint8_t timer_idx) {
	if (cmd->device_type != DEVICE_TYPE_PUMP || cmd->timeout_ms == 0U) {
		CAN_SendNackPublic(cmd->cmd_code, CAN_ERR_INVALID_PARAM);
		return;
	}

	if (runtime_state[timer_idx].phase != FLUIDICS_IDLE) {
		CAN_SendNackPublic(cmd->cmd_code, CAN_ERR_DEVICE_BUSY);
		return;
	}

	if (IsSafetyTimerFaultInjected(cmd) || fluidic_timers[timer_idx] == NULL) {
		Fluidics_SetOutput(cmd->device_type, cmd->physical_id, false);
		CAN_SendNackPublic(cmd->cmd_code, CAN_ERR_DEVICE_BUSY);
		return;
	}

	// --- Подготовка операции и запуск таймера ---

	// Регистрируем операцию и запускаем таймер до включения выхода.
	Fluidics_SetRuntimeState(timer_idx, cmd, true);

	if (osTimerStart(fluidic_timers[timer_idx], cmd->timeout_ms) != osOK) {
		Fluidics_SetOutput(cmd->device_type, cmd->physical_id, false);
		Fluidics_ClearRuntimeState(timer_idx);
		CAN_SendNackPublic(cmd->cmd_code, CAN_ERR_DEVICE_BUSY);
		return;
	}

	// --- Применение ON/OPEN с проверкой результата ---

	/*
	 * Если reset запретил включение, отменяем подготовленную операцию.
	 * reset_pending блокирует callback даже при неудачной остановке таймера.
	 */
	if (!Fluidics_SetOutput(cmd->device_type, cmd->physical_id, true)) {
		Fluidics_ClearRuntimeState(timer_idx);
		(void) osTimerStop(fluidic_timers[timer_idx]);
		CAN_SendNackPublic(cmd->cmd_code, CAN_ERR_DEVICE_BUSY);
		return;
	}

	AppFaultHandlerTest_TriggerAfterOn(cmd);
	AppWatchdogTest_StallFluidicsAfterOn(cmd);

	// ВАЖНО: DONE здесь не отправляется.
	// Его отправит Fluidics_HandleTimerExpired() после OFF.
}

static void Fluidics_HandleStartOpen(const PumpValveCommand_t *cmd,
		uint8_t timer_idx) {
	uint32_t timeout = cmd->timeout_ms;

	if (runtime_state[timer_idx].phase != FLUIDICS_IDLE) {
		CAN_SendNackPublic(cmd->cmd_code, CAN_ERR_DEVICE_BUSY);
		return;
	}

	if (timeout == 0U) {
		timeout =
				(cmd->device_type == DEVICE_TYPE_PUMP) ?
						DEFAULT_PUMP_TIMEOUT_MS : DEFAULT_VALVE_TIMEOUT_MS;
	}

	if (IsSafetyTimerFaultInjected(cmd) || fluidic_timers[timer_idx] == NULL) {
		Fluidics_SetOutput(cmd->device_type, cmd->physical_id, false);
		CAN_SendNackPublic(cmd->cmd_code, CAN_ERR_DEVICE_BUSY);
		return;
	}

	// --- Подготовка операции и запуск таймера ---

	// Регистрируем операцию и запускаем таймер до включения выхода.
	Fluidics_SetRuntimeState(timer_idx, cmd, false);

	if (osTimerStart(fluidic_timers[timer_idx], timeout) != osOK) {
		Fluidics_SetOutput(cmd->device_type, cmd->physical_id, false);
		Fluidics_ClearRuntimeState(timer_idx);
		CAN_SendNackPublic(cmd->cmd_code, CAN_ERR_DEVICE_BUSY);
		return;
	}

	// --- Применение ON/OPEN с проверкой результата ---

	/*
	 * Если reset запретил включение, отменяем подготовленную операцию.
	 * reset_pending блокирует callback даже при неудачной остановке таймера.
	 */
	if (!Fluidics_SetOutput(cmd->device_type, cmd->physical_id, true)) {
		Fluidics_ClearRuntimeState(timer_idx);
		(void) osTimerStop(fluidic_timers[timer_idx]);
		CAN_SendNackPublic(cmd->cmd_code, CAN_ERR_DEVICE_BUSY);
		return;
	}

	AppFaultHandlerTest_TriggerAfterOn(cmd);
	AppWatchdogTest_StallFluidicsAfterOn(cmd);

	// State-command DONE: ресурс уже переведен в ON/OPEN, safety timer активен.
	CAN_SendDone(cmd->cmd_code, cmd->device_id);
}

// --- Подтверждение после обработки STOP в задаче таймеров ---
/*
 * Вызов поставлен после xTimerStop в ту же очередь FreeRTOS.
 * Результат хранится в runtime. STOP_WAKE только пробуждает контроллер.
 */
static void Fluidics_StopConfirmed(void *argument, uint32_t operation_id) {
	const TimerContext_t *ctx = (const TimerContext_t*) argument;
	const uint8_t i = ctx->timer_idx;
	bool accepted = false;

	const uint32_t primask = __get_PRIMASK();
	__disable_irq();

	if (runtime_state[i].phase == FLUIDICS_STOPPING
			&& runtime_state[i].operation_id == operation_id) {
		runtime_state[i].stop_confirmed = true;
		accepted = true;
	}

	__set_PRIMASK(primask);

	if (accepted) {
		PumpValveCommand_t wake = { 0 };
		wake.msg_type = FLUIDICS_MSG_STOP_WAKE;
		(void) osMessageQueuePut(fluidics_queueHandle, &wake, 0U, 0U);
	}
}

// --- Повтор только непринятой стадии STOP; без ожидания внутри функции ---
/*
 * xTimerStop и подтверждающий вызов идут через одну очередь FreeRTOS.
 * osTimerStop здесь неприменим: он отказывает для неактивного таймера,
 * хотя ранее поставленный START ещё может находиться в очереди.
 * DONE отправляет только доменная задача после подтверждения и очистки.
 */
static void Fluidics_ServiceStops(void) {
	for (uint8_t i = 0U; i < TOTAL_DEVICES; i++) {
		if (AppSafety_IsResetPending()) {
			return;
		}
		if (runtime_state[i].phase != FLUIDICS_STOPPING) {
			continue;
		}

		if (fluidic_timers[i] == NULL) {
			/* Таймер не создан: источника старого callback не существует. */
			runtime_state[i].stop_confirmed = true;
		} else {
			if (runtime_state[i].stop_stage == STOP_QUEUE_COMMAND) {
				if (xTimerStop((TimerHandle_t)fluidic_timers[i], 0U) != pdPASS) {
					continue;
				}
				runtime_state[i].stop_stage = STOP_QUEUE_CONFIRMATION;
			}
			if (runtime_state[i].stop_stage == STOP_QUEUE_CONFIRMATION) {
				if (xTimerPendFunctionCall(Fluidics_StopConfirmed,
						&timer_contexts[i], runtime_state[i].operation_id,
						0U) != pdPASS) {
					continue;
				}
				runtime_state[i].stop_stage = STOP_WAIT_CONFIRMATION;
			}
		}

		bool reply = false;
		uint16_t cmd_code = 0U;
		uint8_t device_id = 0U;
		const uint32_t primask = __get_PRIMASK();
		__disable_irq();
		if (runtime_state[i].stop_confirmed) {
			reply = !AppSafety_IsResetPending();
			cmd_code = runtime_state[i].stop_cmd_code;
			device_id = runtime_state[i].stop_device_id;
			Fluidics_ClearRuntimeState(i);
		}
		__set_PRIMASK(primask);

		/* Старые completion имеют старый operation_id; новый запуск его сменит. */
		if (reply) {
			CAN_SendDone(cmd_code, device_id);
		}
	}
}

// --- STOP/CLOSE: OFF сразу, DONE после подтверждения отмены ---
static void Fluidics_HandleStopClose(const PumpValveCommand_t *cmd,
		uint8_t timer_idx) {
	bool accepted = false;
	const uint32_t saved_primask = __get_PRIMASK();
	__disable_irq();
	(void) Fluidics_SetOutput(cmd->device_type, cmd->physical_id, false);
	if (!AppSafety_IsResetPending()
			&& runtime_state[timer_idx].phase != FLUIDICS_STOPPING) {
		runtime_state[timer_idx].phase = FLUIDICS_STOPPING;
		runtime_state[timer_idx].stop_stage = STOP_QUEUE_COMMAND;
		runtime_state[timer_idx].stop_confirmed = false;
		runtime_state[timer_idx].stop_cmd_code = cmd->cmd_code;
		runtime_state[timer_idx].stop_device_id = cmd->device_id;
		accepted = true;
	}
	__set_PRIMASK(saved_primask);

	if (!accepted) {
		// Повторный STOP не перезаписывает ранее принятый запрос.
		CAN_SendNackPublic(cmd->cmd_code, CAN_ERR_DEVICE_BUSY);
	}
}

void app_start_task_pump_controller(void *argument) {
	PumpValveCommand_t cmd;

	(void) argument;

	Init_FluidicTimers();
	AppWatchdog_Heartbeat(APP_WDG_CLIENT_FLUIDICS);

	for (;;) {
		// Отмена выполняется и при отсутствии новых сообщений.
		(void) Fluidics_SyncResetState();
		Fluidics_ServiceStops();

		AppWatchdog_Heartbeat(APP_WDG_CLIENT_FLUIDICS);

		if (osMessageQueueGet(fluidics_queueHandle, &cmd, NULL,
		APP_WATCHDOG_TASK_IDLE_TIMEOUT_MS) != osOK) {
			continue;
		}

		AppWatchdog_Heartbeat(APP_WDG_CLIENT_FLUIDICS);

		// --- Отбрасывание сообщений отменённого домена ---
		if (Fluidics_SyncResetState()) {
			if (cmd.msg_type == FLUIDICS_MSG_COMMAND) {
				CAN_SendNackPublic(cmd.cmd_code, CAN_ERR_DEVICE_BUSY);
			}

			// Старое событие таймера не подтверждаем через DONE.
			continue;
		}

		Fluidics_ServiceStops();
		if (cmd.msg_type == FLUIDICS_MSG_STOP_WAKE) {
			continue;
		}

		if (cmd.msg_type == FLUIDICS_MSG_TIMER_EXPIRED) {
			Fluidics_HandleTimerExpired(&cmd);
			continue;
		}

		uint8_t timer_idx = Fluidics_GetTimerIndex(cmd.physical_id,
				cmd.device_type);

		if (timer_idx == DEVICE_ID_INVALID) {
			CAN_SendNackPublic(cmd.cmd_code, CAN_ERR_INVALID_DEVICE_ID);
			continue;
		}

		switch (cmd.cmd_code) {
		case CAN_CMD_PUMP_RUN_DURATION:
			Fluidics_HandleRunDuration(&cmd, timer_idx);
			break;

		case CAN_CMD_PUMP_START:
		case CAN_CMD_VALVE_OPEN:
			Fluidics_HandleStartOpen(&cmd, timer_idx);
			break;

		case CAN_CMD_PUMP_STOP:
		case CAN_CMD_VALVE_CLOSE:
			Fluidics_HandleStopClose(&cmd, timer_idx);
			break;

		default:
			CAN_SendNackPublic(cmd.cmd_code, CAN_ERR_UNKNOWN_CMD);
			break;
		}
	}
}
