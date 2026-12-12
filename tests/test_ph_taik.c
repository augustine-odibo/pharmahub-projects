/* Safety unit tests for the PH-TAIK core. RESEARCH ONLY. */
#include "../src/ph_taik.h"
#include <stdio.h>
#include <math.h>
#include <string.h>

static int fails = 0, passes = 0;
#define CHECK(cond, name) do { if (cond) { passes++; printf("  PASS  %s\n", name); } \
                               else { fails++; printf("  FAIL  %s\n", name); } } while (0)

static pht_input_t normal_in(void)
{
    pht_input_t in; memset(&in, 0, sizeof in);
    in.cgm_valid = true; in.glucose_mgdl = 120; in.t_res_a_c = 25; in.t_res_b_c = 25; in.t_skin_c = 33;
    return in;
}
static void fresh(pht_ctx_t *c) { pht_config_t cfg; pht_default_config(&cfg); pht_init(c, &cfg, 1.0f); }

int main(void)
{
    pht_ctx_t c; pht_output_t o; pht_input_t in;
    float basal_mu = 1000.0f / 60.0f;

    printf("Kinetics\n");
    { pht_config_t cfg; pht_default_config(&cfg);
      CHECK(fabsf(pht_phi(&cfg, 33) - 1.0f) < 1e-4, "thermal clock = 1 at reference skin temp");
      CHECK(fabsf(pht_phi(&cfg, 43) - 2.0f) < 1e-3, "thermal clock doubles at +10 degC (Q10=2)");
      CHECK(pht_kdeg(&cfg, 37) > pht_kdeg(&cfg, 25) * 2, "Arrhenius: degradation faster when hot");
      CHECK(fabsf(pht_action_remaining(0, 55) - 1.0f) < 1e-5, "full dose on board at time 0");
      CHECK(pht_action_remaining(600, 55) < 0.01f, "dose essentially gone after 10 h"); }

    printf("States and alarms\n");
    fresh(&c); in = normal_in(); pht_step(&c, &in, &o);
    CHECK(o.state == PHT_NORMAL && o.alarms == 0, "normal conditions -> NORMAL, no alarms");
    fresh(&c); in = normal_in(); in.t_res_b_c = 31; pht_step(&c, &in, &o);
    CHECK(o.state == PHT_HOLD && (o.alarms & PHT_ALM_SENSOR_FAULT), "thermistors disagree -> HOLD + sensor alarm");
    fresh(&c); in = normal_in(); in.t_res_a_c = in.t_res_b_c = 1; pht_step(&c, &in, &o);
    CHECK(o.state == PHT_HOLD, "freezing reservoir -> HOLD");
    fresh(&c); in = normal_in(); in.t_res_a_c = in.t_res_b_c = 35; pht_step(&c, &in, &o);
    CHECK(o.state == PHT_CAUTION, "warm reservoir (35 degC) -> CAUTION");
    { pht_config_t cfg; pht_default_config(&cfg); pht_init(&c, &cfg, 0.6f); }
    in = normal_in(); pht_step(&c, &in, &o);
    CHECK(o.alarms & PHT_ALM_REPLACE_INSULIN, "heat-damaged insulin -> replace-reservoir alarm");

    printf("Basal safety\n");
    fresh(&c); in = normal_in(); in.glucose_mgdl = 70; pht_step(&c, &in, &o);
    CHECK(o.deliver_mu == 0 && (o.alarms & PHT_ALM_LOW_SUSPEND), "low glucose -> basal suspended");
    fresh(&c); in = normal_in(); in.glucose_mgdl = 100; in.glucose_trend_mgdl_per_min = -1.5f; pht_step(&c, &in, &o);
    CHECK(o.deliver_mu == 0, "predicted low in 30 min -> basal suspended");
    fresh(&c); in = normal_in(); in.glucose_mgdl = 300; in.t_res_a_c = in.t_res_b_c = 35; pht_step(&c, &in, &o);
    CHECK(o.deliver_mu <= basal_mu + 1e-3, "CAUTION never raises basal above programmed, even when high");
    fresh(&c); in = normal_in(); in.glucose_mgdl = 400; pht_step(&c, &in, &o);
    CHECK(o.deliver_mu <= 2 * basal_mu / 0.9f + 1e-3, "NORMAL auto-basal capped at 2x programmed");
    fresh(&c); in = normal_in(); in.t_res_b_c = 31; pht_step(&c, &in, &o);
    CHECK(o.deliver_mu > 0, "temperature fault alone never stops basal (DKA protection)");
    fresh(&c); in = normal_in(); in.cgm_valid = false; in.glucose_mgdl = 400; pht_step(&c, &in, &o);
    CHECK(fabsf(o.deliver_mu - basal_mu) < 1e-3, "no CGM -> programmed basal only, no automation");

    printf("Bolus safety\n");
    fresh(&c); in = normal_in(); in.meal_carbs_g = 60; pht_step(&c, &in, &o);
    CHECK(o.deliver_mu > basal_mu * 10, "NORMAL: meal bolus starts immediately");
    fresh(&c); in = normal_in(); in.t_res_b_c = 31; in.meal_carbs_g = 60;
    float given = 0; for (int m = 0; m < 29; m++) { pht_step(&c, &in, &o); given += o.deliver_mu; in.meal_carbs_g = 0; }
    CHECK(given <= 29 * basal_mu + 1e-2 && (o.alarms & PHT_ALM_TEMP_UNSAFE), "HOLD: bolus delayed and beeping");
    for (int m = 0; m < 30; m++) { pht_step(&c, &in, &o); given += o.deliver_mu; }
    CHECK((o.alarms & PHT_ALM_CONFIRM_BOLUS) && given <= 59 * basal_mu + 1e-2, "HOLD expired: needs user confirmation, no auto bolus");
    in.user_confirmed = true; pht_step(&c, &in, &o);
    CHECK(o.deliver_mu > basal_mu, "after user confirms, reduced extended bolus starts");
    fresh(&c); in = normal_in(); in.glucose_mgdl = 72; in.meal_carbs_g = 60; pht_step(&c, &in, &o);
    CHECK(o.deliver_mu == 0, "no bolus delivered into a low");
    fresh(&c); in = normal_in(); in.meal_carbs_g = 500; pht_step(&c, &in, &o);
    CHECK(o.deliver_mu <= c.cfg.max_bolus_mu_per_min + 1e-3, "hard max delivery rate enforced");
    fresh(&c); in = normal_in(); in.t_skin_c = 40; in.meal_carbs_g = 60; pht_step(&c, &in, &o);
    CHECK(o.deliver_mu < 500 && (o.alarms & PHT_ALM_WARM_EXTENDED), "hot site: bolus extended, not given at once");

    printf("\n%d passed, %d failed\n", passes, fails);
    return fails ? 1 : 0;
}
