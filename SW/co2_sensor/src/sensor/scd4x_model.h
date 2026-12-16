#pragma once

/*
 * Pure (I2C-free) state machine for SCD43 maintenance, so the sequencing can be
 * unit-tested on the host. See tests/scd4x/ and scd4x_co2_read().
 *
 * FRC, factory reset and attribute reads stop periodic measurement and restart it themselves
 * on success; a failure leaves it idle, so a RESTART is owed. After either, skip cycles
 * while the first new sample is produced.
 */

#include <stdbool.h>
#include <stdint.h>

#include "sensor_reading.h"

/* Maintenance request: none, factory reset, or (any other value) a forced
 * recalibration to that target in ppm. */
#define SCD4X_REQ_NONE          0u
#define SCD4X_REQ_FACTORY_RESET UINT32_MAX

/* Cycles with no reading after a restart, while the sensor produces its first sample. */
#define SCD4X_RESTART_SKIP 2

struct scd4x_ctl {
	enum co2_state state;
	uint16_t recal_target_ppm;
	uint8_t recal_wait; /* measure cycles left before FRC */
	uint8_t skip;
	bool restart_owed;
};

enum scd4x_step {
	SCD4X_STEP_MEASURE,
	SCD4X_STEP_SKIP,
	SCD4X_STEP_RESTART,
	SCD4X_STEP_FRC,
	SCD4X_STEP_FACTORY_RESET,
};

/* The caller clears the request after this call, so it is applied or dropped here.
 * The wait before FRC lets the sensor measure in the current environment (datasheet: at
 * least 3 minutes of operation). */
static inline enum scd4x_step scd4x_next_step(struct scd4x_ctl *c, uint32_t request,
					      uint8_t recal_wait_cycles)
{
	if (request != SCD4X_REQ_NONE && c->state == CO2_STATE_MEASURE) {
		if (request == SCD4X_REQ_FACTORY_RESET) {
			c->state = CO2_STATE_FACTORY_RESET;
		} else {
			c->state = CO2_STATE_RECALIBRATE;
			c->recal_target_ppm = (uint16_t)request;
			c->recal_wait = recal_wait_cycles;
		}
	}

	if (c->restart_owed) {
		/* The sensor stopped measuring, so a pending FRC waits the full time again. */
		c->recal_wait = recal_wait_cycles;
		return SCD4X_STEP_RESTART;
	}
	if (c->skip > 0) {
		c->skip--;
		return SCD4X_STEP_SKIP;
	}
	if (c->state == CO2_STATE_FACTORY_RESET) {
		return SCD4X_STEP_FACTORY_RESET;
	}
	if (c->state == CO2_STATE_RECALIBRATE) {
		if (c->recal_wait == 0) {
			return SCD4X_STEP_FRC;
		}
		c->recal_wait--;
	}
	return SCD4X_STEP_MEASURE;
}

static inline void scd4x_step_done(struct scd4x_ctl *c, enum scd4x_step step, int err)
{
	switch (step) {
	case SCD4X_STEP_FRC:
	case SCD4X_STEP_FACTORY_RESET:
		c->state = CO2_STATE_MEASURE;
		if (err == 0) {
			c->skip = SCD4X_RESTART_SKIP;
		} else {
			c->restart_owed = true;
		}
		break;
	case SCD4X_STEP_RESTART:
		if (err == 0) {
			c->restart_owed = false;
			c->skip = SCD4X_RESTART_SKIP;
		} else {
			/* Drop an accepted request the sensor cannot run so a maintenance request
			 * never sticks. */
			c->state = CO2_STATE_MEASURE;
		}
		break;
	default:
		break;
	}
}

/* Datasheet range of the ambient pressure compensation input. */
static inline bool scd4x_pressure_ok(int16_t pressure_hPa)
{
	return pressure_hPa >= 700 && pressure_hPa <= 1200;
}
