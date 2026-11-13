/*
 * task_can_handler.c
 *
 * Транспортный уровень CAN для Pump Board (CAN_ADDR=0x30).
 * Event-driven через osThreadFlags.
 *
 *  Created on: Dec 8, 2025
 *      Author: andrey
 *
 *  Refactored: Mar 6, 2026
 */

#include "task_can_handler.h"
#include "app_flash.h"
#include "main.h"
#include "cmsis_os.h"
#include "app_queues.h"
#include "app_config.h"
#include "tasks/task_watchdog.h"
#include "can_protocol.h"
#include <string.h>
#include <stdbool.h>

#define CAN_FILTER_IDE       (1UL << 2)
#define CAN_FILTER_MSGTYPE_DST_MASK   (0x03FFUL << 19)  // bits [28:19]

// --- Внешние хэндлы HAL ---
extern CAN_HandleTypeDef hcan;

/*
 * CAN diagnostics are intentionally kept in the transport layer.
 * They count what happens before a frame reaches Dispatcher:
 * queue overflows, transport-level drops, HAL TX errors, and CAN fault states.
 *
 * The counters are exposed later through service command 0xF007 GET_STATUS.
 */
static volatile CanDiagnostics_t g_can_diag;
	// --- Восстановление после bus-off (DDS-240 §2.6) ---
	static uint32_t s_busoff_window_tick;
	static uint8_t s_busoff_restarts;


// --- Программная проверка входящей команды ---

/*
 * CAN-задача проверяет кадр до разбора payload и передачи диспетчеру.
 * Первое нарушение завершает проверку без ACK/NACK.
 * IDE/DLC/type/dst увеличивают существующие DROP-счётчики F007.
 * RTR и source отбрасываются без добавления новых метрик.
 * Direct и broadcast проходят одинаковые проверки.
 * Параметры прикладной команды здесь не проверяются.
 */
static bool CAN_IsAcceptedCommand(const CanRxFrame_t *rx_frame) {
	uint8_t destination;
	uint8_t source;
	uint8_t node_id;

	if (rx_frame == NULL) {
		return false;
	}

	if (rx_frame->header.IDE != CAN_ID_EXT) {
		g_can_diag.dropped_not_ext++;
		return false;
	}

	if (rx_frame->header.RTR != CAN_RTR_DATA) {
		return false;
	}

	if (rx_frame->header.DLC != 8U) {
		g_can_diag.dropped_wrong_dlc++;
		return false;
	}

	if (CAN_GET_MSG_TYPE(rx_frame->header.ExtId) != CAN_MSG_TYPE_COMMAND) {
		g_can_diag.dropped_wrong_type++;
		return false;
	}

	destination = CAN_GET_DST_ADDR(rx_frame->header.ExtId);
	source = CAN_GET_SRC_ADDR(rx_frame->header.ExtId);
	node_id = (uint8_t) AppConfig_GetPerformerID();

	if (source != CAN_ADDR_CONDUCTOR) {
		return false;
	}

	if ((destination != node_id) && (destination != CAN_ADDR_BROADCAST)) {
		g_can_diag.dropped_wrong_dst++;
		return false;
	}

	return true;
}

/*
 * Centralized TX enqueue helper.
 *
 * All ACK/NACK/DONE/DATA frames pass through can_tx_queueHandle.
 * If the queue is full, we cannot report that over CAN reliably, so we only
 * increment the diagnostic counter. The Conductor will observe the missing
 * response by timeout and can later query GET_STATUS.
 */

static void CAN_ConfigureFilterBank(uint8_t bank, uint8_t dst_addr,
		uint8_t msg_type) {
	CAN_FilterTypeDef sFilterConfig;
	sFilterConfig.FilterBank = bank;
	sFilterConfig.FilterMode = CAN_FILTERMODE_IDMASK;
	sFilterConfig.FilterScale = CAN_FILTERSCALE_32BIT;
	sFilterConfig.FilterFIFOAssignment = CAN_RX_FIFO0;
	sFilterConfig.SlaveStartFilterBank = 14;
	sFilterConfig.FilterActivation = ENABLE;

	uint32_t exid = CAN_BUILD_ID(0, msg_type, dst_addr, 0);
	uint32_t id = (exid << 3) | CAN_FILTER_IDE;
	uint32_t mask = CAN_FILTER_MSGTYPE_DST_MASK | CAN_FILTER_IDE;

	sFilterConfig.FilterIdHigh = (uint16_t) (id >> 16);
	sFilterConfig.FilterIdLow = (uint16_t) (id & 0xFFFF);
	sFilterConfig.FilterMaskIdHigh = (uint16_t) (mask >> 16);
	sFilterConfig.FilterMaskIdLow = (uint16_t) (mask & 0xFFFF);

	if (HAL_CAN_ConfigFilter(&hcan, &sFilterConfig) != HAL_OK)
		Error_Handler();
}

void CAN_UpdateDirectFilter(uint8_t device_id) {
	CAN_ConfigureFilterBank(1, device_id, CAN_MSG_TYPE_COMMAND);
}

static void CAN_RecoverFromBusOff(void) {
	const uint32_t now = osKernelGetTickCount();

	if ((now - s_busoff_window_tick) > pdMS_TO_TICKS(10000U)) {
		s_busoff_window_tick = now;
		s_busoff_restarts = 0U;
	}

	// Лимит 3 рестарта за 10 с: далее отказ считается неустранимым.
	if (++s_busoff_restarts > 3U) {
		Error_Handler();
	}

	osDelay(100U);
	AppWatchdog_Heartbeat(APP_WDG_CLIENT_CAN);

	if (HAL_CAN_Stop(&hcan) != HAL_OK) {
		Error_Handler();
	}

	CAN_ConfigureFilterBank(0, CAN_ADDR_BROADCAST, CAN_MSG_TYPE_COMMAND);
	CAN_ConfigureFilterBank(1, (uint8_t) AppConfig_GetPerformerID(),
			CAN_MSG_TYPE_COMMAND);

	if (HAL_CAN_Start(&hcan) != HAL_OK) {
		Error_Handler();
	}

	if (HAL_CAN_ActivateNotification(&hcan,
	CAN_IT_RX_FIFO0_MSG_PENDING |
	CAN_IT_RX_FIFO0_FULL |
	CAN_IT_RX_FIFO0_OVERRUN |
	CAN_IT_ERROR_WARNING |
	CAN_IT_ERROR_PASSIVE |
	CAN_IT_BUSOFF |
	CAN_IT_LAST_ERROR_CODE |
	CAN_IT_ERROR) != HAL_OK) {
		Error_Handler();
	}
}

static void CAN_QueueTxFrame(CanTxFrame_t *tx) {
	if (osMessageQueuePut(can_tx_queueHandle, tx, 0, 0) == osOK) {
		osThreadFlagsSet(task_can_handleHandle, FLAG_CAN_TX);
	} else {
		g_can_diag.tx_queue_overflow++;
	}
}

// --- Снимок CAN-диагностики ---

/*
 * CAN-модуль копирует счётчики для Dispatcher / F007 под запретом IRQ.
 * После копирования восстанавливает исходный PRIMASK:
 * если вызывающий код уже запретил прерывания, запрет сохраняется.
 */
void CAN_Diagnostics_GetSnapshot(CanDiagnostics_t *out) {
	uint32_t primask;

	if (out == NULL) {
		return;
	}

	primask = __get_PRIMASK();
	__disable_irq();

	memcpy(out, (const void*) &g_can_diag, sizeof(CanDiagnostics_t));

	__set_PRIMASK(primask);
}

/*
 * Called from CAN RX ISR path when the ISR cannot enqueue a received frame.
 */
void CAN_Diagnostics_RecordRxQueueOverflow(void) {
	g_can_diag.rx_queue_overflow++;
}

/*
 * Called by application/domain tasks when their command queue is full.
 * For Fluidics this means Dispatcher could not enqueue into fluidics_queueHandle.
 */
void CAN_Diagnostics_RecordAppQueueOverflow(void) {
	g_can_diag.app_queue_overflow++;
}

/*
 * Called from HAL_CAN_ErrorCallback().
 *
 * hal_error is the HAL accumulated error mask.
 * esr is a raw snapshot of the bxCAN ESR register:
 * - EWGF: error warning
 * - EPVF: error passive
 * - BOFF: bus-off
 */
void CAN_Diagnostics_RecordCanError(uint32_t hal_error, uint32_t esr) {
	g_can_diag.can_error_callback_count++;
	g_can_diag.last_hal_error = hal_error;
	g_can_diag.last_esr = esr;

	if ((esr & CAN_ESR_EWGF) != 0U) {
		g_can_diag.error_warning_count++;
	}

	if ((esr & CAN_ESR_EPVF) != 0U) {
		g_can_diag.error_passive_count++;
	}

	if ((esr & CAN_ESR_BOFF) != 0U) {
		g_can_diag.bus_off_count++;
	}
}

// ============================================================
// Публичные функции отправки ответов дирижеру
// ============================================================

void CAN_SendAck(uint16_t cmd_code) {
	CanTxFrame_t tx;

	/*
	 * Полностью инициализируем кадр перед заполнением:
	 * заголовок HAL и неиспользованные байты payload.
	 */
	memset(&tx, 0, sizeof(tx));

	tx.header.ExtId = CAN_BUILD_ID(CAN_PRIORITY_NORMAL, CAN_MSG_TYPE_ACK,
			CAN_ADDR_CONDUCTOR, AppConfig_GetPerformerID());
	tx.header.IDE = CAN_ID_EXT;
	tx.header.RTR = CAN_RTR_DATA;
	tx.header.DLC = 8; // Строго 8
	tx.data[0] = (uint8_t) (cmd_code & 0xFF);
	tx.data[1] = (uint8_t) ((cmd_code >> 8) & 0xFF);

	CAN_QueueTxFrame(&tx);
}

void CAN_SendNackPublic(uint16_t cmd_code, uint16_t error_code) {

	CanTxFrame_t tx;

	/*
	 * Полностью инициализируем кадр перед заполнением:
	 * заголовок HAL и неиспользованные байты payload.
	 */
	memset(&tx, 0, sizeof(tx));

	tx.header.ExtId = CAN_BUILD_ID(CAN_PRIORITY_NORMAL, CAN_MSG_TYPE_NACK,
			CAN_ADDR_CONDUCTOR, AppConfig_GetPerformerID());
	tx.header.IDE = CAN_ID_EXT;
	tx.header.RTR = CAN_RTR_DATA;
	tx.header.DLC = 8;
	tx.data[0] = (uint8_t) (cmd_code & 0xFF);
	tx.data[1] = (uint8_t) ((cmd_code >> 8) & 0xFF);
	tx.data[2] = (uint8_t) (error_code & 0xFF);
	tx.data[3] = (uint8_t) ((error_code >> 8) & 0xFF);

	CAN_QueueTxFrame(&tx);
}

void CAN_SendDone(uint16_t cmd_code, uint8_t device_id) {

	CanTxFrame_t tx;

	/*
	 * Полностью инициализируем кадр перед заполнением:
	 * заголовок HAL и неиспользованные байты payload.
	 */
	memset(&tx, 0, sizeof(tx));

	tx.header.ExtId = CAN_BUILD_ID(CAN_PRIORITY_NORMAL,
			CAN_MSG_TYPE_DATA_DONE_LOG, CAN_ADDR_CONDUCTOR,
			AppConfig_GetPerformerID());
	tx.header.IDE = CAN_ID_EXT;
	tx.header.RTR = CAN_RTR_DATA;
	tx.header.DLC = 8;
	tx.data[0] = CAN_SUB_TYPE_DONE;
	tx.data[1] = (uint8_t) (cmd_code & 0xFF);
	tx.data[2] = (uint8_t) ((cmd_code >> 8) & 0xFF);
	tx.data[3] = device_id;

	CAN_QueueTxFrame(&tx);
}

// --- Постановка DATA в очередь передачи ---

/*
 * CAN-модуль формирует DATA с явно заданным sequence_info:
 * бит 7 — последний кадр, биты 6..0 — номер кадра.
 * Payload копируется сразу; вызывающий код может использовать локальный буфер.
 * Неиспользованные поля заголовка и байты данных обнуляются.
 * cmd_code не входит в DATA: команду определяет контекст транзакции.
 * Постановка в очередь сама по себе не подтверждает доставку.
 */
void CAN_SendData(uint16_t cmd_code, uint8_t sequence_info, const uint8_t *data,
		uint8_t len) {
	CanTxFrame_t tx;
	uint8_t copy_len;

	(void) cmd_code;

	memset(&tx, 0, sizeof(tx));

	copy_len = len;
	if (copy_len > 6U) {
		copy_len = 6U;
	}

	tx.header.ExtId = CAN_BUILD_ID(CAN_PRIORITY_NORMAL,
			CAN_MSG_TYPE_DATA_DONE_LOG, CAN_ADDR_CONDUCTOR,
			AppConfig_GetPerformerID());
	tx.header.IDE = CAN_ID_EXT;
	tx.header.RTR = CAN_RTR_DATA;
	tx.header.DLC = 8U;

	tx.data[0] = CAN_SUB_TYPE_DATA;
	tx.data[1] = sequence_info;

	if ((data != NULL) && (copy_len > 0U)) {
		memcpy(&tx.data[2], data, copy_len);
	}

	CAN_QueueTxFrame(&tx);
}

// ============================================================
// Основная задача
// ============================================================

void app_start_task_can_handler(void *argument) {
	CanRxFrame_t rx_frame;
	CanTxFrame_t tx_frame;
	uint32_t txMailbox;

	// --- Настройка аппаратных CAN-фильтров  ---
	// Bank 0: broadcast COMMAND; Bank 1: direct COMMAND на рантайм-адрес.
	CAN_ConfigureFilterBank(0, CAN_ADDR_BROADCAST, CAN_MSG_TYPE_COMMAND);
	CAN_ConfigureFilterBank(1, (uint8_t) AppConfig_GetPerformerID(),
	CAN_MSG_TYPE_COMMAND);

	// --- Запуск CAN ---
	if (HAL_CAN_Start(&hcan) != HAL_OK) {
		Error_Handler();
	}

	// --- Активация прерываний CAN RX FIFO0 ---

	/*
	 * Enable normal RX interrupt plus diagnostic CAN fault notifications.
	 *
	 * RX_FIFO0_MSG_PENDING is the normal receive path.
	 * The rest are used only to count degraded CAN states for GET_STATUS.
	 */

	if (HAL_CAN_ActivateNotification(&hcan,
	CAN_IT_RX_FIFO0_MSG_PENDING |
	CAN_IT_RX_FIFO0_FULL |
	CAN_IT_RX_FIFO0_OVERRUN |
	CAN_IT_ERROR_WARNING |
	CAN_IT_ERROR_PASSIVE |
	CAN_IT_BUSOFF |
	CAN_IT_LAST_ERROR_CODE |
	CAN_IT_ERROR) != HAL_OK) {
		Error_Handler();
	}

	// --- Event-driven основной цикл ---
	for (;;) {
		/*
		 * CAN-задача подтверждает прогресс после штатного возврата
		 * из ожидания. В текущем проекте tick равен 1 мс.
		 */
		uint32_t flags = osThreadFlagsWait(
		FLAG_CAN_RX | FLAG_CAN_TX | FLAG_CAN_BUSOFF,
		osFlagsWaitAny,
		APP_WATCHDOG_TASK_IDLE_TIMEOUT_MS);

		// Отсутствие трафика допустимо: задача завершила ожидание.
		if (flags == osFlagsErrorTimeout) {
			AppWatchdog_Heartbeat(APP_WDG_CLIENT_CAN);
			continue;
		}

		// Ошибочный возврат не подтверждает работоспособность задачи.
		if ((flags & osFlagsError) != 0U) {
			continue;
		}

		// Получено событие; переходим к обработке RX/TX.
		AppWatchdog_Heartbeat(APP_WDG_CLIENT_CAN);


	// --- Обработка входящих CAN-фреймов ---
	if ((flags & FLAG_CAN_BUSOFF) != 0U) {
		CAN_RecoverFromBusOff();
	}

	if (flags & FLAG_CAN_RX) {
		while (osMessageQueueGet(can_rx_queueHandle, &rx_frame, NULL, 0) == osOK) {
			/*
			 * Executor transport accepts only 29-bit Extended ID frames.
			 * Standard 11-bit frames are intentionally dropped without NACK:
			 * the Conductor must detect this by ACK timeout.
			 */
			// --- Проверка кадра перед разбором команды ---
			if (!CAN_IsAcceptedCommand(&rx_frame)) {
				continue;
			}

			// Упаковка в ParsedCanCommand_t
			ParsedCanCommand_t parsed;
			memset(&parsed, 0, sizeof(parsed));
			parsed.cmd_code = (uint16_t) (rx_frame.data[0]
					| ((uint16_t) rx_frame.data[1] << 8));
			parsed.device_id = rx_frame.data[2];
			parsed.data_len = rx_frame.header.DLC - 3;

			for (uint8_t i = 0; i < parsed.data_len && i < 5; i++) {
				parsed.data[i] = rx_frame.data[3 + i];
			}

			/*
			 * Try to forward the parsed command to Dispatcher.
			 *
			 * If this queue is full, the frame already passed the CAN transport checks,
			 * but application parsing will never see it. We cannot send NACK here because
			 * ACK/NACK policy belongs to Dispatcher, not to the transport task.
			 *
			 * The Conductor will observe ACK timeout and can then use GET_STATUS.
			 */
			if (osMessageQueuePut(dispatcher_queueHandle, &parsed, 0, 0)
					== osOK) {
				/*
				 * Count frames that were really accepted by the internal command path.
				 * Transport-level drops are counted separately above.
				 */
				g_can_diag.rx_total++;
			} else {
				g_can_diag.dispatcher_queue_overflow++;
			}
		}
	}

	// --- Отправка исходящих CAN-фреймов ---
	if (flags & FLAG_CAN_TX) {
		while (osMessageQueueGet(can_tx_queueHandle, &tx_frame, NULL, 0) == osOK) {
			// Mailbox Guard (Advanced)
			uint32_t start_tick = osKernelGetTickCount();
			while (HAL_CAN_GetTxMailboxesFreeLevel(&hcan) == 0) {
				if ((osKernelGetTickCount() - start_tick) > 10)
					break;
				osDelay(1);
			}

			/*
			 * Mailbox Guard:
			 * wait a short bounded time for a free hardware TX mailbox.
			 * If none appears, drop the frame and count it. Blocking longer
			 * here would stall the transport task.
			 */
			if (HAL_CAN_GetTxMailboxesFreeLevel(&hcan) > 0) {
				if (HAL_CAN_AddTxMessage(&hcan, &tx_frame.header, tx_frame.data,
						&txMailbox) == HAL_OK) {
					g_can_diag.tx_total++;
				} else {
					g_can_diag.tx_hal_error++;
					g_can_diag.last_hal_error = HAL_CAN_GetError(&hcan);
					g_can_diag.last_esr = hcan.Instance->ESR;
				}
			} else {
				g_can_diag.tx_mailbox_timeout++;
			}

		}
	}
}
}
