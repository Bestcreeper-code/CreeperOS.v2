#pragma once
#include <stdint.h>

#define CMD_CLIENT_SHIFT 29
#define CMD_CLIENT_MI (0u << CMD_CLIENT_SHIFT)
#define CMD_CLIENT_2D (2u << CMD_CLIENT_SHIFT)
#define CMD_CLIENT_3D (3u << CMD_CLIENT_SHIFT)

#define CMD_LEN(dw) ((dw) - 2)// size - header size

#define MI_OP(op) (CMD_CLIENT_MI | ((uint32_t)(op) << 23))
#define BLT_OP(op) (CMD_CLIENT_2D | ((uint32_t)(op) << 22))