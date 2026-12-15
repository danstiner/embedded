/*
 * Unit tests for the SCD43 maintenance step machine (src/sensor/scd4x_model.h).
 */

#include <errno.h>

#include <zephyr/ztest.h>

#include "scd4x_model.h"

#define RECAL_WAIT 6

static struct scd4x_ctl ctl;

/* One cycle; FRC/FACTORY_RESET/RESTART complete with `result`. */
static enum scd4x_step cycle(uint32_t request = SCD4X_REQ_NONE, int result = 0)
{
	enum scd4x_step step = scd4x_next_step(&ctl, request, RECAL_WAIT);

	if (step == SCD4X_STEP_FRC || step == SCD4X_STEP_FACTORY_RESET ||
	    step == SCD4X_STEP_RESTART) {
		scd4x_step_done(&ctl, step, result);
	}
	return step;
}

static void before(void *)
{
	ctl = scd4x_ctl{};
}

ZTEST_SUITE(scd4x_model, NULL, NULL, before, NULL, NULL);

ZTEST(scd4x_model, test_idle_measures)
{
	for (int i = 0; i < 5; i++) {
		zassert_equal(cycle(), SCD4X_STEP_MEASURE);
		zassert_equal(ctl.state, CO2_STATE_MEASURE);
	}
}

ZTEST(scd4x_model, test_recal_waits_six_cycles_then_frc)
{
	zassert_equal(cycle(430), SCD4X_STEP_MEASURE);
	zassert_equal(ctl.state, CO2_STATE_RECALIBRATE);
	for (int i = 1; i < 6; i++) {
		zassert_equal(cycle(), SCD4X_STEP_MEASURE);
		zassert_equal(ctl.state, CO2_STATE_RECALIBRATE);
	}
	zassert_equal(cycle(), SCD4X_STEP_FRC);
	zassert_equal(ctl.recal_target_ppm, 430);
	zassert_equal(ctl.state, CO2_STATE_MEASURE);
}

ZTEST(scd4x_model, test_recal_failure_returns_to_measure_and_restarts)
{
	cycle(430);
	for (int i = 1; i < 6; i++) {
		cycle();
	}
	zassert_equal(cycle(SCD4X_REQ_NONE, -EIO), SCD4X_STEP_FRC);
	zassert_equal(ctl.state, CO2_STATE_MEASURE);
	zassert_equal(cycle(), SCD4X_STEP_RESTART);
}

ZTEST(scd4x_model, test_factory_reset_runs_on_the_cycle_it_is_taken)
{
	enum scd4x_step step = scd4x_next_step(&ctl, SCD4X_REQ_FACTORY_RESET, RECAL_WAIT);

	zassert_equal(step, SCD4X_STEP_FACTORY_RESET);
	zassert_equal(ctl.state, CO2_STATE_FACTORY_RESET);
	scd4x_step_done(&ctl, step, 0);
	zassert_equal(ctl.state, CO2_STATE_MEASURE);
}

ZTEST(scd4x_model, test_failed_restart_retried_until_success)
{
	zassert_equal(cycle(SCD4X_REQ_FACTORY_RESET, -EIO), SCD4X_STEP_FACTORY_RESET);
	zassert_equal(cycle(SCD4X_REQ_NONE, -EIO), SCD4X_STEP_RESTART);
	zassert_equal(cycle(), SCD4X_STEP_RESTART);
	zassert_equal(cycle(), SCD4X_STEP_SKIP);
	zassert_equal(cycle(), SCD4X_STEP_SKIP);
	zassert_equal(cycle(), SCD4X_STEP_MEASURE);
}

ZTEST(scd4x_model, test_two_skip_cycles_after_success)
{
	cycle(430);
	for (int i = 1; i < 6; i++) {
		cycle();
	}
	zassert_equal(cycle(), SCD4X_STEP_FRC);
	zassert_equal(cycle(), SCD4X_STEP_SKIP);
	zassert_equal(cycle(), SCD4X_STEP_SKIP);
	zassert_equal(cycle(), SCD4X_STEP_MEASURE);
}

ZTEST(scd4x_model, test_second_request_dropped)
{
	cycle(430);
	zassert_equal(cycle(SCD4X_REQ_FACTORY_RESET), SCD4X_STEP_MEASURE);
	zassert_equal(ctl.state, CO2_STATE_RECALIBRATE);
	zassert_equal(ctl.recal_target_ppm, 430);
	for (int i = 2; i < 6; i++) {
		zassert_equal(cycle(), SCD4X_STEP_MEASURE);
	}
	zassert_equal(cycle(), SCD4X_STEP_FRC);
	for (int i = 0; i < 10; i++) {
		zassert_not_equal(cycle(), SCD4X_STEP_FACTORY_RESET);
	}
}

ZTEST(scd4x_model, test_request_during_skip_waits_full_recal)
{
	zassert_equal(cycle(SCD4X_REQ_FACTORY_RESET), SCD4X_STEP_FACTORY_RESET);
	zassert_equal(cycle(430), SCD4X_STEP_SKIP);
	zassert_equal(cycle(), SCD4X_STEP_SKIP);
	for (int i = 0; i < 6; i++) {
		zassert_equal(cycle(), SCD4X_STEP_MEASURE);
	}
	zassert_equal(cycle(), SCD4X_STEP_FRC);
}

ZTEST(scd4x_model, test_request_while_restart_owed)
{
	cycle(430);
	for (int i = 1; i < 6; i++) {
		cycle();
	}
	zassert_equal(cycle(SCD4X_REQ_NONE, -EIO), SCD4X_STEP_FRC);
	zassert_equal(cycle(SCD4X_REQ_FACTORY_RESET), SCD4X_STEP_RESTART);
	zassert_equal(cycle(), SCD4X_STEP_SKIP);
	zassert_equal(cycle(), SCD4X_STEP_SKIP);
	zassert_equal(cycle(), SCD4X_STEP_FACTORY_RESET);
}

ZTEST(scd4x_model, test_request_dropped_when_restart_keeps_failing)
{
	cycle(430);
	for (int i = 1; i < 6; i++) {
		cycle();
	}
	zassert_equal(cycle(SCD4X_REQ_NONE, -EIO), SCD4X_STEP_FRC);
	zassert_equal(cycle(SCD4X_REQ_FACTORY_RESET, -EIO), SCD4X_STEP_RESTART);
	zassert_equal(ctl.state, CO2_STATE_MEASURE);
	zassert_equal(cycle(SCD4X_REQ_NONE, -EIO), SCD4X_STEP_RESTART);
	zassert_equal(ctl.state, CO2_STATE_MEASURE);
	zassert_equal(cycle(), SCD4X_STEP_RESTART);
	zassert_equal(cycle(), SCD4X_STEP_SKIP);
}

ZTEST(scd4x_model, test_restart_during_recal_waits_full_recal)
{
	cycle(430);
	for (int i = 1; i < 5; i++) {
		cycle();
	}
	ctl.restart_owed = true; /* the sensor stopped, one cycle before FRC */
	zassert_equal(cycle(), SCD4X_STEP_RESTART);
	zassert_equal(cycle(), SCD4X_STEP_SKIP);
	zassert_equal(cycle(), SCD4X_STEP_SKIP);
	for (int i = 0; i < 6; i++) {
		zassert_equal(cycle(), SCD4X_STEP_MEASURE);
		zassert_equal(ctl.state, CO2_STATE_RECALIBRATE);
	}
	zassert_equal(cycle(), SCD4X_STEP_FRC);
	zassert_equal(ctl.recal_target_ppm, 430);
}

ZTEST(scd4x_model, test_pressure_bounds)
{
	zassert_true(scd4x_pressure_ok(700));
	zassert_true(scd4x_pressure_ok(1200));
	zassert_false(scd4x_pressure_ok(699));
	zassert_false(scd4x_pressure_ok(1201));
}
