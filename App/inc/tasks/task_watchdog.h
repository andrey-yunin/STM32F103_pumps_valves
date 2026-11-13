/*
 * task_watchdog.h
 *
 * Heartbeat API for the IWDG supervisor and the supervisor task entry point.
 *
 * Each critical task periodically reports progress through
 * AppWatchdog_Heartbeat(). The supervisor refreshes IWDG only when all
 * registered clients have progressed since the previous check.
 */

#ifndef TASK_WATCHDOG_H_
#define TASK_WATCHDOG_H_

#include <stdint.h>

#define APP_WATCHDOG_SUPERVISOR_PERIOD_MS     1000U
#define APP_WATCHDOG_TASK_IDLE_TIMEOUT_MS     500U

typedef enum {
	APP_WDG_CLIENT_CAN = 0,
	APP_WDG_CLIENT_DISPATCHER,
	APP_WDG_CLIENT_FLUIDICS,
	APP_WDG_CLIENT_COUNT
} AppWatchdogClient_t;

void AppWatchdog_Heartbeat(AppWatchdogClient_t client);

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
