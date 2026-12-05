/*
 * can_port.c - see can_port.h
 */
#include "can_port.h"

#include <string.h>

#include "cy_pdl.h"
#include "cybsp.h"

#include "../duet/duet_wire.h"
#include "motion_clock.h"

#define CAN_HW        canfd_0_chan_1_HW
#define CAN_CH        canfd_0_chan_1_CHANNEL_NUM
#define CAN_IRQ       canfd_0_chan_1_IRQ_0
#define CAN_IRQ_PRIO  2u

#define RX_RING_SIZE  16u                   /* power of two */
#define TX_RING_SIZE  16u                   /* power of two */
#define TX_BUFFER     0u                    /* a single dedicated Tx buffer keeps frames in order */

/* CAN-FD controller memory layout: ext filters + Rx FIFO0 + (empty) FIFO1/Rx buffers + Tx event
 * FIFO + 1 Tx buffer. With 64 byte elements an Rx element is 72 bytes: 16 * 72 + ... < 2 KiB. */
#define RX_FIFO0_ELEMENTS   16u
#define MESSAGE_RAM_SIZE    4096u

/* Nominal bit timing. Duet describes timing in quanta of the 48 MHz CAN clock, and our CAN clock is
 * 48 MHz, so prescaler 1 reproduces it exactly: bit = 1 sync quantum + tseg1 + tseg2, with
 * tseg1 = nTseg1 and tseg2 = period - 1 - nTseg1. The default (48 quanta, tseg1 36, tseg2 11, SJW 11)
 * gives 1 Mbit/s with a 77 % sample point. The PDL takes register values, i.e. quanta minus 1. */
static cy_stc_canfd_bitrate_t s_nominal_bitrate;
/* The data phase is unused (no bit-rate switching) but must hold valid values: 1 Mbit/s as 16 quanta. */
static const cy_stc_canfd_bitrate_t k_data_bitrate =
{
    .prescaler     = 3u - 1u,
    .timeSegment1  = 12u - 1u,
    .timeSegment2  = 3u - 1u,
    .syncJumpWidth = 3u - 1u,
};
static const cy_stc_canfd_transceiver_delay_compensation_t k_tdc = { .tdcEnabled = false, .tdcOffset = 0u, .tdcFilterWindow = 0u };

/* Receive filters. Classic-type extended filters: a frame passes if (id & mask) == (efid1 & mask).
 *   [0] destination == this board     [1] destination == broadcast (127)
 * Anything else is rejected in hardware. The dst field is bits 6..0 of the identifier. */
#define NUM_XID_FILTERS 2u
static cy_stc_canfd_f0_t k_f0[NUM_XID_FILTERS] =
{
    { .efid1 = 0u, .efec = CY_CANFD_EFEC_STORE_RX_FIFO_0 },
    { .efid1 = DUET_BROADCAST_ADDRESS, .efec = CY_CANFD_EFEC_STORE_RX_FIFO_0 },
};
static cy_stc_canfd_f1_t k_f1[NUM_XID_FILTERS] =
{
    { .efid2 = 0x7Fu, .eft = CY_CANFD_EFT_CLASSIC_FILTER },
    { .efid2 = 0x7Fu, .eft = CY_CANFD_EFT_CLASSIC_FILTER },
};
static cy_stc_extid_filter_t k_xid_filters[NUM_XID_FILTERS] =
{
    { .f0_f = &k_f0[0], .f1_f = &k_f1[0] },
    { .f0_f = &k_f0[1], .f1_f = &k_f1[1] },
};
static const cy_stc_canfd_sid_filter_config_t k_sid_cfg = { .numberOfSIDFilters = 0u, .sidFilter = NULL };
static const cy_stc_canfd_extid_filter_config_t k_xid_cfg =
{
    .numberOfEXTIDFilters = NUM_XID_FILTERS,
    .extidFilter = k_xid_filters,
    .extIDANDMask = 0x1FFFFFFFul,
};
static const cy_stc_canfd_global_filter_config_t k_global_filter =
{
    .nonMatchingFramesStandard = CY_CANFD_REJECT_NON_MATCHING,
    .nonMatchingFramesExtended = CY_CANFD_REJECT_NON_MATCHING,
    .rejectRemoteFramesStandard = true,
    .rejectRemoteFramesExtended = true,
};
static const cy_en_canfd_fifo_config_t k_fifo0 =
{
    .mode = CY_CANFD_FIFO_MODE_OVERWRITE,   /* never stall on a full FIFO; the newest frame wins */
    .watermark = 0u,
    .numberOfFIFOElements = RX_FIFO0_ELEMENTS,
    .topPointerLogicEnabled = false,
};
static const cy_en_canfd_fifo_config_t k_fifo1 =
{
    .mode = CY_CANFD_FIFO_MODE_BLOCKING,
    .watermark = 0u,
    .numberOfFIFOElements = 0u,
    .topPointerLogicEnabled = false,
};

static cy_stc_canfd_context_t s_ctx;

/* ---- software rings ---- */
static can_frame_t s_rx_ring[RX_RING_SIZE];
static volatile uint32_t s_rx_head;      /* written by the ISR */
static volatile uint32_t s_rx_tail;      /* written by the main loop */

typedef struct { uint32_t id; uint8_t len; uint8_t data[64]; } tx_item_t;
static tx_item_t s_tx_ring[TX_RING_SIZE];
static uint32_t s_tx_head;               /* main loop only */
static uint32_t s_tx_tail;

static can_stats_t s_stats;

/* Tx buffer descriptor handed to the PDL */
static cy_stc_canfd_t0_t s_t0 = { .id = 0u, .rtr = CY_CANFD_RTR_DATA_FRAME, .xtd = CY_CANFD_XTD_EXTENDED_ID, .esi = CY_CANFD_ESI_ERROR_ACTIVE };
static cy_stc_canfd_t1_t s_t1 = { .dlc = 0u, .brs = false, .fdf = CY_CANFD_FDF_CAN_FD_FRAME, .efc = false, .mm = 0u };
static uint32_t s_tx_words[16];
static cy_stc_canfd_tx_buffer_t s_tx_buf = { .t0_f = &s_t0, .t1_f = &s_t1, .data_area_f = s_tx_words };

/* ---- receive ---- */

static void rx_callback(bool rx_fifo_msg, uint8_t buf_or_fifo, cy_stc_canfd_rx_buffer_t *msg)
{
    (void)rx_fifo_msg;
    (void)buf_or_fifo;

    /* Sample both clocks back to back, then back-date to the frame's start with the controller's
     * hardware timestamp (1 us units at the 1 Mbit/s bit rate, 16 bit). */
    const uint32_t now_ticks = motion_clock_ticks();
    const uint16_t ts_now = (uint16_t)CAN_HW->CH[CAN_CH].M_TTCAN.TSCV;

    if (msg->r0_f->xtd != CY_CANFD_XTD_EXTENDED_ID || msg->r0_f->rtr != CY_CANFD_RTR_DATA_FRAME)
    {
        return;
    }

    const uint32_t latency_us = (uint16_t)(ts_now - (uint16_t)msg->r1_f->rxts);
    if (latency_us < s_stats.min_rx_latency_us) { s_stats.min_rx_latency_us = latency_us; }
    if (latency_us > s_stats.max_rx_latency_us) { s_stats.max_rx_latency_us = latency_us; }

    const uint32_t head = s_rx_head;
    if ((uint32_t)(head - s_rx_tail) >= RX_RING_SIZE)
    {
        ++s_stats.rx_overflow;
        return;
    }

    can_frame_t *f = &s_rx_ring[head & (RX_RING_SIZE - 1u)];
    f->id = msg->r0_f->id & 0x1FFFFFFFu;
    f->len = duet_dlc_to_len(msg->r1_f->dlc);
    f->rx_ticks = now_ticks - (latency_us * 3u) / 4u;       /* 1 us = 0.75 ticks of 750 kHz */
    memcpy(f->data, msg->data_area_f, f->len);
    ++s_stats.rx_frames;

    s_rx_head = head + 1u;      /* publish after the frame is complete */
}

static void error_callback(uint32_t error_mask)
{
    if ((error_mask & (CANFD_CH_M_TTCAN_IR_RF0L__Msk | CANFD_CH_M_TTCAN_IR_RF0F_Msk)) != 0u)
    {
        ++s_stats.rx_fifo_lost;
    }
    Cy_CANFD_ClearInterrupt(CAN_HW, CAN_CH, error_mask);
}

static void can_isr(void)
{
    Cy_CANFD_IrqHandler(CAN_HW, CAN_CH, &s_ctx);
}

/* ---- public API ---- */

static void set_address_filters(uint8_t address)
{
    k_f0[0].efid1 = address;
    k_f0[1].efid1 = DUET_BROADCAST_ADDRESS;
}

bool can_port_init(uint8_t own_address, const duet_can_timing_t *timing)
{
    set_address_filters(own_address);
    const uint16_t tseg2 = duet_timing_tseg2(timing);
    s_nominal_bitrate.prescaler = 0u;
    s_nominal_bitrate.timeSegment1 = (uint32_t)timing->n_tseg1 - 1u;
    s_nominal_bitrate.timeSegment2 = (uint32_t)tseg2 - 1u;
    s_nominal_bitrate.syncJumpWidth = (uint32_t)timing->n_jump_width - 1u;
    s_stats.min_rx_latency_us = UINT32_MAX;

    const cy_stc_canfd_config_t cfg =
    {
        .txCallback = NULL,
        .rxCallback = rx_callback,
        .errorCallback = error_callback,
        .canFDMode = true,                          /* ISO CAN-FD frames; BRS is simply never requested */
        .bitrate = &s_nominal_bitrate,
        .fastBitrate = &k_data_bitrate,
        .tdcConfig = &k_tdc,
        .sidFilterConfig = &k_sid_cfg,
        .extidFilterConfig = &k_xid_cfg,
        .globalFilterConfig = &k_global_filter,
        .rxBufferDataSize = CY_CANFD_BUFFER_DATA_SIZE_64,
        .rxFIFO1DataSize = CY_CANFD_BUFFER_DATA_SIZE_64,
        .rxFIFO0DataSize = CY_CANFD_BUFFER_DATA_SIZE_64,
        .txBufferDataSize = CY_CANFD_BUFFER_DATA_SIZE_64,
        .rxFIFO0Config = &k_fifo0,
        .rxFIFO1Config = &k_fifo1,
        .noOfRxBuffers = 0u,
        .noOfTxBuffers = 1u,
        .messageRAMaddress = CY_CAN0MRAM_BASE + 0u,
        .messageRAMsize = MESSAGE_RAM_SIZE,
    };

    const cy_stc_sysint_t irq_cfg = { .intrSrc = CAN_IRQ, .intrPriority = CAN_IRQ_PRIO };
    (void)Cy_SysInt_Init(&irq_cfg, &can_isr);
    NVIC_EnableIRQ(CAN_IRQ);

    if (Cy_CANFD_Init(CAN_HW, CAN_CH, &cfg, &s_ctx) != CY_CANFD_SUCCESS)
    {
        return false;
    }

    /* Hardware Rx timestamps: internal counter, one count per nominal bit time (1 us at 1 Mbit/s).
     * TSCC is write-protected outside configuration mode, which Cy_CANFD_Init has just left. */
    if (Cy_CANFD_ConfigChangesEnable(CAN_HW, CAN_CH) != CY_CANFD_SUCCESS)
    {
        return false;
    }
    CAN_HW->CH[CAN_CH].M_TTCAN.TSCC = _VAL2FLD(CANFD_CH_M_TTCAN_TSCC_TSS, 1u) | _VAL2FLD(CANFD_CH_M_TTCAN_TSCC_TCP, 0u);
    return Cy_CANFD_ConfigChangesDisable(CAN_HW, CAN_CH) == CY_CANFD_SUCCESS;
}

bool can_port_send(uint32_t id, const uint8_t *data, uint8_t len)
{
    if ((uint32_t)(s_tx_head - s_tx_tail) >= TX_RING_SIZE || len > 64u)
    {
        ++s_stats.tx_dropped;
        return false;
    }
    tx_item_t *t = &s_tx_ring[s_tx_head & (TX_RING_SIZE - 1u)];
    t->id = id & 0x1FFFFFFFu;
    t->len = duet_padded_len(len);
    memset(t->data, 0, sizeof t->data);
    if (len > 0u)
    {
        memcpy(t->data, data, len);
    }
    ++s_tx_head;
    ++s_stats.tx_queued;
    return true;
}

bool can_port_receive(can_frame_t *out)
{
    const uint32_t tail = s_rx_tail;
    if (tail == s_rx_head)
    {
        return false;
    }
    *out = s_rx_ring[tail & (RX_RING_SIZE - 1u)];
    s_rx_tail = tail + 1u;
    return true;
}

static bool hw_tx_busy(void)
{
    return (CAN_HW->CH[CAN_CH].M_TTCAN.TXBRP & (1u << TX_BUFFER)) != 0u;
}

void can_port_poll(void)
{
    /* bus-off: the controller sets INIT; clearing it starts the standard recovery sequence */
    if ((CAN_HW->CH[CAN_CH].M_TTCAN.CCCR & CANFD_CH_M_TTCAN_CCCR_INIT_Msk) != 0u)
    {
        ++s_stats.bus_off_events;
        CAN_HW->CH[CAN_CH].M_TTCAN.CCCR &= ~CANFD_CH_M_TTCAN_CCCR_INIT_Msk;
    }

    while (s_tx_tail != s_tx_head && !hw_tx_busy())
    {
        const tx_item_t *t = &s_tx_ring[s_tx_tail & (TX_RING_SIZE - 1u)];
        s_t0.id = t->id;
        s_t1.dlc = duet_len_to_dlc(t->len);
        memcpy(s_tx_words, t->data, sizeof s_tx_words);
        if (Cy_CANFD_UpdateAndTransmitMsgBuffer(CAN_HW, CAN_CH, &s_tx_buf, TX_BUFFER, &s_ctx) != CY_CANFD_SUCCESS)
        {
            break;      /* try again next pass */
        }
        ++s_tx_tail;
    }
}

bool can_port_tx_idle(void)
{
    return s_tx_tail == s_tx_head && !hw_tx_busy();
}

const can_stats_t *can_port_stats(void)
{
    return &s_stats;
}
