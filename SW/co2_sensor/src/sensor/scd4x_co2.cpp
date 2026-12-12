/* SCD43 CO2 sensor on the Zephyr scd4x driver (periodic measurement, low-power mode). */

#include "scd4x_co2.h"
#include "scd4x_model.h"

#include <zephyr/device.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/util.h>

/* The header lacks C++ linkage. */
extern "C" {
#include <zephyr/drivers/sensor/scd4x.h>
}

#include <zephyr/logging/log.h>
LOG_MODULE_DECLARE(sensor_reading, LOG_LEVEL_INF);

static const struct device *const scd4x_dev = DEVICE_DT_GET(DT_NODELABEL(scd4x));

/* Owned by the measurement loop. scd4x_request is the hand-off from Mode Select; both run on the
 * CHIP thread today, the atomic keeps it safe if that changes. */
static struct scd4x_ctl ctl;
static atomic_t scd4x_request = ATOMIC_INIT(SCD4X_REQ_NONE);
static bool present;

void scd4x_co2_init(sensor_state &state)
{
	present = device_is_ready(scd4x_dev);
	state.have_co2 = present;
	if (!present) {
		LOG_WRN("SCD4x not ready");
	}
}

static void submit_request(uint32_t request)
{
	if (!present) {
		LOG_WRN("SCD4x absent, ignoring request");
	} else if (!atomic_cas(&scd4x_request, SCD4X_REQ_NONE, (atomic_val_t)request)) {
		LOG_WRN("SCD4x request already pending, ignoring");
	}
}

void scd4x_co2_request_recal(uint16_t target_ppm)
{
	submit_request(target_ppm);
}

void scd4x_co2_request_factory_reset(void)
{
	submit_request(SCD4X_REQ_FACTORY_RESET);
}

enum co2_state scd4x_co2_state(void)
{
	const uint32_t request = (uint32_t)atomic_get(&scd4x_request);

	if (request == SCD4X_REQ_FACTORY_RESET) {
		return CO2_STATE_FACTORY_RESET;
	}
	if (request != SCD4X_REQ_NONE) {
		return CO2_STATE_RECALIBRATE;
	}
	return ctl.state;
}

static void measure(sensor_state &state)
{
	struct sensor_value val;

	if (state.bme688.valid && scd4x_pressure_ok(state.bme688.pressure_hPa)) {
		val = {state.bme688.pressure_hPa, 0};
		const int err = sensor_attr_set(
			scd4x_dev, SENSOR_CHAN_ALL,
			(enum sensor_attribute)SENSOR_ATTR_SCD4X_AMBIENT_PRESSURE, &val);
		if (err) {
			LOG_WRN("SCD4x pressure set: %d", err);
		}
	}

	int err = sensor_sample_fetch(scd4x_dev);
	if (err == 0) {
		err = sensor_channel_get(scd4x_dev, SENSOR_CHAN_CO2, &val);
	}
	if (err) {
		LOG_WRN("SCD4x read: %d", err);
		return;
	}
	if (val.val1 == 0) {
		LOG_INF("SCD4x: no sample yet");
		return;
	}

	state.co2.co2_ppm = (uint16_t)val.val1;
	state.co2.valid = true;
	LOG_INF("SCD4x: CO2=%u ppm", state.co2.co2_ppm);
}

void scd4x_co2_read(sensor_state &state)
{
	if (!present) {
		return;
	}

	const uint32_t request = (uint32_t)atomic_set(&scd4x_request, SCD4X_REQ_NONE);
	const enum scd4x_step step = scd4x_next_step(
		&ctl, request, DIV_ROUND_UP(180, CONFIG_APP_MEASUREMENT_INTERVAL_SEC));
	int err = 0;

	state.co2.valid = false;

	switch (step) {
	case SCD4X_STEP_MEASURE:
		measure(state);
		return;

	case SCD4X_STEP_SKIP:
		return;

	case SCD4X_STEP_RESTART: {
		struct sensor_value val;

		/* Read only for the driver's side effect: attr_get stops and restarts periodic
		 * measurement (left idle on failure). */
		err = sensor_attr_get(
			scd4x_dev, SENSOR_CHAN_ALL,
			(enum sensor_attribute)SENSOR_ATTR_SCD4X_AUTOMATIC_CALIB_ENABLE, &val);
		LOG_INF("SCD4x restart: %d", err);
		break;
	}

	case SCD4X_STEP_FRC: {
		uint16_t correction = 0;

		err = scd4x_forced_recalibration(scd4x_dev, ctl.recal_target_ppm, &correction);
		/* The driver returns the correction already offset (datasheet: word - 0x8000). */
		LOG_INF("SCD4x FRC: target=%u err=%d corr=%d ppm", ctl.recal_target_ppm, err,
			(int16_t)correction);
		break;
	}

	case SCD4X_STEP_FACTORY_RESET:
		err = scd4x_factory_reset(scd4x_dev);
		LOG_INF("SCD4x factory reset: %d", err);
		break;
	}

	scd4x_step_done(&ctl, step, err);
}
