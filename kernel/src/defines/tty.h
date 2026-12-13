#pragma once


#include "defines/ioctl.h"



#define IOCTL_TCGETS _IO('T', 1)
#define IOCTL_TCSETS _IO('T', 2)

struct termios {
    unsigned int c_iflag;
    unsigned int c_oflag;
    unsigned int c_cflag;
    unsigned int c_lflag;
    unsigned char c_line;
    unsigned char c_cc[19];
};
