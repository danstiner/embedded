# CO2 sensor

Matter over Thread or Zigbee, chosen at build time. The Matter build lines are in
`.github/workflows/co2_sensor.yml`; paths below are relative to `SW/`.

## Zigbee build

A Zigbee router for `bl54l15u_usb_co2` and `bl54l15u_devkit@2026v2` (not the battery
hygrometer). Needs the `ncs-zigbee` add-on from `west/west.yml` (`west update`).

```sh
west build -b bl54l15u_usb_co2/nrf54l15/cpuapp co2_sensor -- -DBOARD_ROOT=$(pwd) \
  -DEXTRA_CONF_FILE="prj_extra_release.conf;prj_extra_zigbee.conf" \
  -DEXTRA_DTC_OVERLAY_FILE=zigbee_partitions.overlay
```

For RTT logs, use `prj_extra_rtt.conf` instead of the release conf and add
`-Dmcuboot_EXTRA_CONF_FILE="$(pwd)/co2_sensor/sysbuild/mcuboot.conf;$(pwd)/co2_sensor/sysbuild/mcuboot_extra_rtt.conf"`.

The Zigbee image re-carves the flash above the MCUboot slots for the Zigbee NVRAM, so
flashing it over a Matter-provisioned board erases that board's Matter factory data and
fabric. Going back needs `tools/matter/provisioning/provision.py --flash` and recommissioning.

Short press while not joined restarts network steering; a 6 s hold factory resets
(leaves the network and erases the Zigbee NVRAM).

After an update that changes the device type or clusters, remove the device in ZHA and
pair it again: ZHA keeps what it learned at the first interview.
