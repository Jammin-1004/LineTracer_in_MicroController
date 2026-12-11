#include "run70.h"
#include "pico/stdlib.h"
#include "tusb.h"

int main(void)
{
    gpio_init(PICO_VBUS_PIN);
    gpio_set_dir(PICO_VBUS_PIN, GPIO_IN);
    const bool usb_boot = gpio_get(PICO_VBUS_PIN);
    stop_button_init();
    drive_init();  /* Motor outputs zero through the three boot flashes. */
    if (!usb_boot && !gpio_get(PICO_VBUS_PIN)) {
        run_until_usb();
    }
    while (!gpio_get(PICO_VBUS_PIN)) {
        sleep_ms(10);
    }
    disk_init(log_latest(), log_unfinished());
    const tusb_rhport_init_t port = {.role = TUSB_ROLE_DEVICE, .speed = TUSB_SPEED_AUTO};
    tusb_init(0, &port);
    for (;;) {
        tud_task();
    }
}
