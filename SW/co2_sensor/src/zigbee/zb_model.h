#pragma once

#include "sensor_reading.h"

#include <stdint.h>

/* ZCL attribute encodings of a sensor_state; invalid readings become each cluster's "unknown". */
struct zb_measurements {
	int16_t temperature; /* 0x0402: 0.01 deg C */
	uint16_t humidity;   /* 0x0405: 0.01 % */
	int16_t pressure;    /* 0x0403: 0.1 kPa = 1 hPa */
	float co2;           /* 0x040D: fraction of one, not ppm */
};

constexpr int16_t ZB_TEMPERATURE_UNKNOWN = INT16_MIN;
constexpr uint16_t ZB_HUMIDITY_UNKNOWN = UINT16_MAX;
constexpr int16_t ZB_PRESSURE_UNKNOWN = INT16_MIN;

inline zb_measurements zb_encode(const sensor_state &s)
{
	return {
		s.sht4x.valid ? s.sht4x.temperature_cC : ZB_TEMPERATURE_UNKNOWN,
		s.sht4x.valid ? s.sht4x.humidity_cPct : ZB_HUMIDITY_UNKNOWN,
		s.bme688.valid ? s.bme688.pressure_hPa : ZB_PRESSURE_UNKNOWN,
		s.co2.valid ? (float)s.co2.co2_ppm * 1e-6f : __builtin_nanf(""),
	};
}
