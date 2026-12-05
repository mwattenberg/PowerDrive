/*
 * main.c - PowerDrive firmware entry point.
 *
 * Phase A (Design/04_firmware_duet_can.md section 14): the board joins the Duet
 * CAN-FD bus as an expansion board: announces itself, tracks the master clock,
 * and answers returnInfo / reset / standard requests. No motor control yet.
 */
#include "cy_pdl.h"
#include "cybsp.h"

#include "src/bench/bench_pwm.h"
#include "src/board/board.h"
#include "src/board/can_port.h"
#include "src/board/motion_clock.h"
#include "src/board/nvm.h"
#include "src/drive/drive.h"
#include "src/drive/pwm.h"
#include "src/duet/duet_node.h"
#include "src/duet/duet_wire.h"
#include "src/board/bringup.h"
#include "src/board/tli49012.h"
#include "src/board/xdp720.h"
#include "src/powerscope/PowerScope.h"
#include "src/powerscope/PowerScope_USB.h"
#include "src/powerscope/ps_channels.h"

static const duet_ops_t k_duet_ops =
{
    .send           = can_port_send,
    .ticks          = motion_clock_ticks,
    .millis         = motion_clock_millis,
    .emergency_stop = board_emergency_stop,
    .safe_state     = board_safe_state,
    .reset          = board_reset,
    .tx_idle        = can_port_tx_idle,
    .unique_id      = board_unique_id,
    .store_identity = board_store_identity,
    .nvm_summary    = board_nvm_summary,
    .drive_summary  = board_drive_summary,
};

static duet_node_t s_node;

/* RUN LED pattern shows the link state at a glance:
 *   waiting for the bus: slow blink | syncing: medium | announcing: fast | operational: mostly on */
static void update_leds(uint32_t now_ms)
{
    static uint32_t last_toggle_ms;
    static bool run_on;
    uint32_t half_period_ms;
    switch (s_node.state)
    {
    case DUET_STATE_SYNCING:     half_period_ms = 250u; break;
    case DUET_STATE_ANNOUNCING:  half_period_ms = 100u; break;
    case DUET_STATE_OPERATIONAL: half_period_ms = (run_on ? 900u : 100u); break;
    case DUET_STATE_SAFE:        half_period_ms = 500u; break;
    case DUET_STATE_WAIT_BUS:
    default:                     half_period_ms = 1000u; break;
    }

    if ((uint32_t)(now_ms - last_toggle_ms) >= half_period_ms)
    {
        last_toggle_ms = now_ms;
        run_on = !run_on;
        Cy_GPIO_Write(PIN_LED_RUN_PORT, PIN_LED_RUN_PIN, run_on ? 1u : 0u);
    }
    Cy_GPIO_Write(PIN_LED_FAULT_PORT, PIN_LED_FAULT_PIN, (s_node.state == DUET_STATE_SAFE) ? 1u : 0u);
}

int main(void)
{
    if (cybsp_init() != CY_RSLT_SUCCESS)
    {
        CY_ASSERT(0);
    }
    pwm_outputs_disconnect();       /* gate inputs low before anything else can run */
#ifdef BENCH_PWM_PATTERN
    bench_pwm_run();                /* bench only: fixed open-loop PWM, never returns */
#endif
    __enable_irq();

    motion_clock_init();

    /* CAN address and bit timing come from the EEPROM (set with M952); a blank or damaged EEPROM
     * leaves the defaults, so commission new boards one at a time. */
    uint8_t address = DUET_DEFAULT_ADDRESS;
    duet_can_timing_t timing;
    duet_timing_default(&timing);

    nvm_init();
    nvm_identity_t stored;
    if (nvm_load_identity(&stored))
    {
        address = stored.can_address;
        if (stored.timing_valid)
        {
            timing = stored.timing;
        }
    }

    duet_node_init(&s_node, &k_duet_ops, address, &timing);
    if (!can_port_init(address, &timing))
    {
        CY_ASSERT(0);
    }

    /* position sensor SPI */
    (void)tli49012_init();

    /* input eFuse: limits are volatile, so program them after every power-up */
    if (xdp720_init(XDP720_DEFAULT_ADDRESS))
    {
        xdp720_config_t efuse;
        xdp720_config_defaults(&efuse);
        (void)xdp720_configure(&efuse);
    }

    drive_init();
    PowerScope_init(ps_channels_read, &PowerScope_USB_transport);     /* USB telemetry stream */

    for (;;)
    {
        can_frame_t frame;
        while (can_port_receive(&frame))
        {
            duet_node_on_frame(&s_node, frame.id, frame.data, frame.len, frame.rx_ticks);
        }
        duet_node_poll(&s_node);
        can_port_poll();
        drive_poll();
        bringup_poll(motion_clock_millis());
        PowerScope_task();
        update_leds(motion_clock_millis());
    }
}
