#ifndef ECSIM_REGISTER_MAP_H
#define ECSIM_REGISTER_MAP_H
#define ECSIM_TAP_DEFAULT "ecsim0"
#define ECSIM_ETHERTYPE 0x88A4
#define ECSIM_MAX_FRAME 1600
#define ECSIM_MAX_SLAVES 32

#define ESC_TYPE             0x0000
#define ESC_STATION_ADDRESS  0x0010
#define ESC_ALIAS_ADDRESS    0x0012
#define ESC_DL_CONTROL       0x0100
#define ESC_DL_STATUS        0x0110
#define ESC_AL_CONTROL       0x0120
#define ESC_AL_STATUS        0x0130
#define ESC_AL_STATUS_CODE   0x0134
#define ESC_EEPROM_CONTROL   0x0502
#define ESC_EEPROM_DATA      0x0508
#define ESC_DC_SYSTEM_TIME   0x0910

#define EC_STATE_INIT   0x01
#define EC_STATE_PREOP  0x02
#define EC_STATE_SAFEOP 0x04
#define EC_STATE_OP     0x08

#define EC_CMD_APRD 0x01
#define EC_CMD_APWR 0x02
#define EC_CMD_APRW 0x03
#define EC_CMD_FPRD 0x04
#define EC_CMD_FPWR 0x05
#define EC_CMD_FPRW 0x06
#define EC_CMD_BRD  0x07
#define EC_CMD_BWR  0x08
#define EC_CMD_BRW  0x09
#define EC_CMD_LRD  0x0A
#define EC_CMD_LWR  0x0B
#define EC_CMD_LRW  0x0C

#define EC_CMD_ARMW 0x0D
#define EC_CMD_FRMW 0x0E
#endif
