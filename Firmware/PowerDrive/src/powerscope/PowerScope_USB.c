/*
 * PowerScope_USB.c
 *
 * See PowerScope_USB.h.
 */

#if defined(COMPONENT_MW_EMUSB_DEVICE)

#include <string.h>
#include "cybsp.h"
#include "USB.h"
#include "USB_Bulk.h"
#include "USB_HW_Infineon_psc3m6.h"
#include "PowerScope_USB.h"

/* Millisecond tick for the stack */
volatile uint32_t g_tick_ms;

static const USB_DEVICE_INFO PS_deviceInfo =
{
    PowerScope_USB_VENDOR_ID,
    PowerScope_USB_PRODUCT_ID,
    PowerScope_USB_VENDOR_NAME,
    PowerScope_USB_PRODUCT_NAME,
    PowerScope_USB_SERIAL_NUMBER
};

static const USB_MS_OS_EXT_PROP PS_msExtProp =
{
    USB_MSOS_EXT_PROPTYPE_REG_SZ,
    "DeviceInterfaceGUID",
    PowerScope_USB_INTERFACE_GUID,
    0U                          /* NUL-terminated, same as the stack's own */
};

static USB_BULK_HANDLE     PS_bulkHandle;
static volatile bool       PS_streamRequested = false;
static bool                PS_wasActive;
static U8                  PS_epOutBuffer[PowerScope_USB_PACKET_SIZE];

#define PS_RING_MASK        (PowerScope_USB_RING_FRAMES - 1U)
#define PS_CHUNK_BYTES      (PowerScope_USB_CHUNK_FRAMES * PowerScope_FRAME_BYTES)

volatile uint32_t PowerScope_USB_dropped_frames;

/* Single producer (sendFrame) / single consumer (task) ring buffer. head and
 * tail are free-running frame counters. */
static channel_data_t    PS_ring[PowerScope_USB_RING_FRAMES][PowerScope_FRAME_WORDS];
static volatile uint32_t PS_head;
static volatile uint32_t PS_tail;

static void PowerScope_USB_init(void);
static bool PowerScope_USB_isActive(void);
static void PowerScope_USB_sendFrame(const channel_data_t *frame);
static void PowerScope_USB_task(void);
static int  PowerScope_USB_vendorRequestHook(const USB_SETUP_PACKET *pSetupPacket);

const PowerScope_transport_t PowerScope_USB_transport =
{
    .init     = PowerScope_USB_init,
    .isActive = PowerScope_USB_isActive,
    .sendFrame = PowerScope_USB_sendFrame,
    .task     = PowerScope_USB_task
};

/* emUSB tick source: called every ms from SysTick */
void SysTick_Handler(void)
{
    g_tick_ms++;
    USB_DRIVER_Infineon_PSC3M6_SysTick();
}

U32 USB_OS_GetTickCnt(void)
{
    return (U32)g_tick_ms;
}

/* Registers the vendor-class bulk interface (IN 0x81, OUT 0x02) with WinUSB
 * descriptors and starts the stack. */
static void PowerScope_USB_init(void)
{
    USB_BULK_INIT_DATA initData;

    SystemCoreClockUpdate();
    (void)SysTick_Config(SystemCoreClock / PowerScope_USB_TICK_HZ);

    USBD_Init();

    /* Endpoint order matters: IN first so that it becomes 0x81. The OUT
     * endpoint is unused but part of the bulk interface. */
    initData.EPIn  = USBD_AddEP(USB_DIR_IN,  USB_TRANSFER_TYPE_BULK, 0, NULL, 0);
    initData.EPOut = USBD_AddEP(USB_DIR_OUT, USB_TRANSFER_TYPE_BULK, 0,
                                PS_epOutBuffer, sizeof(PS_epOutBuffer));
    PS_bulkHandle = USBD_BULK_Add(&initData);

    /* Microsoft OS descriptors: Windows binds WinUSB automatically and
     * registers the PowerScope interface GUID. This is what
     * USBD_BULK_SetMSDescInfo() does, with the stack's default GUID. Must come
     * after USBD_BULK_Add() and before USBD_Start(). */
    USBD_SetMSDescInfo(0U, "WINUSB", NULL, &PS_msExtProp, 1U);

    USBD_SetVendorRequestHook(0, PowerScope_USB_vendorRequestHook);
    USBD_SetDeviceInfo(&PS_deviceInfo);
    USBD_Start();
}

/* Stream only while the host has configured the device and asked for data */
static bool PowerScope_USB_isActive(void)
{
    const bool active = PS_streamRequested &&
                        ((USBD_GetState() & USB_STAT_CONFIGURED) == USB_STAT_CONFIGURED);

    /* PowerScope starts its timer right after this returns true: begin with
     * an empty ring */
    if (active && !PS_wasActive)
    {
        PS_head = 0U;
        PS_tail = 0U;
        PowerScope_USB_dropped_frames = 0U;
    }
    PS_wasActive = active;

    return active;
}

static void PowerScope_USB_sendFrame(const channel_data_t *frame)
{
    if ((PS_head - PS_tail) >= PowerScope_USB_RING_FRAMES)
    {
        PowerScope_USB_dropped_frames++;
        return;
    }

    memcpy(PS_ring[PS_head & PS_RING_MASK], frame, PowerScope_FRAME_BYTES);

    __DMB();
    PS_head++;
}

/* The ring is a whole number of chunks, so a chunk is always one contiguous
 * slice of it and is sent straight from there. The frames are released only
 * after the write, so the timer interrupt cannot overwrite them. */
static void PowerScope_USB_task(void)
{
    if ((PS_head - PS_tail) < PowerScope_USB_CHUNK_FRAMES)
    {
        return;
    }

    /* A host that stops reading must not block the stream: drop the chunk */
    if (USBD_BULK_Write(PS_bulkHandle, PS_ring[PS_tail & PS_RING_MASK], PS_CHUNK_BYTES,
                        PowerScope_USB_WRITE_TIMEOUT_MS) != (int)PS_CHUNK_BYTES)
    {
        USBD_BULK_CancelWrite(PS_bulkHandle);
    }
    PS_tail += PowerScope_USB_CHUNK_FRAMES;
}

/* Handles the start / stop vendor requests. Called from the USB ISR, so it
 * only sets a flag; PowerScope_task() starts / stops the stream.
 * Returns 0 if the request was handled, 1 to let the stack process / stall it. */
static int PowerScope_USB_vendorRequestHook(const USB_SETUP_PACKET *pSetupPacket)
{
    switch (pSetupPacket->bRequest)
    {
        case PowerScope_USB_REQUEST_START:
            PS_streamRequested = true;
            break;

        case PowerScope_USB_REQUEST_STOP:
            PS_streamRequested = false;
            break;

        default:
            return 1;
    }

    /* Zero-length data stage: acknowledge */
    USBD_WriteEP0FromISR(NULL, 0, 0);
    return 0;
}

#endif /* COMPONENT_MW_EMUSB_DEVICE */
