# TODO

## Upstream (sdk-nrf)
- [ ] **`E: LED index out of the range` at boot (cosmetic).** The Matter samples-common
      board layer (`nrf/samples/matter/common/src/board/board.cpp:41,104,116,129`)
      initializes/iterates `mLED2` unconditionally; only LED3/LED4 have
      `#if NUMBER_OF_LEDS >= 3/4` guards. On our 1-LED board `dk_set_led(1, …)` fails its
      range check and logs the error at boot and during the factory-reset blink. Harmless
      (returns `-EINVAL`, LED2 is never used). Proper fix is an upstream PR adding
      `#if NUMBER_OF_LEDS >= 2` guards — not patching our NCS checkout locally.
 - [ ] Check if we can use the stcc4 driver yet: https://github.com/zephyrproject-rtos/zephyr/commit/6011b07c5c05494dfe2b6fe1d2e7dd4e1e8a0de8#diff-3ab8bb22bb789f710ee793f63e5bd828eb3fb79aaa30a64c03c53fa0764d827b

## Hardware (2026v4)
- [ ] Drive the buzzer/siren (P2.05) on leak — currently reserved/stub (`CONFIG_APP_BUZZER`)
- [ ] Calibrate CR2 battery curve / health thresholds against a real discharge log
- [ ] Calibrate leak threshold (`CONFIG_APP_LEAK_THRESHOLD_MV`). Analog SAADC read + software
      threshold now implemented (default 1200 mV ≈ 1.5 MΩ reach). Remaining: bench-measure
      `V_sense` at known water resistances and confirm 1 MΩ trips; tune the default if needed.
- [x] Fix leak sensor continuously firing and logging while wet — edge interrupt disabled while
      wet (no storm) + log only on wet/dry transition

## Code review findings (verified against source 2026-11-11)

Correctness
- [ ] `src/bthome/co2_cal_svc.cpp`: the recalibration characteristic is unauthenticated, so
      anyone in BLE range can trigger a recal.
- [ ] STCC4 status word 0x0004 (also seen: 0x0104) is undocumented, and accurate units on
      this board read it too (SN-0003, 2026-11), so the firmware only logs the word. Ask
      Sensirion what the bits mean.
- [ ] `sensor_reading.cpp` `sensor_read_stcc4()` warm-up steps: a failed
      `stcc4_start_continuous()` leaves CO2 unavailable for the whole warm-up with the sensor
      never warmed up, and a failed `stcc4_stop_continuous()` leaves it in continuous mode
      until reboot. Neither error reaches the state machine.
- [ ] `sensor_read_stcc4()` recalibration: one failed reading aborts all 30 (up to an hour at
      the release cadence). Retry the reading on the next cycle, bounded.
- [ ] `stcc4_model.h` `stcc4_next_step()`: `cond_until` is stamped before the I2C commands
      that precede conditioning, so the window ends about 100 ms early after a factory
      reset. Only matters if the CO2 period divides 22 s.

Efficiency
- [ ] `sensor_reading.cpp`: the 12 h post-factory-reset warm-up rewrites compensation every
      cycle for a reading it discards.
