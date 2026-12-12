/* PH-TAIK control core - RESEARCH PROTOTYPE, NOT FOR HUMAN USE. */
#include "ph_taik.h"
#include <math.h>
#include <string.h>

#define R_GAS 8.314f

static float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }
static float minf(float a, float b) { return a < b ? a : b; }
static float maxf(float a, float b) { return a > b ? a : b; }

void pht_default_config(pht_config_t *c)
{
    c->basal_u_per_h = 1.0f;  c->icr_g_per_u = 10.0f;  c->isf_mgdl_per_u = 45.0f;  c->target_mgdl = 110.0f;
    c->tmax_min = 55.0f;      c->q10 = 2.0f;           c->t_skin_ref_c = 33.0f;
    c->kdeg_ref_per_min = 0.02f / (30.0f * 24.0f * 60.0f);
    c->ea_j_per_mol = 90e3f;  c->t_res_ref_c = 25.0f;
    c->res_caution_c = 30.0f; c->res_hard_c = 42.0f;   c->res_freeze_c = 2.0f;
    c->skin_caution_c = 37.0f; c->sensor_disagree_c = 1.5f; c->potency_alarm = 0.90f;
    c->max_bolus_mu_per_min = 1500.0f;  c->bolus_window_min = 30;
}

void pht_init(pht_ctx_t *ctx, const pht_config_t *cfg, float initial_potency)
{
    memset(ctx, 0, sizeof(*ctx));
    ctx->cfg = *cfg;
    ctx->potency = initial_potency;
}

float pht_phi(const pht_config_t *c, float t_skin)
{
    return powf(c->q10, (t_skin - c->t_skin_ref_c) / 10.0f);
}

float pht_kdeg(const pht_config_t *c, float t_res)
{
    float T = t_res + 273.15f, Tr = c->t_res_ref_c + 273.15f;
    return c->kdeg_ref_per_min * expf(-c->ea_j_per_mol / R_GAS * (1.0f / T - 1.0f / Tr));
}

/* Erlang-3 survival: fraction of a dose still active after thermal time tau */
float pht_action_remaining(float tau, float tmax)
{
    if (tau < 0) tau = 0;
    float a = tau / tmax;
    return expf(-a) * (1.0f + a + 0.5f * a * a);
}

static float thermal_iob_mu(const pht_ctx_t *ctx)
{
    float s = 0;
    for (int i = 0; i < PHT_MAX_DOSE_HISTORY; i++)
        if (ctx->dose_mu[i] > 0)
            s += ctx->dose_mu[i] * pht_action_remaining(ctx->tau - ctx->dose_tau[i], ctx->cfg.tmax_min);
    return s;
}

static void queue_bolus(pht_ctx_t *ctx, float mu, float rate)
{
    for (int i = 0; i < PHT_MAX_BOLUS_QUEUE; i++)
        if (ctx->queue[i].mu_left <= 0) { ctx->queue[i].mu_left = mu; ctx->queue[i].rate_mu_per_min = rate; return; }
    /* queue full: refuse silently would be unsafe in a real device -> caller sees no delivery; flagged in tests */
}

void pht_step(pht_ctx_t *ctx, const pht_input_t *in, pht_output_t *out)
{
    const pht_config_t *c = &ctx->cfg;
    uint32_t alarms = 0;
    float u_basal = c->basal_u_per_h * 1000.0f / 60.0f;   /* mU/min */

    if (in->reservoir_replaced) ctx->potency = 1.0f;

    /* 1. sensor validation */
    float t_res = 0.5f * (in->t_res_a_c + in->t_res_b_c);
    bool sensor_ok = fabsf(in->t_res_a_c - in->t_res_b_c) <= c->sensor_disagree_c
                     && in->t_res_a_c > 0 && in->t_res_a_c < 50 && in->t_res_b_c > 0 && in->t_res_b_c < 50;
    if (!sensor_ok) alarms |= PHT_ALM_SENSOR_FAULT;

    /* 2. models */
    float phi = pht_phi(c, in->t_skin_c);
    if (sensor_ok) ctx->potency *= expf(-pht_kdeg(c, t_res));   /* no update from bad readings */
    if (ctx->potency < c->potency_alarm) alarms |= PHT_ALM_REPLACE_INSULIN;

    /* 3. delivery confidence score */
    float h_res = 1.0f;
    if (t_res >= c->res_hard_c || t_res <= c->res_freeze_c) h_res = 0.5f;
    else if (t_res > c->res_caution_c) h_res = 0.9f;
    float g_skin = in->t_skin_c <= c->skin_caution_c ? 1.0f : 0.9f;
    float p_term = minf(1.0f, ctx->potency / c->potency_alarm * 0.95f + 0.05f);
    float dcs = p_term * (sensor_ok ? 1.0f : 0.0f) * h_res * g_skin;
    pht_state_t st = dcs >= 0.95f ? PHT_NORMAL : (dcs >= 0.75f ? PHT_CAUTION : PHT_HOLD);

    /* 4. bolus request (thermal IOB) */
    float iob_mu = thermal_iob_mu(ctx);
    if (in->meal_carbs_g > 0 && !ctx->pending.active) {
        float corr = in->cgm_valid ? (in->glucose_mgdl - c->target_mgdl) / c->isf_mgdl_per_u : 0.0f;
        float bolus_u = in->meal_carbs_g / c->icr_g_per_u + corr - iob_mu / 1000.0f;
        if (bolus_u > 0) { ctx->pending.mu = bolus_u * 1000.0f; ctx->pending.requested_min = (uint16_t)ctx->minute; ctx->pending.active = true; }
    }

    /* 5. predictive low-glucose suspend (all states) */
    float g_pred = in->glucose_mgdl + 30.0f * in->glucose_trend_mgdl_per_min;
    bool low = in->cgm_valid && (g_pred < 80.0f || in->glucose_mgdl < 75.0f);

    /* 6. basal */
    float u_b;
    if (low) { u_b = 0; alarms |= PHT_ALM_LOW_SUSPEND; }
    else if (!in->cgm_valid) u_b = u_basal * minf(1.0f, 1.0f / phi);   /* no CGM: no automation */
    else if (st == PHT_NORMAL) u_b = u_basal * clampf(1.0f + (g_pred - c->target_mgdl) / 150.0f, 0.0f, 2.0f) / maxf(ctx->potency, 0.9f);
    else u_b = u_basal * minf(1.0f, 1.0f / phi);           /* never above programmed */

    /* 7. pending bolus release */
    if (ctx->pending.active) {
        uint32_t waited = ctx->minute - ctx->pending.requested_min;
        float mu = ctx->pending.mu;
        if (low) {
            /* keep pending; never bolus into a predicted low */
        } else if (st == PHT_NORMAL) {
            float rate = phi > 1.15f ? mu / (20.0f * phi) : c->max_bolus_mu_per_min;
            if (phi > 1.15f) alarms |= PHT_ALM_WARM_EXTENDED;
            queue_bolus(ctx, mu, rate); ctx->pending.active = false;
        } else if (st == PHT_CAUTION) {
            alarms |= PHT_ALM_WARM_EXTENDED;
            queue_bolus(ctx, mu, mu / 45.0f); ctx->pending.active = false;
        } else if (waited >= c->bolus_window_min) {
            alarms |= PHT_ALM_CONFIRM_BOLUS;               /* never auto-deliver late */
            if (in->user_confirmed) { queue_bolus(ctx, 0.8f * mu, 0.8f * mu / 60.0f); ctx->pending.active = false; }
        } else {
            alarms |= PHT_ALM_TEMP_UNSAFE;
        }
    }

    /* 8. zero-order delivery this minute, hard limits */
    float u_bol = 0;
    bool hard_stop = (t_res >= c->res_hard_c || t_res <= c->res_freeze_c) && !in->user_confirmed;
    for (int i = 0; i < PHT_MAX_BOLUS_QUEUE; i++) {
        pht_bolus_t *b = &ctx->queue[i];
        if (b->mu_left <= 0 || hard_stop || low) continue;
        float give = minf(minf(b->rate_mu_per_min, c->max_bolus_mu_per_min), b->mu_left);
        b->mu_left -= give; u_bol += give;
    }
    float total = minf(u_b + u_bol, c->max_bolus_mu_per_min);

    /* 9. bookkeeping */
    ctx->dose_mu[ctx->dose_head] = total * ctx->potency;
    ctx->dose_tau[ctx->dose_head] = ctx->tau;
    ctx->dose_head = (uint16_t)((ctx->dose_head + 1) % PHT_MAX_DOSE_HISTORY);
    ctx->tau += phi;
    ctx->minute++;

    out->deliver_mu = total;
    out->state = st;
    out->dcs = dcs;
    out->potency = ctx->potency;
    out->iob_u = iob_mu / 1000.0f;
    out->alarms = alarms;
}
