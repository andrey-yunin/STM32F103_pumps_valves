/*
 * pumps_valves_gpio.c
 *
 *  Created on: Dec 12, 2025
 *      Author: andrey
 *  Refactored on: Mar 10, 2026
 *      Author: andrey
 */

#include "pumps_valves_gpio.h"
#include "main.h" // Для HAL_GPIO_WritePin и макросов пинов (например, PUMP1_GPIO_Port)
#include "app_config.h"
#include "app_safety.h"

/* Массивы для насосов (13 шт) */
static GPIO_TypeDef *const pump_ports[NUM_PUMPS] = {
PUMP_1_GPIO_Port, PUMP_2_GPIO_Port, PUMP_3_GPIO_Port, PUMP_4_GPIO_Port,
PUMP_5_GPIO_Port, PUMP_6_GPIO_Port, PUMP_7_GPIO_Port, PUMP_8_GPIO_Port,
PUMP_9_GPIO_Port, PUMP_10_GPIO_Port, PUMP_11_GPIO_Port, PUMP_12_GPIO_Port,
PUMP_13_GPIO_Port };

static uint16_t const pump_pins[NUM_PUMPS] = {
PUMP_1_Pin, PUMP_2_Pin, PUMP_3_Pin, PUMP_4_Pin,
PUMP_5_Pin, PUMP_6_Pin, PUMP_7_Pin, PUMP_8_Pin,
PUMP_9_Pin, PUMP_10_Pin, PUMP_11_Pin, PUMP_12_Pin,
PUMP_13_Pin };

/* Массивы для клапанов (3 шт) */
static GPIO_TypeDef *const valve_ports[NUM_VALVES] = {
VALVE_1_GPIO_Port, VALVE_2_GPIO_Port, VALVE_3_GPIO_Port };

static uint16_t const valve_pins[NUM_VALVES] = {
VALVE_1_Pin, VALVE_2_Pin, VALVE_3_Pin };

// --- Управление насосом с запретом включения перед reset ---

// --- Применение состояния насоса ---

/*
 * Как в HC: проверка запрета и запись GPIO выполняются неделимо.
 * Отказ включения возвращается вызывающему домену.
 * После успешной записи последующий reset может выключить выход,
 * но это не меняет результата уже выполненного действия.
 */
bool PumpsValves_SetPumpState(uint8_t pump_idx, bool is_on) {
	if (pump_idx >= NUM_PUMPS) {
		return false;
	}

	const uint32_t saved_primask = __get_PRIMASK();
	__disable_irq();

	if (is_on && AppSafety_IsResetPending()) {
		__set_PRIMASK(saved_primask);
		return false;
	}

	HAL_GPIO_WritePin(pump_ports[pump_idx], pump_pins[pump_idx],
			is_on ? GPIO_PIN_SET : GPIO_PIN_RESET);

	__DSB();
	__set_PRIMASK(saved_primask);
	return true;
}

// --- Применение состояния клапана ---

/*
 * Возвращает результат применения управляющего уровня.
 * Проверка reset и запись GPIO защищены одним участком.
 * Закрытие разрешено независимо от reset_pending.
 */
bool PumpsValves_SetValveState(uint8_t valve_idx, bool is_open) {
	if (valve_idx >= NUM_VALVES) {
		return false;
	}

	const uint32_t saved_primask = __get_PRIMASK();
	__disable_irq();

	if (is_open && AppSafety_IsResetPending()) {
		__set_PRIMASK(saved_primask);
		return false;
	}

	HAL_GPIO_WritePin(valve_ports[valve_idx], valve_pins[valve_idx],
			is_open ? GPIO_PIN_SET : GPIO_PIN_RESET);

	__DSB();
	__set_PRIMASK(saved_primask);
	return true;
}

void PumpsValves_AllOff(void) {
	__HAL_RCC_GPIOA_CLK_ENABLE();
	__HAL_RCC_GPIOB_CLK_ENABLE();

	for (uint8_t i = 0; i < NUM_PUMPS; i++) {
		HAL_GPIO_WritePin(pump_ports[i], pump_pins[i], GPIO_PIN_RESET);
	}

	for (uint8_t i = 0; i < NUM_VALVES; i++) {
		HAL_GPIO_WritePin(valve_ports[i], valve_pins[i], GPIO_PIN_RESET);
	}
}

