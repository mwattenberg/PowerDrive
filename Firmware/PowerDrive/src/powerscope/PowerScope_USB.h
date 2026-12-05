/*
 * PowerScope_USB.h
 *
 * PowerScope transport: USB full-speed vendor-class bulk interface using
 * SEGGER emUSB-Device, enumerating as a WinUSB device.
 *
 * The stream is on bulk IN endpoint 0x81. The host gates it with two vendor
 * requests on the control endpoint: REQUEST_START and REQUEST_STOP. The
 * interface GUID is registered through the Microsoft OS descriptors, which is
 * how the host application finds the device.
 *
 * The transport owns the 1 ms system tick that emUSB needs when it runs
 * without an RTOS (build with USBD_NORTOS_TICKCNT_ENABLE=0).
 *
 * Only built when the emUSB-Device library is part of the project.
 */

#ifndef POWERSCOPE_USB_H_
#define POWERSCOPE_USB_H_

#include "PowerScope.h"

/*******************************************************************************
 * USB identity
 ******************************************************************************/
#ifndef PowerScope_USB_VENDOR_ID
#define PowerScope_USB_VENDOR_ID            (0x04B4U)
#endif
#ifndef PowerScope_USB_PRODUCT_ID
#define PowerScope_USB_PRODUCT_ID           (0x0082U)
#endif
#ifndef PowerScope_USB_VENDOR_NAME
#define PowerScope_USB_VENDOR_NAME          "Infineon / mwattenberg"
#endif
#ifndef PowerScope_USB_PRODUCT_NAME
#define PowerScope_USB_PRODUCT_NAME         "PowerScope"
#endif
#ifndef PowerScope_USB_SERIAL_NUMBER
#define PowerScope_USB_SERIAL_NUMBER        NULL
#endif

/* The host application finds the device through this interface GUID */
#ifndef PowerScope_USB_INTERFACE_GUID
#define PowerScope_USB_INTERFACE_GUID       "{8D2C9D52-5C6B-4F0B-9F1B-3EBE8C4F9A61}"
#endif

/*******************************************************************************
 * USB protocol
 ******************************************************************************/
/* Full-speed bulk packet size. A chunk (PowerScope_USB_CHUNK_FRAMES frames)
 * must be a whole number of packets. */
#define PowerScope_USB_PACKET_SIZE          (64U)

/* Vendor requests (control endpoint) that start / stop the stream */
#define PowerScope_USB_REQUEST_START        (0xA0U)
#define PowerScope_USB_REQUEST_STOP         (0xA1U)

/* A write that the host does not read within this time is abandoned and the
 * chunk is dropped, so the stream resyncs when the host stops reading. */
#ifndef PowerScope_USB_WRITE_TIMEOUT_MS
#define PowerScope_USB_WRITE_TIMEOUT_MS     (100)
#endif

/*******************************************************************************
 * Buffering
 *
 * Frames are produced in an interrupt, the host reads large transfers: frames are
 * collected in a ring buffer and sent as chunks from the main loop.
 ******************************************************************************/
/* Ring buffer size in frames, a power of two and a multiple of
 * PowerScope_USB_CHUNK_FRAMES. It has to absorb the longest time the host
 * needs for one chunk (ring time = RING_FRAMES / PowerScope_SAMPLE_RATE_HZ). */
#ifndef PowerScope_USB_RING_FRAMES
#define PowerScope_USB_RING_FRAMES          (1024U)
#endif

/* Frames per bulk transfer; chunks are sent straight from the ring. Larger
 * chunks amortize the per-transfer overhead (higher throughput) at the cost of
 * latency. The host reads one transfer at a time and the endpoint is not
 * polled in between, so the chunk must be large enough to hide that gap. */
#ifndef PowerScope_USB_CHUNK_FRAMES
#define PowerScope_USB_CHUNK_FRAMES         (128U)
#endif

/* System tick rate for the stack */
#define PowerScope_USB_TICK_HZ              (1000U)

/* Frames lost because the ring was full, reset when the stream starts. Read it
 * with a debugger, or send it to the host as a channel. */
extern volatile uint32_t PowerScope_USB_dropped_frames;

extern const PowerScope_transport_t PowerScope_USB_transport;

#endif /* POWERSCOPE_USB_H_ */
