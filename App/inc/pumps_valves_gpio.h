/*
 * pumps_valves_gpio.h
 *
 *Модуль низкоуровневого управления GPIO для насосов и клапанов.
 * Использует 0-ориентированные физические индексы (physical_id).
 *
 *  Created on: Dec 12, 2025
 *      Author: andrey
 *  Refactored: Mar 10, 2026
 *		Author: andrey
 *
 *
 */

#ifndef PUMPS_VALVES_GPIO_H_
#define PUMPS_VALVES_GPIO_H_

#include <stdint.h>
#include <stdbool.h>

/* Модуль управления GPIO для насосов и клапанов. */
/* Использует физические индексы (0-based) для доступа к массивам портов и пинов. */

/*
 * Применяет состояние насоса.
 * Возвращает false при неверном индексе или запрете включения перед reset.
 * Выключение допустимого выхода разрешено всегда.
 */
bool PumpsValves_SetPumpState(uint8_t pump_idx, bool is_on);

/*
 * Применяет состояние клапана.
 * Возвращает false при неверном индексе или запрете открытия перед reset.
 * Закрытие допустимого выхода разрешено всегда.
 */
bool PumpsValves_SetValveState(uint8_t valve_idx, bool is_open);

/**
 * Переводит все насосы и клапаны в безопасное состояние OFF.
 */
void PumpsValves_AllOff(void);

#endif /* PUMPS_VALVES_GPIO_H_ */
