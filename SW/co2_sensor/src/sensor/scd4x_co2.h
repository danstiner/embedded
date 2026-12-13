#pragma once

#include "sensor_reading.h"

/** Probe the SCD43; sets state.have_co2. Call once at boot. */
void scd4x_co2_init(sensor_state &state);

/** One CO2 cycle: a measurement or the next maintenance step. */
void scd4x_co2_read(sensor_state &state);

/** Request a forced recalibration to target_ppm. Safe from any thread; refused when the
 *  sensor is absent or a request is pending. */
void scd4x_co2_request_recal(uint16_t target_ppm);

/** Request a factory reset. Same rules as scd4x_co2_request_recal(). */
void scd4x_co2_request_factory_reset(void);

/** Current maintenance state, counting a request the loop has not picked up yet. */
enum co2_state scd4x_co2_state(void);
