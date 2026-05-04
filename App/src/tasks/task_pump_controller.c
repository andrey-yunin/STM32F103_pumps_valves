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
#include "app_watchdog.h"
#include "pumps_valves_gpio.h"
#include "task_can_handler.h"
#include <string.h>

#if (APP_FAULT_HANDLER_TEST_TRIGGER_AFTER_ON != 0)
#include "stm32f1xx_it.h"
#endif

typedef struct {
	uint8_t timer_idx;
  	uint8_t physical_id;
  	uint8_t device_type;
} TimerContext_t;

typedef struct {
	bool busy;
  	bool finite_run;
  	uint16_t cmd_code;
  	uint8_t device_id;
} FluidicsRuntimeState_t;

static osTimerId_t fluidic_timers[TOTAL_DEVICES];
static TimerContext_t timer_contexts[TOTAL_DEVICES];
static volatile FluidicsRuntimeState_t runtime_state[TOTAL_DEVICES];

static uint8_t Fluidics_GetTimerIndex(uint8_t physical_id, uint8_t device_type)
{
	if (device_type == DEVICE_TYPE_PUMP && physical_id < NUM_PUMPS) {
		return physical_id;
		}

	if (device_type == DEVICE_TYPE_VALVE && physical_id < NUM_VALVES) {
		return (uint8_t)(physical_id + NUM_PUMPS);
  	}
	return DEVICE_ID_INVALID;
}

static void Fluidics_SetOutput(uint8_t device_type, uint8_t physical_id, bool active)
{
	if (device_type == DEVICE_TYPE_PUMP) {
		PumpsValves_SetPumpState(physical_id, active);
		}
	else {
		PumpsValves_SetValveState(physical_id, active);
		}
	}

static void Fluidics_ClearRuntimeState(uint8_t timer_idx)
{
	runtime_state[timer_idx].busy = false;
  	runtime_state[timer_idx].finite_run = false;
  	runtime_state[timer_idx].cmd_code = 0U;
  	runtime_state[timer_idx].device_id = 0U;
}

static void Fluidics_SetRuntimeState(uint8_t timer_idx,
		const PumpValveCommand_t *cmd,
		bool finite_run)
{
	runtime_state[timer_idx].busy = true;
  	runtime_state[timer_idx].finite_run = finite_run;
  	runtime_state[timer_idx].cmd_code = cmd->cmd_code;
  	runtime_state[timer_idx].device_id = cmd->device_id;
}



static void Fluidics_PostTimerExpiredEvent(const TimerContext_t *ctx,
		uint16_t cmd_code,
  		uint8_t device_id)
{
	PumpValveCommand_t event;

  	memset(&event, 0, sizeof(event));
  	event.msg_type = FLUIDICS_MSG_TIMER_EXPIRED;
  	event.cmd_code = cmd_code;
  	event.device_id = device_id;
  	event.physical_id = ctx->physical_id;
  	event.device_type = ctx->device_type;
  	event.state = false;

  	if (osMessageQueuePut(fluidics_queueHandle, &event, 0, 0) != osOK) {
  		// Если completion-событие потеряно, DONE отправлять нельзя.
  		// Дирижер увидит operation timeout, а диагностика покажет app overflow.
  		CAN_Diagnostics_RecordAppQueueOverflow();
  		}
  	}

static void AutoOff_Callback(void *argument)
{
	TimerContext_t *ctx = (TimerContext_t *)argument;
  	uint8_t timer_idx = ctx->timer_idx;

  	// Любой истекший таймер сначала переводит физический выход в безопасное OFF.
  	Fluidics_SetOutput(ctx->device_type, ctx->physical_id, false);

  	if (runtime_state[timer_idx].busy && runtime_state[timer_idx].finite_run) {
  		// Для PUMP_RUN_DURATION истечение таймера является штатным completion.
  		// CAN DONE отправит Fluidics task после обработки этого события.
  		Fluidics_PostTimerExpiredEvent(ctx,
  				runtime_state[timer_idx].cmd_code,
  				runtime_state[timer_idx].device_id);
  	}

  	// Для PUMP_START / VALVE_OPEN это safety auto-off.
  	// Такой auto-off не является штатным DONE текущей команды.
}

static void Init_FluidicTimers(void)
{
	for (uint8_t i = 0; i < TOTAL_DEVICES; i++) {
  	timer_contexts[i].timer_idx = i;
  	timer_contexts[i].physical_id = (i < NUM_PUMPS) ? i : (uint8_t)(i - NUM_PUMPS);
  	timer_contexts[i].device_type = (i < NUM_PUMPS) ? DEVICE_TYPE_PUMP : DEVICE_TYPE_VALVE;

  	Fluidics_ClearRuntimeState(i);
  	fluidic_timers[i] = osTimerNew(AutoOff_Callback, osTimerOnce, &timer_contexts[i], NULL);
  	}
}

static bool IsSafetyTimerFaultInjected(const PumpValveCommand_t *cmd)
{
	#if (FLUIDICS_TEST_FORCE_TIMER_START_FAIL != 0)
	return (cmd->device_id == FLUIDICS_TEST_FAIL_DEVICE_ID);
	#else
	(void)cmd;
	return false;
	#endif
}

static void AppWatchdogTest_StallFluidicsAfterOn(const PumpValveCommand_t *cmd)
{
	#if (APP_WATCHDOG_TEST_STALL_FLUIDICS_AFTER_ON != 0)
	if (cmd->state && cmd->device_id == APP_WATCHDOG_TEST_STALL_DEVICE_ID) {
		for (;;) {
			osDelay(APP_WATCHDOG_TASK_IDLE_TIMEOUT_MS);
			}
		}
	#else
	(void)cmd;
	#endif
	}

static void AppFaultHandlerTest_TriggerAfterOn(const PumpValveCommand_t *cmd)
{
	#if (APP_FAULT_HANDLER_TEST_TRIGGER_AFTER_ON != 0)
	if (cmd->state && cmd->device_id == APP_FAULT_HANDLER_TEST_DEVICE_ID) {
		HardFault_Handler();
		}
	#else
  	(void)cmd;
  	#endif
}

static void Fluidics_HandleTimerExpired(const PumpValveCommand_t *cmd)
{
	uint8_t timer_idx = Fluidics_GetTimerIndex(cmd->physical_id, cmd->device_type);

	if (timer_idx == DEVICE_ID_INVALID) {
		return;
		}

	if (!runtime_state[timer_idx].busy || !runtime_state[timer_idx].finite_run) {
		return;
		}

	if (runtime_state[timer_idx].cmd_code != cmd->cmd_code ||
			runtime_state[timer_idx].device_id != cmd->device_id) {
		return;
		}

	// Повторное OFF идемпотентно и защищает от гонки STOP/timer.
  	Fluidics_SetOutput(cmd->device_type, cmd->physical_id, false);
  	Fluidics_ClearRuntimeState(timer_idx);

  	// DONE по PUMP_RUN_DURATION отправляется только здесь:
  	// duration_ms истек, насос выключен, ресурс освобожден.
  	CAN_SendDone(cmd->cmd_code, cmd->device_id);
}

static void Fluidics_HandleRunDuration(const PumpValveCommand_t *cmd, uint8_t timer_idx)
{
	if (cmd->device_type != DEVICE_TYPE_PUMP || cmd->timeout_ms == 0U) {
		CAN_SendNackPublic(cmd->cmd_code, CAN_ERR_INVALID_PARAM);
  		return;
  		}

	if (runtime_state[timer_idx].busy) {
		CAN_SendNackPublic(cmd->cmd_code, CAN_ERR_DEVICE_BUSY);
  		return;
  		}

	if (IsSafetyTimerFaultInjected(cmd) || fluidic_timers[timer_idx] == NULL) {
		Fluidics_SetOutput(cmd->device_type, cmd->physical_id, false);
  		CAN_SendNackPublic(cmd->cmd_code, CAN_ERR_DEVICE_BUSY);
  		return;
  		}

	// Сначала фиксируем pending finite operation и запускаем timer.
  	// Нагрузка включается только после успешного старта timer.
  	Fluidics_SetRuntimeState(timer_idx, cmd, true);

  	if (osTimerStart(fluidic_timers[timer_idx], cmd->timeout_ms) != osOK) {
  		Fluidics_SetOutput(cmd->device_type, cmd->physical_id, false);
  		Fluidics_ClearRuntimeState(timer_idx);
  		CAN_SendNackPublic(cmd->cmd_code, CAN_ERR_DEVICE_BUSY);
  		return;
  		}

  	Fluidics_SetOutput(cmd->device_type, cmd->physical_id, true);

  	AppFaultHandlerTest_TriggerAfterOn(cmd);
  	AppWatchdogTest_StallFluidicsAfterOn(cmd);

  	// ВАЖНО: DONE здесь не отправляется.
  	// Его отправит Fluidics_HandleTimerExpired() после OFF.
}

static void Fluidics_HandleStartOpen(const PumpValveCommand_t *cmd, uint8_t timer_idx)
{
	uint32_t timeout = cmd->timeout_ms;

	if (runtime_state[timer_idx].busy) {
		CAN_SendNackPublic(cmd->cmd_code, CAN_ERR_DEVICE_BUSY);
  		return;
  		}

	if (timeout == 0U) {
		timeout = (cmd->device_type == DEVICE_TYPE_PUMP) ?
				DEFAULT_PUMP_TIMEOUT_MS : DEFAULT_VALVE_TIMEOUT_MS;
		}

	if (IsSafetyTimerFaultInjected(cmd) || fluidic_timers[timer_idx] == NULL) {
		Fluidics_SetOutput(cmd->device_type, cmd->physical_id, false);
  		CAN_SendNackPublic(cmd->cmd_code, CAN_ERR_DEVICE_BUSY);
  		return;
  		}

	Fluidics_SetRuntimeState(timer_idx, cmd, false);

  	if (osTimerStart(fluidic_timers[timer_idx], timeout) != osOK) {
  		Fluidics_SetOutput(cmd->device_type, cmd->physical_id, false);
  		Fluidics_ClearRuntimeState(timer_idx);
  		CAN_SendNackPublic(cmd->cmd_code, CAN_ERR_DEVICE_BUSY);
  		return;
  		}

  	Fluidics_SetOutput(cmd->device_type, cmd->physical_id, true);

  	AppFaultHandlerTest_TriggerAfterOn(cmd);
  	AppWatchdogTest_StallFluidicsAfterOn(cmd);

  	// State-command DONE: ресурс уже переведен в ON/OPEN, safety timer активен.
  	CAN_SendDone(cmd->cmd_code, cmd->device_id);
}

static void Fluidics_HandleStopClose(const PumpValveCommand_t *cmd, uint8_t timer_idx)
{
	// STOP/CLOSE разрешены даже при busy: это штатный путь освобождения ресурса.
  	Fluidics_SetOutput(cmd->device_type, cmd->physical_id, false);

  	if (fluidic_timers[timer_idx] != NULL) {
  		osTimerStop(fluidic_timers[timer_idx]);
  	}

  	Fluidics_ClearRuntimeState(timer_idx);

  	// STOP/CLOSE DONE: ресурс находится в OFF/CLOSED.
  	CAN_SendDone(cmd->cmd_code, cmd->device_id);
}

void app_start_task_pump_controller(void *argument)
{
	PumpValveCommand_t cmd;

  	(void)argument;

  	Init_FluidicTimers();
  	AppWatchdog_Heartbeat(APP_WDG_CLIENT_FLUIDICS);

  	for (;;) {
  		AppWatchdog_Heartbeat(APP_WDG_CLIENT_FLUIDICS);

  		if (osMessageQueueGet(fluidics_queueHandle, &cmd, NULL,
  				APP_WATCHDOG_TASK_IDLE_TIMEOUT_MS) != osOK) {
  			continue;
  		}

  		AppWatchdog_Heartbeat(APP_WDG_CLIENT_FLUIDICS);

  		if (cmd.msg_type == FLUIDICS_MSG_TIMER_EXPIRED) {
  			Fluidics_HandleTimerExpired(&cmd);
  			continue;
  		}

  		uint8_t timer_idx = Fluidics_GetTimerIndex(cmd.physical_id, cmd.device_type);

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

