/*
 * can_protocol.h
 *
 * Константы CAN-протокола для исполнителя насосов и клапанов (Pump Board).
 * Объединяет системные сервисные команды и прикладные команды управления жидкостью.
 * Адаптация протокола дирижера (can_packer.h) для STM32F103 bxCAN.
 *
 *  Created on: Mar 6, 2026
 *      Author: andrey
 */

#ifndef CAN_PROTOCOL_H_
#define CAN_PROTOCOL_H_

#include <stdint.h>
#include <stdbool.h>

// ============================================================
// Приоритеты (биты 28-26 CAN ID)
// ============================================================
#define CAN_PRIORITY_HIGH           0
#define CAN_PRIORITY_NORMAL         1

// ============================================================
// Типы сообщений (биты 25-24 CAN ID)
// ============================================================
#define CAN_MSG_TYPE_COMMAND        0   // Conductor -> Executor
#define CAN_MSG_TYPE_ACK            1   // Executor -> Conductor
#define CAN_MSG_TYPE_NACK           2   // Executor -> Conductor
#define CAN_MSG_TYPE_DATA_DONE_LOG  3   // DATA/DONE/LOG (Executor -> Conductor)

// ============================================================
// Подтипы для MSG_TYPE_DATA_DONE_LOG (первый байт payload)
// ============================================================
#define CAN_SUB_TYPE_DONE           0x01
#define CAN_SUB_TYPE_DATA           0x02
#define CAN_SUB_TYPE_LOG            0x03

// ============================================================
// Адреса узлов (биты 23-16 dst, 15-8 src)
// ============================================================
#define CAN_ADDR_BROADCAST          0x00
#define CAN_ADDR_HOST               0x01
#define CAN_ADDR_CONDUCTOR          0x10
#define CAN_ADDR_MOTOR_BOARD        0x20
#define CAN_ADDR_PUMP_BOARD     0x30
#define CAN_ADDR_THERMO_BOARD   0x40

// --- Допустимые адреса семейства Fluidics ---

/*
 * Диапазон из dds240_global_config.h.
 * Используется при назначении NodeID и загрузке конфигурации.
 */
#define CAN_ADDR_PUMP_BOARD_BASE    0x30U
#define CAN_ADDR_PUMP_BOARD_LAST    0x3FU

// ============================================================
// Типы устройств (Hardware Type ID для команды INFO)
// ============================================================
#define CAN_DEVICE_TYPE_MOTION  0x01  // Плата управления моторами
#define CAN_DEVICE_TYPE_THERMO  0x02  // Плата термоконтроллера
#define CAN_DEVICE_TYPE_FLUIDIC 0x03  // Плата управления жидкостью (Насосы/Клапаны)

// ============================================================
// Коды команд (байты 0-1 payload, Little-Endian) Fluidics (0x02xx)
// ============================================================

// Насосы (0x02xx)
#define CAN_CMD_PUMP_RUN_DURATION   0x0201  // Атомарно: включить насос на duration_ms, выключить, затем DONE
#define CAN_CMD_PUMP_START          0x0202  // Включить насос
#define CAN_CMD_PUMP_STOP           0x0203  // Выключить насос

// Клапаны (0x02xx, расширение)
#define CAN_CMD_VALVE_OPEN          0x0204  // Открыть клапан
#define CAN_CMD_VALVE_CLOSE         0x0205  // Закрыть клапан

// ============================================================
// Сервисные команды (0xF001 - 0xF00F)
// ============================================================
#define CAN_CMD_SRV_GET_DEVICE_INFO     0xF001  // Получить тип и версию
#define CAN_CMD_SRV_REBOOT              0xF002  // Перезагрузка
#define CAN_CMD_SRV_FLASH_COMMIT        0xF003  // Сохранить настройки в Flash
#define CAN_CMD_SRV_GET_UID             0xF004  // Получить Unique ID (3 пакета)
#define CAN_CMD_SRV_SET_NODE_ID         0xF005  // Установить новый CAN NodeID
#define CAN_CMD_SRV_FACTORY_RESET       0xF006  // Сброс к заводским настройкам

// Магические ключи для опасных операций
#define SRV_MAGIC_REBOOT                0x55AA  // Ключ для Reboot
#define SRV_MAGIC_FACTORY_RESET         0xDEAD  // Ключ для Factory Reset
#define CAN_CMD_SRV_GET_STATUS          0xF007  // Получить диагностический статус

// ============================================================
// Коды ошибок NACK
// ============================================================
// Common executor NACK namespace: одинаковые значения для всех плат.
#define CAN_ERR_NONE                0x0000
#define CAN_ERR_UNKNOWN_CMD         0x0001
#define CAN_ERR_INVALID_DEVICE_ID   0x0002
#define CAN_ERR_DEVICE_BUSY         0x0003
#define CAN_ERR_INVALID_KEY         0x0004
#define CAN_ERR_FLASH_WRITE         0x0005
#define CAN_ERR_INVALID_PARAM       0x0006  // Некорректный параметр команды, например duration_ms=0

// ============================================================
// Метрики GET_STATUS (0xF007): metric_id:uint16 LE + value:uint32 LE
// ============================================================
#define CAN_STATUS_RX_TOTAL             0x0001
#define CAN_STATUS_TX_TOTAL             0x0002
#define CAN_STATUS_RX_QUEUE_OVERFLOW    0x0003
#define CAN_STATUS_TX_QUEUE_OVERFLOW    0x0004
#define CAN_STATUS_DISPATCHER_OVERFLOW  0x0005
#define CAN_STATUS_DROP_NOT_EXT         0x0006
#define CAN_STATUS_DROP_WRONG_DST       0x0007
#define CAN_STATUS_DROP_WRONG_TYPE      0x0008
#define CAN_STATUS_DROP_WRONG_DLC       0x0009
#define CAN_STATUS_TX_MAILBOX_TIMEOUT   0x000A
#define CAN_STATUS_TX_HAL_ERROR         0x000B
#define CAN_STATUS_ERROR_CALLBACK       0x000C
#define CAN_STATUS_ERROR_WARNING        0x000D
#define CAN_STATUS_ERROR_PASSIVE        0x000E
#define CAN_STATUS_BUS_OFF              0x000F
#define CAN_STATUS_LAST_HAL_ERROR       0x0010
#define CAN_STATUS_LAST_ESR             0x0011
#define CAN_STATUS_APP_QUEUE_OVERFLOW   0x0012

// ============================================================
// Макрос построения 29-bit CAN ID
// ============================================================
#define CAN_BUILD_ID(priority, msg_type, dst_addr, src_addr) \
	((uint32_t)(((priority) & 0x07) << 26) | \
			(((msg_type) & 0x03) << 24) | \
			(((dst_addr) & 0xFF) << 16) | \
			(((src_addr) & 0xFF) << 8))

// Макросы извлечения полей из CAN ID
#define CAN_GET_PRIORITY(id)    ((uint8_t)(((id) >> 26) & 0x07))
#define CAN_GET_MSG_TYPE(id)    ((uint8_t)(((id) >> 24) & 0x03))
#define CAN_GET_DST_ADDR(id)    ((uint8_t)(((id) >> 16) & 0xFF))
#define CAN_GET_SRC_ADDR(id)    ((uint8_t)(((id) >> 8)  & 0xFF))

// ============================================================
// Публичные функции отправки ответов дирижеру
// ============================================================
void CAN_SendAck(uint16_t cmd_code);
void CAN_SendNackPublic(uint16_t cmd_code, uint16_t error_code);
void CAN_SendDone(uint16_t cmd_code, uint8_t device_id);
void CAN_SendData(uint16_t cmd_code, uint8_t sequence_info, const uint8_t *data,
		uint8_t len);
void CAN_UpdateDirectFilter(uint8_t device_id);

#endif /* CAN_PROTOCOL_H_ */
