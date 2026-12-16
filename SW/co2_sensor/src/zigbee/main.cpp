#include <app_version.h>
#include <dk_buttons_and_leds.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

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

struct DeviceCtx {
	zb_zcl_basic_attrs_ext_t basic;
	zb_zcl_identify_attrs_t identify;
};

static DeviceCtx dev_ctx;

ZB_ZCL_DECLARE_IDENTIFY_ATTRIB_LIST(identify_attr_list, &dev_ctx.identify.identify_time);

ZB_ZCL_DECLARE_BASIC_ATTRIB_LIST_EXT(basic_attr_list, &dev_ctx.basic.zcl_version,
				     &dev_ctx.basic.app_version, &dev_ctx.basic.stack_version,
				     &dev_ctx.basic.hw_version, dev_ctx.basic.mf_name,
				     dev_ctx.basic.model_id, dev_ctx.basic.date_code,
				     &dev_ctx.basic.power_source, dev_ctx.basic.location_id,
				     &dev_ctx.basic.ph_env, dev_ctx.basic.sw_ver);

static zb_zcl_cluster_desc_t app_clusters[] = {
	ZB_ZCL_CLUSTER_DESC(ZB_ZCL_CLUSTER_ID_BASIC,
			    ZB_ZCL_ARRAY_SIZE(basic_attr_list, zb_zcl_attr_t), basic_attr_list,
			    ZB_ZCL_CLUSTER_SERVER_ROLE, ZB_ZCL_MANUF_CODE_INVALID),
	ZB_ZCL_CLUSTER_DESC(
		ZB_ZCL_CLUSTER_ID_IDENTIFY, ZB_ZCL_ARRAY_SIZE(identify_attr_list, zb_zcl_attr_t),
		identify_attr_list, ZB_ZCL_CLUSTER_SERVER_ROLE, ZB_ZCL_MANUF_CODE_INVALID),
};

// The simple descriptor macros token-paste their arguments, so these must be literal ints.
ZB_DECLARE_SIMPLE_DESC(2, 0);
ZB_AF_SIMPLE_DESC_TYPE(2, 0)
simple_desc_app_ep = {APP_ENDPOINT,
		      ZB_AF_HA_PROFILE_ID,
		      ZB_HA_SIMPLE_SENSOR_DEVICE_ID,
		      0,
		      0,
		      2,
		      0,
		      {ZB_ZCL_CLUSTER_ID_BASIC, ZB_ZCL_CLUSTER_ID_IDENTIFY}};

ZB_AF_DECLARE_ENDPOINT_DESC(app_ep, APP_ENDPOINT, ZB_AF_HA_PROFILE_ID, 0, NULL,
			    ZB_ZCL_ARRAY_SIZE(app_clusters, zb_zcl_cluster_desc_t), app_clusters,
			    (zb_af_simple_desc_1_1_t *)&simple_desc_app_ep, 0, NULL, 0, NULL);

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
