#pragma once

/* CO2 sensor fault (failed self-test or calibration), reported as General Diagnostics
 * ActiveHardwareFaults = [Sensor] (Home Assistant: the "Active hardware faults" problem
 * sensor, disabled by default). */
namespace SensorFaults
{
/* Install the diagnostic data provider that serves the fault. Call before
 * Nrf::Matter::PrepareServer(), so every cluster sees the same provider. */
void Init();

/* Matter thread only. A change reports the attribute and a HardwareFaultChange event. */
void Set(bool fault);
} /* namespace SensorFaults */
