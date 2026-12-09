#include "sensor_faults.h"

#include <app/clusters/general-diagnostics-server/CodegenIntegration.h>
#include <lib/support/TypeTraits.h>
#include <platform/DiagnosticDataProvider.h>

using namespace chip;
using namespace chip::DeviceLayer;
using chip::app::Clusters::GeneralDiagnostics::HardwareFaultEnum;

namespace
{
bool sensor_fault;

/* The platform provider plus ActiveHardwareFaults. It wraps rather than subclasses the
 * platform class: a second instance of that would re-read the reset cause after the first
 * one cleared it, and report the wrong BootReason. Forwards exactly the methods the Zephyr
 * provider (platform/Zephyr/DiagnosticDataProviderImpl.h) implements; the rest keep the
 * base class's "unsupported" default, as before. */
class FaultDiagnosticProvider : public DiagnosticDataProvider
{
	static DiagnosticDataProvider &Impl()
	{
		return GetDiagnosticDataProviderImpl();
	}

      public:
	bool SupportsWatermarks() override
	{
		return Impl().SupportsWatermarks();
	}
	CHIP_ERROR GetCurrentHeapFree(uint64_t &v) override
	{
		return Impl().GetCurrentHeapFree(v);
	}
	CHIP_ERROR GetCurrentHeapUsed(uint64_t &v) override
	{
		return Impl().GetCurrentHeapUsed(v);
	}
	CHIP_ERROR GetCurrentHeapHighWatermark(uint64_t &v) override
	{
		return Impl().GetCurrentHeapHighWatermark(v);
	}
	CHIP_ERROR ResetWatermarks() override
	{
		return Impl().ResetWatermarks();
	}
	CHIP_ERROR GetThreadMetrics(ThreadMetrics **out) override
	{
		return Impl().GetThreadMetrics(out);
	}
	void ReleaseThreadMetrics(ThreadMetrics *m) override
	{
		Impl().ReleaseThreadMetrics(m);
	}
	CHIP_ERROR GetRebootCount(uint16_t &v) override
	{
		return Impl().GetRebootCount(v);
	}
	CHIP_ERROR GetUpTime(uint64_t &v) override
	{
		return Impl().GetUpTime(v);
	}
	CHIP_ERROR GetTotalOperationalHours(uint32_t &v) override
	{
		return Impl().GetTotalOperationalHours(v);
	}
	CHIP_ERROR GetBootReason(BootReasonType &v) override
	{
		return Impl().GetBootReason(v);
	}
	CHIP_ERROR GetNetworkInterfaces(NetworkInterface **out) override
	{
		return Impl().GetNetworkInterfaces(out);
	}
	void ReleaseNetworkInterfaces(NetworkInterface *n) override
	{
		Impl().ReleaseNetworkInterfaces(n);
	}

	CHIP_ERROR GetActiveHardwareFaults(GeneralFaults<kMaxHardwareFaults> &faults) override
	{
		return sensor_fault ? faults.add(to_underlying(HardwareFaultEnum::kSensor))
				    : CHIP_NO_ERROR;
	}
} provider;
} /* namespace */

void SensorFaults::Init()
{
	SetDiagnosticDataProvider(&provider);
}

void SensorFaults::Set(bool fault)
{
	if (fault == sensor_fault) {
		return;
	}

	GeneralFaults<kMaxHardwareFaults> previous;
	GeneralFaults<kMaxHardwareFaults> current;

	provider.GetActiveHardwareFaults(previous);
	sensor_fault = fault;
	provider.GetActiveHardwareFaults(current);
	app::Clusters::GeneralDiagnostics::GlobalNotifyHardwareFaultsDetect(previous, current);
}
