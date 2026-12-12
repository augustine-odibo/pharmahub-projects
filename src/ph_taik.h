/*
 * PH-TAIK - PharmaHub Thermo-Adaptive Insulin Kinetics
 * Control core (portable C99, no heap, no OS).
 *
 * RESEARCH PROTOTYPE - NOT FOR HUMAN USE.
 * Not validated under IEC 62304 / ISO 14971 / IEC 60601-2-24.
 * Never connect this code to a pump that is attached to a person.
 */
#ifndef PH_TAIK_H
#define PH_TAIK_H
#include <stdint.h>
#include <stdbool.h>

#define PHT_MAX_BOLUS_QUEUE   4
#define PHT_MAX_DOSE_HISTORY  360   /* minutes of dose history kept for thermal IOB */

typedef enum { PHT_NORMAL = 0, PHT_CAUTION = 1, PHT_HOLD = 2 } pht_state_t;

/* Alarm bits */
#define PHT_ALM_SENSOR_FAULT   (1u << 0)  /* thermistors disagree / implausible   */
#define PHT_ALM_TEMP_UNSAFE    (1u << 1)  /* bolus delayed by temperature         */
#define PHT_ALM_CONFIRM_BOLUS  (1u << 2)  /* user must confirm a held bolus       */
#define PHT_ALM_REPLACE_INSULIN (1u << 3) /* estimated potency below threshold    */
#define PHT_ALM_WARM_EXTENDED  (1u << 4)  /* bolus extended because site is warm  */
#define PHT_ALM_LOW_SUSPEND    (1u << 5)  /* predictive low-glucose suspend       */

typedef struct {
    /* therapy settings (from clinician) */
    float basal_u_per_h;      /* programmed basal                    */
    float icr_g_per_u;        /* insulin-to-carb ratio               */
    float isf_mgdl_per_u;     /* insulin sensitivity factor          */
    float target_mgdl;
    /* model constants */
    float tmax_min;           /* SC absorption time constant         */
    float q10;                /* skin-temperature absorption Q10     */
    float t_skin_ref_c;
    float kdeg_ref_per_min;   /* potency loss rate at t_res_ref      */
    float ea_j_per_mol;
    float t_res_ref_c;
    /* safety limits */
    float res_caution_c, res_hard_c, res_freeze_c;
    float skin_caution_c;
    float sensor_disagree_c;
    float potency_alarm;      /* e.g. 0.90                            */
    float max_bolus_mu_per_min;
    uint16_t bolus_window_min;
} pht_config_t;

typedef struct {               /* sampled once per minute */
    bool  cgm_valid;           /* false -> no automation: programmed basal only */
    float glucose_mgdl;
    float glucose_trend_mgdl_per_min;
    float t_res_a_c, t_res_b_c;
    float t_skin_c;
    float meal_carbs_g;        /* >0 when the user requests a meal bolus this minute */
    bool  user_confirmed;      /* user pressed confirm on a held bolus             */
    bool  reservoir_replaced;  /* user installed a fresh reservoir                 */
} pht_input_t;

typedef struct {
    float deliver_mu;          /* insulin to deliver this minute (milliunits)      */
    pht_state_t state;
    float dcs;                 /* delivery confidence score 0..1                   */
    float potency;             /* estimated potency 0..1                           */
    float iob_u;               /* thermal-time insulin on board (U)                */
    uint32_t alarms;           /* PHT_ALM_* bits                                   */
} pht_output_t;

typedef struct { float mu_left; float rate_mu_per_min; } pht_bolus_t;
typedef struct { float mu; uint16_t requested_min; bool active; } pht_pending_t;

typedef struct {
    pht_config_t cfg;
    float potency;
    float tau;                 /* thermal time (min)                               */
    uint32_t minute;
    pht_bolus_t queue[PHT_MAX_BOLUS_QUEUE];
    pht_pending_t pending;
    float dose_mu[PHT_MAX_DOSE_HISTORY];
    float dose_tau[PHT_MAX_DOSE_HISTORY];
    uint16_t dose_head;
} pht_ctx_t;

void pht_default_config(pht_config_t *cfg);
void pht_init(pht_ctx_t *ctx, const pht_config_t *cfg, float initial_potency);
void pht_step(pht_ctx_t *ctx, const pht_input_t *in, pht_output_t *out);

/* exposed for unit tests */
float pht_phi(const pht_config_t *cfg, float t_skin_c);
float pht_kdeg(const pht_config_t *cfg, float t_res_c);
float pht_action_remaining(float tau_elapsed, float tmax);

#endif
