/*
 * app_safety.c
 *
 *  Created on: Oct 8, 2026
 *      Author: andrey
 */

/*
 * Подготовка Fluidics к перезагрузке.
 * Общий механизм HC/Thermo; физический safe-off принадлежит
 * драйверу насосов и клапанов. Здесь нет управления таймерами,
 * очередями, Flash или передачи CAN.
 */

#include "app_safety.h"
#include "pumps_valves_gpio.h"
#include "main.h"

// --- Запрет включения до перезапуска MCU ---

/*
 * Владелец признака — модуль safety.
 * Программного снятия запрета нет; начальное состояние
 * восстанавливается при перезапуске MCU.
 */
static volatile bool app_safety_reset_pending = false;

// --- Отключение физических выходов ---

void AppSafety_AllOff(void)
{
    PumpsValves_AllOff();
}

// --- Чтение признака подготовки к reset ---

bool AppSafety_IsResetPending(void)
{
    return app_safety_reset_pending;
}

// --- Установка запрета и отключение выходов ---

/*
 * Запрет и OFF выполняются без переключения задач между ними.
 * Исходное состояние прерываний сохраняется.
 * В критической секции нет ожиданий или вызовов RTOS.
 */
void AppSafety_PrepareReset(void)
{
    const uint32_t saved_primask = __get_PRIMASK();
    __disable_irq();

    app_safety_reset_pending = true;
    AppSafety_AllOff();
    __DSB();

    __set_PRIMASK(saved_primask);
}



