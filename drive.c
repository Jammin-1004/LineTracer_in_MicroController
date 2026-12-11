#include "run70.h"
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/pwm.h"

/* Both IR sensors sit on the line (black = 1). Motor A is the right wheel,
 * motor B the left. */
enum {
    TRACKING_PIN_L = 17,
    TRACKING_PIN_R = 18,
    MOTOR_PIN_A_1A = 10,
    MOTOR_PIN_A_1B = 11,
    MOTOR_PIN_B_1A = 12,
    MOTOR_PIN_B_1B = 13,
    FORWARD_SPEED_U16 = 60000,
    TURN_SPEED_U16 = 45000,
    SOFT_SPEED_U16 = 38000,       /* pivot duty for the first SOFT_TICKS */
    SOFT_TICKS = 25,
    BRAKE_TICKS = 3,              /* counter-pivot when the line is back */
    SHORT_PIVOT_TICKS = 75,
    STRAIGHTEN_TICKS = 30,
    LEFT_LOST_WINDOW_TICKS = 300, /* U-turn rule window after a lost left pivot */
    BRIEF_RIGHT_TICKS = 10,
    PWM_FREQUENCY_HZ = 1000,
    PWM_PERIOD_COUNTS = 10000,
    LED_BOOT_FLASH_MS = 150,
    LED_PERIOD_TICKS = 1000000 / CONTROL_INTERVAL_US,
    LED_ON_TICKS = 200000 / CONTROL_INTERVAL_US,
};
_Static_assert(MOTOR_PIN_A_1A % 2 == 0 && MOTOR_PIN_A_1B == MOTOR_PIN_A_1A + 1, "motor A slice");
_Static_assert(MOTOR_PIN_B_1A % 2 == 0 && MOTOR_PIN_B_1B == MOTOR_PIN_B_1A + 1, "motor B slice");

static uint led_tick;
static uint prev_command;
static uint last_turn;
static uint turn_ticks;
static bool pivot_lost;
static uint pivot_side, prev_pivot_side;
static uint brake_ticks, straighten_ticks, brake_from;
static uint left_lost_age, right_ticks;
static bool memory_turn;

static uint16_t level(uint16_t duty)
{
    return (uint16_t)(((uint32_t)duty * PWM_PERIOD_COUNTS + UINT16_MAX / 2u) / UINT16_MAX);
}

static void motor(uint16_t a1, uint16_t a2, uint16_t b1, uint16_t b2)
{
    pwm_set_both_levels(pwm_gpio_to_slice_num(MOTOR_PIN_A_1A), level(a1), level(a2));
    pwm_set_both_levels(pwm_gpio_to_slice_num(MOTOR_PIN_B_1A), level(b1), level(b2));
}

static void reset_state(void)
{
    prev_command = STOP_COMMAND;
    last_turn = 0;
    turn_ticks = 0;
    pivot_lost = false;
    pivot_side = 0;
    prev_pivot_side = 0;
    brake_ticks = 0;
    straighten_ticks = 0;
    left_lost_age = LEFT_LOST_WINDOW_TICKS;
    right_ticks = 0;
    memory_turn = false;
}

void drive_init(void)
{
    const uint pins[] = {MOTOR_PIN_A_1A, MOTOR_PIN_A_1B, MOTOR_PIN_B_1A, MOTOR_PIN_B_1B};
    for (uint i = 0; i < count_of(pins); ++i) {
        gpio_init(pins[i]);
        gpio_put(pins[i], false);
        gpio_set_dir(pins[i], GPIO_OUT);
    }
    gpio_init(TRACKING_PIN_L);
    gpio_set_dir(TRACKING_PIN_L, GPIO_IN);
    gpio_pull_up(TRACKING_PIN_L);
    gpio_init(TRACKING_PIN_R);
    gpio_set_dir(TRACKING_PIN_R, GPIO_IN);
    gpio_pull_up(TRACKING_PIN_R);

    pwm_config config = pwm_get_default_config();
    pwm_config_set_wrap(&config, PWM_PERIOD_COUNTS - 1u);
    pwm_config_set_clkdiv(&config, (float)clock_get_hz(clk_sys) /
                                   (PWM_FREQUENCY_HZ * PWM_PERIOD_COUNTS));
    const uint slice_a = pwm_gpio_to_slice_num(MOTOR_PIN_A_1A);
    const uint slice_b = pwm_gpio_to_slice_num(MOTOR_PIN_B_1A);
    pwm_init(slice_a, &config, false);
    pwm_init(slice_b, &config, false);
    motor(0, 0, 0, 0);
    for (uint i = 0; i < count_of(pins); ++i) gpio_set_function(pins[i], GPIO_FUNC_PWM);
    pwm_set_mask_enabled((1u << slice_a) | (1u << slice_b));

    gpio_init(PICO_DEFAULT_LED_PIN);
    gpio_put(PICO_DEFAULT_LED_PIN, false);
    gpio_set_dir(PICO_DEFAULT_LED_PIN, GPIO_OUT);
    led_tick = 0;
    reset_state();

    for (uint i = 0; i < 3; ++i) {
        gpio_put(PICO_DEFAULT_LED_PIN, true);
        sleep_ms(LED_BOOT_FLASH_MS);
        gpio_put(PICO_DEFAULT_LED_PIN, false);
        sleep_ms(LED_BOOT_FLASH_MS);
    }
}

/* On while driving, a 1 Hz pulse while stopped. */
static void update_led(uint command)
{
    gpio_put(PICO_DEFAULT_LED_PIN, command != STOP_COMMAND || led_tick < LED_ON_TICKS);
    led_tick = (led_tick + 1u) % LED_PERIOD_TICKS;
}

static uint read_track(void)
{
    const uint32_t in = gpio_get_all();
    return (((in >> TRACKING_PIN_L) & 1u) << 1u) | ((in >> TRACKING_PIN_R) & 1u);
}

RunSample drive_tick(uint32_t elapsed_us)
{
    const uint raw = read_track();
    uint track = raw;
    uint command = STOP_COMMAND;
    const uint16_t pivot = turn_ticks < SOFT_TICKS ? SOFT_SPEED_U16 : TURN_SPEED_U16;

    /* Line back under both sensors after a pivot: straighten after a short
     * pivot that reversed the one before, otherwise counter-pivot briefly. */
    if (track == 3 && (prev_command == TURN_RIGHT_COMMAND || prev_command == TURN_LEFT_COMMAND)) {
        brake_from = prev_command;
        if (turn_ticks <= SHORT_PIVOT_TICKS && prev_pivot_side != 0 &&
            prev_pivot_side != prev_command) {
            straighten_ticks = STRAIGHTEN_TICKS;
            brake_ticks = 0;
        } else {
            brake_ticks = BRAKE_TICKS;
            straighten_ticks = 0;
        }
    } else if (track != 3) {
        brake_ticks = 0;
        straighten_ticks = 0;
    }

    if (straighten_ticks > 0) {
        --straighten_ticks;
        if (brake_from == TURN_RIGHT_COMMAND) motor(0, FORWARD_SPEED_U16, 0, 0);
        else motor(0, 0, 0, FORWARD_SPEED_U16);
        command = STRAIGHTEN_COMMAND;
    } else if (brake_ticks > 0) {
        --brake_ticks;
        if (brake_from == TURN_RIGHT_COMMAND) motor(0, TURN_SPEED_U16, TURN_SPEED_U16, 0);
        else motor(TURN_SPEED_U16, 0, 0, TURN_SPEED_U16);
        command = BRAKE_COMMAND;
    } else {
        /* U-turn rule: soon after a left pivot that lost the line, a brief
         * right pivot ending in 00 keeps turning left. */
        if (track == 0 && last_turn == TURN_RIGHT_COMMAND &&
            right_ticks < BRIEF_RIGHT_TICKS && left_lost_age < LEFT_LOST_WINDOW_TICKS) {
            last_turn = TURN_LEFT_COMMAND;
            memory_turn = true;
        }
        if (track == 0) track = last_turn;  /* line lost: keep the last turn */
        switch (track) {
        case 1:
            motor(pivot, 0, 0, pivot);
            command = TURN_RIGHT_COMMAND;
            break;
        case 2:
            motor(0, pivot, pivot, 0);
            command = TURN_LEFT_COMMAND;
            break;
        case 3:
            motor(0, FORWARD_SPEED_U16, 0, FORWARD_SPEED_U16);
            command = FORWARD_COMMAND;
            break;
        default:
            motor(0, 0, 0, 0);
            break;
        }
    }

    if (prev_command == TURN_LEFT_COMMAND && command != TURN_LEFT_COMMAND && pivot_lost)
        left_lost_age = 0;
    else if (left_lost_age < LEFT_LOST_WINDOW_TICKS)
        ++left_lost_age;
    if (command != TURN_LEFT_COMMAND) memory_turn = false;

    if (command == TURN_RIGHT_COMMAND || command == TURN_LEFT_COMMAND) {
        last_turn = command;
        if (command == prev_command) {
            ++turn_ticks;
            pivot_lost = pivot_lost || raw == 0;
        } else {
            turn_ticks = 1u;
            pivot_lost = raw == 0;
            prev_pivot_side = pivot_side;
            pivot_side = command;
        }
        if (command == TURN_RIGHT_COMMAND) right_ticks = turn_ticks;
    } else {
        turn_ticks = 0;
        pivot_lost = false;
    }
    prev_command = command;
    update_led(command);
    return (RunSample){elapsed_us, 0, (uint8_t)(raw | (memory_turn ? TRACK_MEM_FLAG : 0u)),
                       (uint8_t)command};
}

RunSample drive_stop(uint32_t elapsed_us)
{
    motor(0, 0, 0, 0);
    reset_state();
    update_led(STOP_COMMAND);
    return (RunSample){elapsed_us, 0, (uint8_t)read_track(), STOP_COMMAND};
}
