#ifndef _ACTIVITY_LED_H_
#define _ACTIVITY_LED_H_

void activity_led_on();
void activity_led_off_maybe();
// Overrides the build's LED pin (-1 = none). The pin must be set up already.
void activity_led_set_pin(int pin, bool inverted);

#endif
