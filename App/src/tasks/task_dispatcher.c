/*
 * task_dispatcher.c
 *
 * Диспетчер команд (Application Logic).
 * Выполняет парсинг команд, сервисные функции и маппинг через Flash.
 * Соответствует стандарту DDS-240 для единой экосистемы.
 *
 *  Created on: Dec 8, 2025
 *  Refactored: Apr 7, 2026 (Compliance with DDS-240 Pattern)
 */

#include "task_dispatcher.h"
#include "cmsis_os.h"
#include "app_queues.h"
#include "app_config.h"
#include "app_flash.h"
#include "can_protocol.h"
#include "device_mapping.h"
#include "task_can_handler.h"
#include "tasks/task_watchdog.h"
#include "task_watchdog.h"
#include <string.h>
#include "main.h"
#include "app_safety.h"

// --- Проверка нового адреса платы ---

/*
 * Dispatcher допускает F005 только внутри адресной группы Fluidics.
 * Функция не изменяет конфигурацию. Уникальность адреса среди плат
 * обеспечивается при настройке системы.
 */
static bool Dispatcher_IsValidNodeId(uint8_t node_id) {
	return (node_id >= CAN_ADDR_PUMP_BOARD_BASE)
			&& (node_id <= CAN_ADDR_PUMP_BOARD_LAST);
}

// Отправляет одну диагностическую метрику GET_STATUS.
//
// Формат DATA payload после subtype/sequence:
// byte 2..3: metric_id, uint16 little-endian
// byte 4..7: value, uint32 little-endian
//
// Это общий формат для всех исполнителей DDS-240.
static void SendStatusMetric(uint16_t cmd_code, uint16_t metric_id,
		uint32_t value) {
	uint8_t data[6];

	data[0] = (uint8_t) (metric_id & 0xFF);
	data[1] = (uint8_t) ((metric_id >> 8) & 0xFF);

	data[2] = (uint8_t) (value & 0xFF);
	data[3] = (uint8_t) ((value >> 8) & 0xFF);
	data[4] = (uint8_t) ((value >> 16) & 0xFF);
	data[5] = (uint8_t) ((value >> 24) & 0xFF);

	// Каждая метрика F007 — самостоятельный DATA, sequence=0, EOT=1.
	CAN_SendData(cmd_code, 0x80U, data, sizeof(data));
}

void app_start_task_dispatcher(void *argument) {
	ParsedCanCommand_t parsed;
	PumpValveCommand_t fluid_cmd;

	for (;;) {
		// 1. Ожидаем команду от CAN Handler
		AppWatchdog_Heartbeat(APP_WDG_CLIENT_DISPATCHER);
		if (osMessageQueueGet(dispatcher_queueHandle, &parsed, NULL,
		APP_WATCHDOG_TASK_IDLE_TIMEOUT_MS) != osOK) {
			continue;
		}
		AppWatchdog_Heartbeat(APP_WDG_CLIENT_DISPATCHER);

		// 2. --- ЗОЛОТОЙ ЭТАЛОН: Немедленное подтверждение приема (ACK) ---
		CAN_SendAck(parsed.cmd_code);

		// 3. Распределение команд по группам
		switch (parsed.cmd_code) {
#if APP_WATCHDOG_TEST_HOOKS
		// --- Тестовые команды watchdog по Thermo R03 ---
		/*
		 * F0FD: версия тестового формата, hooks и причина загрузки.
		 * F0FE: 1 — CAN yield, 2 — Dispatcher yield, 4 — CAN busy-loop.
		 * Ключ BEEF; режим 3 здесь не реализован.
		 * ACK уже поставлен в очередь перед switch.
		 */
		case APP_WDG_TEST_INFO_COMMAND: {
			uint32_t csr = app_watchdog_test_reset_csr;
			uint8_t data[6] = {
				1U,
				APP_WATCHDOG_TEST_HOOKS,
				(uint8_t) csr,
				(uint8_t) (csr >> 8U),
				(uint8_t) (csr >> 16U),
				(uint8_t) (csr >> 24U)
			};

			CAN_SendData(parsed.cmd_code, 0x80U, data, sizeof(data));
			CAN_SendDone(parsed.cmd_code, 0U);
			break;
		}

		case APP_WDG_TEST_FAULT_COMMAND: {
			if (parsed.data_len < 2U
					|| ((uint16_t) parsed.data[0]
						| ((uint16_t) parsed.data[1] << 8U))
						!= APP_WDG_TEST_KEY) {
				CAN_SendNackPublic(parsed.cmd_code, CAN_ERR_INVALID_KEY);
				break;
			}

			if (parsed.device_id != 1U && parsed.device_id != 2U
					&& parsed.device_id != 4U) {
				CAN_SendNackPublic(parsed.cmd_code, CAN_ERR_INVALID_PARAM);
				break;
			}

			/*
			 * Окно передачи ACK, как в Thermo.
			 * Задержка не гарантирует доставку кадра.
			 */
			if (osDelay(100U) != osOK) {
				Error_Handler();
			}

			AppWatchdog_TestArm(parsed.device_id);

			// DONE отсутствует: ожидается watchdog reset.
			break;
		}
#endif
		// ============================================================
		// ГРУППА 0x02xx: УПРАВЛЕНИЕ ЖИДКОСТНОЙ СИСТЕМОЙ
		// ============================================================

		case CAN_CMD_PUMP_RUN_DURATION:
		case CAN_CMD_PUMP_START:
		case CAN_CMD_PUMP_STOP:
		case CAN_CMD_VALVE_OPEN:
		case CAN_CMD_VALVE_CLOSE: {
			// Dispatcher уже отправил ACK. Все дальнейшие отказы идут как NACK.
			DeviceMappingResult_t mapping = DeviceMapping_Resolve(
					parsed.device_id);

			if (mapping.physical_id == DEVICE_ID_INVALID) {
				CAN_SendNackPublic(parsed.cmd_code, CAN_ERR_INVALID_DEVICE_ID);
				continue;
			}

			memset(&fluid_cmd, 0, sizeof(fluid_cmd));
			fluid_cmd.msg_type = FLUIDICS_MSG_COMMAND;
			fluid_cmd.cmd_code = parsed.cmd_code;
			fluid_cmd.device_id = parsed.device_id;
			fluid_cmd.physical_id = mapping.physical_id;
			fluid_cmd.device_type = mapping.device_type;

			// bytes 3..6 executor payload: uint32 little-endian.
			// Для PUMP_RUN_DURATION это duration_ms.
			// Для START/OPEN это safety timeout, 0 означает default timeout.

			if (parsed.data_len >= 4) {
				fluid_cmd.timeout_ms = (uint32_t) (parsed.data[0]
						| ((uint32_t) parsed.data[1] << 8)
						| ((uint32_t) parsed.data[2] << 16)
						| ((uint32_t) parsed.data[3] << 24));
			}

			bool is_valve_cmd = (parsed.cmd_code == CAN_CMD_VALVE_OPEN
					|| parsed.cmd_code == CAN_CMD_VALVE_CLOSE);

			bool is_pump_cmd = (parsed.cmd_code == CAN_CMD_PUMP_START
					|| parsed.cmd_code == CAN_CMD_PUMP_STOP
					|| parsed.cmd_code == CAN_CMD_PUMP_RUN_DURATION);

			// Тип ресурса проверяем до проверки duration, чтобы команда насоса на клапан
			// не маскировалась как ошибка параметра.
			if ((fluid_cmd.device_type == DEVICE_TYPE_PUMP && is_valve_cmd)
					|| (fluid_cmd.device_type == DEVICE_TYPE_VALVE
							&& is_pump_cmd)) {
				CAN_SendNackPublic(parsed.cmd_code, CAN_ERR_INVALID_DEVICE_ID);
				continue;
			}

			if (parsed.cmd_code == CAN_CMD_PUMP_RUN_DURATION
					&& fluid_cmd.timeout_ms == 0U) {
				CAN_SendNackPublic(parsed.cmd_code, CAN_ERR_INVALID_PARAM);
				continue;
			}

			fluid_cmd.state = (parsed.cmd_code == CAN_CMD_PUMP_START
					|| parsed.cmd_code == CAN_CMD_VALVE_OPEN
					|| parsed.cmd_code == CAN_CMD_PUMP_RUN_DURATION);

			if (osMessageQueuePut(fluidics_queueHandle, &fluid_cmd, 0, 0)
					!= osOK) {
				CAN_Diagnostics_RecordAppQueueOverflow();
				CAN_SendNackPublic(parsed.cmd_code, CAN_ERR_DEVICE_BUSY);
			}
			break;
		}

			// ============================================================
			// ГРУППА 0xF0xx: УНИВЕРСАЛЬНЫЕ СЕРВИСНЫЕ КОМАНДЫ
			// ============================================================
		case CAN_CMD_SRV_GET_DEVICE_INFO: {
			uint8_t uid[12];
			uint8_t data[6];
			AppConfig_GetMCU_UID(uid);

			// --- F001: три последовательных DATA, затем DONE ---
			// Диспетчер задаёт порядок фрагментов; EOT установлен только в третьем.

			// Кадр 0: метаданные и начало UID.
			data[0] = CAN_DEVICE_TYPE_FLUIDIC;
			data[1] = FW_REV_MAJOR;
			data[2] = FW_REV_MINOR;
			data[3] = TOTAL_DEVICES;
			data[4] = uid[0];
			data[5] = uid[1];
			CAN_SendData(parsed.cmd_code, 0x00U, data, sizeof(data));

			// Кадр 1: середина UID.
			memcpy(data, &uid[2], 6);
			CAN_SendData(parsed.cmd_code, 0x01U, data, sizeof(data));

			// Кадр 2: конец UID, последний DATA.
			memcpy(data, &uid[8], 4);
			data[4] = 0;
			data[5] = 0;
			CAN_SendData(parsed.cmd_code, 0x82U, data, sizeof(data));

			CAN_SendDone(parsed.cmd_code, 0);
			break;
		}

			// --- F002: подготовка к перезагрузке ---

			/*
			 * После проверки ключа запрещаем включение и выключаем выходы.
			 * Домен учитывает reset_pending при обработке и завершении операций.
			 * CAN продолжает работать для передачи сервисного ответа.
			 */
		case CAN_CMD_SRV_REBOOT: {
			uint16_t key = (uint16_t) ((uint16_t) parsed.data[0]
					| ((uint16_t) parsed.data[1] << 8U));

			if (key != SRV_MAGIC_REBOOT) {
				CAN_SendNackPublic(parsed.cmd_code, CAN_ERR_INVALID_KEY);
				break;
			}

			AppSafety_PrepareReset();
			CAN_SendDone(parsed.cmd_code, 0U);

			// Окно передачи ответа, не подтверждение доставки.
			if (osDelay(100U) != osOK) {
				Error_Handler();
			}

			NVIC_SystemReset();
			break;
		}

		case CAN_CMD_SRV_FLASH_COMMIT: {
			if (AppConfig_Commit()) {
				CAN_SendDone(parsed.cmd_code, 0);
			} else {
				CAN_SendNackPublic(parsed.cmd_code, CAN_ERR_FLASH_WRITE);
			}
			break;
		}

			// --- F006: подготовка к reset и сброс конфигурации ---

			/*
			 * Проверяем ключ один раз.
			 * До стирания Flash запрещаем включение и выключаем выходы.
			 * Единственный результат операции передаём через DONE либо NACK,
			 * затем выполняем reset.
			 */
		case CAN_CMD_SRV_FACTORY_RESET: {
			uint16_t key = (uint16_t) ((uint16_t) parsed.data[0]
					| ((uint16_t) parsed.data[1] << 8U));

			if (key != SRV_MAGIC_FACTORY_RESET) {
				CAN_SendNackPublic(parsed.cmd_code, CAN_ERR_INVALID_KEY);
				break;
			}

			AppSafety_PrepareReset();

			if (AppConfig_FactoryReset()) {
				CAN_SendDone(parsed.cmd_code, 0U);
			} else {
				CAN_SendNackPublic(parsed.cmd_code, CAN_ERR_FLASH_WRITE);
			}

			// Окно передачи ответа, не подтверждение доставки.
			if (osDelay(100U) != osOK) {
				Error_Handler();
			}

			NVIC_SystemReset();
			break;
		}

			// --- F005: изменение CAN-адреса платы Fluidics ---

			/*
			 * Проверяем адрес до изменения RAM и direct-фильтра.
			 * ACK уже отправлен диспетчером со старого адреса.
			 * DONE отправляется с нового; сохранение во Flash — отдельная F003.
			 */
		case CAN_CMD_SRV_SET_NODE_ID: {
			if (!Dispatcher_IsValidNodeId(parsed.device_id)) {
				CAN_SendNackPublic(parsed.cmd_code, CAN_ERR_INVALID_PARAM);
				break;
			}

			AppConfig_SetPerformerID(parsed.device_id);

			// Обновляем bank1 до DONE; broadcast-банк остаётся прежним.
			CAN_UpdateDirectFilter(parsed.device_id);

			CAN_SendDone(parsed.cmd_code, parsed.device_id);
			break;
		}

		case CAN_CMD_SRV_GET_UID: {
			uint8_t uid[12];
			uint8_t data[6];
			AppConfig_GetMCU_UID(uid);

			// --- F004: два последовательных DATA, затем DONE ---
			// Диспетчер делит UID на две части; EOT установлен во второй.

			memcpy(data, &uid[0], 6);
			CAN_SendData(parsed.cmd_code, 0x00U, data, sizeof(data));

			memcpy(data, &uid[6], 6);
			CAN_SendData(parsed.cmd_code, 0x81U, data, sizeof(data));

			CAN_SendDone(parsed.cmd_code, 0);
			break;
		}

		case CAN_CMD_SRV_GET_STATUS: {
			CanDiagnostics_t diag;

			// Берем атомарный снимок счетчиков.
			// После этого отправка может занять несколько CAN-фреймов,
			// но все значения относятся к одному моменту времени.
			CAN_Diagnostics_GetSnapshot(&diag);

			SendStatusMetric(parsed.cmd_code, CAN_STATUS_RX_TOTAL,
					diag.rx_total);
			SendStatusMetric(parsed.cmd_code, CAN_STATUS_TX_TOTAL,
					diag.tx_total);
			SendStatusMetric(parsed.cmd_code, CAN_STATUS_RX_QUEUE_OVERFLOW,
					diag.rx_queue_overflow);
			SendStatusMetric(parsed.cmd_code, CAN_STATUS_TX_QUEUE_OVERFLOW,
					diag.tx_queue_overflow);
			SendStatusMetric(parsed.cmd_code, CAN_STATUS_DISPATCHER_OVERFLOW,
					diag.dispatcher_queue_overflow);
			SendStatusMetric(parsed.cmd_code, CAN_STATUS_DROP_NOT_EXT,
					diag.dropped_not_ext);
			SendStatusMetric(parsed.cmd_code, CAN_STATUS_DROP_WRONG_DST,
					diag.dropped_wrong_dst);
			SendStatusMetric(parsed.cmd_code, CAN_STATUS_DROP_WRONG_TYPE,
					diag.dropped_wrong_type);
			SendStatusMetric(parsed.cmd_code, CAN_STATUS_DROP_WRONG_DLC,
					diag.dropped_wrong_dlc);
			SendStatusMetric(parsed.cmd_code, CAN_STATUS_TX_MAILBOX_TIMEOUT,
					diag.tx_mailbox_timeout);
			SendStatusMetric(parsed.cmd_code, CAN_STATUS_TX_HAL_ERROR,
					diag.tx_hal_error);
			SendStatusMetric(parsed.cmd_code, CAN_STATUS_ERROR_CALLBACK,
					diag.can_error_callback_count);
			SendStatusMetric(parsed.cmd_code, CAN_STATUS_ERROR_WARNING,
					diag.error_warning_count);
			SendStatusMetric(parsed.cmd_code, CAN_STATUS_ERROR_PASSIVE,
					diag.error_passive_count);
			SendStatusMetric(parsed.cmd_code, CAN_STATUS_BUS_OFF,
					diag.bus_off_count);
			SendStatusMetric(parsed.cmd_code, CAN_STATUS_LAST_HAL_ERROR,
					diag.last_hal_error);
			SendStatusMetric(parsed.cmd_code, CAN_STATUS_LAST_ESR,
					diag.last_esr);
			SendStatusMetric(parsed.cmd_code, CAN_STATUS_APP_QUEUE_OVERFLOW,
					diag.app_queue_overflow);

			CAN_SendDone(parsed.cmd_code, 0);
			break;
		}

		default:
			CAN_SendNackPublic(parsed.cmd_code, CAN_ERR_UNKNOWN_CMD);
			break;
		}
	}
}
