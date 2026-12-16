/* SCD43 CO2 sensor on the Zephyr scd4x driver (periodic measurement, low-power mode). */

#include "scd4x_co2.h"
#include "scd4x_model.h"

#include <zephyr/device.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/crc.h>
#include <zephyr/sys/util.h>

/* The header lacks C++ linkage. */
extern "C" {
#include <zephyr/drivers/sensor/scd4x.h>
}

#include <zephyr/logging/log.h>
LOG_MODULE_DECLARE(sensor_reading, LOG_LEVEL_INF);

static const struct device *const scd4x_dev = DEVICE_DT_GET(DT_NODELABEL(scd4x));
static const struct i2c_dt_spec scd4x_i2c = I2C_DT_SPEC_GET(DT_NODELABEL(scd4x));

/* Low-power periodic mode makes a sample every 30 s and the loop's cadence drifts against it, so
 * a cycle can land before the next sample: repeat the last one until it is three periods old,
 * then report none and restart the sensor, which has stopped. */
#define SAMPLE_MAX_AGE_MS (3 * 30 * MSEC_PER_SEC)
static uint16_t last_ppm;      /* 0: none since boot or the last restart */
static int64_t last_sample_ms; /* the last sample, boot or restart, whichever is latest */

/* ctl is owned by the measurement loop; ctl_state mirrors ctl.state for other threads.
 * scd4x_request is the hand-off from the maintenance requester. */
static struct scd4x_ctl ctl;
static atomic_t ctl_state = ATOMIC_INIT(CO2_STATE_MEASURE);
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
	} else if (atomic_get(&ctl_state) != CO2_STATE_MEASURE) {
		/* scd4x_next_step() would drop it. */
		LOG_WRN("SCD4x maintenance in progress, ignoring request");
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
	return (enum co2_state)atomic_get(&ctl_state);
}

/* The driver's fetch succeeds and keeps its old sample when none is ready, so ask the sensor
 * first (datasheet: get_data_ready_status 0xE4B8, 1 ms, low 11 bits nonzero when ready). */
static int data_ready(bool *ready)
{
	static const uint8_t cmd[] = {0xE4, 0xB8};
	uint8_t rx[3];
	int err = i2c_write_dt(&scd4x_i2c, cmd, sizeof(cmd));

	if (err == 0) {
		k_msleep(1);
		err = i2c_read_dt(&scd4x_i2c, rx, sizeof(rx));
	}
	if (err == 0 && crc8(rx, 2, 0x31, 0xFF, false) != rx[2]) {
		err = -EIO;
	}
	*ready = err == 0 && (sys_get_be16(rx) & 0x07FF) != 0;
	return err;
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

	bool ready;
	const int ready_err = data_ready(&ready);
	int err = ready_err;

	if (err == 0 && ready) {
		err = sensor_sample_fetch(scd4x_dev);
		if (err == 0) {
			err = sensor_channel_get(scd4x_dev, SENSOR_CHAN_CO2, &val);
		}
	}
	if (err) {
		/* Treat a failed read like a missing sample: the last one still holds. */
		LOG_WRN("SCD4x read: %d", err);
		ready = false;
	}
	if (ready && val.val1 != 0) {
		last_ppm = (uint16_t)val.val1;
		last_sample_ms = k_uptime_get();
		LOG_INF("SCD4x: CO2=%u ppm", last_ppm);
	}
	if (k_uptime_get() - last_sample_ms > SAMPLE_MAX_AGE_MS) {
		/* A sensor that answers but never has a sample was reset on its own (a supply
		 * dip) and sits idle; only the driver's init started it measuring. */
		if (ready_err == 0) {
			LOG_WRN("SCD4x: no sample in %d s, restarting", SAMPLE_MAX_AGE_MS / 1000);
			ctl.restart_owed = true;
		}
		return;
	}
	if (last_ppm == 0) {
		return;
	}

	state.co2.co2_ppm = last_ppm;
	state.co2.valid = true;
}

void scd4x_co2_read(sensor_state &state)
{
	if (!present) {
		return;
	}

	const uint32_t request = (uint32_t)atomic_get(&scd4x_request);
	const enum scd4x_step step = scd4x_next_step(
		&ctl, request, DIV_ROUND_UP(180, CONFIG_APP_MEASUREMENT_INTERVAL_SEC));
	/* Mirror first, then clear: another thread never sees an accepted request vanish. */
	atomic_set(&ctl_state, ctl.state);
	if (request != SCD4X_REQ_NONE) {
		atomic_clear(&scd4x_request);
	}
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

	/* Never report a sample from before a restart, FRC or factory reset. */
	last_ppm = 0;
	last_sample_ms = k_uptime_get();
	scd4x_step_done(&ctl, step, err);
	atomic_set(&ctl_state, ctl.state);
}
