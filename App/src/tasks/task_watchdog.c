/*
 * task_watchdog.c
 *
 *  Created on: Apr 21, 2026
 *      Author: andrey
 */

#include "task_watchdog.h"
#include "app_watchdog.h"
#include "cmsis_os.h"
#include "main.h"
#include "pumps_valves_gpio.h"

#include <stdbool.h>

extern IWDG_HandleTypeDef hiwdg;

static volatile uint32_t app_watchdog_heartbeats[APP_WDG_CLIENT_COUNT];

// --- Инъекция остановки прогресса клиента по Thermo R03 ---
/*
 * Механизм Thermo R03.
 * Режимы 1 (CAN) и 2 (Dispatcher) уступают CPU без heartbeat.
 * Режим 4 (CAN) занимает CPU без вызовов RTOS и без запрета IRQ.
 * Supervisor с приоритетом Realtime может вытеснить CAN-задачу.
 * Тестовое состояние очищается обычным startup при reset.
 */
#if APP_WATCHDOG_TEST_HOOKS
static volatile uint32_t app_watchdog_test_mode;
volatile uint32_t app_watchdog_test_reset_csr;
volatile uint32_t app_watchdog_test_entered;

void AppWatchdog_TestArm(uint8_t mode) {
	app_watchdog_test_mode = mode;
}

static void AppWatchdog_TestCheckpoint(AppWatchdogClient_t client) {
	uint32_t mode = app_watchdog_test_mode;
	if ((mode >= 1U && mode <= 2U && (uint32_t) client == mode - 1U)
			|| (mode == 4U && client == APP_WDG_CLIENT_CAN)) {
		app_watchdog_test_entered = mode;

		for (;;) {
			if (mode != 4U) {
				if (osDelay(1U) != osOK) {
					Error_Handler();
				}
			} else {
				// Нет yield, запрета IRQ и обслуживания IWDG.
				__NOP();
			}
		}
	}
}
#endif

void AppWatchdog_Heartbeat(AppWatchdogClient_t client) {
#if APP_WATCHDOG_TEST_HOOKS
	AppWatchdog_TestCheckpoint(client);
#endif

	if ((uint32_t) client < (uint32_t) APP_WDG_CLIENT_COUNT) {
		app_watchdog_heartbeats[client]++;
	}
}

static bool AppWatchdog_AllClientsHealthy(
		uint32_t previous[APP_WDG_CLIENT_COUNT],
		uint8_t missed[APP_WDG_CLIENT_COUNT]) {
	bool all_healthy = true;

	for (uint32_t i = 0U; i < (uint32_t) APP_WDG_CLIENT_COUNT; i++) {
		uint32_t current = app_watchdog_heartbeats[i];

		if (current != previous[i]) {
			missed[i] = 0U;
		} else if (missed[i] < APP_WATCHDOG_MAX_MISSED_CHECKS) {
			missed[i]++;
		}

		if (missed[i] >= APP_WATCHDOG_MAX_MISSED_CHECKS) {
			all_healthy = false;
		}

		previous[i] = current;
	}

	return all_healthy;
}

// --- Контроль прогресса задач и обслуживание IWDG ---

/*
 * Сохраняем профиль Fluidics: период и порог пропущенных проверок.
 * При отказе клиента или ошибке ожидания переходим в Error_Handler,
 * который выключает выходы и прекращает штатное выполнение.
 */
void app_start_task_watchdog(void *argument) {
	uint32_t previous[APP_WDG_CLIENT_COUNT] = { 0 };
	uint8_t missed[APP_WDG_CLIENT_COUNT] = { 0 };

	(void) argument;

#if APP_WATCHDOG_TEST_HOOKS
	// --- Причина текущей загрузки для проверки следующего reset ---
	/*
	 * Как в Thermo R03: сохраняем CSR один раз при старте.
	 * Затем очищаем sticky flags, чтобы различать старый и новый reset.
	 * Работает только при включённой тестовой инструментализации.
	 */
	app_watchdog_test_reset_csr = RCC->CSR;
	__HAL_RCC_CLEAR_RESET_FLAGS();
#endif

	// IWDG запущен до планировщика; начинаем первое окно наблюдения.
	HAL_IWDG_Refresh(&hiwdg);

	for (;;) {
		// В текущем проекте частота RTOS — 1000 Гц: один tick = 1 мс.
		if (osDelay(APP_WATCHDOG_SUPERVISOR_PERIOD_MS) != osOK) {
			Error_Handler();
		}

		if (!AppWatchdog_AllClientsHealthy(previous, missed)) {
			Error_Handler();
		}

		// Порог отказа клиентов не достигнут.
		HAL_IWDG_Refresh(&hiwdg);
	}
}
