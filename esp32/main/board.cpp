#include "board.hpp"

#include "driver/ledc.h"
#include "driver/pulse_cnt.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "nvs.h"
#include "nvs_flash.h"

#include <algorithm>
#include <cmath>

static const char *const TAG = "board";
static constexpr int I2C_TIMEOUT_MS = 20;
static constexpr std::uint32_t ANALOG_STALE_MS = 500;
static constexpr std::uint32_t LEDC_FULL = 1 << 10;
static pcnt_unit_handle_t counters[FLOWS];

bool RateBoard::begin()
{
	// The motor outputs first, so nothing moves while the rest starts
	ledc_timer_config_t timer = {};
	timer.speed_mode = LEDC_LOW_SPEED_MODE;
	timer.duty_resolution = LEDC_TIMER_10_BIT;
	timer.timer_num = LEDC_TIMER_0;
	timer.freq_hz = board::MOTOR_PWM_HZ;
	timer.clk_cfg = LEDC_AUTO_CLK;
	ESP_ERROR_CHECK(ledc_timer_config(&timer));
	for (int i = 0; i < 4; i++)
	{
		ledc_channel_config_t channel = {};
		channel.gpio_num = board::MOTOR[i / 2][i % 2];
		channel.speed_mode = LEDC_LOW_SPEED_MODE;
		channel.channel = static_cast<ledc_channel_t>(i);
		channel.timer_sel = LEDC_TIMER_0;
		ESP_ERROR_CHECK(ledc_channel_config(&channel));
	}
	gpio_set_direction(board::OLD_BOARD_ENABLE, GPIO_MODE_OUTPUT);
	gpio_set_level(board::OLD_BOARD_ENABLE, 1);

	for (gpio_num_t pin : board::DIGITAL)
	{
		gpio_set_direction(pin, GPIO_MODE_INPUT);
		gpio_set_pull_mode(pin, GPIO_PULLUP_ONLY);
	}
	for (int i = 0; i < FLOWS; i++)
	{
		gpio_set_pull_mode(board::FLOW[i], GPIO_PULLUP_ONLY);
		pcnt_unit_config_t unit = {};
		unit.low_limit = -1;
		unit.high_limit = 32000;
		ESP_ERROR_CHECK(pcnt_new_unit(&unit, &counters[i]));
		pcnt_glitch_filter_config_t filter = {};
		filter.max_glitch_ns = 10000;
		ESP_ERROR_CHECK(pcnt_unit_set_glitch_filter(counters[i], &filter));
		pcnt_chan_config_t config = {};
		config.edge_gpio_num = board::FLOW[i];
		config.level_gpio_num = -1;
		pcnt_channel_handle_t channel = nullptr;
		ESP_ERROR_CHECK(pcnt_new_channel(counters[i], &config, &channel));
		ESP_ERROR_CHECK(pcnt_channel_set_edge_action(channel, PCNT_CHANNEL_EDGE_ACTION_INCREASE, PCNT_CHANNEL_EDGE_ACTION_HOLD));
		ESP_ERROR_CHECK(pcnt_unit_enable(counters[i]));
		ESP_ERROR_CHECK(pcnt_unit_clear_count(counters[i]));
		ESP_ERROR_CHECK(pcnt_unit_start(counters[i]));
	}

	i2c_master_bus_config_t busConfig = {};
	busConfig.i2c_port = I2C_NUM_0;
	busConfig.sda_io_num = board::I2C_SDA;
	busConfig.scl_io_num = board::I2C_SCL;
	busConfig.clk_source = I2C_CLK_SRC_DEFAULT;
	busConfig.glitch_ignore_cnt = 7;
	busConfig.flags.enable_internal_pullup = true;
	i2c_master_bus_handle_t bus = nullptr;
	ESP_ERROR_CHECK(i2c_new_master_bus(&busConfig, &bus));
	i2c_device_config_t device = {};
	device.dev_addr_length = I2C_ADDR_BIT_LEN_7;
	device.scl_speed_hz = 400000;
	device.device_address = board::PCA9685_ADDRESS;
	ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &device, &pca));
	device.device_address = board::ADS1115_ADDRESS;
	ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &device, &ads));

	const auto prescale = static_cast<std::uint8_t>(std::lround(25000000.0f / (4096 * board::SECTION_PWM_HZ)) - 1);
	const std::uint8_t setup[][2] = { { 0x00, 0x30 }, { 0xFE, prescale }, { 0x00, 0x20 } }; // sleep, frequency, run with auto increment
	bool ok = true;
	for (const auto &command : setup)
	{
		ok &= ESP_OK == i2c_master_transmit(pca, command, 2, I2C_TIMEOUT_MS);
	}
	esp_rom_delay_us(500);
	for (int i = 1; i <= OUTPUTS; i++)
	{
		setOutput(i, 0);
	}
	if (!ok)
	{
		ESP_LOGE(TAG, "PCA9685 does not answer, outputs 1-8 do not work");
	}
	return ok;
}

std::uint32_t RateBoard::millis()
{
	return static_cast<std::uint32_t>(esp_timer_get_time() / 1000);
}

void RateBoard::poll()
{
	const std::uint32_t now = millis();
	// ADS1115: start a conversion, read it on a later call. +-6.144 V range, 0.1875 mV per bit, 250 samples/s
	if (adcChannel >= 0 && now - adcStart >= 6)
	{
		const std::uint8_t reg = 0x00;
		std::uint8_t data[2];
		if (ESP_OK == i2c_master_transmit_receive(ads, &reg, 1, data, 2, I2C_TIMEOUT_MS))
		{
			const auto raw = static_cast<std::int16_t>((data[0] << 8) | data[1]);
			const float value = raw * 0.1875f;
			analog[adcChannel] = analogSeen[adcChannel] ? analog[adcChannel] * 0.7f + value * 0.3f : value;
			analogSeen[adcChannel] = true;
			analogTime[adcChannel] = now;
		}
		adcChannel = (adcChannel + 1) % ANALOGS;
		adcStart = 0;
	}
	else if (adcChannel < 0)
	{
		adcChannel = 0;
	}
	if (0 == adcStart)
	{
		const std::uint8_t start[3] = { 0x01, static_cast<std::uint8_t>(0xC1 | (adcChannel << 4)), 0xA3 };
		i2c_master_transmit(ads, start, 3, I2C_TIMEOUT_MS);
		adcStart = now ? now : 1;
	}

	if (now - flowStart >= 500)
	{
		for (int i = 0; i < FLOWS; i++)
		{
			int count = 0;
			pcnt_unit_get_count(counters[i], &count);
			pcnt_unit_clear_count(counters[i]);
			flowHz[i] = count * 1000.0f / (now - flowStart);
		}
		flowStart = now;
	}
}

bool RateBoard::readAnalog(int index, float &milliVolts)
{
	milliVolts = analog[index];
	return analogSeen[index] && millis() - analogTime[index] < ANALOG_STALE_MS;
}

bool RateBoard::readDigital(int index)
{
	return 0 == gpio_get_level(board::DIGITAL[index]); // the optocouplers pull the pin low
}

float RateBoard::readFlowHz(int index)
{
	return flowHz[index];
}

bool RateBoard::pca_write(std::uint8_t channel, std::uint16_t on, std::uint16_t off)
{
	const std::uint8_t data[5] = { static_cast<std::uint8_t>(0x06 + 4 * channel), static_cast<std::uint8_t>(on), static_cast<std::uint8_t>(on >> 8), static_cast<std::uint8_t>(off), static_cast<std::uint8_t>(off >> 8) };
	return ESP_OK == i2c_master_transmit(pca, data, sizeof(data), I2C_TIMEOUT_MS);
}

void RateBoard::setOutput(int number, float duty)
{
	const int i = number - 1;
	duty = std::max(-1.0f, std::min(duty, 1.0f));
	if (outputKnown[i] && outputs[i] == duty)
	{
		return;
	}
	const float side[2] = { std::max(duty, 0.0f), std::max(-duty, 0.0f) };
	bool ok = true;
	for (int s = 0; s < 2; s++)
	{
		// The side that switches off goes first, so both are never on
		const int side_index = (duty >= 0) ? 1 - s : s;
		const float value = side[side_index];
		if (number <= 8)
		{
			const std::uint8_t channel = static_cast<std::uint8_t>(i * 2 + side_index);
			if (value >= 1)
				ok &= pca_write(channel, 0x1000, 0); // fully on
			else if (value <= 0)
				ok &= pca_write(channel, 0, 0x1000); // fully off
			else
				ok &= pca_write(channel, 0, static_cast<std::uint16_t>(value * 4095));
		}
		else
		{
			const auto channel = static_cast<ledc_channel_t>((number - 9) * 2 + side_index);
			ledc_set_duty(LEDC_LOW_SPEED_MODE, channel, static_cast<std::uint32_t>(value * LEDC_FULL));
			ledc_update_duty(LEDC_LOW_SPEED_MODE, channel);
		}
	}
	outputs[i] = duty;
	outputKnown[i] = ok; // after a bus error it is written again
}

bool RateBoard::load(Config &config)
{
	nvs_handle_t handle;
	if (ESP_OK != nvs_open("striptill", NVS_READONLY, &handle))
	{
		return false;
	}
	Config read;
	std::size_t size = sizeof(read);
	const bool ok = ESP_OK == nvs_get_blob(handle, "config", &read, &size) && sizeof(read) == size && read.version == config.version;
	nvs_close(handle);
	if (ok)
	{
		config = read;
	}
	return ok;
}

void RateBoard::save(const Config &config)
{
	nvs_handle_t handle;
	if (ESP_OK == nvs_open("striptill", NVS_READWRITE, &handle))
	{
		nvs_set_blob(handle, "config", &config, sizeof(config));
		nvs_commit(handle);
		nvs_close(handle);
	}
}

std::uint32_t RateBoard::unitNumber()
{
	std::uint8_t mac[6] = {};
	ESP_ERROR_CHECK(esp_efuse_mac_get_default(mac));
	return ((mac[3] & 0x1FU) << 16) | (mac[4] << 8) | mac[5]; // the last 21 bits, the front ones are Espressif's
}

std::uint8_t RateBoard::loadAddress()
{
	std::uint8_t address = NO_ADDRESS;
	nvs_handle_t handle;
	if (ESP_OK == nvs_open("striptill", NVS_READONLY, &handle))
	{
		nvs_get_u8(handle, "address", &address); // leaves it alone when there is none
		nvs_close(handle);
	}
	return address;
}

void RateBoard::saveAddress(std::uint8_t address)
{
	nvs_handle_t handle;
	if (ESP_OK == nvs_open("striptill", NVS_READWRITE, &handle))
	{
		nvs_set_u8(handle, "address", address);
		nvs_commit(handle);
		nvs_close(handle);
	}
}
