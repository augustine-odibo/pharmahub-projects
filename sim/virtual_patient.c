/* Virtual-patient test bench: runs the PH-TAIK core against a Hovorka/Bergman
 * PK/PD model for 24 h and prints CSV. RESEARCH ONLY. */
#include "../src/ph_taik.h"
#include <stdio.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    float init_potency = argc > 1 ? (float)atof(argv[1]) : 1.0f;
    const float BW = 70, VI = 0.12f, KE = 0.138f, P1 = 0.01f, P2 = 0.025f, SI = 5.2e-4f, P3 = SI * P2;
    const float VG = 1.6f * BW, TMG = 40, F = 0.8f, GB = 120;
    pht_config_t cfg; pht_default_config(&cfg);
    pht_ctx_t ctx; pht_init(&ctx, &cfg, init_potency);
    float ub = cfg.basal_u_per_h * 1000 / 60;
    float S1 = ub * cfg.tmax_min, S2 = S1, Ib = ub / (VI * BW * KE), I = Ib, X = 0, G = GB, Q1 = 0, Q2 = 0, Gprev = G;
    float potency_true = init_potency;
    int in_range = 0, below = 0, above = 0; float gmin = 999, gmax = 0, gsum = 0, total_u = 0;
    int replaced_at = -1;
    printf("minute,glucose,deliver_u_per_h,state,dcs,potency,t_skin,t_res,alarms\n");
    for (int k = 0; k < 1440; k++) {
        float t_skin = 33, t_res = 26;
        float ramp = fminf(fmaxf((k - 750) / 30.0f, 0), 1) * fminf(fmaxf((900 - k) / 30.0f, 0), 1);
        if (k >= 750 && k < 900) { t_skin += 6 * ramp; t_res += 13 * ramp; }
        if (k >= 1320 && k < 1365) t_skin = 40;
        float t_res_b = t_res;
        if (k >= 1120 && k < 1200) t_res_b = t_res + 6 + 2 * sinf(k / 3.0f);

        pht_input_t in; memset(&in, 0, sizeof in);
        in.cgm_valid = true; in.glucose_mgdl = G; in.glucose_trend_mgdl_per_min = G - Gprev;
        in.t_res_a_c = t_res; in.t_res_b_c = t_res_b; in.t_skin_c = t_skin;
        if (k == 420) in.meal_carbs_g = 50;
        if (k == 780) in.meal_carbs_g = 70;
        if (k == 1140) in.meal_carbs_g = 60;
        in.user_confirmed = (ctx.pending.active && k - ctx.pending.requested_min >= cfg.bolus_window_min); /* simulated user */
        if (replaced_at < 0 && ctx.potency < cfg.potency_alarm) replaced_at = k + 30;
        if (k == replaced_at) { in.reservoir_replaced = true; potency_true = 1.0f; }
        if (in.meal_carbs_g > 0) Q1 += in.meal_carbs_g * 1000 * F;

        pht_output_t out; pht_step(&ctx, &in, &out);
        float u_eff = out.deliver_mu * potency_true;
        potency_true *= expf(-pht_kdeg(&cfg, t_res));
        float tm = cfg.tmax_min / pht_phi(&cfg, t_skin);
        float dS1 = u_eff - S1 / tm, dS2 = (S1 - S2) / tm, dI = S2 / (tm * VI * BW) - KE * I;
        float Ra = Q2 / TMG, dQ1 = -Q1 / TMG, dQ2 = (Q1 - Q2) / TMG;
        float dX = -P2 * X + P3 * (I - Ib), dG = -(P1 + X) * G + P1 * GB + Ra / VG;
        Gprev = G;
        S1 += dS1; S2 += dS2; I += dI; Q1 += dQ1; Q2 += dQ2; X += dX; G = fmaxf(G + dG, 20);
        in_range += (G >= 70 && G <= 180); below += G < 70; above += G > 180;
        gmin = fminf(gmin, G); gmax = fmaxf(gmax, G); gsum += G; total_u += out.deliver_mu / 1000;
        printf("%d,%.1f,%.2f,%d,%.2f,%.3f,%.1f,%.1f,%u\n", k, G, out.deliver_mu * 60 / 1000, out.state, out.dcs, out.potency, t_skin, t_res, out.alarms);
    }
    fprintf(stderr, "TIR %.1f%%  <70 %.1f%%  >180 %.1f%%  min %.0f  max %.0f  mean %.0f  insulin %.1f U\n",
            in_range / 14.4, below / 14.4, above / 14.4, gmin, gmax, gsum / 1440, total_u);
    return 0;
}
