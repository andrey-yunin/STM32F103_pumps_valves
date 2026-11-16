/*
 * app_config.h
 *
 *  Created on: Dec 9, 2025
 *      Author: andrey
 *
 *  Refactored: Mar 6, 2026
 *  Updated: Apr 7, 2026 (Compliance with DDS-240 Ecosystem Standard)
 */

#ifndef APP_CONFIG_H_
#define APP_CONFIG_H_

#include <main.h>
#include <stdbool.h>

// =============================================================================
//                             ОБЩИЕ НАСТРОЙКИ ПРИЛОЖЕНИЯ
// =============================================================================

// Количество исполнительных устройств на плате
#define NUM_PUMPS                   13
#define NUM_VALVES                  3
#define TOTAL_DEVICES               (NUM_PUMPS + NUM_VALVES) // Всего 16

#define DEVICE_ID_INVALID           0xFF // Значение для неинициализированного устройства

// Версия прошивки
#define FW_REV_MAJOR                0x01
#define FW_REV_MINOR                0x01
#define FW_REV_PATCH                0x00

// --- Идентификация на шине CAN ---
// NodeID по умолчанию — младший адрес семейства (dds240_global_config.h).
#define CAN_NODE_ID                 0x30
// Семейство Pumps/Valves на шине: 0x30..0x3F (CAN_ADDR_*_BOARD_BASE/LAST в dds240_global_config.h).
#define CAN_NODE_ID_MIN             0x30
#define CAN_NODE_ID_MAX             0x3F

#define CAN_DATA_MAX_LEN            8    // Максимальная длина поля данных CAN-фрейма

// Типы сообщений внутри fluidics_queueHandle.
// COMMAND приходит от Dispatcher.
// TIMER_EXPIRED создается timer callback для завершения finite-команды.
#define FLUIDICS_MSG_COMMAND        0U
#define FLUIDICS_MSG_TIMER_EXPIRED  1U

#define FLUIDICS_MSG_STOP_WAKE      2U  // Пробуждение после подтверждения STOP


// =============================================================================
//                             НАСТРОЙКИ ОЧЕРЕДЕЙ FREERTOS
// =============================================================================

#define CAN_RX_QUEUE_LEN            16
#define CAN_TX_QUEUE_LEN            32
#define DISPATCHER_QUEUE_LEN        10
#define FLUIDICS_QUEUE_LEN          8

// Флаги для Task_CAN_Handler (osThreadFlags)
#define FLAG_CAN_RX                 0x01
#define FLAG_CAN_TX                 0x02
#define FLAG_CAN_BUSOFF 0x04


// Таймауты безопасности по умолчанию (Safety Timeouts)
#define DEFAULT_PUMP_TIMEOUT_MS     60000   // 60 секунд
#define DEFAULT_VALVE_TIMEOUT_MS    300000  // 5 минут (300 секунд)

// =============================================================================
//                     ВРЕМЕННЫЕ ТЕСТЫ ОТКАЗОВ / FAULT INJECTION
// =============================================================================
//
// Используется только для приемочного теста safety timer.
// В штатной прошивке должно быть 0.
//
// Когда FLUIDICS_TEST_FORCE_TIMER_START_FAIL = 1, контроллер делает вид,
// что safety timer для указанного канала не стартовал. Нагрузка при этом
// не должна включиться, а Дирижер должен получить NACK DEVICE_BUSY без DONE.
#define FLUIDICS_TEST_FORCE_TIMER_START_FAIL   0
#define FLUIDICS_TEST_FAIL_DEVICE_ID           0

//
// Используется только для приемочного теста IWDG supervisor.
// В штатной прошивке должно быть 0.
//
// Когда APP_WATCHDOG_TEST_STALL_FLUIDICS_AFTER_ON = 1, Fluidics-задача
// намеренно зависает после включения указанного logical device_id.
// Ожидаемое поведение: supervisor выключает все выходы, перестает кормить
// IWDG, затем плата уходит в аппаратный reset.
#define APP_WATCHDOG_TEST_STALL_FLUIDICS_AFTER_ON   0
#define APP_WATCHDOG_TEST_STALL_DEVICE_ID           0

//
// Используется только для приемочного теста fault handlers.
// В штатной прошивке должно быть 0.
//
// Когда APP_FAULT_HANDLER_TEST_TRIGGER_AFTER_ON = 1, Fluidics-задача после
// включения указанного logical device_id входит в HardFault_Handler() до
// отправки DONE. Ожидаемое поведение: fault handler выключает все выходы,
// IWDG не кормится, затем плата уходит в аппаратный reset.
#define APP_FAULT_HANDLER_TEST_TRIGGER_AFTER_ON      0
#define APP_FAULT_HANDLER_TEST_DEVICE_ID             0



// =============================================================================
//                             СТРУКТУРЫ ДАННЫХ
// =============================================================================

/**
 * @brief Промежуточная структура: CAN Handler -> Dispatcher
 * Содержит распакованные поля CAN-фрейма по стандарту DDS-240
 */
typedef struct {
    uint16_t cmd_code;      // Код команды (байты 0-1 payload, Little-Endian)
    uint8_t  device_id;     // ID целевого устройства/канала (байт 2 payload)
    uint8_t  data[5];       // Параметры команды (байты 3-7 payload)
    uint8_t  data_len;      // Длина полезных данных в массиве data
} ParsedCanCommand_t;

/**
 * @brief Доменное сообщение для Task_Pump_Controller.
 *
 * Для PUMP_START / VALVE_OPEN:
 *   timeout_ms = safety timeout, 0 означает default timeout.
 *
 * Для PUMP_RUN_DURATION:
 *   timeout_ms = duration_ms, 0 запрещен.
 *
 * Для TIMER_EXPIRED:
 *   сообщение создается локальным timer callback и означает, что finite-команда
 *   физически завершила время работы. DONE отправляется только из task context.
 */

typedef struct {
    uint8_t  physical_id;   // Физический индекс GPIO
    uint8_t  device_type;   // DEVICE_TYPE_PUMP / DEVICE_TYPE_VALVE
    uint16_t cmd_code;      // Команда для NACK/DONE
    uint8_t  device_id;     // Логический ID, возвращается в DONE
    bool     state;         // true=ON/OPEN, false=OFF/CLOSE
    uint32_t timeout_ms;    // Safety timeout или длительность RUN
    uint8_t  msg_type;      // COMMAND, TIMER_EXPIRED или STOP_WAKE
    uint32_t operation_id;  // Номер запуска; только внутреннее сообщение
} PumpValveCommand_t;

/**
 * @brief Обертки для HAL CAN фреймов
 */
typedef struct {
    CAN_RxHeaderTypeDef header;
    uint8_t data[CAN_DATA_MAX_LEN];
} CanRxFrame_t;

typedef struct {
    CAN_TxHeaderTypeDef header;
    uint8_t data[CAN_DATA_MAX_LEN];
} CanTxFrame_t;

#endif // APP_CONFIG_H
