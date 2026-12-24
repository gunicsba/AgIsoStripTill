// Settings and hardware interface of the strip-till ECU. No ISOBUS and no ESP32 code in here.
#pragma once
#include <cstdint>

constexpr int CIRCUITS = 3;
constexpr int ANALOGS = 4;
constexpr int OUTPUTS = 10; // 1-8: section outputs, 9-10: motor outputs M1 and M2
constexpr int DIGITALS = 3; // WORK1, BIN1, BIN2
constexpr int FLOWS = 2;
constexpr int SUPPLY_ANALOG = 3; // AIN3 measures the supply pressure
constexpr std::int32_t MAX_TARGET = 2500; // 0.1 bar

enum ValveMode : std::int32_t
{
	Proportional = 0, // one-way PWM that holds its value, for proportional pressure valves
	TwoWay = 1, // PWM in the direction of the error, 0 inside the deadband
	Timed = 2 // full on for a part of 100 ms, then a pause, for on/off air valves
};
enum WorkSource : std::int32_t
{
	Always = 0,
	WorkSwitch = 1,
	RearHitch = 2
};

// Everything is an int32 in the unit of the VT object, so one table can connect them to the screens
struct AnalogConfig
{
	std::int32_t offset_mV = 500; // the signal at 0 bar
	std::int32_t divisor = 160; // 0.1 mV per bar: bar = (mV - offset) / divisor
	std::int32_t fine = 1; // show 0.1 bar steps, otherwise 1 bar
	std::int32_t lowEnabled = 0;
	std::int32_t low = 0; // 0.1 bar
	std::int32_t highEnabled = 0;
	std::int32_t high = 2200; // 0.1 bar
	std::int32_t delay = 20; // 0.1 s
};

struct CircuitConfig
{
	std::int32_t target = 600; // 0.1 bar
	std::int32_t mode = Proportional;
	std::int32_t channel = 9;
	std::int32_t sensor = 0;
	std::int32_t kp = 40;
	std::int32_t ki = 30;
	std::int32_t deadband = 10; // 0.1 bar
	std::int32_t minPwm = 20; // %
	std::int32_t maxPwm = 100; // %
	std::int32_t pulse = 50; // % of 100 ms
	std::int32_t wait = 400; // ms
};

struct GeometryConfig
{
	std::int32_t rows = 6;
	std::int32_t spacing_mm = 750;
	std::int32_t connection = 0; // index of the list on the screen
	std::int32_t x_mm = 1500; // from the connection point back to the tools
	std::int32_t y_mm = 0; // right is positive
	std::int32_t workSource = Always;
};

struct Config
{
	std::uint32_t version = 1; // raise it when the layout changes, old settings are then dropped
	AnalogConfig analog[ANALOGS];
	CircuitConfig circuit[CIRCUITS];
	GeometryConfig geometry;

	Config()
	{
		for (int i = 0; i < CIRCUITS; i++)
		{
			circuit[i].sensor = i;
		}
		circuit[1].channel = 10;
		circuit[2].channel = 1;
		circuit[2].mode = Timed;
		circuit[2].target = 40; // an air cylinder
		circuit[2].deadband = 2;
		analog[2].divisor = 4000; // 0.5-4.5 V, 10 bar
		analog[2].high = 80;
	}
	std::int32_t width_mm() const
	{
		return geometry.rows * geometry.spacing_mm;
	}
};

class Hal
{
public:
	virtual ~Hal() = default;
	virtual std::uint32_t millis() = 0;
	virtual bool readAnalog(int index, float &milliVolts) = 0; // false: no fresh value
	virtual bool readDigital(int index) = 0;
	virtual float readFlowHz(int index) = 0;
	virtual void setOutput(int number, float duty) = 0; // 1..OUTPUTS, -1..1, the sign is the direction
	virtual bool load(Config &config) = 0;
	virtual void save(const Config &config) = 0;
	virtual std::uint32_t unitNumber() = 0; // different on every unit, 21 bits
	virtual std::uint8_t loadAddress() = 0; // the last address on the bus, NO_ADDRESS if there was none
	virtual void saveAddress(std::uint8_t address) = 0;

	static constexpr std::uint8_t NO_ADDRESS = 0xFE;
};
