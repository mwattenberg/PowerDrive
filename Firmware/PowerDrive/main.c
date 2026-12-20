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

#ifdef LED_TEST
#ifndef LED_TEST_ECO_DRIVE_UW
#define LED_TEST_ECO_DRIVE_UW 50u     /* start of the search for the lowest drive level the driver accepts (about 28 uW for 50 ohm, 21 pF) */
#endif
/* LED_TEST=1 (make LEDTEST=1): tolerate a failing clock (e.g. crystal not starting) so main() is reached; the device
 * then runs from the internal oscillator. Only blinks D2/D3, nothing else is started. */
volatile uint32_t g_clock_error;
volatile uint32_t g_eco_result[16], g_eco_status[16], g_eco_cfg[16], g_eco_config2_default;
void cycfg_ClockStartupError(uint32_t error)
{
    g_clock_error = error;
}
#endif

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
#ifdef LED_TEST
    /* no cybsp_init(): its clock setup would hang on the missing crystal; run on the default clock */
    Cy_GPIO_Pin_Init(PIN_LED_RUN_PORT, PIN_LED_RUN_PIN, &PIN_LED_RUN_config);
    Cy_GPIO_Pin_Init(PIN_LED_FAULT_PORT, PIN_LED_FAULT_PIN, &PIN_LED_FAULT_config);
    /* ECO diagnostic: try several crystal settings, result per try in g_eco_result[] (0 = started, 1 = bad param,
     * 2 = timeout), status register after each try in g_eco_status[]. 100 ms timeout each. */
    {
        /* ECO on and left on, default trims from the driver, so the crystal pins can be probed */
        (void)Cy_GPIO_Pin_FastInit(GPIO_PRT1, 0, CY_GPIO_DM_ANALOG, 0UL, HSIOM_SEL_GPIO);
        (void)Cy_GPIO_Pin_FastInit(GPIO_PRT1, 1, CY_GPIO_DM_ANALOG, 0UL, HSIOM_SEL_GPIO);
        /* lowest drive level the driver accepts, starting at LED_TEST_ECO_DRIVE_UW: result per try in g_eco_result[1..],
         * accepted level in g_eco_cfg[0] */
        {
            uint32_t d = (uint32_t)LED_TEST_ECO_DRIVE_UW;
            for (uint32_t k = 1u; k < 16u && d <= 40u; k++, d++)
            {
                g_eco_result[k] = (uint32_t)Cy_SysClk_EcoConfigure(16000000UL, 21u, 50u, d);
                if (g_eco_result[k] == 0u) { g_eco_cfg[0] = d; g_eco_result[0] = 0u; break; }
                g_eco_result[0] = g_eco_result[k];
            }
        }
        SRSS_CLK_ECO_CONFIG |= SRSS_CLK_ECO_CONFIG_ECO_EN_Msk;
        Cy_SysLib_DelayUs(30000u);
        g_eco_status[0] = SRSS_CLK_ECO_STATUS & 3u;
        g_eco_config2_default = SRSS_CLK_ECO_CONFIG2;
    }
    for (;;)
    {
        Cy_GPIO_Write(PIN_LED_RUN_PORT, PIN_LED_RUN_PIN, 1u);
        Cy_GPIO_Write(PIN_LED_FAULT_PORT, PIN_LED_FAULT_PIN, 0u);
        for (volatile uint32_t i = 0; i < 4800u; i++) { }
        Cy_GPIO_Write(PIN_LED_RUN_PORT, PIN_LED_RUN_PIN, 0u);
        Cy_GPIO_Write(PIN_LED_FAULT_PORT, PIN_LED_FAULT_PIN, 1u);
        for (volatile uint32_t i = 0; i < 4800u; i++) { }
    }
#endif
    if (cybsp_init() != CY_RSLT_SUCCESS)
    {
        CY_ASSERT(0);
    }
    pwm_outputs_disconnect();       /* gate inputs low before anything else can run */
#ifdef LED_TEST
    for (;;)
    {
        Cy_GPIO_Write(PIN_LED_RUN_PORT, PIN_LED_RUN_PIN, 1u);
        Cy_GPIO_Write(PIN_LED_FAULT_PORT, PIN_LED_FAULT_PIN, 0u);
        Cy_SysLib_Delay(300u);
        Cy_GPIO_Write(PIN_LED_RUN_PORT, PIN_LED_RUN_PIN, 0u);
        Cy_GPIO_Write(PIN_LED_FAULT_PORT, PIN_LED_FAULT_PIN, 1u);
        Cy_SysLib_Delay(300u);
    }
#endif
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
