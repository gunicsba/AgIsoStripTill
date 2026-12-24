#include "control.hpp"

#include <algorithm>
#include <cmath>

namespace
{
	constexpr std::uint32_t CONTROL_PERIOD_MS = 50;
	constexpr std::uint32_t TIMED_WINDOW_MS = 100;
	constexpr float NEAR_TARGET = 0.3f; // the integral only builds up this close to the target

	float clamp(float value, float low, float high)
	{
		return std::max(low, std::min(value, high));
	}
}

float to_bar(const AnalogConfig &config, float milliVolts)
{
	const float divisor = std::max<std::int32_t>(1, config.divisor) / 10.0f;
	return (milliVolts - config.offset_mV) / divisor;
}

void step_target(Config &config, int circuit, int direction)
{
	constexpr float SIGNAL_SPAN_MV = 4000; // 0.5-4.5 V
	auto &settings = config.circuit[circuit];
	const auto &analog = config.analog[static_cast<int>(clamp(settings.sensor, 0, ANALOGS - 1))];
	const float range = SIGNAL_SPAN_MV * 10 / std::max<std::int32_t>(1, analog.divisor); // bar
	const std::int32_t step = (range > 50) ? 10 : 1;
	settings.target = std::max<std::int32_t>(0, std::min(settings.target + direction * step, MAX_TARGET));
}

float run_valve(const CircuitConfig &config, ValveState &state, float target, float actual, std::uint32_t now)
{
	const float low = clamp(config.minPwm / 100.0f, 0, 1);
	const float high = clamp(config.maxPwm / 100.0f, low, 1);
	const float error = target - actual;
	const bool inside = std::fabs(error) <= config.deadband / 10.0f;
	const float relative = clamp(error / std::max(target, 1.0f), -1, 1);

	if (!state.running)
	{
		state = ValveState();
		state.running = true;
		state.lastRun = now - CONTROL_PERIOD_MS;
		state.phaseStart = now;
		state.lastError = relative;
	}

	if (Timed == config.mode)
	{
		const std::uint32_t pulse = TIMED_WINDOW_MS * static_cast<std::uint32_t>(clamp(config.pulse, 0, 100)) / 100;
		const std::uint32_t elapsed = now - state.phaseStart;
		if (state.pausing)
		{
			if (elapsed < static_cast<std::uint32_t>(std::max<std::int32_t>(0, config.wait)))
			{
				return state.duty = 0;
			}
			state.pausing = false;
			state.phaseStart = now;
		}
		else if (elapsed >= pulse && 0 != state.duty)
		{
			state.pausing = true;
			state.phaseStart = now;
			return state.duty = 0;
		}
		if (inside || 0 == pulse)
		{
			state.phaseStart = now; // ready to start a full pulse
			return state.duty = 0;
		}
		return state.duty = (error > 0) ? high : -high;
	}

	if (now - state.lastRun < CONTROL_PERIOD_MS)
	{
		return state.duty;
	}
	state.lastRun = now;

	if (Proportional == config.mode)
	{
		if (target <= 0)
		{
			state.integral = 0;
			return state.duty = 0;
		}
		if (!inside)
		{
			// PI in velocity form: the output keeps its value once the pressure is right
			state.integral += config.kp / 100.0f * (relative - state.lastError) + config.ki / 100.0f * 0.2f * relative;
			state.integral = clamp(state.integral, 0, 1);
		}
		state.lastError = relative;
		return state.duty = low + (high - low) * state.integral;
	}

	// TwoWay: the PWM is the speed of the change, so it is 0 when the pressure is right
	if (inside)
	{
		state.integral = 0;
		return state.duty = 0;
	}
	if (relative * state.integral < 0)
	{
		state.integral = 0; // it went past the target
	}
	if (std::fabs(relative) < NEAR_TARGET)
	{
		state.integral = clamp(state.integral + config.ki / 100.0f * 0.1f * relative, -1, 1);
	}
	const float drive = clamp(config.kp / 100.0f * 2.0f * relative + state.integral, -1, 1);
	return state.duty = std::copysign(low + (high - low) * std::fabs(drive), drive);
}

Fault FaultDetector::update(const AnalogConfig &config, bool valid, float bar, bool lowActive, std::uint32_t now)
{
	Fault seen = Fault::None;
	if (!valid)
	{
		seen = (config.lowEnabled || config.highEnabled || lowActive) ? Fault::Sensor : Fault::None;
	}
	else if (config.highEnabled && bar > config.high / 10.0f)
	{
		seen = Fault::High;
	}
	else if (config.lowEnabled && lowActive && bar < config.low / 10.0f)
	{
		seen = Fault::Low;
	}
	if (seen != pending)
	{
		pending = seen;
		since = now;
	}
	if (Fault::None == seen || now - since >= static_cast<std::uint32_t>(std::max<std::int32_t>(0, config.delay)) * 100)
	{
		active = seen;
	}
	return active;
}

Controller::Controller(Hal &halToUse, Config &configToUse) :
  hal(halToUse), config(configToUse)
{
}

void Controller::set_enabled(bool enable)
{
	if (enable && test)
	{
		return;
	}
	enabled = enable;
	if (!enable)
	{
		all_off();
	}
}

bool Controller::set_test(bool enable, float speed)
{
	if (enable && (enabled || speed >= STANDSTILL_KMH))
	{
		return false;
	}
	std::fill(testDuty, testDuty + OUTPUTS, 0.0f);
	test = enable;
	testStart = hal.millis();
	all_off();
	return true;
}

void Controller::set_test_output(int number, float value)
{
	if (test && number >= 1 && number <= OUTPUTS)
	{
		testDuty[number - 1] = clamp(value, -1, 1);
		testStart = hal.millis();
	}
}

void Controller::all_off()
{
	for (int i = 1; i <= OUTPUTS; i++)
	{
		hal.setOutput(i, 0);
	}
	for (int i = 0; i < CIRCUITS; i++)
	{
		valves[i].running = false;
		duty[i] = 0;
	}
}

void Controller::update(float speed)
{
	const std::uint32_t now = hal.millis();
	for (int i = 0; i < ANALOGS; i++)
	{
		analogValid[i] = hal.readAnalog(i, milliVolts[i]);
		bar[i] = analogValid[i] ? to_bar(config.analog[i], milliVolts[i]) : 0;
		bool used = (SUPPLY_ANALOG == i);
		for (const auto &circuit : config.circuit)
		{
			used |= (circuit.sensor == i && circuit.target > 0);
		}
		fault[i] = detectors[i].update(config.analog[i], analogValid[i], bar[i], enabled && used, now);
	}

	if (test)
	{
		if (speed >= STANDSTILL_KMH || now - testStart >= TEST_TIMEOUT_MS)
		{
			set_test(false, speed);
			return;
		}
		for (int i = 0; i < OUTPUTS; i++)
		{
			hal.setOutput(i + 1, testDuty[i]);
		}
		return;
	}
	if (!enabled)
	{
		return; // the outputs were switched off when the control was
	}
	float wanted[OUTPUTS] = {};
	for (int i = 0; i < CIRCUITS; i++)
	{
		const auto &circuit = config.circuit[i];
		const int sensor = static_cast<int>(clamp(circuit.sensor, 0, ANALOGS - 1));
		if (!analogValid[sensor])
		{
			valves[i].running = false;
			duty[i] = 0; // never control without a measurement
		}
		else if (Fault::High == fault[sensor])
		{
			valves[i].running = false;
			duty[i] = (Proportional == circuit.mode) ? 0.0f : -clamp(circuit.maxPwm / 100.0f, 0, 1); // let the pressure out
		}
		else
		{
			duty[i] = run_valve(circuit, valves[i], circuit.target / 10.0f, bar[sensor], now);
		}
		if (circuit.channel >= 1 && circuit.channel <= OUTPUTS && 0 == wanted[circuit.channel - 1])
		{
			wanted[circuit.channel - 1] = duty[i];
		}
	}
	for (int i = 0; i < OUTPUTS; i++)
	{
		hal.setOutput(i + 1, wanted[i]);
	}
}
