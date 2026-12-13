#include "app_task.h"

#include "app/matter_init.h"
#include "app/task_executor.h"
#include "board/board.h"
#include "clusters/identify.h"
#include "lib/core/CHIPError.h"

#include <app-common/zap-generated/attributes/Accessors.h>
#include <app/data-model/Nullable.h>
#include <app/server/AppDelegate.h>
#if defined(CONFIG_APP_MATTER_CO2)
#include "co2_mode_manager.h"
#if defined(CONFIG_STCC4_ENABLE)
#include "sensor_faults.h"
#endif
#endif

#include <zephyr/logging/log.h>

LOG_MODULE_DECLARE(app, CONFIG_CHIP_APP_LOG_LEVEL);

using namespace ::chip;
using namespace ::chip::app;
using namespace ::chip::app::DataModel;
using namespace ::chip::DeviceLayer;

namespace
{
constexpr chip::EndpointId kSensorEndpointId = 1;

#if defined(CONFIG_APP_MATTER_AIR_QUALITY)
/* CO2 alone sets the rating. Good to Moderate are EN 16798-1:2019 Annex B categories I-III
 * (550/800/1350 ppm above outdoor air, taken as the recalibration target); Poor ends at the
 * German Environment Agency's 2000 ppm "unacceptable" guide value and Very Poor at the
 * 5000 ppm 8-hour occupational limit (OSHA PEL). */
Clusters::AirQuality::AirQualityEnum Co2AirQuality(uint16_t ppm)
{
	using Clusters::AirQuality::AirQualityEnum;
	constexpr uint16_t outdoor = CONFIG_APP_CO2_RECAL_TARGET_PPM;
	static_assert(outdoor + 1350 < 2000, "Moderate must end below Poor's absolute limit");

	if (ppm <= outdoor + 550) {
		return AirQualityEnum::kGood;
	}
	if (ppm <= outdoor + 800) {
		return AirQualityEnum::kFair;
	}
	if (ppm <= outdoor + 1350) {
		return AirQualityEnum::kModerate;
	}
	if (ppm <= 2000) {
		return AirQualityEnum::kPoor;
	}
	if (ppm <= 5000) {
		return AirQualityEnum::kVeryPoor;
	}
	return AirQualityEnum::kExtremelyPoor;
}
#endif

/* Pairing-mode LED: pulse while a commissioning window is open, off otherwise.
 * The board library default instead holds the LED solid on once provisioned,
 * which would drain the battery. Low duty cycle to limit draw during the
 * (up to 15 minute) window. */
constexpr uint32_t kPairingLedOnMs = 100;
constexpr uint32_t kPairingLedOffMs = 900;

bool commissioning_window_open;

void UpdateStatusLed()
{
	auto &led = Nrf::GetBoard().GetLED(Nrf::DeviceLeds::LED1);
	if (commissioning_window_open) {
		led.Blink(kPairingLedOnMs, kPairingLedOffMs);
	} else {
		led.Set(false);
	}
}

/* Callbacks run on the Matter thread; the LED state is owned by the app task
 * thread (the board library also calls UpdateStatusLed there), so hop over. */
class WindowLedDelegate : public AppDelegate
{
	void OnCommissioningWindowOpened() override
	{
		Nrf::PostTask([] {
			commissioning_window_open = true;
			UpdateStatusLed();
		});
	}

	void OnCommissioningWindowClosed() override
	{
		Nrf::PostTask([] {
			commissioning_window_open = false;
			UpdateStatusLed();
		});
	}
} window_led_delegate;

/* The stock delegate blinks LED2, which these boards lack. Blink LED1 instead and hand it
 * back to the pairing pulse when identify ends. */
class Led1IdentifyDelegate : public Nrf::Matter::IdentifyDelegateImplNrf
{
      public:
	Led1IdentifyDelegate()
		: IdentifyDelegateImplNrf(false, [] { Nrf::PostTask([] { UpdateStatusLed(); }); })
	{
	}

	void OnIdentifyStart(Clusters::IdentifyCluster &) override
	{
		Nrf::PostTask([] {
			Nrf::GetBoard()
				.GetLED(Nrf::DeviceLeds::LED1)
				.Blink(Nrf::LedConsts::kIdentifyBlinkRate_ms);
		});
	}
} identify_delegate;

DefaultTimerDelegate identify_timer;
Nrf::Matter::IdentifyCluster identify_cluster(kSensorEndpointId, identify_delegate, identify_timer);
} /* namespace */

#if defined(CONFIG_APP_MATTER_CO2)
bool AppTask::sCo2ModeReflecting;

void AppTask::ReflectCo2Mode()
{
	/* co2_state values are 1:1 with the Mode Select modes (Measure/Recalibrate/Factory
	 * Reset = 0/1/2), so the state maps straight onto CurrentMode. */
	uint8_t want = static_cast<uint8_t>(sensor_co2_state());
	uint8_t current = Co2Cal::kModeNormal;
	Clusters::ModeSelect::Attributes::CurrentMode::Get(kSensorEndpointId, &current);
	if (current == want) {
		return;
	}
	sCo2ModeReflecting = true;
	Clusters::ModeSelect::Attributes::CurrentMode::Set(kSensorEndpointId, want);
	sCo2ModeReflecting = false;
}
#endif /* CONFIG_APP_MATTER_CO2 */

void AppTask::SensorTimerCallback(k_timer *timer)
{
	if (!timer) {
		return;
	}

	/* Attribute writes must run on the Matter thread; the singleton is reached via
	 * Instance(), so no per-timer context is needed. */
	DeviceLayer::PlatformMgr().ScheduleWork(
		[](intptr_t) { AppTask::Instance().UpdateSensorAttributes(); }, 0);
}

void AppTask::UpdateSensorAttributes()
{
	sensor_read_cycle(sensors, cycle++);

	/* Invalid readings are written as null so the controller sees "unknown"
	 * rather than a frozen last value. Unchanged writes (including repeated
	 * nulls) are deduped by the SDK and generate no reports. */
	if (sensors.sht4x.valid) {
		Clusters::TemperatureMeasurement::Attributes::MeasuredValue::Set(
			kSensorEndpointId, sensors.sht4x.temperature_cC);
		Clusters::RelativeHumidityMeasurement::Attributes::MeasuredValue::Set(
			kSensorEndpointId, sensors.sht4x.humidity_cPct);
	} else {
		Clusters::TemperatureMeasurement::Attributes::MeasuredValue::SetNull(
			kSensorEndpointId);
		Clusters::RelativeHumidityMeasurement::Attributes::MeasuredValue::SetNull(
			kSensorEndpointId);
	}

#if defined(CONFIG_APP_MATTER_PRESSURE)
	if (sensors.bme688.valid) {
		Clusters::PressureMeasurement::Attributes::MeasuredValue::Set(
			kSensorEndpointId, sensors.bme688.pressure_hPa);
	} else {
		Clusters::PressureMeasurement::Attributes::MeasuredValue::SetNull(
			kSensorEndpointId);
	}
#endif

#if defined(CONFIG_APP_MATTER_CO2)
	if (sensors.co2.valid) {
		co2_instance.SetMeasuredValue(
			DataModel::MakeNullable(static_cast<float>(sensors.co2.co2_ppm)));
	} else {
		co2_instance.SetMeasuredValue(DataModel::NullNullable);
	}
	ReflectCo2Mode();
#if defined(CONFIG_STCC4_ENABLE)
	SensorFaults::Set(sensors.co2.self_test_failed);
#endif
#endif

#if defined(CONFIG_APP_MATTER_AIR_QUALITY)
	/* UpdateAirQuality() reports even an unchanged value, so write only on change. */
	auto air_quality = sensors.co2.valid ? Co2AirQuality(sensors.co2.co2_ppm)
					     : Clusters::AirQuality::AirQualityEnum::kUnknown;
	if (air_quality != air_quality_instance.GetAirQuality()) {
		air_quality_instance.UpdateAirQuality(air_quality);
	}
#endif

#if !defined(CONFIG_APP_USB_POWERED)
	/* Battery (Power Source on endpoint 0), absent on USB-powered boards.
	 * battery_health (OK/LOW/CRITICAL = 0/1/2) maps 1:1 onto BatChargeLevelEnum;
	 * the coarse health is the right fit for the flat CR2 curve. */
	if (sensors.battery_voltage.valid) {
		Clusters::PowerSource::Attributes::BatVoltage::Set(
			0, static_cast<uint32_t>(sensors.battery_voltage.millivolts));
	} else {
		Clusters::PowerSource::Attributes::BatVoltage::SetNull(0);
	}
	if (sensors.battery_soc.valid) {
		Clusters::PowerSource::Attributes::BatChargeLevel::Set(
			0, static_cast<Clusters::PowerSource::BatChargeLevelEnum>(
				   sensors.battery_soc.health));
		/* BatPercentRemaining is in half-percent units (0-200). */
		uint8_t pct = sensors.battery_soc.percent > 100 ? 100 : sensors.battery_soc.percent;
		Clusters::PowerSource::Attributes::BatPercentRemaining::Set(
			0, DataModel::MakeNullable(static_cast<uint8_t>(pct * 2)));
	} else {
		/* BatChargeLevel is non-nullable per spec, so it keeps its last value. */
		Clusters::PowerSource::Attributes::BatPercentRemaining::SetNull(0);
	}
#endif
}

CHIP_ERROR AppTask::Init()
{
	/* Initialize Matter stack */
	Nrf::Matter::InitData initData{};
	/* Drives the pairing-mode LED; registered via the server init params so it
	 * also sees the autostart commissioning window opened during Server::Init(). */
	initData.mServerInitParams->appDelegate = &window_led_delegate;
#if defined(CONFIG_STCC4_ENABLE)
	SensorFaults::Init();
#endif
#if defined(CONFIG_APP_MATTER_CO2)
	/* The CO2 instance's Init() checks the ember endpoint table, which is only
	 * populated by Server::Init() on the Matter thread; defer it to the
	 * post-server-init callback (same pattern as the NCS thermostat sample). */
	initData.mPostServerInitClbk = [] {
		auto &co2 = Instance().co2_instance;
		ReturnLogErrorOnFailure(co2.Init());
		co2.SetMinMeasuredValue(MakeNullable(0.0f));
		co2.SetMaxMeasuredValue(MakeNullable(40000.0f));
#if defined(CONFIG_APP_MATTER_AIR_QUALITY)
		ReturnLogErrorOnFailure(Instance().air_quality_instance.Init());
#endif
		/* The Mode Select cluster serves SupportedModes via an
		 * AttributeAccessInterface, so it needs a registered manager or HA
		 * shows an empty dropdown and ChangeToMode fails. */
		Clusters::ModeSelect::setSupportedModesManager(Co2Cal::GetModeManager());
		Co2Cal::ApplyDescription();
		return CHIP_NO_ERROR;
	};
#endif
	ReturnErrorOnFailure(Nrf::Matter::PrepareServer(initData));

	if (!Nrf::GetBoard().Init(nullptr, UpdateStatusLed)) {
		LOG_ERR("User interface initialization failed.");
		return CHIP_ERROR_INCORRECT_STATE;
	}

	ReturnErrorOnFailure(
		Nrf::Matter::RegisterEventHandler(Nrf::Board::DefaultMatterEventHandler, 0));
	ReturnErrorOnFailure(identify_cluster.Init());

	/* Initialize sensors */
	sensor_init(sensors);
	sensor_fuel_gauge_init(sensors);

	return Nrf::Matter::StartServer();
}

CHIP_ERROR AppTask::StartApp()
{
	ReturnErrorOnFailure(Init());

	uint32_t intervalMs = CONFIG_APP_MEASUREMENT_INTERVAL_SEC * 1000;
	k_timer_init(&timer, AppTask::SensorTimerCallback, nullptr);
	k_timer_start(&timer, K_MSEC(intervalMs), K_MSEC(intervalMs));

	while (true) {
		Nrf::DispatchNextTask();
	}

	return CHIP_NO_ERROR;
}
