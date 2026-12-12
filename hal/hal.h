/* Hardware abstraction layer - implement for your target board.
 * RESEARCH PROTOTYPE - NOT FOR HUMAN USE. */
#ifndef PHT_HAL_H
#define PHT_HAL_H
#include <stdbool.h>
#include <stdint.h>
float hal_read_reservoir_temp_a(void);  /* degC, thermistor A           */
float hal_read_reservoir_temp_b(void);  /* degC, thermistor B           */
float hal_read_skin_temp(void);         /* degC, infusion-site sensor   */
bool  hal_read_cgm(float *mgdl, float *trend_mgdl_per_min);
void  hal_motor_deliver_mu(float mu);   /* drive the pump mechanism     */
void  hal_buzzer(uint32_t alarm_bits);  /* beep / vibrate pattern       */
void  hal_display(int state, float dcs, float iob_u, uint32_t alarm_bits);
bool  hal_user_confirmed(void);
float hal_user_meal_carbs(void);
bool  hal_reservoir_replaced(void);
void  hal_wait_one_minute(void);
#endif
