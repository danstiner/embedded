#include "app_task.h"
#include "co2_mode_manager.h"
#include "scd4x_co2.h"

#include <app-common/zap-generated/ids/Attributes.h>
#include <app-common/zap-generated/ids/Clusters.h>
#include <app/ConcreteAttributePath.h>
#include <lib/support/CodeUtils.h>
#include <protocols/interaction_model/StatusCode.h>

using namespace ::chip;
using namespace ::chip::app::Clusters;
using chip::Protocols::InteractionModel::Status;

/* Global weak hook invoked before an ember attribute write; a non-Success return aborts the
 * write. Reject every controller mode change while a maintenance op is running, so CurrentMode
 * never moves. The SDK's ChangeToMode handler ignores the failed write and still answers
 * Success, so the controller only sees that CurrentMode did not change. */
chip::Protocols::InteractionModel::Status
MatterPreAttributeChangeCallback(const chip::app::ConcreteAttributePath &attributePath,
				 uint8_t type, uint16_t size, uint8_t *value)
{
#if defined(CONFIG_APP_MATTER_CO2)
	if (attributePath.mClusterId == ModeSelect::Id &&
	    attributePath.mAttributeId == ModeSelect::Attributes::CurrentMode::Id &&
	    !AppTask::IsCo2ModeReflecting() && sensor_co2_state() != CO2_STATE_MEASURE) {
		return Status::Busy;
	}
#endif
	ARG_UNUSED(attributePath);
	ARG_UNUSED(type);
	ARG_UNUSED(size);
	ARG_UNUSED(value);
	return Status::Success;
}

/* Global weak hook invoked by the ember attribute store after any attribute
 * write. HA's Mode Select select entity issues ChangeToMode, whose cluster-server
 * handler sets CurrentMode -> ember write -> this callback. */
void MatterPostAttributeChangeCallback(const chip::app::ConcreteAttributePath &attributePath,
				       uint8_t type, uint16_t size, uint8_t *value)
{
#if defined(CONFIG_APP_MATTER_CO2)
	if (attributePath.mClusterId == ModeSelect::Id &&
	    attributePath.mAttributeId == ModeSelect::Attributes::CurrentMode::Id &&
	    !AppTask::IsCo2ModeReflecting()) {
		/* Controller-driven Recalibrate/Factory Reset start work; ReflectCo2Mode()'s own
		 * writes are skipped above. The pre-write hook refuses changes while an op runs,
		 * so Measure (0) only lands when idle and is a no-op. */
		if (value != nullptr && size >= 1) {
			if (*value == Co2Cal::kModeRecalibrate) {
#if IS_ENABLED(CONFIG_SCD4X)
				scd4x_co2_request_recal(CONFIG_APP_CO2_RECAL_TARGET_PPM);
			} else if (*value == Co2Cal::kModeFactoryReset) {
				scd4x_co2_request_factory_reset();
#else
				sensor_request_stcc4_recal(CONFIG_APP_CO2_RECAL_TARGET_PPM);
			} else if (*value == Co2Cal::kModeFactoryReset) {
				sensor_request_stcc4_factory_reset();
#endif
			}
		}
	}
#endif
	ARG_UNUSED(attributePath);
	ARG_UNUSED(type);
	ARG_UNUSED(size);
	ARG_UNUSED(value);
}
