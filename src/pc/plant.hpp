// A simple machine for the PC: cylinders whose pressure follows the outputs.
#pragma once
#include "../core/config.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cmath>

class SimulatedHal : public Hal
{
public:
	std::uint32_t millis() override
	{
		using namespace std::chrono;
		return manualClock ? clock : static_cast<std::uint32_t>(duration_cast<milliseconds>(steady_clock::now() - start).count());
	}
	void step(float seconds)
	{
		for (int i = 0; i < CIRCUITS; i++)
		{
			const auto &circuit = config->circuit[i];
			const float drive = outputs[std::max(1, std::min<int>(circuit.channel, OUTPUTS)) - 1];
			const float top = (2 == i) ? std::min(supply, 8.0f) : supply;
			if (Proportional == circuit.mode)
			{
				pressure[i] += (std::max(drive, 0.0f) * top - pressure[i]) * std::min(1.0f, seconds / 0.3f);
			}
			else
			{
				pressure[i] += drive * top * 0.8f * seconds;
			}
			pressure[i] = std::max(0.0f, std::min(pressure[i], top));
		}
	}
	bool readAnalog(int index, float &milliVolts) override
	{
		if (nullptr == config)
		{
			return false;
		}
		if (forced[index] >= 0)
		{
			milliVolts = static_cast<float>(forced[index]);
			return true;
		}
		float value = (SUPPLY_ANALOG == index) ? supply : 0.0f;
		for (int i = 0; i < CIRCUITS; i++)
		{
			if (config->circuit[i].sensor == index)
			{
				value = pressure[i];
			}
		}
		// The sensors themselves: 0.5-4.5 V, 250 bar, and 10 bar for the air on AIN2. The settings must match them.
		milliVolts = 500.0f + value * ((2 == index) ? 400.0f : 16.0f);
		return connected[index];
	}
	bool readDigital(int index) override { return digital[index]; }
	float readFlowHz(int index) override { return flow[index]; }
	void setOutput(int number, float duty) override { outputs[number - 1] = duty; }
	bool load(Config &target) override
	{
		if (nullptr == fileName)
		{
			return false;
		}
		Config read;
		std::FILE *file = std::fopen(fileName, "rb");
		const bool ok = file && 1 == std::fread(&read, sizeof(read), 1, file) && read.version == target.version;
		if (file)
		{
			std::fclose(file);
		}
		if (ok)
		{
			target = read;
		}
		return ok;
	}
	void save(const Config &source) override
	{
		if (std::FILE *file = fileName ? std::fopen(fileName, "wb") : nullptr)
		{
			std::fwrite(&source, sizeof(source), 1, file);
			std::fclose(file);
		}
	}

	std::uint32_t unitNumber() override { return 75; }
	std::uint8_t loadAddress() override { return address; }
	void saveAddress(std::uint8_t value) override { address = value; } // only until the program ends

	const Config *config = nullptr;
	const char *fileName = nullptr;
	float outputs[OUTPUTS] = {};
	float pressure[CIRCUITS] = {};
	float supply = 180;
	float flow[FLOWS] = {};
	int forced[ANALOGS] = { -1, -1, -1, -1 };
	bool connected[ANALOGS] = { true, true, true, true };
	bool digital[DIGITALS] = {};
	std::uint8_t address = NO_ADDRESS;
	bool manualClock = false;
	std::uint32_t clock = 0;

private:
	std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
};
