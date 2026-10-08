/*
 * app_safety.h
 *
 *  Created on: Oct 8, 2026
 *      Author: andrey
 */

#ifndef INC_APP_SAFETY_H_
#define INC_APP_SAFETY_H_

#include <stdbool.h>

// --- Безопасное состояние выходов ---

/*
 * Выключает все насосы и клапаны без RTOS и CAN.
 * Сам по себе вызов не запрещает последующее включение.
 */
void AppSafety_AllOff(void);

// --- Подготовка к перезагрузке ---

/*
 * Устанавливает запрет включения до reset и выключает выходы.
 * Вызывается после проверки ключа сервисной команды.
 * CAN и RTOS продолжают работать для передачи ответа.
 */
void AppSafety_PrepareReset(void);

/*
 * Возвращает признак подготовки к reset.
 * Драйвер защищает проверку признака и запись GPIO
 * одной критической секцией.
 */
bool AppSafety_IsResetPending(void);

#endif /* APP_SAFETY_H_ */
