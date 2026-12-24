// Strip-till ECU on the ESP32S3 RCv1.7 board
#include "app/app.hpp"
#include "board.hpp"

#include "agiso_implement/implement_runtime.hpp"

#include "isobus/hardware_integration/can_hardware_interface.hpp"
#include "isobus/hardware_integration/twai_plugin.hpp"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"

extern "C" void app_main()
{
	if (ESP_OK != nvs_flash_init())
	{
		ESP_ERROR_CHECK(nvs_flash_erase());
		ESP_ERROR_CHECK(nvs_flash_init());
	}
	static RateBoard hal;
	hal.begin();

	static twai_general_config_t general = TWAI_GENERAL_CONFIG_DEFAULT(board::CAN_TX, board::CAN_RX, TWAI_MODE_NORMAL);
	general.rx_queue_len = 64;
	general.tx_queue_len = 32;
	static twai_timing_config_t timing = TWAI_TIMING_CONFIG_250KBITS();
	static twai_filter_config_t filter = TWAI_FILTER_CONFIG_ACCEPT_ALL();
	auto driver = std::make_shared<isobus::TWAIPlugin>(&general, &timing, &filter);
	isobus::CANHardwareInterface::set_number_of_can_channels(1);
	isobus::CANHardwareInterface::assign_can_channel_frame_handler(0, driver);
	if (!isobus::CANHardwareInterface::start() || !driver->get_is_valid())
	{
		ESP_LOGE("main", "CAN did not start");
		return;
	}
	vTaskDelay(pdMS_TO_TICKS(250));

#ifdef STRIPTILL_ENGLISH
	static App app(hal, true);
#else
	static App app(hal, false);
#endif
	static agiso::ImplementRuntime runtime(app);
	if (!runtime.start(0))
	{
		ESP_LOGE("main", "The implement did not start");
		return;
	}
	TickType_t wake = xTaskGetTickCount();
	while (true)
	{
		hal.poll();
		runtime.update();
		vTaskDelayUntil(&wake, pdMS_TO_TICKS(10));
	}
}
