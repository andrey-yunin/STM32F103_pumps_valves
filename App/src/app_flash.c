/*
 * app_flash.c
 *
 * Реализация работы с Flash и идентификацией по эталонному образцу экосистемы.
 *
 *  Created on: Apr 7, 2026
 *      Author: andrey
 */

#include "app_flash.h"
#include "main.h"
#include "cmsis_os.h"
#include "can_protocol.h"
#include <string.h>

// --- Инкапсулированные данные (скрыты внутри модуля) ---
static AppConfig_t g_app_config;
static osMutexId_t configMutex = NULL;

// Атрибуты мьютекса (стандарт FreeRTOS CMSIS_V2)
const osMutexAttr_t configMutex_attr = { "configMutex",                  // name
		osMutexRecursive | osMutexPrioInherit,  // attr_bits
		NULL,                                   // cb_mem
		0U                                      // cb_size
		};

/**
 * @brief Чтение 96-битного уникального идентификатора чипа (MCU UID).
 */
void AppConfig_GetMCU_UID(uint8_t *out_uid) {
	if (out_uid == NULL)
		return;
	uint8_t *uid_base = (uint8_t*) 0x1FFFF7E8;
	memcpy(out_uid, uid_base, 12);
}

/**
 * @brief Расчет контрольной суммы (CRC16).
 */
static uint16_t CalculateCRC16(AppConfig_t *cfg) {
	uint16_t crc = 0xFFFF;
	uint8_t *p = (uint8_t*) cfg;
	uint16_t len = sizeof(AppConfig_t) - sizeof(cfg->checksum);

	for (uint16_t i = 0; i < len; i++) {
		crc ^= p[i];
		for (uint8_t j = 0; j < 8; j++) {
			if (crc & 1)
				crc = (crc >> 1) ^ 0xA001;
			else
				crc >>= 1;
		}
	}
	return crc;
}

/**
 * @brief Загрузка настроек по умолчанию (Заводские настройки).
 */
static void LoadDefaults(void) {
	memset(&g_app_config, 0, sizeof(AppConfig_t));
	g_app_config.magic = APP_CONFIG_MAGIC;
	g_app_config.performer_id = CAN_ADDR_PUMP_BOARD; // По умолчанию 0x30

	// Дефолтный маппинг: 0, 1... 15 (Директива 2.0: Насосы 0-12, Клапаны 13-15)
	for (uint8_t i = 0; i < 16; i++) {
		g_app_config.device_map[i] = i;
	}
	g_app_config.checksum = CalculateCRC16(&g_app_config);
}

void AppConfig_Init(void) {

	if (configMutex == NULL) {
		configMutex = osMutexNew(&configMutex_attr);
	}

	// --- Проверка создания mutex конфигурации ---
	/*
	 * Модуль конфигурации требует рабочего mutex для доступа из задач.
	 * При отказе создания прекращаем инициализацию через существующий
	 * аварийный обработчик, как в HC/Thermo.
	 */
	if (configMutex == NULL) {
		Error_Handler();
		return;
	}

	// --- Проверка сохранённой конфигурации ---

	/*
	 * Конфигурация принимается только при корректных magic, CRC
	 * и принадлежности NodeID адресной группе Fluidics.
	 * При отказе загружаем заводские настройки в RAM;
	 * содержимое Flash автоматически не изменяем.
	 */
	AppConfig_t *flash_cfg = (AppConfig_t*) APP_CONFIG_FLASH_ADDR;

	if ((flash_cfg->magic == APP_CONFIG_MAGIC)
			&& (flash_cfg->checksum == CalculateCRC16(flash_cfg))
			&& (flash_cfg->performer_id >= CAN_ADDR_PUMP_BOARD_BASE)
			&& (flash_cfg->performer_id <= CAN_ADDR_PUMP_BOARD_LAST)) {
		memcpy(&g_app_config, flash_cfg, sizeof(AppConfig_t));
	} else {
		LoadDefaults();
	}

}

// --- Стирание страницы конфигурации ---

/*
 * Модуль конфигурации сериализует доступ через configMutex.
 * Стирается только выделенная страница; результаты HAL проверяются.
 * Текущая RAM-конфигурация сохраняется до перезагрузки, чтобы ответ F006
 * отправлялся с действующего адреса платы.
 * Ошибка не гарантирует сохранность старой записи: стирание могло
 * уже состояться до ошибки блокировки Flash.
 */
bool AppConfig_FactoryReset(void) {
	FLASH_EraseInitTypeDef erase_config = { 0 };
	uint32_t page_error = 0U;
	HAL_StatusTypeDef status;

	if (configMutex == NULL) {
		return false;
	}

	if (osMutexAcquire(configMutex, osWaitForever) != osOK) {
		return false;
	}

	erase_config.TypeErase = FLASH_TYPEERASE_PAGES;
	erase_config.PageAddress = APP_CONFIG_FLASH_ADDR;
	erase_config.NbPages = 1U;

	status = HAL_FLASH_Unlock();

	if (status == HAL_OK) {
		status = HAL_FLASHEx_Erase(&erase_config, &page_error);
	}

	// Закрываем доступ и после неудачной попытки операции.
	if (HAL_FLASH_Lock() != HAL_OK) {
		status = HAL_ERROR;
	}

	if (osMutexRelease(configMutex) != osOK) {
		Error_Handler();
		return false;
	}

	return status == HAL_OK;
}

uint8_t AppConfig_GetFluidicLogicalID(uint8_t physical_idx) {
	uint8_t id = DEVICE_ID_INVALID;
	if (physical_idx < 16
			&& osMutexAcquire(configMutex, osWaitForever) == osOK) {
		id = g_app_config.device_map[physical_idx];
		osMutexRelease(configMutex);
	}
	return id;
}

void AppConfig_SetFluidicLogicalID(uint8_t physical_idx, uint8_t logical_id) {
	if (physical_idx < 16
			&& osMutexAcquire(configMutex, osWaitForever) == osOK) {
		g_app_config.device_map[physical_idx] = logical_id;
		osMutexRelease(configMutex);
	}
}

uint32_t AppConfig_GetPerformerID(void) {
	uint32_t id = CAN_ADDR_PUMP_BOARD;
	if (osMutexAcquire(configMutex, osWaitForever) == osOK) {
		id = (uint32_t) g_app_config.performer_id;
		osMutexRelease(configMutex);
	}
	return id;
}

void AppConfig_SetPerformerID(uint32_t id) {
	if (osMutexAcquire(configMutex, osWaitForever) == osOK) {
		g_app_config.performer_id = (uint8_t) id;
		osMutexRelease(configMutex);
	}
}

// --- Сохранение конфигурации во Flash ---

/*
 * Модуль конфигурации сохраняет RAM-конфигурацию под mutex.
 * Стирание и запись разрешены только после успешного Unlock.
 * Ошибка Unlock/Erase/Program/Lock возвращается как false;
 * Dispatcher преобразует её в NACK FLASH_WRITE.
 * Формат структуры, CRC и адрес страницы сохраняются.
 * Операция не атомарна: при ошибке старая запись уже может быть стёрта.
 */
bool AppConfig_Commit(void) {
	bool success = false;
	HAL_StatusTypeDef status = HAL_ERROR;
	uint32_t page_error = 0U;
	FLASH_EraseInitTypeDef erase_config = { 0 };

	if (osMutexAcquire(configMutex, osWaitForever) == osOK) {
		g_app_config.checksum = CalculateCRC16(&g_app_config);

		erase_config.TypeErase = FLASH_TYPEERASE_PAGES;
		erase_config.PageAddress = APP_CONFIG_FLASH_ADDR;
		erase_config.NbPages = 1U;

		status = HAL_FLASH_Unlock();

		if (status == HAL_OK) {
			status = HAL_FLASHEx_Erase(&erase_config, &page_error);
		}

		if (status == HAL_OK) {
			uint32_t *data = (uint32_t*) &g_app_config;
			uint32_t address = APP_CONFIG_FLASH_ADDR;

			for (uint32_t i = 0U; i < sizeof(AppConfig_t); i += 4U) {
				status = HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, address,
						*data);
				if (status != HAL_OK) {
					break;
				}

				address += 4U;
				data++;
			}
		}

		// Закрываем доступ и после неудачной попытки операции.
		if (HAL_FLASH_Lock() != HAL_OK) {
			status = HAL_ERROR;
		}

		success = (status == HAL_OK);
		osMutexRelease(configMutex);
	}

	return success;
}
