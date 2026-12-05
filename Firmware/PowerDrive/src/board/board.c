/*
 * board.c - see board.h
 */
#include "board.h"

#include <stdio.h>
#include <string.h>

#include "cy_pdl.h"
#include "cybsp.h"

#include "nvm.h"
#include "../drive/drive.h"

void board_emergency_stop(void)
{
    drive_emergency_stop();     /* all gate inputs low, latched as a fault */
}

void board_safe_state(void)
{
    board_emergency_stop();
}

void board_reset(void)
{
    NVIC_SystemReset();
    for (;;)
    {
    }
}

void board_unique_id(uint8_t id[16])
{
    const uint64_t uid = Cy_SysLib_GetUniqueId();
    memset(id, 0, 16);
    memcpy(id, &uid, sizeof uid);
}

bool board_store_identity(uint8_t new_address, const duet_can_timing_t *timing)
{
    /* start from the stored identity so changing only one of address/timing keeps the other */
    nvm_identity_t id;
    if (!nvm_load_identity(&id))
    {
        id.can_address = DUET_DEFAULT_ADDRESS;
        id.timing_valid = false;
        duet_timing_default(&id.timing);
    }
    if (new_address != 0u)
    {
        id.can_address = new_address;
    }
    if (timing != NULL)
    {
        id.timing = *timing;
        id.timing_valid = true;
    }
    return nvm_store_identity(&id);
}

void board_nvm_summary(char *buf, size_t cap)
{
    const nvm_status_t *s = nvm_status();
    snprintf(buf, cap, "EEPROM %s, identity %s (seq %u), read errors %lu, write errors %lu",
             s->eeprom_present ? "present" : "NOT FOUND", s->identity_valid ? "stored" : "default",
             (unsigned)s->identity_seq, (unsigned long)s->read_errors, (unsigned long)s->write_errors);
}

void board_drive_summary(char *buf, size_t cap)
{
    static const char *const states[] = { "off", "precharge", "run", "FAULT" };
    const uint32_t st = g_drive.state;
    snprintf(buf, cap,
             "Drive %s, faults 0x%lX, Vbus %.1f V, winding currents %.3f/%.3f A (common mode %.3f/%.3f), "
             "id %.3f iq %.3f A, main loop %.1f kHz, overruns %lu",
             st < 4u ? states[st] : "?", (unsigned long)g_drive.faults, (double)drive_vbus(),
             (double)drive_winding_current(0u), (double)drive_winding_current(1u),
             (double)drive_common_mode_current(0u), (double)drive_common_mode_current(1u),
             (double)g_drive.id, (double)g_drive.iq, (double)drive_loop_khz(), (unsigned long)g_drive.isr_overruns);
}
