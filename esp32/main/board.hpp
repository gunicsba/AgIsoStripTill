// The ESP32S3 RCv1.7 rate board (F. Vagi / B. Gunics).
// Pinout: https://claude.ai/artifact/KNkvet8QCzuHFW9gzfkVGT
#pragma once
#include "core/config.hpp"

#include "driver/gpio.h"
#include "driver/i2c_master.h"

namespace board
{
	constexpr gpio_num_t CAN_TX = GPIO_NUM_17, CAN_RX = GPIO_NUM_16;
	constexpr gpio_num_t I2C_SDA = GPIO_NUM_8, I2C_SCL = GPIO_NUM_18;
	constexpr gpio_num_t DIGITAL[DIGITALS] = { GPIO_NUM_40, GPIO_NUM_42, GPIO_NUM_41 }; // WORK1, BIN1, BIN2, optocoupled
	constexpr gpio_num_t FLOW[FLOWS] = { GPIO_NUM_21, GPIO_NUM_47 };
	constexpr gpio_num_t MOTOR[2][2] = { { GPIO_NUM_4, GPIO_NUM_5 }, { GPIO_NUM_7, GPIO_NUM_15 } }; // M1 (MOT9), M2 (ZONE1): IN1, IN2
	constexpr gpio_num_t OLD_BOARD_ENABLE = GPIO_NUM_13; // Cytron enable on older boards
	constexpr std::uint8_t PCA9685_ADDRESS = 0x40, ADS1115_ADDRESS = 0x48;
	constexpr std::uint32_t MOTOR_PWM_HZ = 200; // for proportional valves, usually 100-300 Hz
	constexpr float SECTION_PWM_HZ = 200; // one frequency for outputs 1-8
}

class RateBoard : public Hal
{
public:
	bool begin(); // all outputs are off when it returns
	void poll(); // reads one ADC channel per call and measures the flow inputs

	std::uint32_t millis() override;
	bool readAnalog(int index, float &milliVolts) override;
	bool readDigital(int index) override;
	float readFlowHz(int index) override;
	void setOutput(int number, float duty) override;
	bool load(Config &config) override;
	void save(const Config &config) override;
	std::uint32_t unitNumber() override;
	std::uint8_t loadAddress() override;
	void saveAddress(std::uint8_t address) override;

private:
	bool pca_write(std::uint8_t channel, std::uint16_t on, std::uint16_t off);

	i2c_master_dev_handle_t pca = nullptr;
	i2c_master_dev_handle_t ads = nullptr;
	float outputs[OUTPUTS] = {};
	bool outputKnown[OUTPUTS] = {};
	float analog[ANALOGS] = {};
	std::uint32_t analogTime[ANALOGS] = {};
	bool analogSeen[ANALOGS] = {};
	int adcChannel = -1;
	std::uint32_t adcStart = 0;
	std::uint32_t flowStart = 0;
	float flowHz[FLOWS] = {};
};
