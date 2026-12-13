# CO2 Sensor App Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers-extended-cc:subagent-driven-development (recommended) or superpowers-extended-cc:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A new Matter-over-Thread app, `SW/co2_sensor`, forked from `SW/hygrometer` on `main`, that builds 2026v3 (STCC4, sleepy end device), the new USB CO2 board (SCD43, Thread router) and DevKit 2026v2 (the USB board's stand-in), and is proven on DevKit #4.

**Architecture:** The hygrometer is copied unchanged in one commit, then trimmed and changed. One Kconfig symbol, `APP_USB_POWERED` (on for the USB board and the DevKit), switches cadence, router role, ICD, battery reporting and data model. The SCD43 follows `main`'s STCC4 pattern: a pure step machine (`src/sensor/scd4x_model.h`, host-tested) decides one maintenance step per measurement cycle, and `src/sensor/scd4x_co2.cpp` carries it out through Zephyr's `scd4x` driver on the Matter thread. `main`'s STCC4 code stays as it is, beside it.

**Tech Stack:** Zephyr / nRF Connect SDK 3.3.0, Matter (CHIP) over OpenThread, nRF54L15, ztest + twister on `qemu_cortex_m3`, ZAP.

**Spec:** `docs/superpowers/specs/2026-11-24-co2-sensor-app-design.md` (revised 2026-12-09, approved by Dan).

## Global Constraints

- `<checkout>` is the embedded checkout the work runs in: on t1 (Linux, from 2026-12-11) the main checkout `~/git/danstiner/embedded`; on the Mac it was the worktree `.claude/worktrees/co2-sensor-app`. Work on branch `sw-co2-sensor-app` (rebased onto `origin/main` `69c9310` on 2026-12-11). Commits are allowed on this branch; nothing is pushed unless Dan asks. Every commit message ends with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.
- Toolchain: in every shell command, first run the NCS v3.3.0 environment block for this machine from memory `ncs-toolchain-shell-env`. Build directories go in the session scratchpad (`<scratchpad>/co2/<name>`), never in the repo.
- Run `west` from `<checkout>/SW`, the west workspace (in a git worktree there is none: run it from the main checkout's `SW` with the same arguments). With `A=<checkout>/SW/co2_sensor` and `$B` a scratchpad build dir:
  - Matter release: `west build -p -b <board> -s $A -d $B -- -DBOARD_ROOT=$A/.. -DEXTRA_CONF_FILE="prj_extra_release.conf;prj_extra_matter.conf" -DSB_EXTRA_CONF_FILE=sysbuild_extra_matter.conf`
  - Matter debug, RTT: `west build -p -b <board> -s $A -d $B -- -DBOARD_ROOT=$A/.. -DEXTRA_CONF_FILE="prj_extra_rtt.conf;prj_extra_matter.conf" -DSB_EXTRA_CONF_FILE=sysbuild_extra_matter.conf -Dmcuboot_EXTRA_CONF_FILE="$A/sysbuild/mcuboot.conf;$A/sysbuild/mcuboot_extra_rtt.conf"` (both MCUboot confs: memory `hygrometer-mcuboot-extra-conf-suppresses-base`)
  - Boards: `bl54l15u_hygrometer@2026v3/nrf54l15/cpuapp`, `bl54l15u_usb_co2/nrf54l15/cpuapp`, `bl54l15u_devkit@2026v2/nrf54l15/cpuapp`.
  - Host tests: `west twister -p qemu_cortex_m3 -T $A/tests -O <scratchpad>/co2/twister-out --inline-logs -v` (CI's platform; it needs `qemu-system-arm`). On Linux without QEMU, `-p native_sim` runs the same tests; say which platform ran.
- Signing uses the untracked `SW/keys/dev.pem`; its public half is the tracked `SW/keys/dev.pub`.
- Do not change anything under `SW/hygrometer` except the one README line in Task 11, and nothing under `SW/boards/local/bl54l15u_hygrometer`, `SW/boards/local/bl54l15u_devkit` or `SW/boards/local/bl54l15u_partitions.dtsi`.
- Format C/C++ with the toolchain's clang-format (memory `no-fluff-comments`). Comments only for non-obvious hardware behavior or *why*; American English. The app's own sources build without warnings.
- Identity: 2026v3 keeps product ID 32780, product and BLE name "Hygrometer", and `src/default_zap/v3` byte for byte. USB board: 32783, "CO2 Sensor". DevKit: 32784, "CO2 Sensor DevKit". `VERSION` 0.2.0.
- No flashing of any deployed 2026v3 unit. Hardware work is DevKit #4 only, through the J-Link on Dan's nRF54 DK, with Dan.

**User decisions (already made):**
- Separate app forked from `SW/hygrometer`; Matter now, Zigbee later in its own spec; no BTHome (2026-11-23).
- Copy-fork: the hygrometer is untouched (2026-11-23).
- USB board measures every 30 s; MCUmgr over BLE cut; SCD43 recalibration and factory reset in (2026-11-23).
- Fork from `main`; the STCC4 stack is brought in "as needed" (2026-12-09; done by the 2026-12-11 rebase below).
- Data model changes are allowed where truly needed, with Dan's OK (2026-12-09).
- DevKit #4 (2026v2) is the bench stand-in; the SCD43 is on Qwiic J1 (2026-12-07); debugging goes through the J-Link on Dan's nRF54 DK (2026-12-09).
- Commits on `sw-co2-sensor-app` are allowed; nothing is pushed until Dan asks (2026-11-24).
- PR 28 and #36 merged; rebase onto `main` and redo the copy before any code changes (2026-12-11).
- The STCC4 warm-up layer keeps its fixed timer (option a) and goes out as its own hygrometer PR; it is ported to `co2_sensor` if it merges after this branch is cut (2026-12-11).

## Review Focus

1. SCD43 missing or not ready at boot (unplugged on #4): CO2 reports null, and a Recalibrate or Factory Reset request is refused instead of leaving Mode Select stuck. Checks: review of `scd4x_co2_request_*` (Task 6) and the unplugged-at-boot criterion in Task 9.
2. One I2C error on a shared bus (the DevKit's sensors share `i2c20` with the PMIC): one invalid cycle, then valid again; nothing about the failure outlives the cycle. Check: review of `scd4x_co2_read` (Task 6).
3. Pressure exactly at the driver's limits (700 and 1200 hPa) is written; 699 and 1201 are not. Test: `test_pressure_bounds` (Task 6).
4. A request arriving during the two no-reading cycles after a restart still waits a full 3 minutes of measuring. Test: `test_request_during_skip_waits_full_recal` (Task 6).
5. 2026v3 in the new app differs from the hygrometer's 2026v3 only where the spec says. Check: the parity step in Task 2.

## Execution order

0, 1, 3, 2, 4, 5, 6, 7, 8, 9, 10, 11, 12. Task 3 runs before Task 2 because Task 2's `Kconfig` names `BOARD_BL54L15U_USB_CO2`, which Task 3's board files define. Task 0 is done (the commit that adds this plan).

---

### Task 0: Commit spec and plan on the branch

**Goal:** The spec and this plan are the first commit on `sw-co2-sensor-app`.

**Files:**
- Create: `docs/superpowers/specs/2026-11-24-co2-sensor-app-design.md`
- Create: `docs/superpowers/plans/2026-12-09-co2-sensor-app.md`, `docs/superpowers/plans/2026-12-09-co2-sensor-app.md.tasks.json`

**Acceptance Criteria:**
- [ ] `git log -1 --stat` on `sw-co2-sensor-app` shows exactly these three files.

**Verify:** `git log -1 --stat` → three files under `docs/superpowers/`.

**Steps:**
- [ ] **Step 1: Commit** — `git add docs/superpowers && git commit -m "docs: CO2 sensor app design and plan"` (with the Co-Authored-By line).

---

### Task 1: Copy the hygrometer into `SW/co2_sensor` unchanged

**Goal:** One commit that adds the files the new app starts from, byte-identical to `SW/hygrometer` on `main`, so later diffs show only what changed.

**Files:**
- Create under `SW/co2_sensor/`, copied from `SW/hygrometer/`: `.gitignore`, `CMakeLists.txt`, `Kconfig`, `Kconfig.sysbuild`, `VERSION`, `prj.conf`, `prj_extra_matter.conf`, `prj_extra_production.conf`, `prj_extra_release.conf`, `prj_extra_rtt.conf`, `prj_extra_shell.conf`, `sysbuild.conf`, `sysbuild_extra_matter.conf`, `sysbuild_extra_production.conf`, `sysbuild/` (all four files), `boards/bl54l15u_hygrometer_nrf54l15_cpuapp.conf`, `boards/bl54l15u_hygrometer_nrf54l15_cpuapp.overlay`, `src/battery_model.inc`, `src/matter/*` (including `sensor_faults.{cpp,h}`), `src/sensor/{sensor_reading.cpp,sensor_reading.h,sht4x.h,stcc4.cpp,stcc4.h,stcc4_model.h}`, `src/default_zap/v3/**`, `tests/stcc4/**`.
- Left out: `README.md`, `TODO.md` (written fresh in Task 11), `sysbuild.cmake` (nrf54l15dk only), `boards/` files for the devkit, nrf54l15dk and 2026v4, `boards/matter.overlay`, `dts/`, `src/bthome/`, `src/sensor/leak*`, `src/default_zap/v4/`, `tests/leak/`, all `build*` directories.

**Acceptance Criteria:**
- [ ] `diff -r` of every copied file against `SW/hygrometer` shows no difference.
- [ ] The commit touches only `SW/co2_sensor/`.

**Verify:** `for f in $(cd SW/co2_sensor && git ls-files); do cmp SW/co2_sensor/$f SW/hygrometer/$f; done` → no output.

**Steps:**
- [ ] **Step 1: Copy the listed files** with `git ls-files` from `SW/hygrometer` filtered to the list (never copy untracked build directories).
- [ ] **Step 2: `git add SW/co2_sensor`, then run the verify command** (`git ls-files` only lists staged files).
- [ ] **Step 3: Commit** — `co2_sensor: copy the hygrometer app unchanged`; the body lists what was left out and why.

---

### Task 2: 2026v3 builds from the new app

**Goal:** `co2_sensor` builds a Matter image for `bl54l15u_hygrometer@2026v3` that matches the hygrometer's 2026v3 except where the spec allows, without MCUmgr, at version 0.2.0, and it refuses unsupported boards and radio-less builds at configure time.

**Files:**
- Modify: `SW/co2_sensor/CMakeLists.txt`, `SW/co2_sensor/Kconfig`, `SW/co2_sensor/prj.conf`, `SW/co2_sensor/prj_extra_release.conf`, `SW/co2_sensor/VERSION`, `SW/co2_sensor/tests/stcc4/testcase.yaml`, `SW/co2_sensor/boards/bl54l15u_hygrometer_nrf54l15_cpuapp.conf`, `SW/co2_sensor/boards/bl54l15u_hygrometer_nrf54l15_cpuapp.overlay`, `SW/co2_sensor/src/matter/app_task.cpp`, `SW/co2_sensor/src/matter/app_task.h`, `SW/co2_sensor/src/matter/main.cpp` (only where they reference leak code)

**Acceptance Criteria:**
- [ ] 2026v3 Matter release and Matter RTT debug link.
- [ ] `.config` of the release build: `CONFIG_MCUMGR` unset, `CONFIG_CHIP_OTA_REQUESTOR=y`, `CONFIG_CHIP_DEVICE_PRODUCT_ID=32780`, `CONFIG_BT_DEVICE_NAME="Hygrometer"`, `CONFIG_APP_MEASUREMENT_INTERVAL_SEC=60`, `CONFIG_APP_CO2_INTERVAL_DIVISOR=2`, `CONFIG_APP_PRESSURE_INTERVAL_DIVISOR=30`, `CONFIG_IMG_ERASE_PROGRESSIVELY=y`; the build produces `matter.ota`.
- [ ] Parity with `SW/hygrometer` on `main`, both Matter release for 2026v3 (the hygrometer built with `-DEXTRA_DTC_OVERLAY_FILE=boards/matter.overlay` as its README says): `zephyr.dts` identical once comments are stripped; `diff -r` of `src/default_zap/v3` empty; app `.config` differs only by removed app symbols (leak, buzzer, BTHome), MCUmgr symbols and what they selected, the version, and `APP_USB_POWERED`; MCUboot `.config` and devicetree identical (devicetree compared the same way). The differences are saved for the PR body.
- [ ] `west build` without `prj_extra_matter.conf` fails at configure time with a message naming `prj_extra_matter.conf` and `sysbuild_extra_matter.conf`.
- [ ] `west build -b bl54l15u_hygrometer/nrf54l15/cpuapp` (no revision, so 2026v4) and `-b nrf54l15dk/nrf54l15/cpuapp` fail at configure time with a message listing the three supported boards.

**Verify:** the two builds above, twister on `$A/tests` (stcc4 passes), plus `grep -E "^CONFIG_(MCUMGR|CHIP_OTA_REQUESTOR|CHIP_DEVICE_PRODUCT_ID|BT_DEVICE_NAME|APP_MEASUREMENT_INTERVAL_SEC|APP_CO2_INTERVAL_DIVISOR|APP_PRESSURE_INTERVAL_DIVISOR)=" $B/co2_sensor/zephyr/.config` → the values above, and `ls $B/matter.ota`.

**Steps:**
- [ ] **Step 1: `CMakeLists.txt`.** `project(co2_sensor)`. Remove the leak sources and the whole BTHome `else()` branch. After `find_package(Zephyr …)`: `message(FATAL_ERROR …)` unless `CONFIG_APP_USE_MATTER`, naming both conf files; and `message(FATAL_ERROR …)` unless the build is one of `bl54l15u_hygrometer` with `BOARD_REVISION` `2026v3`, `bl54l15u_usb_co2`, or `bl54l15u_devkit` with `BOARD_REVISION` `2026v2`.
- [ ] **Step 2: `Kconfig`.** Remove `APP_LEAK_SENSOR`, `APP_LEAK_THRESHOLD_MV`, `APP_BUZZER`, `APP_MATTER_LEAK` and every `if APP_LEAK_SENSOR` default. Add, outside `if APP_USE_MATTER`:

  ```kconfig
  config APP_USB_POWERED
  	bool "Board runs from USB: Thread router, no ICD, no battery reporting"
  	default y if BOARD_BL54L15U_USB_CO2 || BOARD_BL54L15U_DEVKIT
  ```

  Cadence defaults become per board: `APP_MEASUREMENT_INTERVAL_SEC` `default 30 if APP_USB_POWERED`, `default 60`; `APP_CO2_INTERVAL_DIVISOR` `default 1 if APP_USB_POWERED`, `default 2`; `APP_PRESSURE_INTERVAL_DIVISOR` `default 1 if APP_USB_POWERED`, `default 30`. `BT_DEVICE_NAME` and `CHIP_DEVICE_PRODUCT_NAME`: `"CO2 Sensor DevKit" if BOARD_BL54L15U_DEVKIT`, `"CO2 Sensor" if BOARD_BL54L15U_USB_CO2`, else `"Hygrometer"`. `CHIP_DEVICE_PRODUCT_ID`: `32784 if BOARD_BL54L15U_DEVKIT`, `32783 if BOARD_BL54L15U_USB_CO2`, `32780`. The zap path stays v3 here; Task 5 adds the `usb_co2` branch.
- [ ] **Step 3: `prj.conf`.** Delete the `CONFIG_MCUMGR*`, `CONFIG_IMG_MANAGER`, `CONFIG_BT_L2CAP_TX_MTU`, `CONFIG_BT_BUF_ACL_*` lines and any other line in that block whose value Matter or sysbuild already sets, keeping `CONFIG_IMG_ERASE_PROGRESSIVELY=y`; the 2026v3 `.config` diff decides (only MCUmgr symbols and their selections may change). Delete `CONFIG_APP_MEASUREMENT_INTERVAL_SEC=10`. Move `CONFIG_MFD`, `CONFIG_WATCHDOG`, `CONFIG_REGULATOR`, `CONFIG_NRF_FUEL_GAUGE` into `boards/bl54l15u_hygrometer_nrf54l15_cpuapp.conf`.
- [ ] **Step 4: `prj_extra_release.conf`.** Delete the three cadence lines (`APP_MEASUREMENT_INTERVAL_SEC`, `APP_CO2_INTERVAL_DIVISOR`, `APP_PRESSURE_INTERVAL_DIVISOR`).
- [ ] **Step 5: Board overlay.** Add `&ieee802154 { status = "okay"; };` to `boards/bl54l15u_hygrometer_nrf54l15_cpuapp.overlay`; it replaces the deleted `boards/matter.overlay`.
- [ ] **Step 6: Leak references.** Remove `CONFIG_APP_MATTER_LEAK` code from `app_task.{h,cpp}` and `main.cpp` (and `leak.h` includes).
- [ ] **Step 6b: `tests/stcc4/testcase.yaml`**: scenario renamed `co2_sensor.sensor.stcc4`; twister on `$A/tests` passes.
- [ ] **Step 7: `VERSION`** → `VERSION_MAJOR = 0`, `VERSION_MINOR = 2`, `PATCHLEVEL = 0`, `VERSION_TWEAK = 0`, `EXTRAVERSION = dev`.
- [ ] **Step 8: Build and check.** Both 2026v3 builds, the `.config` greps, the three configure-time refusals, then the parity comparison against a hygrometer build of `<checkout>/SW/hygrometer` (`-s` pointed at it, `-DEXTRA_DTC_OVERLAY_FILE=boards/matter.overlay`). Save the `.config` diff to the scratchpad for Task 12.
- [ ] **Step 9: Commit** — `co2_sensor: build 2026v3 Matter without MCUmgr, cadence per board`.

---

### Task 3: Board definition `bl54l15u_usb_co2`

**Goal:** A Zephyr board for the USB CO2 board 2026v1, modeled on `bl54l15u_hygrometer`, with the shared partitions.

**Files:**
- Create in `SW/boards/local/bl54l15u_usb_co2/`: `board.yml`, `board.cmake`, `Kconfig.bl54l15u_usb_co2`, `Kconfig.defconfig`, `bl54l15u_usb_co2_nrf54l15_cpuapp.dts`, `bl54l15u_usb_co2-pinctrl.dtsi`, `bl54l15u_usb_co2_nrf54l15_cpuapp_defconfig`, `dts/bindings/vendor-prefixes.txt`

**Acceptance Criteria:**
- [ ] No revisions in `board.yml`; runners as the hygrometer board (`jlink`, `nrfutil`, the `--recover` run_once group).
- [ ] DTS includes `../bl54l15u_partitions.dtsi` and carries the hygrometer board's `cpuapp_sram`, `lfxo` (internal, 9000 fF), `hfxo` (internal, 15000 fF), `regulators`/`vregmain` DCDC, `radio`, `grtc`, `clock`, `temp`, chosen nodes.
- [ ] `i2c21`: SDA P1.14, SCL P1.04, `bias-pull-up` in default and sleep states, `I2C_BITRATE_STANDARD`, children with the node labels the code uses: `sht4x: sht4x@44` (`sensirion,sht4x`, `repeatability = <2>`), `scd4x: scd4x@62` (`sensirion,scd41`, `mode = <1>`, comment that the SCD43 has no compatible of its own), `bme688: bme680@76` (`bosch,bme680`).
- [ ] `uart20`: TX P1.10, RX P1.12, 115200, `status = "okay"`, `zephyr,console` chosen; defconfig `CONFIG_SERIAL=n`.
- [ ] `leds`/`red_led`-style node on `gpio2` pin 4 active high as `led0`; `buttons` (`gpio-keys`) with the button on `gpio0` pin 1, `GPIO_PULL_UP | GPIO_ACTIVE_LOW`, `INPUT_KEY_0`, as `sw0`; `watchdog0 = &wdt31`; `gpio0`, `gpio1`, `gpio2`, `gpiote20`, `gpiote30` okay. No PMIC, no `i2c20`.

**Verify:** after Task 5 the USB build's `zephyr.dts` shows these nodes; here, `west build -b bl54l15u_usb_co2/nrf54l15/cpuapp -d $B -s $ZEPHYR_BASE/samples/basic/blinky -- -DBOARD_ROOT=$A/..` from the main `SW` workspace → builds, and `grep -A3 "scd4x@62\|uart@c6000\|leds {" $B/zephyr/zephyr.dts` shows the nodes. (Pin muxing for UARTE20: confirm the node name in the built DTS.)

**Steps:**
- [ ] **Step 1: Write the board files**, copying structure and comments' style from `SW/boards/local/bl54l15u_hygrometer` (header comment lists the hardware and cites `HW/BL54L15μ_USB_CO2/README.md` section 5.7 for pins).
- [ ] **Step 2: Build blinky for the board** (verify command) and inspect `zephyr.dts`.
- [ ] **Step 3: Commit** — `boards: bl54l15u_usb_co2 for the USB CO2 board 2026v1`.

---

### Task 4: `usb_co2` data model

**Goal:** `src/default_zap/usb_co2/` holds 2026v3's data model with ICD Management removed from endpoint 0 and Power Source switched to wired, regenerated with ZAP.

**Files:**
- Create: `SW/co2_sensor/src/default_zap/usb_co2/co2_sensor.zap`, `co2_sensor.matter`, `zap-generated/*` (from `west zap-generate`)

**Acceptance Criteria:**
- [ ] `diff src/default_zap/v3/hygrometer.matter src/default_zap/usb_co2/co2_sensor.matter` shows only: the ICD Management server cluster gone from endpoint 0 (and its client/descriptor list entries), Power Source with `FeatureMap` 1 (WIRED), `WiredCurrentType` present with default 1 (DC), and the battery attributes (`BatVoltage`, `BatPercentRemaining`, `BatChargeLevel`, `BatReplacementNeeded`, `BatReplaceability`, and any other `Bat*` present in v3) removed.
- [ ] Endpoint 1 clusters unchanged: Identify, Descriptor, Temperature, Pressure, Relative Humidity, CO2 Concentration, Mode Select.
- [ ] `src/default_zap/v3` unchanged.

**Verify:** the `diff` above, read line by line; `git diff --stat src/default_zap/v3` → empty.

**Steps:**
- [ ] **Step 1: Copy** `v3/hygrometer.zap` to `usb_co2/co2_sensor.zap`.
- [ ] **Step 2: Edit** the copy (`west zap-gui -z src/default_zap/usb_co2/co2_sensor.zap`, or a JSON edit of the `.zap`): disable the ICD Management server cluster on the root endpoint type; Power Source: `FeatureMap` default 1, enable `WiredCurrentType` (default 1), disable every battery attribute.
- [ ] **Step 3: Generate** — `west zap-generate -z src/default_zap/usb_co2/co2_sensor.zap` (it may download the ZAP tool on first use; that is the project's documented workflow).
- [ ] **Step 4: Check the `.matter` diff** against the acceptance criteria.
- [ ] **Step 5: Commit** — `co2_sensor: usb_co2 data model (no ICD, wired power)`.

---

### Task 5: USB board as a Matter router

**Goal:** The USB board builds Matter release, RTT debug and UART debug images as a Thread router with its own identity and data model, no battery reporting, and no STCC4.

**Files:**
- Modify: `SW/co2_sensor/Kconfig`, `SW/co2_sensor/src/matter/app_task.cpp`, `SW/co2_sensor/src/sensor/sensor_reading.cpp`
- Create: `SW/co2_sensor/boards/bl54l15u_usb_co2_nrf54l15_cpuapp.overlay`, `SW/co2_sensor/boards/bl54l15u_usb_co2_nrf54l15_cpuapp.conf`, `SW/co2_sensor/prj_extra_uart.conf`

**Acceptance Criteria:**
- [ ] USB board Matter release, RTT debug and UART debug (`prj_extra_uart.conf;prj_extra_matter.conf`) link; 2026v3 release still links with an unchanged `.config` apart from Task 2's.
- [ ] USB `.config`: `CONFIG_OPENTHREAD_FTD=y`, `CONFIG_OPENTHREAD_NORDIC_LIBRARY_FTD=y`, `CONFIG_CHIP_ENABLE_ICD_SUPPORT` unset, `CONFIG_CHIP_ICD_LIT_SUPPORT` unset, `CONFIG_CHIP_ICD_REPORT_ON_ACTIVE_MODE` unset, `CONFIG_OPENTHREAD_DEFAULT_TX_POWER=8`, `CONFIG_CHIP_DEVICE_PRODUCT_ID=32783`, `CONFIG_STCC4_ENABLE` unset, `CONFIG_SCD4X=y`, `CONFIG_NRF_FUEL_GAUGE` unset, `CONFIG_MCUMGR` unset, `CONFIG_NCS_SAMPLE_MATTER_ZAP_FILE_PATH` ends in `usb_co2/co2_sensor.zap`.
- [ ] USB `zephyr.dts`: the three sensors on `i2c21`, `uart20` on P1.10/P1.12 as console, LED P2.04, button P0.01, `ieee802154` and `bt_hci_controller` okay.
- [ ] No warnings from `SW/co2_sensor/src` in any of these builds.
- [ ] Signed image sizes for all USB builds recorded in the scratchpad.

**Verify:** the three USB builds; `grep` of the `.config` symbols above; `grep -c "warning:" ` over the build logs filtered to `co2_sensor/src` → 0.

**Steps:**
- [ ] **Step 1: `Kconfig`** inside `if APP_USE_MATTER`, ours first so they win:

  ```kconfig
  choice OPENTHREAD_NORDIC_LIBRARY_CONFIGURATION
  	default OPENTHREAD_NORDIC_LIBRARY_FTD if APP_USB_POWERED
  	default OPENTHREAD_NORDIC_LIBRARY_MTD
  endchoice
  choice OPENTHREAD_DEVICE_TYPE
  	default OPENTHREAD_FTD if APP_USB_POWERED
  	default OPENTHREAD_MTD
  endchoice
  ```

  `CHIP_ENABLE_ICD_SUPPORT`, `CHIP_ICD_LIT_SUPPORT`, `CHIP_ICD_REPORT_ON_ACTIVE_MODE`: `default n if APP_USB_POWERED` then `default y` (a bare `default y if !APP_USB_POWERED` falls through to NCS's own `default y`). `OPENTHREAD_DEFAULT_TX_POWER`: `default 8 if APP_USB_POWERED`, `default 0`. Zap path: `default "${APPLICATION_CONFIG_DIR}/src/default_zap/usb_co2/co2_sensor.zap" if APP_USB_POWERED`. `APP_MATTER_CO2`: `default y if STCC4_ENABLE || SCD4X`. `APP_CO2_RECAL_TARGET_PPM`: `depends on STCC4_ENABLE || SCD4X`, help mentions both sensors (`zcl_callbacks.cpp` uses it in every CO2 build).
- [ ] **Step 2: Board app files.** `.overlay`: `boot-led = &<led node>` alias, `&bt_hci_controller` and `&ieee802154` okay. `.conf`: `CONFIG_STCC4_ENABLE=n`.
- [ ] **Step 3: `prj_extra_uart.conf`**: console and logging on UART (`CONFIG_SERIAL=y`, `CONFIG_CONSOLE=y`, `CONFIG_UART_CONSOLE=y`, `CONFIG_LOG=y`, `CONFIG_LOG_BACKEND_UART=y`, `CONFIG_USE_SEGGER_RTT=n`, the same log buffer and `CONFIG_CHIP_LOG_SIZE_OPTIMIZATION` as `prj_extra_rtt.conf`). Header comment with the usage line, chaining `sysbuild/mcuboot.conf;sysbuild/mcuboot_extra_uart.conf`.
- [ ] **Step 4: `app_task.cpp`**: the Power Source battery writes compiled only `#if !defined(CONFIG_APP_USB_POWERED)`.
- [ ] **Step 5: `sensor_reading.cpp`**: the STCC4 statics (`stcc4_ctl`, `stcc4_request`) guarded by `HAVE_STCC4_BUS && CONFIG_STCC4_ENABLE`; `sensor_bus` stays defined whenever the `bme688` node is okay (the BME688 heater-off writes use it). The `i2c20` pinctrl declaration moves under the `npm2100_ldsw` guard it serves.
- [ ] **Step 6: Build all three USB variants and 2026v3 release**, check `.config`, `zephyr.dts`, warnings. If the RTT debug build does not link, lower log levels in `prj_extra_rtt.conf` only (record which); never change partitions.
- [ ] **Step 7: Commit** — `co2_sensor: USB board as a Matter router`.

---

### Task 6: SCD43 step machine and driver calls, with host tests

**Goal:** `src/sensor/scd4x_model.h` decides one SCD43 maintenance step per cycle and is tested on the host; `src/sensor/scd4x_co2.{h,cpp}` carries the steps out through Zephyr's `scd4x` driver; the CO2 reading gets sensor-neutral names across the app.

**Files:**
- Create: `SW/co2_sensor/src/sensor/scd4x_model.h`, `SW/co2_sensor/src/sensor/scd4x_co2.h`, `SW/co2_sensor/src/sensor/scd4x_co2.cpp`
- Create: `SW/co2_sensor/tests/scd4x/CMakeLists.txt`, `SW/co2_sensor/tests/scd4x/prj.conf`, `SW/co2_sensor/tests/scd4x/testcase.yaml`, `SW/co2_sensor/tests/scd4x/src/main.cpp`
- Modify (renames only): `SW/co2_sensor/src/sensor/sensor_reading.h`, `SW/co2_sensor/src/sensor/sensor_reading.cpp`, `SW/co2_sensor/src/matter/app_task.cpp`

**Interfaces** (used by Task 7):

```cpp
/* sensor_reading.h, renamed from stcc4_reading / have_stcc4 / stcc4 */
struct co2_reading { uint16_t co2_ppm; bool valid; bool self_test_failed; };
/* sensor_state: bool have_co2; struct co2_reading co2; */

/* scd4x_model.h: header-only static inline like stcc4_model.h; no driver calls */
#define SCD4X_REQ_NONE          0u
#define SCD4X_REQ_FACTORY_RESET UINT32_MAX /* any other value: recalibrate to that ppm */
#define SCD4X_RESTART_SKIP      2          /* cycles with no reading after a restart */
struct scd4x_ctl { enum co2_state state; uint16_t recal_target_ppm; uint8_t recal_wait; uint8_t skip; bool restart_owed; };
enum scd4x_step { SCD4X_STEP_MEASURE, SCD4X_STEP_SKIP, SCD4X_STEP_RESTART, SCD4X_STEP_FRC, SCD4X_STEP_FACTORY_RESET };
static inline enum scd4x_step scd4x_next_step(struct scd4x_ctl *c, uint32_t request, uint8_t recal_wait_cycles);
static inline void scd4x_step_done(struct scd4x_ctl *c, enum scd4x_step step, int err);
static inline bool scd4x_pressure_ok(int16_t pressure_hPa); /* 700..1200 hPa inclusive */

/* scd4x_co2.h */
void scd4x_co2_init(sensor_state &state);          /* have_co2 = device_is_ready(DEVICE_DT_GET(DT_NODELABEL(scd4x))) */
void scd4x_co2_read(sensor_state &state);          /* one cycle */
void scd4x_co2_request_recal(uint16_t target_ppm); /* refused (LOG_WRN) when absent or a request is pending */
void scd4x_co2_request_factory_reset(void);        /* same */
enum co2_state scd4x_co2_state(void);              /* a pending request counts, as sensor_co2_state() does for the STCC4 */
```

`scd4x_next_step`, in order (the caller has already taken the request out of the hand-off, so a request is either applied or dropped here):
1. `request != SCD4X_REQ_NONE` and state Measure: `SCD4X_REQ_FACTORY_RESET` → state Factory Reset; any other value → state Recalibrate, `recal_target_ppm = request`, `recal_wait = recal_wait_cycles`. In any other state the request is dropped.
2. `restart_owed` → `RESTART`.
3. `skip > 0` → `skip--`, `SKIP`.
4. State Factory Reset → `FACTORY_RESET`.
5. State Recalibrate: `recal_wait == 0` → `FRC`; else `recal_wait--`, `MEASURE`.
6. Otherwise `MEASURE`.

`scd4x_step_done`: after `FRC` or `FACTORY_RESET`, state → Measure, then `err == 0` → `skip = SCD4X_RESTART_SKIP`, else `restart_owed = true`. After `RESTART` with `err == 0`: `restart_owed = false`, `skip = SCD4X_RESTART_SKIP`. Otherwise no change.

`scd4x_co2_read` per step, after `request = atomic_set(&scd4x_request, SCD4X_REQ_NONE)` (take and clear in one operation) and `scd4x_next_step(&ctl, request, DIV_ROUND_UP(180, CONFIG_APP_MEASUREMENT_INTERVAL_SEC))` (6 at 30 s; the CO2 divisor does not apply to the SCD43). Absent sensor: return at once, no driver calls. Every step except `MEASURE` leaves `state.co2.valid = false`.
- `MEASURE`: if `state.bme688.valid && scd4x_pressure_ok(state.bme688.pressure_hPa)`, `sensor_attr_set(dev, SENSOR_CHAN_ALL, SENSOR_ATTR_SCD4X_AMBIENT_PRESSURE, {pressure_hPa, 0})` (failure is a LOG_WRN only; the pressure is the previous cycle's). Then `sensor_sample_fetch`: error → invalid. Else `sensor_channel_get(SENSOR_CHAN_CO2)`: `val1 == 0` → invalid (no sample yet), else valid with `co2_ppm = val1`.
- `SKIP`: nothing.
- `RESTART`: `sensor_attr_get(dev, SENSOR_CHAN_ALL, SENSOR_ATTR_SCD4X_AUTOMATIC_CALIB_ENABLE, &v)`, called only for the driver's stop-and-restart side effect (comment says so); `scd4x_step_done` with its result.
- `FRC`: `scd4x_forced_recalibration(dev, ctl.recal_target_ppm, &correction)`; log target, result and correction (`(int16_t)correction` ppm; the driver already subtracts 0x8000); `scd4x_step_done`.
- `FACTORY_RESET`: `scd4x_factory_reset(dev)`; log the result; `scd4x_step_done`.

`<zephyr/drivers/sensor/scd4x.h>` is included inside `extern "C" { }` (it lacks C++ linkage). The SCD4x attribute enum needs a cast to `enum sensor_attribute`.

**Acceptance Criteria:**
- [ ] Twister on `$A/tests` runs `co2_sensor.sensor.scd4x` and `co2_sensor.sensor.stcc4`; both pass on `qemu_cortex_m3`.
- [ ] Every test named in Step 1 exists and asserts what its line says.
- [ ] 2026v3 Matter release still links with no new warnings from `co2_sensor/src` (the renames compile); `scd4x_co2.cpp` is not built yet (Task 7).

**Verify:** `west twister -p qemu_cortex_m3 -T $A/tests -O <scratchpad>/co2/twister-out --inline-logs -v` → 2 of 2 passed; the 2026v3 release build links.

**Steps:**
- [ ] **Step 1: Write the failing tests** in `tests/scd4x/` (CMakeLists, prj.conf and testcase.yaml modeled on `tests/stcc4`; scenario `co2_sensor.sensor.scd4x`). A helper runs one cycle with `recal_wait_cycles = 6` and, for `FRC`/`FACTORY_RESET`/`RESTART`, calls `scd4x_step_done` with a scripted result (0 unless the test says otherwise).
  - `test_idle_measures`: no request → `MEASURE` on 5 cycles, state Measure.
  - `test_recal_waits_six_cycles_then_frc`: request 430 → 6 × `MEASURE` with state Recalibrate, 7th → `FRC` with `recal_target_ppm == 430`; after done(0) state Measure.
  - `test_recal_failure_returns_to_measure_and_restarts`: FRC done(-EIO) → state Measure; next cycle `RESTART`.
  - `test_factory_reset_runs_on_the_cycle_it_is_taken`: request FACTORY_RESET → `FACTORY_RESET`, state Factory Reset until done, Measure after.
  - `test_failed_restart_retried_until_success`: FACTORY_RESET done(-EIO) → `RESTART` done(-EIO) → `RESTART` done(0) → `SKIP`, `SKIP`, `MEASURE`.
  - `test_two_skip_cycles_after_success`: FRC done(0) → `SKIP`, `SKIP`, `MEASURE`.
  - `test_second_request_dropped`: request 430, then FACTORY_RESET on the next cycle → state stays Recalibrate with target 430; `FRC` comes on schedule and `FACTORY_RESET` never does.
  - `test_request_during_skip_waits_full_recal`: after FACTORY_RESET done(0), request 430 on the first `SKIP` cycle → `SKIP`, `SKIP`, 6 × `MEASURE`, `FRC`.
  - `test_request_while_restart_owed`: FRC done(-EIO), then request FACTORY_RESET → `RESTART` done(0), `SKIP`, `SKIP`, `FACTORY_RESET`.
  - `test_pressure_bounds`: `scd4x_pressure_ok` true for 700 and 1200, false for 699 and 1201.
- [ ] **Step 2: Run twister** → `co2_sensor.sensor.scd4x` fails to build (`scd4x_model.h` missing).
- [ ] **Step 3: Implement `scd4x_model.h`** per Interfaces.
- [ ] **Step 4: Run twister** → both scenarios pass.
- [ ] **Step 5: Renames** in `sensor_reading.h`, `sensor_reading.cpp`, `app_task.cpp` (`sensors.co2`, `have_co2`, `SensorFaults::Set(sensors.co2.self_test_failed)`), then write `scd4x_co2.{h,cpp}` per Interfaces. Build 2026v3 Matter release.
- [ ] **Step 6: Commit** — `co2_sensor: SCD43 step machine and driver calls, with host tests`.

---

### Task 7: SCD43 wired into the app

**Goal:** Builds with an SCD4x node read CO2 through `scd4x_co2`, Mode Select drives its recalibration and factory reset with SCD43 labels, and 2026v3 keeps the STCC4 path.

**Files:**
- Modify: `SW/co2_sensor/CMakeLists.txt`, `SW/co2_sensor/src/sensor/sensor_reading.cpp`, `SW/co2_sensor/src/matter/zcl_callbacks.cpp`, `SW/co2_sensor/src/matter/co2_mode_manager.cpp`

**Acceptance Criteria:**
- [ ] 2026v3 release and USB release build without warnings from `co2_sensor/src`; twister still passes.
- [ ] 2026v3 release `.config` unchanged from Task 5; its ELF has no `scd4x_co2_` symbols. The USB ELF has them and has no `stcc4_self_test` (STCC4 driver code absent).
- [ ] Mode Select labels: STCC4 builds keep "Measure", "Recalibrate (requires ~1 hr outdoor air)", "Factory Reset (requires ~12 hr outdoor air)"; SCD43 builds show "Measure", "Recalibrate (after 3 min in outdoor air)", "Factory Reset".

**Verify:** the two builds; `arm-zephyr-eabi-nm $B/co2_sensor/zephyr/zephyr.elf | grep -c scd4x_co2_` → 0 for 2026v3, >0 for USB; `grep -c stcc4_self_test` on the USB `nm` output → 0; `strings` of the USB ELF contains `after 3 min in outdoor air`.

**Steps:**
- [ ] **Step 1: `CMakeLists.txt`**: `target_sources_ifdef(CONFIG_SCD4X app PRIVATE src/sensor/scd4x_co2.cpp)`.
- [ ] **Step 2: `sensor_reading.cpp`**: when `CONFIG_SCD4X`, `sensor_init` calls `scd4x_co2_init(state)`, `sensor_read_cycle` calls `scd4x_co2_read(state)` every cycle in place of the STCC4 read (no divisor), and `sensor_co2_state()` returns `scd4x_co2_state()`.
- [ ] **Step 3: `zcl_callbacks.cpp`**: when `CONFIG_SCD4X`, the post-change callback calls `scd4x_co2_request_recal(CONFIG_APP_CO2_RECAL_TARGET_PPM)` and `scd4x_co2_request_factory_reset()`; otherwise `main`'s STCC4 calls, unchanged. The pre-change veto is untouched.
- [ ] **Step 4: `co2_mode_manager.cpp`**: the SCD43 labels when `CONFIG_SCD4X`.
- [ ] **Step 5: Build, check symbols and strings, run twister.**
- [ ] **Step 6: Commit** — `co2_sensor: read the SCD43 and drive its maintenance from Mode Select`.

---

### Task 8: DevKit 2026v2 as the USB board's stand-in

**Goal:** `bl54l15u_devkit@2026v2` builds the USB board's configuration with the sensors on `i2c20`, its own identity, and a 500 mA VBUS limit.

**Files:**
- Create: `SW/co2_sensor/boards/bl54l15u_devkit_nrf54l15_cpuapp_2026v2.overlay`, `SW/co2_sensor/boards/bl54l15u_devkit_nrf54l15_cpuapp_2026v2.conf` (the spec's names; only 2026v2 builds)

**Acceptance Criteria:**
- [ ] DevKit Matter RTT debug links (the only DevKit build the spec asks for), no warnings from `co2_sensor/src`; `bl54l15u_devkit@2026v1` fails at configure time (Task 2's message).
- [ ] `zephyr.dts`: `sht4x@44`, `scd4x@62` (`sensirion,scd41`, mode 1) and `bme688: bme680@77` under `i2c20` next to `pmic@6b`; charger `vbus-limit-microamp = <500000>`; `boot-led` alias.
- [ ] `.config`: `CONFIG_CHIP_DEVICE_PRODUCT_ID=32784`, `CONFIG_BT_DEVICE_NAME="CO2 Sensor DevKit"`, `CONFIG_OPENTHREAD_FTD=y`, ICD symbols unset, `CONFIG_STCC4_ENABLE` unset, `CONFIG_SCD4X=y`, `CONFIG_NRF_FUEL_GAUGE` unset, `CONFIG_MFD=y`, `CONFIG_REGULATOR=y`, `CONFIG_NPM13XX_CHARGER=y` (its driver applies the VBUS limit), `CONFIG_MCUMGR` unset, zap path `usb_co2`.
- [ ] Signed image size recorded.

**Verify:** the DevKit build plus the `zephyr.dts` and `.config` greps above.

**Steps:**
- [ ] **Step 1: Overlay.** Under `&i2c20` (the board DTS already enables it with the PMIC): the three sensor nodes with the USB board's labels; BME680 at `0x77` (breakout default; Task 9's bus scan corrects it). `&npm1304_charger { vbus-limit-microamp = <500000>; };` with a one-line comment: the SCD43's 205 mA peaks plus the radio exceed 100 mA. `boot-led = &red_led` alias. No UART.
- [ ] **Step 2: Conf.** `CONFIG_MFD=y`, `CONFIG_REGULATOR=y`, `CONFIG_STCC4_ENABLE=n`.
- [ ] **Step 3: Build, check, record the size.** Trim RTT debug log levels as in Task 5 if it does not link.
- [ ] **Step 4: Commit** — `co2_sensor: DevKit 2026v2 as the USB board's stand-in`.

---

### Task 9: Bring-up on DevKit #4 (with Dan)

**Goal:** The spec's seven hardware checks pass on DevKit #4, run by the coordinator with Dan.

> **USER-ORDERED GATE — NON-SKIPPABLE.** This task was requested by the user in the current conversation. It MUST NOT be closed by walking around it, by declaring it "verified inline", or by substituting a cheaper check. Close only after every item in `acceptanceCriteria` has been re-validated independently, with output captured.

**Files:**
- Modify (only if the scan disagrees): `SW/co2_sensor/boards/bl54l15u_devkit_nrf54l15_cpuapp_2026v2.overlay`

**Acceptance Criteria:**
- [ ] I2C scan (debug build plus `prj_extra_shell.conf`, `CONFIG_I2C_SHELL=y`, `CONFIG_SEGGER_RTT_BUFFER_SIZE_DOWN=256`; `i2c scan` on both buses over the RTT shell) lists 0x44, 0x62 and the BME680's address, and the overlay matches it.
- [ ] RTT log shows SHT4x ready, BME688 detected, and the SCD43 present.
- [ ] The SCD43's first nonzero CO2 sample appears about 30 s after boot and then every cycle; the log shows pressure writes accepted.
- [ ] Commissioned into Home Assistant over BLE: CO2, temperature, humidity and pressure entities update; Thread reports the node as a router (`ot state` → `router` in the shell build, or the OTBR topology).
- [ ] Factory Reset via Mode Select: the log shows the reset, CO2 null for the op cycle and two more, then values again; Mode Select back to Measure.
- [ ] Recalibrate after Dan has the unit in outdoor air: FRC after 6 cycles, log shows target 430 and the correction; Mode Select back to Measure.
- [ ] SCD43 unplugged at boot (Dan unplugs J1, then power-cycles): RTT shows it absent, CO2 is unknown in Home Assistant, and choosing Recalibrate leaves Mode Select at Measure with the refusal logged. Plugged back in and rebooted, readings return.
- [ ] One hour of running with no reset or brown-out (no boot banner after the first in the RTT log; uptime in logs continuous).

**Verify:** captured RTT logs (`west rtt` or `JLinkRTTLogger`) for each criterion, saved to the scratchpad and summarized in the task close.

**Steps:**
- [ ] **Step 1: Hook up.** Dan connects the nRF54 DK's debug-out to the SWD adapter on #4, with the UART cable unplugged. `nrfutil device list` / `west flash` sees the external target.
- [ ] **Step 2: KMU keys if needed.** Flash the DevKit debug build; if MCUboot FIH_PANICs, `(cd SW && west ncs-provision upload -i keys/provision-dev.yml)` and flash again.
- [ ] **Step 3: Factory data.** `python tools/matter/provisioning/provision.py --build-dir <devkit build> --flash` (product ID 32784 from the build).
- [ ] **Step 4: Bus scan** with the shell build. Fix the BME680 address in the overlay if needed. A sensor found on `i2c21` (Qwiic J8, powered from LSOUT2) moves under `&i2c21` (enabled), with `&npm1304_ldo2 { regulator-boot-on; regulator-initial-mode = <NPM13XX_LDSW_MODE_LDSW>; startup-delay-us = <30000>; };` (the hygrometer's devkit overlay pattern, LDO2 instead of LDO1; SCD4x power-up is 30 ms). Commit `co2_sensor: DevKit sensors where the bus scan found them`, rebuild, reflash.
- [ ] **Step 5: Run the checks** in the order of the criteria, capturing RTT for each.
- [ ] **Step 6: Record findings** for Task 11 (driver accepts SCD43 as SCD41, first-sample timing, any supply problems).

---

### Task 10: CI and `tidy.sh`

**Goal:** CI builds the new app for its three boards and runs its host tests; `tidy.sh` handles either app.

**Files:**
- Create: `.github/workflows/co2_sensor.yml`
- Modify: `SW/tidy.sh`

**Acceptance Criteria:**
- [ ] `co2_sensor.yml` is `hygrometer.yml`'s structure with: path filters `SW/co2_sensor/**`, `SW/boards/local/bl54l15u_usb_co2/**`, `SW/boards/local/bl54l15u_hygrometer/**`, `SW/boards/local/bl54l15u_devkit/**`, `SW/boards/local/bl54l15u_partitions.dtsi`, `SW/west/**`, `SW/tidy.sh`, the workflow file; matrix 2026v3 and USB board with Matter RTT debug + Matter release + clang-tidy, DevKit with Matter RTT debug only; no BTHome steps; the unit-test job runs `-T co2_sensor/tests`.
- [ ] `tidy.sh <build-dir> [source-filter] [app]` reads `$BUILD_DIR/${3:-hygrometer}/compile_commands.json`; `hygrometer.yml` is unchanged and still valid.
- [ ] `./tidy.sh $B "$(pwd)/co2_sensor/src/" co2_sensor` runs clean locally on the USB release build (if `run-clang-tidy` is installed; otherwise say so).

**Verify:** `python3 -c "import yaml,sys;yaml.safe_load(open('.github/workflows/co2_sensor.yml'))"` → no error; `bash -n SW/tidy.sh`; the local tidy run.

**Steps:**
- [ ] **Step 1: Write the workflow** from `hygrometer.yml`; build commands from Global Constraints.
- [ ] **Step 2: `tidy.sh`** third argument.
- [ ] **Step 3: Verify and commit** — `ci: build and test the CO2 sensor app`.

---

### Task 11: Documents

**Goal:** The new app has its own README and TODO, the hygrometer README points to it, and the USB board README records what the DevKit showed about the SCD43.

**Files:**
- Create: `SW/co2_sensor/README.md`, `SW/co2_sensor/TODO.md`
- Modify: `SW/hygrometer/README.md` (one line), `HW/BL54L15μ_USB_CO2/README.md` (section 8, the SCD4x driver sentence)

**Acceptance Criteria:**
- [ ] README: boards and product IDs; build commands for release, RTT debug and UART debug (USB board) with the chained MCUboot confs; flashing and provisioning (KMU keys, `provision.py`); DevKit wiring (Qwiic J1 → `i2c20`, BME680 address found, J-Link through the nRF54 DK debug-out, why not the Black Magic Probe); Mode Select behavior for each sensor; that the app was copied from `main` at `69c9310`.
- [ ] TODO: `CONFIG_BOOT_MAX_IMG_SECTORS=192` ignored with a Kconfig warning; SCD43 fixed-altitude fallback and stopped-sensor detection; the DevKit board files' stale 2026v1 comments and the hygrometer devkit overlay's LDO1 for a bus 2026v2 powers from LDO2; port the STCC4 warm-up layer (`stcc4-factory-reset-recal`, 0.1.22) if it merges after this branch; the 2026v3 over-the-air check on one unit (0.1.19 → 0.2.0) before any other unit takes 0.2.0.
- [ ] Hygrometer README: one line saying 2026v3 Matter releases come from `SW/co2_sensor` from 0.2.0 on.
- [ ] USB board README section 8: "whether Zephyr's SCD4x driver accepts the SCD43 is unchecked" replaced by Task 9's finding.

**Verify:** `git diff --stat` shows only these four files; links and paths in the README resolve (`ls` each path it names).

**Steps:**
- [ ] **Step 1: Write the two new files** and the two edits (memories `american-english`, `design-doc-citations`).
- [ ] **Step 2: Commit** — `docs: CO2 sensor app README and TODO`.

---

### Task 12: Final verification and PR text

**Goal:** Every build and test the spec lists passes on the branch head, sizes are recorded, and a PR body is ready for when Dan asks to push.

**Files:**
- Create (scratchpad only): `pr-body.md`

**Acceptance Criteria:**
- [ ] From a clean scratchpad: 2026v3 Matter release + RTT debug, USB Matter release + RTT debug + UART debug, DevKit Matter RTT debug all link; the three configure-time refusals fire; twister passes for `$A/tests` and still for `<checkout>/SW/hygrometer/tests`.
- [ ] `git diff origin/main --stat -- SW/hygrometer SW/boards/local/bl54l15u_hygrometer SW/boards/local/bl54l15u_devkit SW/boards/local/bl54l15u_partitions.dtsi .github/workflows/hygrometer.yml` shows only the one README line.
- [ ] `pr-body.md`: summary, the 2026v3 `.config` differences from Task 2, the image size table (every build, against the 724 KiB slot, 741,376 B), tests run, Task 9's hardware results, the hardware tests left for Dan (the 2026v3 over-the-air update from 0.1.19 to 0.2.0 on one unit, the USB board itself), and the warm-up layer port if still pending; ends with the attribution line.

**Verify:** the commands above, outputs saved in the scratchpad.

**Steps:**
- [ ] **Step 1: Rebuild everything clean and run both test suites.**
- [ ] **Step 2: Write `pr-body.md`.** No push and no PR until Dan asks.
