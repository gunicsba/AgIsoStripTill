// Pressure measurement, valve control and fault detection.
// The three valve modes follow the ideas of AOG_RC (PIDmotor, PIDvalve, TimedCombo); the code is new.
#pragma once
#include "config.hpp"

struct ValveState
{
	float duty = 0;
	float lastError = 0;
	float integral = 0;
	std::uint32_t lastRun = 0;
	std::uint32_t phaseStart = 0;
	bool pausing = false;
	bool running = false;
};

// bar = (mV - offset) / divisor
float to_bar(const AnalogConfig &config, float milliVolts);

// One press of + or - (direction 1 or -1) on the target: 1 bar, or 0.1 bar if the sensor measures 50 bar or less
void step_target(Config &config, int circuit, int direction);

// Returns the output, -1..1. Call it often (every 5-20 ms); pulses are as exact as the calls.
float run_valve(const CircuitConfig &config, ValveState &state, float target_bar, float actual_bar, std::uint32_t now_ms);

enum class Fault : std::uint8_t
{
	None,
	Sensor,
	Low,
	High
};

class FaultDetector
{
public:
	// lowActive: the low limit only makes sense while the pressure is meant to be there
	Fault update(const AnalogConfig &config, bool valid, float bar, bool lowActive, std::uint32_t now_ms);

private:
	Fault pending = Fault::None;
	Fault active = Fault::None;
	std::uint32_t since = 0;
};

class Controller
{
public:
	Controller(Hal &hal, Config &config);
	void update(float speed_kmh); // reads the inputs, runs the valves and writes the outputs

	void set_enabled(bool enable);
	bool get_enabled() const { return enabled; }

	// Test mode drives outputs one by one. It only starts at standstill with the control off.
	bool set_test(bool enable, float speed_kmh);
	bool get_test() const { return test; }
	void set_test_output(int number, float duty);
	float get_test_output(int number) const { return testDuty[number - 1]; }

	void all_off();

	float milliVolts[ANALOGS] = {};
	float bar[ANALOGS] = {};
	bool analogValid[ANALOGS] = {};
	Fault fault[ANALOGS] = {};
	float duty[CIRCUITS] = {};

	static constexpr float STANDSTILL_KMH = 0.5f;
	static constexpr std::uint32_t TEST_TIMEOUT_MS = 60000;

private:
	Hal &hal;
	Config &config;
	ValveState valves[CIRCUITS];
	FaultDetector detectors[ANALOGS];
	float testDuty[OUTPUTS] = {};
	std::uint32_t testStart = 0;
	bool enabled = false; // always off after power-up
	bool test = false;
};
