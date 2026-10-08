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

void AppWatchdog_Heartbeat(AppWatchdogClient_t client) {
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
