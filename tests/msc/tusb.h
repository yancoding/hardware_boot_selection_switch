#pragma once

#include <stdbool.h>
#include <stdint.h>

#define CFG_TUD_MSC 1
#define SCSI_SENSE_NOT_READY 0x02
#define SCSI_SENSE_ILLEGAL_REQUEST 0x05
#define SCSI_SENSE_DATA_PROTECT 0x07
#define SCSI_CMD_PREVENT_ALLOW_MEDIUM_REMOVAL 0x1E

bool tud_msc_set_sense(uint8_t lun, uint8_t key, uint8_t code, uint8_t qualifier);
