# CO2 sensor app: fork of the hygrometer, with the USB CO2 board as a Thread router

Status: approved 2026-12-09 (DevKit test stand, fork from `main`); revised 2026-12-11
(rebased onto `main` after PR 28 and #36 merged). First draft 2026-11-24; it replaced the radio-agnostic draft of 2026-11-23
(`usb-co2-bringup-firmware-design`, never approved, deleted).

## Intent

`HW/BL54L15μ_USB_CO2` 2026v1 was ordered on 2026-11-21 and has no firmware. Dan's
decisions on 2026-11-23:

- a separate app, forked from `SW/hygrometer`, for the CO2 sensors;
- it builds Matter and Zigbee, and no BTHome;
- it stays backwards compatible with the STCC4 board (2026v3): a deployed 2026v3 Matter
  unit can take the new app's image over the air;
- the USB board measures every 30 s;
- MCUmgr over BLE is cut;
- SCD43 recalibration and factory reset are in.

This is two projects, done in this order (Dan agreed): this spec covers the fork with
Matter; Zigbee on the USB board gets its own spec afterwards.

No USB board is in hand. On 2026-12-07 Dan set up a stand-in: BL54L15μ DevKit 2026v2
unit #4 with SHT45, SCD43 and BME680 breakouts on Qwiic, and asked to start now. It is
debugged through the J-Link on Dan's nRF54 DK (2026-12-09). The USB board's side is
proven by building, by tests on the host, and on the DevKit, which runs the USB board's
build with its own board files. 2026v3 boards are in hand, so the compatibility claim
can be tested for real once the fork carries the STCC4 work they run (Base).

## Goals

- A new app, `SW/co2_sensor` (my name for it), that builds Matter over Thread for three
  boards, in CI:
  - `bl54l15u_hygrometer@2026v3`: STCC4, battery, sleepy end device, behaving as the
    hygrometer's Matter build does today;
  - `bl54l15u_usb_co2` (new board): SCD43, USB powered, Thread router;
  - `bl54l15u_devkit@2026v2`: a bench stand-in for the USB board. Same sensors and the
    same router build, its own product ID.
- On DevKit #4 before the USB board arrives: the SCD43 answers through Zephyr's driver,
  CO2, temperature, humidity and an air quality rating reach Home Assistant over Matter, the unit
  joins Thread as a router, and recalibration and factory reset run.
- The new app's 2026v3 image is built to be accepted over the air by a deployed unit
  (same product ID, key, layout, higher version). Dan proves it on one unit once this
  PR's builds pass (Checks).
- On the USB board: CO2 from the SCD43 in its 30 s low power periodic mode, a 30 s
  report cycle, the BME68x's pressure sent to the SCD43, and recalibration and factory
  reset through the same Mode Select entries the STCC4 uses.
- No MCUmgr over BLE on either board. Matter OTA is the update path.
- The new SCD43 code is tested on the host.

## Non-goals

- Zigbee (next spec). It needs a short prototype first: the `ncs-zigbee` add-on expected
  Partition Manager regions for its storage (32 K and 4 K) and the project now has
  devicetree partitions with a 24 K storage partition, and the old Zigbee code had no
  CO2 or pressure clusters and no OTA. It may need a flash layout of its own.
- BTHome in the new app.
- Any change to `SW/hygrometer`. It keeps building 2026v3, 2026v4 and 2026v5 as it does
  now. Taking the CO2 side out of it (which also ends 2026v3 BTHome) is a later PR.
- Other dev boards (`nrf54l15dk`, DevKit 2026v1). The new app supports the three boards
  above; others are added when wanted (my call).
- Changes to the DevKit's shared board files (`SW/boards/local/bl54l15u_devkit`). They
  build the hygrometer too. Their stale comments (below) go in `TODO.md`.
- Restructuring the STCC4 code. It is copied as it is.
- A fixed-altitude fallback when the BME68x is not fitted (the SCD43 then keeps its
  default of 1013 hPa), and detecting a sensor that answers but has stopped measuring.
- A change to the flash layout. The router fits the shared one (Fit).

## Anti-goals

- A 2026v3 unit that takes the new image and loses its fabric or cannot be updated
  again. Data model changes are allowed where truly needed, with Dan's OK (2026-12-09).
- Changing what the hygrometer app builds.

## Base: `main` (Dan, 2026-12-09; rebased 2026-12-11)

`sw-co2-sensor-app` is cut from `origin/main` at `69c9310`, which holds the STCC4 work:
recalibration and factory reset run one step per measurement cycle through the
host-tested step machine `stcc4_model.h` (PR 28), a failed self-test is reported as a
Matter hardware fault (General Diagnostics `ActiveHardwareFaults` on endpoint 0, #36),
and the Mode Select calls `sensor_request_stcc4_recal()` and
`sensor_request_stcc4_factory_reset()` from `zcl_callbacks.cpp`. `main`'s hygrometer is
0.1.21; the deployed 2026v3 units run 0.1.19.

The one STCC4 change not in `main` is the warm-up layer (branch
`stcc4-factory-reset-recal`, 0.1.22): any non-zero factory reset reply counts as a
failure, and a factory reset ends with 12 h of continuous warm-up, a fixed 24 h settle
and an automatic recalibration (Dan chose the fixed timer, 2026-12-11). If it merges
before this PR, the copy is refreshed from `main`; if after, its changes are ported to
`SW/co2_sensor` (TODO).

On the Mac, Dan's main working tree (on `sw-leak-sensor-2026v5`, with uncommitted hardware
work) is not touched: the work happened in a worktree under `.claude/worktrees/`. From
2026-12-11 it continues on t1, in that machine's main checkout.

## Constraints

- USB board pins, from its README 5.7:

  | Signal | Pin | Notes |
  | ------ | --- | ----- |
  | SDA, SCL | P1.14, P1.04 | `i2c21`, internal pull-ups, 100 kHz |
  | LED | P2.04 | active high |
  | Button | P0.01 | to ground, internal pull-up |
  | UART TXD (MCU out), RXD (MCU in) | P1.10, P1.12 | 115200 baud |
  | Crystal | P1.00, P1.01 | 32.768 kHz, internal 9 pF load |

- I2C addresses: SCD43 0x62, SHT4x 0x44, BME68x 0x76, all on the one bus.
- The UART must be UARTE20: `i2c21` holds serial instance 21, and of the others only 20
  and 22 reach port 1.
- Zephyr's `scd4x` driver (NCS 3.3.0, `drivers/sensor/sensirion/scd4x`):
  - Compatibles are `sensirion,scd40` and `sensirion,scd41`. It never reads the variant,
    and the SCD43 has the SCD41's command set (SCD4x datasheet, section 3), so the SCD43
    is described as `sensirion,scd41` with `mode = <1>`. Unverified on hardware.
  - In a periodic mode `sensor_sample_fetch` returns 0 without reading when no new sample
    is ready, and the channel then holds the previous sample (0 before the first).
  - Ambient pressure must be 700 to 1200 hPa. Setting it does not interrupt the
    measurement.
  - `scd4x_forced_recalibration(dev, target, &correction)` stops the measurement, waits
    500 ms, sends the command, waits 400 ms, and restarts the measurement.
    `scd4x_factory_reset(dev)` does the same around a 1200 ms reset. Both block the
    caller for that long.
  - On any failure (an I2C error, or the sensor answering 0xFFFF, which the driver
    returns as `-EIO`) both return before the restart and leave the sensor idle. The
    driver has no call that only starts the measurement. Reading any attribute other
    than the ambient pressure stops and restarts it as a side effect, at the cost of
    another 500 ms.
  - Its header, `zephyr/drivers/sensor/scd4x.h`, has no `extern "C"` guard. C++ code
    must wrap the include, or the two functions above fail to link.
  - Forced recalibration needs the sensor to have run for at least 3 minutes, in the
    mode it normally uses, in air of a constant known concentration (SCD4x datasheet,
    forced recalibration).
- A Thread router cannot use the 2026v3 data model: with ICD support off the link fails
  on the ICD Management cluster's callbacks (found by the prototype).
- What a Matter OTA provider and MCUboot match on, and so what 2026v3 must keep:
  vendor ID, product ID 32780, the signing key, the partition layout, the settings
  storage, and a software version above the one deployed.
- Development attestation certificates exist in the SDK for product IDs 0x800F (32783)
  and 0x8010 (32784), so `provision.py` works for both new products without certificate
  work.
- DevKit 2026v2, from its KiCad files in `HW/BL54L15μ_DevKit` (2026v2 is the revision in
  the repo):
  - Qwiic J1 is on the PMIC's bus (`i2c20`, module pads 8 and 3; the board DTS puts
    `i2c20` on P1.07/P1.08) and is powered from nVDD, the nRF's own 3.0 V rail from an
    nPM1304 buck.
  - Qwiic J8 is on `i2c21` (pads 15 and 17, P1.05/P1.04) and is powered from LSOUT2, the
    nPM1304's second load switch, which is off until the app turns it on.
  - The pinctrl comments in `SW/boards/local/bl54l15u_devkit` still call `i2c21` "Qwiic
    J1" (the 2026v1 layout), and the hygrometer's devkit overlay turns on LDO1 for it.
  - Supply: the SCD43 peaks at 205 mA (USB board README section 2). nPM1304: each buck
    is rated 200 mA and each load switch 100 mA. The board DTS limits VBUS to 100 mA,
    and the nPM1304 can be set to 500 mA. Nordic's product pages give these figures;
    check the nPM1304 datasheet before relying on them.
  - The breakouts' bus addresses are unknown. SHT45 is 0x44 and SCD43 0x62 in any case;
    BME680 breakouts are 0x77 by default (Adafruit, SparkFun), 0x76 on the USB board.
- Debug probe: the J-Link on Dan's nRF54 DK, driving #4 through the DK's debug-out header
  (assumed; Dan said "a nrf54 devboard with jlink"). The J-Link flashes with the board's
  `jlink`/`nrfutil` runners, provisions MCUboot's KMU keys (`west ncs-provision`; without
  them MCUboot FIH_PANICs), writes factory data (`provision.py --flash`), and reads RTT
  without halting the CPU. The Black Magic Probe is not used: its RTT poller halts the
  CPU, which trips an MPSL assert shortly after Thread starts. (Its UART cable also has
  VDD and GND swapped against the SWD adapter's J2, which took #4 down on 2026-12-07.)

## Fit

Measured on 2026-11-23 by a throwaway prototype (signed image against the 724,848 B a
slot holds in swap mode; the prototype was a patched hygrometer, not this app):

| Build | Signed image | Free |
| ----- | ------------ | ---- |
| Matter end device, 2026v3, today (with MCUmgr) | 623,180 B | 14.0 % |
| Matter router, USB board, with MCUmgr | 642,216 B | 11.4 % |
| Matter router, USB board, no MCUmgr | 633,768 B | 12.6 % |
| The same with RTT logging | 721,444 B | 0.5 % (3,404 B) |

Cutting MCUmgr also returns about 14 K of RAM (router: about 203 K of 256 K used).

"Debug" here and in CI means `prj.conf` plus `prj_extra_rtt.conf` plus the Matter conf,
without the release conf: logging and asserts on. That is what the 721,444 B build was.

The release image fits with room. The RTT debug build of the router links with 3.4 K to
spare, before the SCD43 maintenance code is added. If it stops linking, trim logging in
the debug build (log levels, not features); the layout does not change for a debug
build. A compressed secondary slot was shown to work and stays in reserve.

The DevKit build is the router plus the nPM1304's MFD, regulator and charger drivers (not
measured; a few K). Its RTT debug build is trimmed the same way if it stops linking.

## Approaches

**1. Copy (chosen by Dan).** `SW/co2_sensor` starts as a copy of the hygrometer with the
leak sensor, BTHome and 2026v4/v5 removed. The hygrometer is untouched and keeps building
2026v3 until a later PR removes its CO2 side. Cost: the sensor code exists twice until
then.

**2. Move.** The same PR takes 2026v3 and the CO2 code out of the hygrometer. No
duplication, but it rewrites the leak firmware in hand, conflicts with PR 34, and ends
2026v3 BTHome now.

**3. Shared library.** Common sensor code moves to a module both apps use. It touches the
hygrometer now, before it is known what the two apps really share.

Where the fork starts:

- **From `main` (chosen by Dan, 2026-12-09).** Work started from `d5ea53f`, with the
  STCC4 stack to be rebased in later. PR 28 and #36 merged by 2026-12-11, so the branch
  was rebased onto `69c9310` and the copy redone before any code changed (Dan,
  2026-12-11).
- **From PR 28's head plus its review fixes** (chosen 2026-12-07, then replaced). It
  started the fork on code still under review.
- **After the whole stack merges.** Cleanest base, but it waits on the warm-up layer's
  review and hardware run.

## Design

### App layout

`SW/co2_sensor`, a copy of `SW/hygrometer` with these parts left out: `src/bthome`,
`src/sensor/leak*`, `src/default_zap/v4`, `tests/leak*`, the leak bindings under `dts`,
and the 2026v4, 2026v5 and devkit files under `boards`.

What changes in the copy:

- `Kconfig`: the leak, buzzer and BTHome symbols go, and so do the per-board choices
  that keyed on `APP_LEAK_SENSOR`. Per-board choices key on the board
  (`BOARD_BL54L15U_USB_CO2`). `APP_USE_MATTER` stays as the radio switch, since Zigbee
  will be the second value; a build that selects no radio fails at configure time with a
  message naming the conf file to add.
- `CMakeLists.txt`: project `co2_sensor`; the BTHome and leak branches go. A board other
  than the three supported fails at configure time (the hygrometer board defaults to
  revision 2026v4, a leak board, so a missing `@2026v3` would otherwise build something
  useless).
- `prj.conf`:
  - the MCUmgr lines go (`CONFIG_MCUMGR*`). The rest of that block stays unless Matter
    or sysbuild sets the same value by itself: the removal must change only MCUmgr
    symbols in 2026v3's `.config`. `CONFIG_IMG_ERASE_PROGRESSIVELY` is the one line
    known to have no other source, so it stays. Check: `CONFIG_MCUMGR` unset,
    `CONFIG_CHIP_OTA_REQUESTOR=y`, and `matter.ota` still produced;
  - the PMIC options (`CONFIG_MFD`, `CONFIG_REGULATOR`, `CONFIG_WATCHDOG`,
    `CONFIG_NRF_FUEL_GAUGE`) move to 2026v3's board conf, so the USB board never has
    them;
  - the measurement interval line goes (next point).
- Cadence is a property of the board, not of debug or release. `Kconfig` defaults:

  | | Interval | CO2 divisor | Pressure divisor |
  | - | - | - | - |
  | 2026v3 | 60 s | 2 | 30 |
  | USB board | 30 s | unused | 1 |

  `prj_extra_release.conf` no longer assigns them. 2026v3's release values are the ones
  it has today. A debug build now uses the same cadence instead of 10 s (my call; pass
  `-DCONFIG_APP_MEASUREMENT_INTERVAL_SEC=10` when wanted).
- `boards/matter.overlay` goes: both radios need `&ieee802154` enabled, so the app's
  board overlays enable it and the build command loses `-DEXTRA_DTC_OVERLAY_FILE`.
- `VERSION` starts at 0.2.0, above any hygrometer release (0.1.x), so the first image is
  an upgrade for a deployed 2026v3 unit.
- `README.md` and `TODO.md` are written for this app (boards, build commands, the UART
  console, the findings below), not copied.

### 2026v3 in the new app

Nothing about it changes except what is listed here: no MCUmgr over BLE, the version,
and the debug cadence. Kept exactly:

- product ID 32780, product name and BLE name "Hygrometer", vendor ID;
- the data model: `src/default_zap/v3` is copied byte for byte, generated files included;
- the sleepy end device settings (MTD, ICD with LIT, 0 dBm);
- partitions (the shared `bl54l15u_partitions.dtsi`), the signing key (`SW/keys`), the
  MCUboot configuration, and the settings storage.

From this PR on, 2026v3 Matter releases come from this app. The hygrometer can still
build a 2026v3 Matter image with the same product ID until its CO2 side is removed; its
versions stay below 0.2.0, so a controller will not offer one to a unit already updated.

### USB board

New directory `SW/boards/local/bl54l15u_usb_co2`, modeled on `bl54l15u_hygrometer`:
`board.yml`, `board.cmake`, `Kconfig.bl54l15u_usb_co2`, `Kconfig.defconfig`,
`bl54l15u_usb_co2_nrf54l15_cpuapp.dts`, `bl54l15u_usb_co2-pinctrl.dtsi`,
`bl54l15u_usb_co2_nrf54l15_cpuapp_defconfig`, `dts/bindings/vendor-prefixes.txt`.

- No revisions yet (my call). 2026v2 is a draft that moves the SHT4x on the board, not on
  the bus; add a revision when one differs electrically.
- It includes the shared `../bl54l15u_partitions.dtsi` and carries the hygrometer board's
  clock, DC/DC, radio, GRTC, SRAM and temperature sensor settings.
- `i2c21` on P1.14 and P1.04 with pull-ups, 100 kHz, and three children:

  ```dts
  sht4x: sht4x@44 {
  	compatible = "sensirion,sht4x";
  	reg = <0x44>;
  	repeatability = <2>;
  };

  /* SCD43: no compatible of its own; SCD41 command set, variant not checked */
  scd4x: scd4x@62 {
  	compatible = "sensirion,scd41";
  	reg = <0x62>;
  	mode = <1>;
  };

  bme688: bme680@76 {
  	compatible = "bosch,bme680";
  	reg = <0x76>;
  };
  ```

- `uart20` on P1.10 (TX) and P1.12 (RX), 115200 baud, as `zephyr,console`. The node is
  enabled; `CONFIG_SERIAL=n` in the defconfig keeps the driver out unless a build asks.
- `leds` with the status LED on `gpio2` pin 4, active high; `buttons` with the button on
  `gpio0` pin 1, pull-up, active low; aliases `led0`, `sw0`, `watchdog0`. `gpio0`,
  `gpio1`, `gpio2` and both GPIOTE instances enabled.
- No PMIC, battery, second I2C bus or load switch.

App files for it: `boards/bl54l15u_usb_co2_nrf54l15_cpuapp.overlay` (`boot-led` alias,
`bt_hci_controller` and `ieee802154` enabled) and `.conf` (`CONFIG_STCC4_ENABLE=n`).

New `prj_extra_uart.conf`: console and logging on the UART, for the debug adapter. The
RTT conf works on this board too. MCUboot's UART logging already has an overlay
(`sysbuild/mcuboot_extra_uart.conf`); the README gives the command that chains it.

### USB board as a Matter router

- Thread: full Thread device (`OPENTHREAD_FTD` and the Nordic FTD library), 8 dBm
  transmit power (the module's maximum; the board is not on a battery).
- ICD off: `CHIP_ENABLE_ICD_SUPPORT`, `CHIP_ICD_LIT_SUPPORT` and
  `CHIP_ICD_REPORT_ON_ACTIVE_MODE` all default on only for 2026v3. (In the hygrometer the
  last two default on regardless, which the prototype found.)
- Identity: product ID 32783, product name and BLE name "CO2 Sensor".
- Its own data model, `src/default_zap/usb_co2`, which is 2026v3's with three changes:
  - the ICD Management cluster removed;
  - Power Source wired instead of battery: feature map 1, `WiredCurrentType` DC, the
    battery attributes removed;
  - endpoint 1 an Air Quality Sensor (0x002C) instead of a Temperature Sensor: the Air
    Quality cluster added with all four optional levels, Pressure removed (that device
    type does not list it, and indoor pressure tracks the weather). Identify, Mode Select,
    Temperature, Relative Humidity and CO2 concentration stay; Mode Select is an extra
    cluster for that device type, kept because only Home Assistant uses it. The BME68x is
    still read for the SCD43's pressure compensation.

  It is made from a copy of 2026v3's file and regenerated with the ZAP tool. The check is
  the build and the diff of the regenerated `.matter` file against 2026v3's, which must
  show only those three changes.
- The air quality rating comes from CO2 alone (`APP_MATTER_AIR_QUALITY`, on for USB
  boards): Good, Fair and Moderate up to EN 16798-1:2019 Annex B categories I-III (550,
  800 and 1350 ppm above outdoor air, taken as `APP_CO2_RECAL_TARGET_PPM`), Poor to the
  German Environment Agency's 2000 ppm guide value, Very Poor to the 5000 ppm 8-hour
  occupational limit (OSHA PEL), Extremely Poor above. Unknown while CO2 is invalid.
- `app_task.cpp`: the battery attribute writes and the fuel gauge init are compiled only
  for boards with a battery (a Kconfig symbol, on for 2026v3).
- Button and LED work as on 2026v3 through the DK library: a tap opens commissioning,
  a 6 s hold factory resets, the LED pulses while a commissioning window is open.
- Power management settings stay as on 2026v3. A router's receiver is always on; what
  else can sleep still should, since heat from the regulator reaches the SHT4x (board
  README 5.9).

### DevKit 2026v2 as the USB board's stand-in

It runs the USB board's code: the router settings above, the `usb_co2` data model, the
SCD43 path, no STCC4, and no battery reporting. The DevKit has a charger and fuel gauge,
but the stand-in exists to test the USB board, not the DevKit (my call).

- Identity: product ID 32784, product name and BLE name "CO2 Sensor DevKit" (my call). A
  shared product ID would let a controller offer a DevKit image to a USB board once its
  version is higher.
- `bl54l15u_devkit` builds only as 2026v2 (the board's default revision); 2026v1 fails at
  configure time like the other unsupported boards.
- App files `boards/bl54l15u_devkit_nrf54l15_cpuapp_2026v2.overlay` and `.conf`. The
  exact file names follow Zephyr's per-revision rules (memory note on board revisions).
  - The three sensors with the node labels the code expects (`sht4x`, `scd4x`, `bme688`)
    on `i2c20`, beside the PMIC: Dan wired the SCD43 to Qwiic J1 (2026-12-07), so it runs
    off the nRF's own buck rail. The first bring-up step is a scan of both buses, which
    confirms where the SHT45 and BME680 are and gives the BME680's address. A sensor
    found on J8 goes under `i2c21`, with `npm1304_ldo2` on at boot in load switch mode
    and a start-up delay (SCD4x power-up is 30 ms) before the sensor drivers initialize.
  - The charger's VBUS limit raised to 500 mA (my call): at 100 mA, the SCD43's 205 mA
    peaks on the buck plus the radio are fed from the battery or brown out VSYS.
  - `boot-led` alias as on the USB board. Button SW1 (P0.00) and the red LED (P2.08) are
    already `sw0` and `led0` in the board files.
  - The `.conf` turns on what the PMIC parts above need (MFD, regulator, charger
    drivers), not the fuel gauge, and sets `CONFIG_STCC4_ENABLE=n`.
- Through the nRF54 DK's J-Link, as for the hygrometer: `west ncs-provision` for the KMU
  keys if MCUboot FIH_PANICs, `west flash`, `provision.py --flash` with product ID 32784,
  and logs over RTT (`prj_extra_rtt.conf`). No UART on the DevKit (my call: the DK's
  J-Link reads RTT without halting the CPU).

### SCD43 path

New `src/sensor/scd4x_co2.cpp` and `scd4x_co2.h`, compiled when `CONFIG_SCD4X` is set
(Zephyr sets it when the devicetree has an enabled SCD4x node).

The CO2 reading becomes sensor neutral, since two sensors now sit behind it:

```cpp
struct co2_reading { uint16_t co2_ppm; bool valid; bool self_test_failed; }; /* was stcc4_reading */
/* in sensor_state: have_co2, co2                                    was have_stcc4, stcc4 */

enum co2_state sensor_co2_state(void);                  /* answers for either sensor */
void scd4x_co2_request_recal(uint16_t target_ppm);      /* new, SCD43 only */
void scd4x_co2_request_factory_reset(void);             /* new, SCD43 only */
```

`self_test_failed` stays false on the SCD43, whose self-test is not run. `main`'s STCC4
request calls stay as they are; `zcl_callbacks.cpp` calls them or the SCD43's, according
to which sensor the build has, and the Mode Select follows `sensor_co2_state()` as it
does today, a request not yet taken up counting as started.

As on the STCC4, the maintenance is split in two: a pure step machine,
`src/sensor/scd4x_model.h` (no driver calls, tested on the host), and the driver calls in
`scd4x_co2.cpp`, one step per cycle on the measurement loop's thread (the Matter thread,
where the Mode Select writes also arrive). A request is handed over through an atomic,
as on the STCC4.

Reading, every cycle:

1. If the BME68x reading is valid, convert it to whole hPa; if within 700 to 1200, set
   `SENSOR_ATTR_SCD4X_AMBIENT_PRESSURE`. A failure is logged and does not fail the read.
   The pressure is the previous cycle's (the BME68x is read after the CO2 sensor).
2. `sensor_sample_fetch`. An error marks the reading invalid.
3. Read `SENSOR_CHAN_CO2`. 0 means no sample yet: invalid. Otherwise stored and valid.
4. For the two cycles after the sensor has been restarted (recalibration, factory
   reset), the reading is invalid: the driver cannot say whether a fetch read a new
   sample, and the old one would otherwise be reported as fresh.

The CO2 divisor does not apply to the SCD43: it measures by itself and a fetch is one
short I2C exchange. The SCD4x's own temperature and humidity are not used.

Maintenance, one step per cycle:

- **Recalibrate.** On a request the state becomes Recalibrate and normal measurement
  continues for 3 minutes (6 cycles at 30 s; derived from the interval), with CO2 still
  reported. Then `scd4x_forced_recalibration` runs with
  `CONFIG_APP_CO2_RECAL_TARGET_PPM`, the result and the correction are logged, and the
  state returns to Measure whether it succeeded or not. The wait starts at the request,
  so the user puts the sensor in outdoor air first and then selects the mode.
- **Factory reset.** On the next cycle `scd4x_factory_reset` runs and the state returns
  to Measure. It erases the forced recalibration and the self-calibration history. There
  is no long warm-up as on the STCC4.
- **A failed operation leaves the sensor stopped** (Constraints). The code then restarts
  it through the driver's public interface: a `sensor_attr_get` of the self-calibration
  enable attribute, used only for its stop-and-restart side effect, with a comment
  saying so. Until that returns 0 the reading is invalid and the restart is tried again
  each cycle. Without this, a failed recalibration would report the last sample as
  fresh until reboot.
- A request while another is pending or running is dropped, as on the STCC4, and the
  Mode Select veto in `zcl_callbacks.cpp` works unchanged through `sensor_co2_state`.
  A request when the SCD43 did not answer at boot is refused, so the Mode Select never
  sticks on an operation that cannot run.
- The two calls block the Matter thread for about 1 s and 1.7 s (0.5 s more on a
  failure). Thread routing runs on
  its own thread, and these are rare and started by the user (my call to accept that
  rather than add a thread).
- Automatic self-calibration stays at the sensor's default (on).

Mode Select labels depend on the sensor. The STCC4's stay as they are. For the SCD43:
"Recalibrate (after 3 min in outdoor air)" and "Factory Reset" (wording left to the
builder). `CONFIG_APP_CO2_RECAL_TARGET_PPM` applies to both sensors; the STCC4-only
options stay under `STCC4_ENABLE`.

Changes to `sensor_reading.cpp` besides the renames: `sensor_init` and
`sensor_read_cycle` call the SCD4x code when it is built, and the STCC4's statics
(`stcc4_ctl`, `stcc4_request`) are guarded by `CONFIG_STCC4_ENABLE` as well as the
`bme688` node, since the USB board is
the first with that node and no STCC4. Our own sources must build without warnings.

### Tests

`SW/co2_sensor/tests/`:

- `stcc4`, copied from the hygrometer.
- New `scd4x`, arranged like `stcc4`: it tests `scd4x_model.h` alone on
  `qemu_cortex_m3`. It checks:
  - with no request, every cycle measures;
  - recalibration: the step machine asks for the recalibration only after 3 minutes of
    measuring cycles, with the target; the state is Recalibrate until then and Measure
    after, on success and on failure;
  - factory reset: asked for once, on the next cycle, then Measure;
  - a failed recalibration or factory reset is followed by the restart; no reading is
    taken until the restart succeeds, and a failed restart is retried the next cycle;
  - a second request during an operation is dropped;
  - no reading for two cycles after a successful operation or restart, and a request
    made during those cycles still waits a full 3 minutes of measuring cycles;
  - the pressure range check: 700 and 1200 hPa pass, 699 and 1201 do not.

The driver calls in `scd4x_co2.cpp` (pressure before fetch, 0 ppm and fetch errors
invalid, a refused request when the sensor is absent) are short and are checked by
review and on DevKit #4.
The Zephyr driver and the I2C traffic are not emulated: that would test upstream code,
and only hardware can show that the SCD43 accepts it.

### CI and documents

- New `.github/workflows/co2_sensor.yml`, modeled on `hygrometer.yml`: for 2026v3 and the
  USB board a debug build (Matter with RTT logging) and a release build with clang-tidy;
  for the DevKit one debug build with RTT logging (never released, my call); plus the
  twister job on `co2_sensor/tests`. `hygrometer.yml` is unchanged.
- `SW/co2_sensor/README.md` covers the DevKit: wiring the sensors, the J-Link through the
  nRF54 DK, provisioning with product ID 32784.
- `SW/tidy.sh` hardcodes `hygrometer` in the path of the compile database. It gains an
  optional app name that defaults to `hygrometer`, so the hygrometer's workflow calls it
  as before. (The script is in that workflow's path filter, so this PR runs it too.)
- `HW/BL54L15μ_USB_CO2/README.md`, section 8: replace "whether Zephyr's SCD4x driver
  accepts the SCD43 is unchecked" with what was found.
- `SW/hygrometer/README.md`: one line pointing to the new app for 2026v3 Matter
  releases. The only edit under `SW/hygrometer`.
- `SW/co2_sensor/TODO.md` records: `CONFIG_BOOT_MAX_IMG_SECTORS=192` in
  `sysbuild/mcuboot.conf` is ignored with a Kconfig warning (MCUboot sizes it from the
  devicetree); the SCD43 items left out (fixed altitude, stopped-sensor detection); the
  DevKit board files' stale 2026v1 comments and the hygrometer devkit overlay's LDO1 for a
  bus that 2026v2 powers from LDO2.

### Checks before calling it done

- Twister: `co2_sensor/tests` pass on `qemu_cortex_m3`; the hygrometer's tests still
  pass.
- Builds, 2026v3 and the USB board: Matter debug with RTT, Matter release; USB board
  also Matter debug with the UART console. DevKit: Matter debug with RTT. A build with no
  radio conf, one for
  `bl54l15u_hygrometer` without `@2026v3`, and one for `bl54l15u_devkit@2026v1`, fail at
  configure time with the intended messages.
- USB board: the built devicetree shows the three sensors on `i2c21`, `uart20` on P1.10
  and P1.12, the LED on P2.04 and the button on P0.01; `.config` shows FTD, ICD off,
  product ID 32783, no MCUmgr.
- DevKit: the built devicetree shows the SCD43 on `i2c20` with the PMIC, the SHT45 and
  BME680 where the scan found them, the VBUS limit at 500 mA; `.config` shows FTD, ICD
  off, product ID 32784, no MCUmgr, no fuel gauge.
- On DevKit #4 (hardware, with Dan), in this order:
  1. the bus scan finds 0x44, 0x62 and the BME680;
  2. RTT shows the app's sensor init: SHT45, SCD43 and BME680 ready;
  3. the SCD43 gives a first nonzero CO2 sample about 30 s after start, then one every
     cycle, and the pressure write is accepted while it measures;
  4. commissioned into Home Assistant over BLE, it shows CO2, temperature, humidity and
     pressure, and Thread reports it as a router;
  5. a factory reset through Mode Select runs and CO2 comes back after two cycles;
  6. a forced recalibration after 3 minutes in outdoor air runs and logs its correction
     (Dan carries it outside);
  7. with the SCD43 unplugged at boot, CO2 reads unknown and a Recalibrate request leaves
     the Mode Select at Measure;
  8. no brown-out or reset over an hour of running.
- 2026v3 parity, new app against the hygrometer on `main`, Matter release:
  - `zephyr.dts` identical once comments are stripped (NCS 3.3.0 annotates each property
    with its source file, and those paths differ);
  - `src/default_zap/v3` identical (`diff -r`);
  - `.config` differs only by the removed app symbols, the MCUmgr symbols and what they
    selected, and the version; the differences are listed in the PR;
  - MCUboot's `.config` and devicetree identical, the devicetree compared the same way.
- The hygrometer's own builds are untouched (no file it builds from changes).
- Image sizes for all three boards, release and debug, recorded in the PR.

Once this PR's builds pass (hardware, with Dan, before any other unit takes 0.2.0): on
one 2026v3 unit, update from the hygrometer Matter release it runs (0.1.19 today) to
the new app over the air; it stays commissioned, reports as before, and Mode Select still
works; then update it once more to a second build of the new app.

### Pull request

One PR from `sw-co2-sensor-app`, cut from `origin/main` (Base), independent of the
warm-up layer. It does not depend on PR 34 (leak
2026v5): the new app leaves the leak code out. The copy is its own commit (files copied
unchanged), followed by the changes, so the review shows what differs from the
hygrometer rather than 4,000 new lines. Dan allowed commits on the branch (2026-11-24);
nothing is pushed until he asks.

## Left for hardware

The DevKit settles the SCD43 driver, the pressure write, recalibration, factory reset and
the router role. Left for the first USB board: all three sensors on one bus with the
internal pull-ups (the breakouts bring their own), the UART direction on P1.10/P1.12, the
LED and button, the radio with the SCD43 on the same LDO, and the board README's section
7 tests.

## Later

1. Zigbee on the USB board (own spec, prototype first).
2. Remove 2026v3 and the CO2 code from the hygrometer, which then is the leak sensor
   app and can take its rename.
3. SCD43: fixed-altitude fallback, stopped-sensor detection.

## Left to the builder

File-internal structure, names of statics and of the new Kconfig symbols, log and label
wording, the step machine's internal fields, how the configure-time refusals are written, the
names of the data model files under `usb_co2`, which log levels to trim if the
router's debug build stops linking, and how the DevKit's PMIC parts are switched on
(devicetree properties and Kconfig symbols).
