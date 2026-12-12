/* Example main loop for a real board. Do NOT flash onto a pump worn by anyone.
 * Build only after implementing hal.h for your hardware. */
#include "../src/ph_taik.h"
#include "hal.h"

int main(void)
{
    pht_config_t cfg; pht_default_config(&cfg);
    pht_ctx_t ctx;    pht_init(&ctx, &cfg, 1.0f);
    for (;;) {
        pht_input_t in = {0}; pht_output_t out;
        in.cgm_valid = hal_read_cgm(&in.glucose_mgdl, &in.glucose_trend_mgdl_per_min);
        in.t_res_a_c = hal_read_reservoir_temp_a();
        in.t_res_b_c = hal_read_reservoir_temp_b();
        in.t_skin_c = hal_read_skin_temp();
        in.meal_carbs_g = hal_user_meal_carbs();
        in.user_confirmed = hal_user_confirmed();
        in.reservoir_replaced = hal_reservoir_replaced();
        pht_step(&ctx, &in, &out);
        hal_motor_deliver_mu(out.deliver_mu);
        if (out.alarms) hal_buzzer(out.alarms);
        hal_display(out.state, out.dcs, out.iob_u, out.alarms);
        hal_wait_one_minute();
    }
}
