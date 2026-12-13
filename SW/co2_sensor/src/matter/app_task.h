#pragma once

#include "board/board.h"
#include "sensor/sensor_reading.h"

#include <app/clusters/air-quality-server/air-quality-server.h>
#include <app/clusters/concentration-measurement-server/concentration-measurement-server.h>
#include <platform/CHIPDeviceLayer.h>

struct Identify;

class AppTask
{
      public:
	static AppTask &Instance()
	{
		static AppTask instance;
		return instance;
	};

	CHIP_ERROR StartApp();

#if defined(CONFIG_APP_MATTER_CO2)
	/* True while the firmware is reflecting sensor state into CurrentMode; the Mode
	 * Select pre/post attribute callbacks ignore those self-writes. */
	static bool IsCo2ModeReflecting()
	{
		return sCo2ModeReflecting;
	}
#endif

      private:
	CHIP_ERROR Init();

#if defined(CONFIG_APP_MATTER_CO2)
	/* Mirror the sensor's CO2 maintenance state into Mode Select CurrentMode. Runs on
	 * the Matter thread each measurement cycle; writes only on change. */
	void ReflectCo2Mode();
	static bool sCo2ModeReflecting;
#endif

	void UpdateSensorAttributes();

	static void SensorTimerCallback(k_timer *timer);

	k_timer timer;
	sensor_state sensors;
	uint32_t cycle = 0;

#if defined(CONFIG_APP_MATTER_CO2)
	/* CO2 concentration measurement — NumericMeasurement only, no peak/average */
	chip::app::Clusters::ConcentrationMeasurement::Instance<true, false, false, false, false,
								false>
		co2_instance;

#if defined(CONFIG_APP_MATTER_AIR_QUALITY)
	/* All four optional levels, so the rating spans Good to Extremely Poor. */
	chip::app::Clusters::AirQuality::Instance air_quality_instance{
		1, chip::BitMask<chip::app::Clusters::AirQuality::Feature>(
			   chip::app::Clusters::AirQuality::Feature::kFair,
			   chip::app::Clusters::AirQuality::Feature::kModerate,
			   chip::app::Clusters::AirQuality::Feature::kVeryPoor,
			   chip::app::Clusters::AirQuality::Feature::kExtremelyPoor)};
#endif

	AppTask()
		: co2_instance(
			  1, chip::app::Clusters::CarbonDioxideConcentrationMeasurement::Id,
			  chip::app::Clusters::ConcentrationMeasurement::MeasurementMediumEnum::
				  kAir,
			  chip::app::Clusters::ConcentrationMeasurement::MeasurementUnitEnum::kPpm)
	{
	}
#else
	AppTask() = default;
#endif
};
