/*
 * board_info.h - identity strings reported to the Duet main board.
 *
 * BOARD_TYPE_NAME is the short name RepRapFirmware uses to recognise the board
 * type and to name firmware files, so keep it stable.
 */
#ifndef BOARD_INFO_H
#define BOARD_INFO_H

#define BOARD_TYPE_NAME      "PowerDrive"
#define FIRMWARE_VERSION     "0.1.0"
#define FIRMWARE_DATE        __DATE__
#define BOOTLOADER_NAME      "none"
#define BOOTLOADER_VERSION   "none"

#endif /* BOARD_INFO_H */
