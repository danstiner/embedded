# CO2 sensor

Matter over Thread CO2, temperature and humidity sensor (plus pressure on the hygrometer) for the
nRF54L15. Matter only: the CMake configuration refuses non-Matter builds and unsupported boards or
revisions.

Forked from [`../hygrometer`](../hygrometer) at `main` commit `69c9310`. Hygrometer 2026v3 Matter
releases come from this app from 0.2.0 on (`VERSION`).

## Boards

| Board / revision                              | CO2    | Role                      | Product ID | Name                |
|-----------------------------------------------|--------|---------------------------|-----------:|---------------------|
| `bl54l15u_hygrometer@2026v3/nrf54l15/cpuapp`  | STCC4  | Sleepy end device, 2×AAA  | 32780      | Hygrometer          |
| `bl54l15u_usb_co2/nrf54l15/cpuapp`            | SCD43  | Thread router, USB power  | 32783      | CO2 Sensor          |
| `bl54l15u_devkit@2026v2/nrf54l15/cpuapp`      | SCD43  | USB board stand-in        | 32784      | CO2 Sensor DevKit   |

Product IDs are in the test certification range 0x8000-0x8063. USB-powered boards (`APP_USB_POWERED`)
are FTD routers without ICD, no battery reporting, 30 s measurement interval, +8 dBm. The USB board
is documented in [`../../HW/BL54L15μ_USB_CO2/README.md`](../../HW/BL54L15%CE%BC_USB_CO2/README.md).
Data models: `src/default_zap/v3/` (hygrometer) and `src/default_zap/usb_co2/` (USB board and DevKit).
The hygrometer's endpoint 1 is a temperature sensor that also carries humidity, pressure and CO2. The
USB board's is an Air Quality Sensor: CO2, temperature, humidity and an air quality rating derived from
CO2. Pressure is not on it (that device type does not list it); the BME68x still feeds the SCD43.

## Build

Run from `SW/`. `A` is this directory, `B` a build directory.

Release:
```sh
west build -p -b <board> -s $A -d $B -- -DBOARD_ROOT=$A/.. \
  -DEXTRA_CONF_FILE="prj_extra_release.conf;prj_extra_matter.conf" \
  -DSB_EXTRA_CONF_FILE=sysbuild_extra_matter.conf
```

RTT debug:
```sh
west build -p -b <board> -s $A -d $B -- -DBOARD_ROOT=$A/.. \
  -DEXTRA_CONF_FILE="prj_extra_rtt.conf;prj_extra_matter.conf" \
  -DSB_EXTRA_CONF_FILE=sysbuild_extra_matter.conf \
  -Dmcuboot_EXTRA_CONF_FILE="$A/sysbuild/mcuboot.conf;$A/sysbuild/mcuboot_extra_rtt.conf"
```

UART debug (USB board):
```sh
west build -p -b bl54l15u_usb_co2/nrf54l15/cpuapp -s $A -d $B -- -DBOARD_ROOT=$A/.. \
  -DEXTRA_CONF_FILE="prj_extra_uart.conf;prj_extra_matter.conf" \
  -DSB_EXTRA_CONF_FILE=sysbuild_extra_matter.conf \
  -Dmcuboot_EXTRA_CONF_FILE="$A/sysbuild/mcuboot.conf;$A/sysbuild/mcuboot_extra_uart.conf"
```

Both MCUboot confs must be chained: `-Dmcuboot_EXTRA_CONF_FILE` replaces the auto-applied
`sysbuild/mcuboot.conf` instead of merging with it. Without it the image-sector count and KMU
settings revert to defaults and the board boot-loops ("TLV beyond image size"). The paths must be
absolute.

`prj_extra_shell.conf` adds an RTT shell with the OpenThread `ot` and Matter shells, but that
overflows flash by about 60 KB on the DevKit and USB images. The recipe that fits (RTT build plus):
```sh
  -DEXTRA_CONF_FILE="prj_extra_rtt.conf;prj_extra_shell.conf;prj_extra_matter.conf" \
  -DCONFIG_I2C_SHELL=y -DCONFIG_OPENTHREAD_SHELL=n -DCONFIG_CHIP_LIB_SHELL=n \
  -DCONFIG_MATTER_LOG_LEVEL_WRN=y
```
This gives `i2c scan` and the kernel shell commands; without `ot state`, read the router role from the
OTBR/HA topology.

Production builds add `prj_extra_production.conf`, `sysbuild_extra_production.conf` and
`-Dmcuboot_EXTRA_CONF_FILE="$A/sysbuild/mcuboot.conf;$A/sysbuild/mcuboot_extra_production.conf"`.

CI: [`.github/workflows/co2_sensor.yml`](../../.github/workflows/co2_sensor.yml).

## Flashing and provisioning

KMU dev keys, once per new chip (MCUboot FIH_PANICs until they are provisioned; see
[`../keys/README.md`](../keys/README.md)):
```sh
west ncs-provision upload -i keys/provision-dev.yml
```

Factory data, from `SW/`:
```sh
python3 tools/matter/provisioning/provision.py --build-dir <build> [--flash] [--prefix X]
```
`--flash` needs `nrfutil device`. Without it, load the generated `history/factory_data_<SN>.hex`
with JLinkExe `loadfile`. `--prefix` replaces `SN` in the serial; the provisioning history lives on
one machine only, so use a prefix (DevKit #4 uses `DK4`) to keep bench serials from colliding with
production units. Details: [`../tools/matter/provisioning/provision.py`](../tools/matter/provisioning/provision.py),
commissioning and OTA: [`../docs/matter.md`](../docs/matter.md).

Exit code 3 right after the BLE address line means an empty factory-data partition: provision again.

## DevKit 2026v2 as the USB board stand-in

- Sensors on Qwiic J1, which is `i2c20` (shared with the nPM1304 at 0x6b). Scan: SHT4x 0x44, SCD43
  0x62, BME680 0x77; the overlay uses these addresses.
- Debug with a J-Link (an nRF54L15 DK's debug-out connector into the DevKit's SWD adapter). Not a Black
  Magic Probe: its RTT halts the core, which trips an MPSL assert reboot once Thread runs, and it
  needs `monitor reset` to recognize the nRF54L. Before flashing via debug-out, read FICR DEVICEID
  (`mem32 0x00FFC304 2` in JLinkExe); if it is the DK's own chip, debug-out is not selecting the
  external target.
- Runs without a battery: the overlay disables charging and sets the VBUS limit to 500 mA for the
  SCD43's 205 mA peaks.
- SCD43 is driven by Zephyr's SCD4x driver as `sensirion,scd41` (checked 2026-12-11, see the USB
  board README section 8).

## Mode Select (CO2 calibration)

Endpoint 1, "CO₂ sensor mode". It mirrors the running operation, returns to Measure when done and
rejects a concurrent request. `APP_CO2_RECAL_TARGET_PPM` (default 430) is the forced-recalibration
target.

| Mode                                   | STCC4 (hygrometer 2026v3)                | SCD43 (USB board, DevKit)        |
|----------------------------------------|------------------------------------------|----------------------------------|
| Measure                                | normal operation                         | normal operation                 |
| Recalibrate                            | "(requires ~1 hr outdoor air)"           | "(after 3 min in outdoor air)"   |
| Factory Reset                          | "(requires ~12 hr outdoor air)"; ~12 h warm-up (`APP_CO2_WARMUP_MIN`) | no suffix |

STCC4 recalibration and warm-up behavior: see "Calibrating the CO2 sensor" in
[`../hygrometer/README.md`](../hygrometer/README.md). Home Assistant names the select from the
Description attribute at interview time; re-add the device after changing it.
