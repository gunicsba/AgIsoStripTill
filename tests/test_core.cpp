#include "../src/core/control.hpp"
#include "../src/pc/plant.hpp"
#include <cstdio>
#include <cstdlib>

#define CHECK(x) \
	do \
	{ \
		if (!(x)) \
		{ \
			std::printf("FAILED line %d: %s\n", __LINE__, #x); \
			std::exit(1); \
		} \
	} while (0)

struct Bench
{
	Config config;
	SimulatedHal hal;
	Controller controller{ hal, config };
	float speed = 0;
	Bench()
	{
		hal.manualClock = true;
		hal.config = &config;
	}
	void run(int ms)
	{
		for (int t = 0; t < ms; t += 5)
		{
			hal.clock += 5;
			hal.step(0.005f);
			controller.update(speed);
		}
	}
};

int main()
{
	AnalogConfig analog; // 500 mV offset, 16 mV/bar
	CHECK(std::fabs(to_bar(analog, 500)) < 0.01f);
	CHECK(std::fabs(to_bar(analog, 2100) - 100) < 0.01f);

	for (int mode : { Proportional, TwoWay, Timed })
	{
		Bench b;
		b.config.circuit[0].mode = mode;
		b.run(100);
		for (float o : b.hal.outputs)
			CHECK(0 == o); // off after power-up
		b.controller.set_enabled(true);
		b.run(30000);
		std::printf("mode %d: target 60 bar, reached %.1f; air target 4 bar, reached %.2f\n", mode, b.controller.bar[0], b.controller.bar[2]);
		CHECK(std::fabs(b.controller.bar[0] - 60) < (Timed == mode ? 8 : 2));
		CHECK(std::fabs(b.controller.bar[2] - 4) < 0.5f);
		b.config.circuit[0].target = 450; // above the 20 % minimum PWM, which gives 36 bar here
		b.run(30000);
		CHECK(std::fabs(b.controller.bar[0] - 45) < (Timed == mode ? 8 : 2));
		b.controller.set_enabled(false);
		for (float o : b.hal.outputs)
			CHECK(0 == o);
	}
	{ // the + and - buttons
		Config c;
		step_target(c, 0, 1);
		CHECK(610 == c.circuit[0].target); // 1 bar on the 250 bar sensor
		step_target(c, 2, -1);
		CHECK(39 == c.circuit[2].target); // 0.1 bar on the 10 bar sensor
		CHECK(600 == c.circuit[1].target);
		c.circuit[0].target = 5;
		step_target(c, 0, -1);
		CHECK(0 == c.circuit[0].target);
		c.circuit[0].target = MAX_TARGET - 5;
		step_target(c, 0, 1);
		CHECK(MAX_TARGET == c.circuit[0].target);
	}
	{ // timed: 50 % of 100 ms on, 400 ms pause
		CircuitConfig c;
		c.mode = Timed;
		ValveState s;
		int on = 0, first = -1, second = -1;
		bool was = false;
		for (int t = 0; t < 1000; t++)
		{
			const bool is = 0 != run_valve(c, s, 60, 0, t);
			on += is;
			if (is && !was)
				(first < 0 ? first : second) = (first < 0 || second < 0) ? t : second;
			was = is;
		}
		std::printf("timed: %d ms on in 1 s, period %d ms\n", on, second - first);
		CHECK(on >= 100 && on <= 154);
		CHECK(std::abs(second - first - 450) <= 2);
	}
	{ // faults: supply too low only counts while it runs, after the delay
		Bench b;
		b.config.analog[SUPPLY_ANALOG].lowEnabled = 1;
		b.config.analog[SUPPLY_ANALOG].low = 1000;
		b.hal.supply = 50;
		b.run(5000);
		CHECK(Fault::None == b.controller.fault[SUPPLY_ANALOG]);
		b.controller.set_enabled(true);
		b.run(1000);
		CHECK(Fault::None == b.controller.fault[SUPPLY_ANALOG]);
		b.run(1500);
		CHECK(Fault::Low == b.controller.fault[SUPPLY_ANALOG]);
		b.hal.supply = 180;
		b.run(100);
		CHECK(Fault::None == b.controller.fault[SUPPLY_ANALOG]);
		// too high: a proportional output closes
		b.config.analog[0].highEnabled = 1;
		b.config.analog[0].high = 1000;
		b.hal.forced[0] = 500 + 16 * 150;
		b.run(3000);
		CHECK(Fault::High == b.controller.fault[0]);
		CHECK(0 == b.hal.outputs[8]);
		// a lost sensor stops its circuit
		b.hal.forced[0] = -1;
		b.hal.connected[0] = false;
		b.run(3000);
		CHECK(Fault::Sensor == b.controller.fault[0]);
		CHECK(0 == b.hal.outputs[8]);
	}
	{ // test mode
		Bench b;
		b.controller.set_test_output(1, 1);
		b.run(50);
		CHECK(0 == b.hal.outputs[0]);
		CHECK(!b.controller.set_test(true, 5));
		CHECK(b.controller.set_test(true, 0));
		b.controller.set_test_output(1, 0.5f);
		b.run(50);
		CHECK(0.5f == b.hal.outputs[0]);
		b.controller.set_enabled(true);
		CHECK(!b.controller.get_enabled());
		b.speed = 3;
		b.run(50);
		CHECK(!b.controller.get_test() && 0 == b.hal.outputs[0]);
		b.speed = 0;
		CHECK(b.controller.set_test(true, 0));
		b.controller.set_test_output(2, 1);
		b.run(61000);
		CHECK(!b.controller.get_test() && 0 == b.hal.outputs[1]);
	}
	std::puts("all tests passed");
}
