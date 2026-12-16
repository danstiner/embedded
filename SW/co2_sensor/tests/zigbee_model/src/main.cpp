/* Unit tests for the Zigbee attribute encodings of a sensor_state (src/zigbee/zb_model.h). */

#include <zephyr/ztest.h>

#include <math.h>

#include "zb_model.h"

static sensor_state valid_state()
{
	sensor_state s = {};

	s.sht4x = {2150, 4825, true};
	s.bme688 = {1013, 101325, true};
	s.co2 = {820, true, false};
	return s;
}

ZTEST_SUITE(zigbee_model, NULL, NULL, NULL, NULL, NULL);

ZTEST(zigbee_model, test_valid_passthrough)
{
	const zb_measurements m = zb_encode(valid_state());

	zassert_equal(m.temperature, 2150);
	zassert_equal(m.humidity, 4825);
	zassert_equal(m.pressure, 1013);
}

ZTEST(zigbee_model, test_negative_temperature)
{
	sensor_state s = valid_state();

	s.sht4x.temperature_cC = -1250;
	zassert_equal(zb_encode(s).temperature, -1250);
}

ZTEST(zigbee_model, test_co2_is_a_fraction)
{
	zassert_within(zb_encode(valid_state()).co2, 820e-6f, 1e-9f);

	sensor_state s = valid_state();

	s.co2.co2_ppm = 5000;
	zassert_within(zb_encode(s).co2, 5000e-6f, 1e-9f);
	s.co2.co2_ppm = 0;
	zassert_equal(zb_encode(s).co2, 0.0f);
}

ZTEST(zigbee_model, test_invalid_is_unknown)
{
	sensor_state s = valid_state();

	s.sht4x.valid = false;
	s.bme688.valid = false;
	s.co2.valid = false;

	const zb_measurements m = zb_encode(s);

	zassert_equal(m.temperature, (int16_t)0x8000);
	zassert_equal(m.humidity, 0xFFFF);
	zassert_equal(m.pressure, (int16_t)0x8000);
	zassert_true(isnan(m.co2));
}

ZTEST(zigbee_model, test_sensors_are_independent)
{
	sensor_state s = valid_state();

	s.co2.valid = false;
	zassert_equal(zb_encode(s).temperature, 2150);
	zassert_equal(zb_encode(s).pressure, 1013);
	zassert_true(isnan(zb_encode(s).co2));

	s = valid_state();
	s.sht4x.valid = false;
	zassert_equal(zb_encode(s).pressure, 1013);
	zassert_within(zb_encode(s).co2, 820e-6f, 1e-9f);
}
