/*
 * PowerScope.h
 *
 * General purpose, high-performance data streaming from a microcontroller to
 * the PowerScope host application.
 *
 * PowerScope sits between two interchangeable parts and knows nothing about
 * either of them. Its own timer sets the stream rate; on every tick it asks
 * the application for the current channel values and sends them:
 *
 *   timer ISR --read()--> application values --sendFrame()--> transport
 *   (rate)               (ADC, PI controller,                 (USB, UART,
 *                         state, ...)                          SPI, ...)
 *
 *   - The application provides a read function that copies the current value
 *     of each channel. The values are sampled asynchronously to the stream:
 *     a value that changes faster than the stream rate is simply sampled, one
 *     that changes slower appears repeatedly.
 *   - A transport carries the frames to the host and decides how to buffer
 *     them: a serial link can push a frame straight into its FIFO, USB
 *     collects frames into large chunks. Ready-made transports:
 *     PowerScope_USB.h, PowerScope_SCB.h.
 *
 * Typical use:
 *
 *   static void my_read(channel_data_t *channel_data) { ... }
 *
 *   PowerScope_init(my_read, &PowerScope_USB_transport);
 *   for (;;)
 *   {
 *       PowerScope_task();
 *   }
 *
 * Everything that defines the stream (frame format, channels, rate) is a
 * define in this header. Defines that only concern one transport live in that
 * transport's header. All defines can be overridden from the build (DEFINES
 * in the Makefile).
 */

#ifndef POWERSCOPE_H_
#define POWERSCOPE_H_

#include <stdbool.h>
#include <stdint.h>

/*******************************************************************************
 * Frame format
 *
 * One frame = START_SEQUENCE followed by NUMBER_OF_CHANNELS samples, all
 * little-endian channel_data_t. The host finds frames by the start sequence.
 ******************************************************************************/
typedef int16_t channel_data_t;

#ifndef PowerScope_NUMBER_OF_CHANNELS
#define PowerScope_NUMBER_OF_CHANNELS       (12U)
#endif
#ifndef PowerScope_START_SEQUENCE
#define PowerScope_START_SEQUENCE           ((channel_data_t)0xAAAA)
#endif
#define PowerScope_CHANNEL_DATA_SIZE        (sizeof(channel_data_t))
#define PowerScope_FRAME_WORDS              (1U + PowerScope_NUMBER_OF_CHANNELS)
#define PowerScope_FRAME_BYTES              (PowerScope_FRAME_WORDS * PowerScope_CHANNEL_DATA_SIZE)

/*******************************************************************************
 * Stream rate
 *
 * Frames per second sent to the host, set by the PowerScope timer
 * (TIMER_POWERSCOPE). The period must fit the 16-bit counter.
 ******************************************************************************/
#ifndef PowerScope_SAMPLE_RATE_HZ
#define PowerScope_SAMPLE_RATE_HZ           (30000UL)
#endif

/* Priority of the timer interrupt, and so of read() and sendFrame() */
#ifndef PowerScope_TIMER_IRQ_PRIORITY
#define PowerScope_TIMER_IRQ_PRIORITY       (5U)
#endif

/*******************************************************************************
 * Types
 ******************************************************************************/
/* Copy the current value of each of the PowerScope_NUMBER_OF_CHANNELS channels
 * into channel_data. Called from the timer interrupt: keep it short. */
typedef void (*PowerScope_read_t)(channel_data_t *channel_data);

/* The transport. */
typedef struct
{
    /* Bring up the link. Called once from PowerScope_init(). */
    void (*init)(void);

    /* True while the host wants data: PowerScope starts its timer on the
     * transition to true and stops it on the transition to false. Links
     * without a host handshake (UART, SPI) simply return true. */
    bool (*isActive)(void);

    /* Take one complete frame (PowerScope_FRAME_WORDS words). Called from the
     * timer interrupt. The frame is only valid during the call. */
    void (*sendFrame)(const channel_data_t *frame);

    /* Service the link from the main loop while the stream is running.
     * Optional, may be NULL. */
    void (*task)(void);
} PowerScope_transport_t;

/*******************************************************************************
 * API
 ******************************************************************************/
/* Bring up the transport and the timer (stopped until the host asks for data).
 * Call after the device is initialized and the global interrupts are enabled.
 * read and transport must stay valid. */
void PowerScope_init(PowerScope_read_t read, const PowerScope_transport_t *transport);

/* Starts / stops the stream as the transport reports the host's wish and
 * services the transport. Call repeatedly from the main loop. */
void PowerScope_task(void);

#endif /* POWERSCOPE_H_ */
