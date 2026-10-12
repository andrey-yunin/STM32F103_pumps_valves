/*
 * task_watchdog.h
 *
 *  Created on: Apr 21, 2026
 *      Author: andrey
 */

#ifndef TASK_WATCHDOG_H_
#define TASK_WATCHDOG_H_

#include <stdint.h>

// --- Тестовый интерфейс watchdog, по механизму Thermo R03 ---
/*
 * Штатное значение — 0.
 * При включении доступны маркер сборки, yield CAN/Dispatcher и busy-loop CAN.
 */
#ifndef APP_WATCHDOG_TEST_HOOKS
#define APP_WATCHDOG_TEST_HOOKS 0
#endif

#if APP_WATCHDOG_TEST_HOOKS
#define APP_WDG_TEST_INFO_COMMAND  0xF0FDU
#define APP_WDG_TEST_FAULT_COMMAND 0xF0FEU
#define APP_WDG_TEST_KEY           0xBEEFU

void AppWatchdog_TestArm(uint8_t mode);

extern volatile uint32_t app_watchdog_test_reset_csr;
extern volatile uint32_t app_watchdog_test_entered;
#endif

void app_start_task_watchdog(void *argument);


#endif /* TASK_WATCHDOG_H_ */
