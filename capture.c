#include "run70.h"
#include "pico/stdlib.h"
#include "hardware/sync.h"
#include "hardware/adc.h"

/* VSYS is read on GP29 / ADC3 through a 1/3 divider. */
enum { VSYS_ADC_PIN = 29, VSYS_ADC_INPUT = 3, VSYS_SAMPLES = 4, DEBOUNCE_US = 30000 };

static uint16_t vsys_mv(void)
{
    adc_select_input(VSYS_ADC_INPUT);
    uint32_t sum = 0;
    for (int i = 0; i < VSYS_SAMPLES; ++i) sum += adc_read();
    return (uint16_t)(sum * 3300u * 3u / (4096u * VSYS_SAMPLES));
}

static volatile bool falling_edge;

static void button_irq(uint gpio, uint32_t events)
{
    if (gpio == STOP_PIN && (events & GPIO_IRQ_EDGE_FALL)) falling_edge = true;
}

void stop_button_init(void)
{
    gpio_init(STOP_PIN);
    gpio_set_dir(STOP_PIN, GPIO_IN);
    gpio_pull_up(STOP_PIN);
    gpio_set_irq_enabled_with_callback(STOP_PIN, GPIO_IRQ_EDGE_FALL, true, button_irq);
    if (!gpio_get(STOP_PIN)) falling_edge = true;
}

typedef struct {
    bool stopped;
    bool waiting_for_release;
    uint64_t release_start;
} StopButton;

/* Each press toggles stopped; the button must stay released for DEBOUNCE_US. */
static bool button_stopped(StopButton *button, uint64_t now)
{
    const uint32_t irq = save_and_disable_interrupts();
    const bool pressed = falling_edge || !gpio_get(STOP_PIN);
    falling_edge = false;
    restore_interrupts(irq);

    if (pressed) {
        if (!button->waiting_for_release) {
            button->stopped = !button->stopped;
            button->waiting_for_release = true;
        }
        button->release_start = 0;
    } else if (button->waiting_for_release) {
        if (!button->release_start) button->release_start = now;
        if (now - button->release_start >= DEBOUNCE_US) button->waiting_for_release = false;
    }
    return button->stopped;
}

/* A press during the boot flashes puts the car on standby (LED 2 Hz, no log);
 * the next press starts the run and the clock. Later presses are the E-stop. */
void run_until_usb(void)
{
    StopButton button = {0};
    adc_init();
    adc_gpio_init(VSYS_ADC_PIN);
    bool failed = !log_begin();
    bool recording = !failed;
    uint64_t saved_at = 0;
    uint64_t start = time_us_64();
    uint64_t now = start;
    uint64_t next = start;
    uint32_t tick = 0;
    const bool button_start = button_stopped(&button, now);
    bool standby = button_start;
    for (;;) {
        const bool usb = gpio_get(PICO_VBUS_PIN);
        const bool stopped = button_stopped(&button, now);
        if (standby && !stopped) {
            standby = false;
            start = now;
            tick = 0;
        }
        const uint64_t elapsed = now - start;
        RunSample sample;
        if (usb || stopped) {
            sample = drive_stop((uint32_t)elapsed);
            if (stopped) sample.drive = BUTTON_STOP_COMMAND;
        } else {
            sample = drive_tick((uint32_t)elapsed);
        }
        const bool log_tick = tick % LOG_EVERY_TICKS == 0;
        if (button_start && tick == 0) sample.track |= TRACK_START_FLAG;
        ++tick;
        if (recording && !standby && log_tick && (!usb || elapsed >= RUN_US)) {
            sample.duty = vsys_mv();
            failed = !log_append(sample);
            recording = !failed && elapsed < RUN_US;
            if (!recording && !failed) saved_at = now;
        }
        if (usb) return;
        if (failed) gpio_put(PICO_DEFAULT_LED_PIN, (now / 100000u) & 1u);
        else if (standby) gpio_put(PICO_DEFAULT_LED_PIN, (now / 250000u) & 1u);
        else if (saved_at && now - saved_at < 720000u)
            gpio_put(PICO_DEFAULT_LED_PIN, ((now - saved_at) / 180000u) & 1u);  /* log saved */
        next += CONTROL_INTERVAL_US;
        sleep_until(from_us_since_boot(next));
        now = time_us_64();
    }
}
