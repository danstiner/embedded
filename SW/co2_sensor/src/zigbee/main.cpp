#include "sensor_reading.h"
#include "zb_model.h"

#include <app_version.h>
#include <dk_buttons_and_leds.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/spinlock.h>

// ZBOSS and the add-on headers have no C++ linkage guards.
extern "C" {
#include <zb_nrf_platform.h>
#include <zboss_api.h>
#include <zboss_api_addons.h>
#include <zigbee/zigbee_app_utils.h>
#include <zigbee/zigbee_error_handler.h>
}

LOG_MODULE_REGISTER(app, LOG_LEVEL_INF);

#define APP_ENDPOINT 1

#define APP_LED    DK_LED1
#define APP_BUTTON DK_BTN1_MSK

#define MANUFACTURER "Barry's Boards"
#ifdef CONFIG_BOARD_BL54L15U_DEVKIT
#define MODEL "CO2 Sensor DevKit"
#else
#define MODEL "CO2 Sensor"
#endif

#define JOIN_LED_ON_MS  100
#define JOIN_LED_OFF_MS 900

#define MEASUREMENT_STACK_SIZE 1536 /* 3x the 480 B peak measured with the thread analyzer */
#define MEASUREMENT_PRIORITY   7    /* below the ZBOSS thread (3) */

struct DeviceCtx {
	zb_zcl_basic_attrs_ext_t basic;
	zb_zcl_identify_attrs_t identify;
	zb_zcl_temp_measurement_attrs_t temperature;
	struct {
		zb_uint16_t value, min, max;
	} humidity;
	struct {
		zb_int16_t value, min, max;
		zb_uint16_t tolerance;
	} pressure;
	struct {
		zb_single_t value, min, max;
	} co2;
};

static DeviceCtx dev_ctx;

ZB_ZCL_DECLARE_IDENTIFY_ATTRIB_LIST(identify_attr_list, &dev_ctx.identify.identify_time);

ZB_ZCL_DECLARE_BASIC_ATTRIB_LIST_EXT(basic_attr_list, &dev_ctx.basic.zcl_version,
				     &dev_ctx.basic.app_version, &dev_ctx.basic.stack_version,
				     &dev_ctx.basic.hw_version, dev_ctx.basic.mf_name,
				     dev_ctx.basic.model_id, dev_ctx.basic.date_code,
				     &dev_ctx.basic.power_source, dev_ctx.basic.location_id,
				     &dev_ctx.basic.ph_env, dev_ctx.basic.sw_ver);

ZB_ZCL_DECLARE_TEMP_MEASUREMENT_ATTRIB_LIST(temperature_attr_list,
					    &dev_ctx.temperature.measure_value,
					    &dev_ctx.temperature.min_measure_value,
					    &dev_ctx.temperature.max_measure_value,
					    &dev_ctx.temperature.tolerance);

ZB_ZCL_DECLARE_REL_HUMIDITY_MEASUREMENT_ATTRIB_LIST(humidity_attr_list, &dev_ctx.humidity.value,
						    &dev_ctx.humidity.min, &dev_ctx.humidity.max);

ZB_ZCL_DECLARE_PRESSURE_MEASUREMENT_ATTRIB_LIST(pressure_attr_list, &dev_ctx.pressure.value,
						&dev_ctx.pressure.min, &dev_ctx.pressure.max,
						&dev_ctx.pressure.tolerance);

// No Tolerance: ZBOSS's descriptor gives it a manufacturer code, so it can't be read.
ZB_ZCL_START_DECLARE_ATTRIB_LIST_CLUSTER_REVISION(co2_attr_list, ZB_ZCL_CARBON_DIOXIDE_MEASUREMENT)
ZB_ZCL_SET_ATTR_DESC(ZB_ZCL_ATTR_CARBON_DIOXIDE_MEASUREMENT_MEASURED_VALUE_ID, &dev_ctx.co2.value)
ZB_ZCL_SET_ATTR_DESC(ZB_ZCL_ATTR_CARBON_DIOXIDE_MEASUREMENT_MIN_MEASURED_VALUE_ID, &dev_ctx.co2.min)
ZB_ZCL_SET_ATTR_DESC(ZB_ZCL_ATTR_CARBON_DIOXIDE_MEASUREMENT_MAX_MEASURED_VALUE_ID, &dev_ctx.co2.max)
ZB_ZCL_FINISH_DECLARE_ATTRIB_LIST;

static zb_zcl_cluster_desc_t app_clusters[] = {
	ZB_ZCL_CLUSTER_DESC(ZB_ZCL_CLUSTER_ID_BASIC,
			    ZB_ZCL_ARRAY_SIZE(basic_attr_list, zb_zcl_attr_t), basic_attr_list,
			    ZB_ZCL_CLUSTER_SERVER_ROLE, ZB_ZCL_MANUF_CODE_INVALID),
	ZB_ZCL_CLUSTER_DESC(
		ZB_ZCL_CLUSTER_ID_IDENTIFY, ZB_ZCL_ARRAY_SIZE(identify_attr_list, zb_zcl_attr_t),
		identify_attr_list, ZB_ZCL_CLUSTER_SERVER_ROLE, ZB_ZCL_MANUF_CODE_INVALID),
	ZB_ZCL_CLUSTER_DESC(ZB_ZCL_CLUSTER_ID_TEMP_MEASUREMENT,
			    ZB_ZCL_ARRAY_SIZE(temperature_attr_list, zb_zcl_attr_t),
			    temperature_attr_list, ZB_ZCL_CLUSTER_SERVER_ROLE,
			    ZB_ZCL_MANUF_CODE_INVALID),
	ZB_ZCL_CLUSTER_DESC(ZB_ZCL_CLUSTER_ID_REL_HUMIDITY_MEASUREMENT,
			    ZB_ZCL_ARRAY_SIZE(humidity_attr_list, zb_zcl_attr_t),
			    humidity_attr_list, ZB_ZCL_CLUSTER_SERVER_ROLE,
			    ZB_ZCL_MANUF_CODE_INVALID),
	ZB_ZCL_CLUSTER_DESC(ZB_ZCL_CLUSTER_ID_PRESSURE_MEASUREMENT,
			    ZB_ZCL_ARRAY_SIZE(pressure_attr_list, zb_zcl_attr_t),
			    pressure_attr_list, ZB_ZCL_CLUSTER_SERVER_ROLE,
			    ZB_ZCL_MANUF_CODE_INVALID),
	ZB_ZCL_CLUSTER_DESC(ZB_ZCL_CLUSTER_ID_CARBON_DIOXIDE_MEASUREMENT,
			    ZB_ZCL_ARRAY_SIZE(co2_attr_list, zb_zcl_attr_t), co2_attr_list,
			    ZB_ZCL_CLUSTER_SERVER_ROLE, ZB_ZCL_MANUF_CODE_INVALID),
};

// The simple descriptor macros token-paste their arguments, so these must be literal ints.
ZB_DECLARE_SIMPLE_DESC(6, 0);
ZB_AF_SIMPLE_DESC_TYPE(6, 0)
simple_desc_app_ep = {
	APP_ENDPOINT,
	ZB_AF_HA_PROFILE_ID,
	ZB_HA_TEMPERATURE_SENSOR_DEVICE_ID,
	0,
	0,
	6,
	0,
	{ZB_ZCL_CLUSTER_ID_BASIC, ZB_ZCL_CLUSTER_ID_IDENTIFY, ZB_ZCL_CLUSTER_ID_TEMP_MEASUREMENT,
	 ZB_ZCL_CLUSTER_ID_REL_HUMIDITY_MEASUREMENT, ZB_ZCL_CLUSTER_ID_PRESSURE_MEASUREMENT,
	 ZB_ZCL_CLUSTER_ID_CARBON_DIOXIDE_MEASUREMENT}};

// One slot per reportable attribute: the measured values of the four measurement clusters.
ZBOSS_DEVICE_DECLARE_REPORTING_CTX(reporting_ctx, 4);

ZB_AF_DECLARE_ENDPOINT_DESC(app_ep, APP_ENDPOINT, ZB_AF_HA_PROFILE_ID, 0, NULL,
			    ZB_ZCL_ARRAY_SIZE(app_clusters, zb_zcl_cluster_desc_t), app_clusters,
			    (zb_af_simple_desc_1_1_t *)&simple_desc_app_ep,
			    ZB_ZCL_ARRAY_SIZE(reporting_ctx, zb_zcl_reporting_info_t),
			    reporting_ctx, 0, NULL);

ZBOSS_DECLARE_DEVICE_CTX_1_EP(app_ctx, app_ep);

static atomic_t joined;
static struct k_work_delayable join_led_work;

static void join_led_handler(struct k_work *)
{
	static bool on;

	if (atomic_get(&joined)) {
		on = false;
		dk_set_led_off(APP_LED);
		return;
	}
	on = !on;
	dk_set_led(APP_LED, on);
	k_work_schedule(&join_led_work, K_MSEC(on ? JOIN_LED_ON_MS : JOIN_LED_OFF_MS));
}

static void set_joined(bool value)
{
	atomic_set(&joined, value);
	if (!value) {
		k_work_schedule(&join_led_work, K_NO_WAIT);
	}
}

static void toggle_identify_led(zb_uint8_t)
{
	static bool on;

	on = !on;
	dk_set_led(APP_LED, on);
	ZB_SCHEDULE_APP_ALARM(toggle_identify_led, 0, ZB_MILLISECONDS_TO_BEACON_INTERVAL(100));
}

// param is ZB_TRUE to start identifying, ZB_FALSE to stop (not a buffer).
static void identify_cb(zb_uint8_t param)
{
	if (param) {
		ZB_SCHEDULE_APP_CALLBACK(toggle_identify_led, 0);
	} else {
		ZB_SCHEDULE_APP_ALARM_CANCEL(toggle_identify_led, ZB_ALARM_ANY_PARAM);
		dk_set_led_off(APP_LED);
	}
}

static void restart_steering(zb_uint8_t)
{
	// Idle between backoff retries counts as not active; skip the wait.
	if (atomic_get(&joined) || zigbee_network_join_commissioning_active()) {
		return;
	}
	zigbee_network_rejoin_abort();
	if (bdb_start_top_level_commissioning(ZB_BDB_NETWORK_STEERING)) {
		zigbee_network_join_commissioning_set_active(true);
	} else {
		LOG_WRN("Steering not started");
	}
}

static void button_changed(uint32_t state, uint32_t changed)
{
	// Releasing after the add-on's factory reset fired is not a short press.
	if ((changed & APP_BUTTON) && !(state & APP_BUTTON) && !was_factory_reset_done()) {
		if (zigbee_schedule_callback(restart_steering, 0) != RET_OK) {
			LOG_WRN("Steering request failed");
		}
	}
	check_factory_reset_button(state, changed);
}

static void attrs_init(void)
{
	dev_ctx.temperature = {ZB_TEMPERATURE_UNKNOWN, -4000, 12500, 20};
	dev_ctx.humidity = {ZB_HUMIDITY_UNKNOWN, 0, 10000};
	dev_ctx.pressure = {ZB_PRESSURE_UNKNOWN, 300, 1100, 1};
	dev_ctx.co2 = {ZB_ZCL_CARBON_DIOXIDE_MEASUREMENT_MEASURED_VALUE_UNKNOWN, 0.0f, 40000e-6f};

	dev_ctx.basic.zcl_version = ZB_ZCL_VERSION;
	dev_ctx.basic.power_source = ZB_ZCL_BASIC_POWER_SOURCE_DC_SOURCE;
	ZB_ZCL_SET_STRING_VAL(dev_ctx.basic.mf_name, MANUFACTURER,
			      ZB_ZCL_STRING_CONST_SIZE(MANUFACTURER));
	ZB_ZCL_SET_STRING_VAL(dev_ctx.basic.model_id, MODEL, ZB_ZCL_STRING_CONST_SIZE(MODEL));
	static_assert(sizeof(APP_VERSION_STRING) <= sizeof(dev_ctx.basic.sw_ver));
	ZB_ZCL_SET_STRING_VAL(dev_ctx.basic.sw_ver, APP_VERSION_STRING,
			      ZB_ZCL_STRING_CONST_SIZE(APP_VERSION_STRING));
	dev_ctx.identify.identify_time = ZB_ZCL_IDENTIFY_IDENTIFY_TIME_DEFAULT_VALUE;
}

static_assert(ZB_TEMPERATURE_UNKNOWN == ZB_ZCL_ATTR_TEMP_MEASUREMENT_VALUE_UNKNOWN);
static_assert(ZB_HUMIDITY_UNKNOWN == ZB_ZCL_ATTR_REL_HUMIDITY_MEASUREMENT_VALUE_UNKNOWN);
static_assert(ZB_PRESSURE_UNKNOWN == ZB_ZCL_ATTR_PRESSURE_MEASUREMENT_VALUE_UNKNOWN);

static struct k_spinlock latest_lock;
static zb_measurements latest;

// ZBOSS's measured-value checks are inverted (the CO2 one also compares against
// MinMeasuredValue twice and rejects every positive reading), so skip them.
static void set_measured_value(zb_uint16_t cluster, zb_uint16_t attr, const void *value,
			       const char *name)
{
	if (zb_zcl_set_attr_val_manuf_internal(APP_ENDPOINT, cluster, ZB_ZCL_CLUSTER_SERVER_ROLE,
					       attr, ZB_ZCL_NON_MANUFACTURER_SPECIFIC,
					       (zb_uint8_t *)value, ZB_FALSE,
					       ZB_FALSE) != ZB_ZCL_STATUS_SUCCESS) {
		LOG_WRN("%s attribute write failed", name);
	}
}

// Runs on the ZBOSS thread.
static void apply_measurements(zb_uint8_t)
{
	zb_measurements m;

	K_SPINLOCK(&latest_lock) {
		m = latest;
	}

	set_measured_value(ZB_ZCL_CLUSTER_ID_TEMP_MEASUREMENT,
			   ZB_ZCL_ATTR_TEMP_MEASUREMENT_VALUE_ID, &m.temperature, "Temperature");
	set_measured_value(ZB_ZCL_CLUSTER_ID_REL_HUMIDITY_MEASUREMENT,
			   ZB_ZCL_ATTR_REL_HUMIDITY_MEASUREMENT_VALUE_ID, &m.humidity, "Humidity");
	set_measured_value(ZB_ZCL_CLUSTER_ID_PRESSURE_MEASUREMENT,
			   ZB_ZCL_ATTR_PRESSURE_MEASUREMENT_VALUE_ID, &m.pressure, "Pressure");
	// The delta check is false whenever a side is NaN, so a change to or from unknown would
	// wait for the max interval; IS_FIRST skips the delta check for the next change.
	zb_zcl_reporting_info_t *rep = zb_zcl_find_reporting_info(
		APP_ENDPOINT, ZB_ZCL_CLUSTER_ID_CARBON_DIOXIDE_MEASUREMENT,
		ZB_ZCL_CLUSTER_SERVER_ROLE,
		ZB_ZCL_ATTR_CARBON_DIOXIDE_MEASUREMENT_MEASURED_VALUE_ID);

	if (rep &&
	    __builtin_isnan(rep->u.send_info.reported_value.single) != __builtin_isnan(m.co2)) {
		ZB_ZCL_SET_REPORTING_FLAG(rep, ZB_ZCL_REPORT_IS_FIRST);
	}
	set_measured_value(ZB_ZCL_CLUSTER_ID_CARBON_DIOXIDE_MEASUREMENT,
			   ZB_ZCL_ATTR_CARBON_DIOXIDE_MEASUREMENT_MEASURED_VALUE_ID, &m.co2, "CO2");
}

// An SCD4x restart blocks ~0.5 s, and forced recalibration and factory reset (0.4-1.2 s) will
// once a Zigbee maintenance cluster requests them, so this runs off the ZBOSS thread.
static void measurement_thread(void *, void *, void *)
{
	sensor_state sensors;
	uint32_t cycle = 0;
	int64_t next = k_uptime_get();

	sensor_init(sensors);
	for (;;) {
		next += CONFIG_APP_MEASUREMENT_INTERVAL_SEC * MSEC_PER_SEC;
		k_sleep(K_TIMEOUT_ABS_MS(next));
		sensor_read_cycle(sensors, cycle++);

		K_SPINLOCK(&latest_lock) {
			latest = zb_encode(sensors);
		}
		if (zigbee_schedule_callback(apply_measurements, 0) != RET_OK) {
			LOG_WRN("Measurement hand-off failed");
		}
	}
}

K_THREAD_DEFINE(measurement, MEASUREMENT_STACK_SIZE, measurement_thread, NULL, NULL, NULL,
		MEASUREMENT_PRIORITY, 0, 0);

void zboss_signal_handler(zb_bufid_t bufid)
{
	zb_zdo_app_signal_hdr_t *hdr = NULL;
	zb_zdo_app_signal_type_t sig = zb_get_app_signal(bufid, &hdr);
	zb_ret_t status = ZB_GET_APP_SIGNAL_STATUS(bufid);

	switch (sig) {
	case ZB_BDB_SIGNAL_DEVICE_REBOOT:
	case ZB_BDB_SIGNAL_STEERING:
	case ZB_BDB_SIGNAL_TC_REJOIN_DONE:
		set_joined(status == RET_OK);
		break;
	case ZB_ZDO_SIGNAL_LEAVE:
		if (status == RET_OK) {
			set_joined(false);
		}
		break;
	default:
		break;
	}

	ZB_ERROR_CHECK(zigbee_default_signal_handler(bufid));

	if (bufid) {
		zb_buf_free(bufid);
	}
}

int main(void)
{
	int err = dk_buttons_init(button_changed);

	err |= dk_leds_init();
	if (err) {
		LOG_ERR("Button/LED init failed");
	}
	register_factory_reset_button(APP_BUTTON);
	k_work_init_delayable(&join_led_work, join_led_handler);
	k_work_schedule(&join_led_work, K_NO_WAIT);

	ZB_AF_REGISTER_DEVICE_CTX(&app_ctx);
	attrs_init();
	ZB_AF_SET_IDENTIFY_NOTIFICATION_HANDLER(APP_ENDPOINT, identify_cb);

	zigbee_enable();
	LOG_INF("Zigbee router %s %s started", MODEL, APP_VERSION_STRING);
	return 0;
}
