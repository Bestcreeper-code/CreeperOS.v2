#include "defines/tty.h"
#include "defines/ioctl.h"
#include "kernel_node.h"
#include "debug/Logger.h"
#include "printf/printf.h"
#include "vfs/chardev/chardev.h"
#include "drivers/PS-2/kbd/ps2-kbd.h"
#include "input/input.h"

static int kbd_event_to_tty(const input_key_event* ev, char* out, size_t out_sz) {
#if TTY_KEYMAP_AZERTY
    static const char normal[128] = {
        0, 27, '&','e','"','\'','(','-','e','_','c','a',')','=', '\b','\t',
        'a','z','e','r','t','y','u','i','o','p','^','$','\n', 0,'q','s',
        'd','f','g','h','j','k','l','m','u','`', 0,'*','w','x','c','v',
        'b','n',',',';',':','!', 0,'*', 0,' ', 0,0,0,0,0,0,
        0,0,0,0,0,0,0,'7','8','9','-','4','5','6','+','1',
        '2','3','0','.',0,0,'<',0,0,0,0,0,0,0,0,0
    };
    static const char shifted[128] = {
        0, 27, '1','2','3','4','5','6','7','8','9','0','+','+', '\b','\t',
        'A','Z','E','R','T','Y','U','I','O','P','"','`','\n', 0,'Q','S',
        'D','F','G','H','J','K','L','M','%','~', 0,'|','W','X','C','V',
        'B','N','?','.','/','!', 0,'*', 0,' ', 0,0,0,0,0,0,
        0,0,0,0,0,0,0,'7','8','9','-','4','5','6','+','1',
        '2','3','0','.',0,0,'>',0,0,0,0,0,0,0,0,0
    };
    static const char altgr[128] = {
        0,0,0,'~','#','{','[','|','`','\\','^','@',']','}',0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
    };
#else
    static const char normal[128] = {
        0, 27, '1','2','3','4','5','6','7','8','9','0','-','=', '\b','\t',
        'q','w','e','r','t','y','u','i','o','p','[',']','\n', 0,'a','s',
        'd','f','g','h','j','k','l',';','\'','`', 0,'\\','z','x','c','v',
        'b','n','m',',','.','/', 0,'*', 0,' ', 0,0,0,0,0,0,
        0,0,0,0,0,0,0,'7','8','9','-','4','5','6','+','1',
        '2','3','0','.',0,0,0,0,0,0,0,0,0,0,0,0
    };
    static const char shifted[128] = {
        0, 27, '!','@','#','$','%','^','&','*','(',')','_','+', '\b','\t',
        'Q','W','E','R','T','Y','U','I','O','P','{','}','\n', 0,'A','S',
        'D','F','G','H','J','K','L',':','"','~', 0,'|','Z','X','C','V',
        'B','N','M','<','>','?', 0,'*', 0,' ', 0,0,0,0,0,0,
        0,0,0,0,0,0,0,'7','8','9','-','4','5','6','+','1',
        '2','3','0','.',0,0,0,0,0,0,0,0,0,0,0,0
    };
    static const char altgr[128] = {0};
#endif

    uint8_t key = (uint8_t)(ev->code & 0xFF);
    bool ext = ((ev->code >> 8) & 0xFF) == 0xE0;

    if (ext) {
        const char* seq = NULL;
        switch (key) {
            case 0x48: seq = "\x1b[A"; break; // up
            case 0x50: seq = "\x1b[B"; break; // down
            case 0x4D: seq = "\x1b[C"; break; // right
            case 0x4B: seq = "\x1b[D"; break; // left
            case 0x47: seq = "\x1b[H"; break; // home
            case 0x4F: seq = "\x1b[F"; break; // end
            case 0x53: seq = "\x1b[3~"; break; // delete
            default: return 0;
        }
        int n = 0;
        while (seq[n] && (size_t)n < out_sz) { out[n] = seq[n]; n++; }
        return n;
    }

    if (key >= 128) return 0;

    char c = 0;
    if ((ev->modifiers & INPUT_MOD_ALTGR) && altgr[key])
        c = altgr[key];
    else {
        bool shift = (ev->modifiers & INPUT_MOD_SHIFT) != 0;
        bool caps = (ev->modifiers & INPUT_MOD_CAPS) != 0;
        bool letter = (normal[key] >= 'a' && normal[key] <= 'z');
        bool upper = letter ? (shift ^ caps) : shift;
        c = upper ? shifted[key] : normal[key];
        if (!c) c = upper ? normal[key] : shifted[key];
    }
    if (!c) return 0;

    if ((ev->modifiers & INPUT_MOD_CTRL) && ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))) {
        c = (char)((c | 0x20) - 'a' + 1);
    }

    if (out_sz < 1) return 0;
    out[0] = c;
    return 1;
}

static ssize_t devtty_read(struct file* file, char* buf, size_t count, loff_t* offset) {
    RET_IF(!file || !buf, -E_INVAL);
    (void)offset;

    size_t n = 0;
    while (n < count) {
        input_key_event ev;
        if (!ps2_kbd_read_event(&ev)) {
            if (n > 0) break;
            if (file->f_flags & O_NONBLOCK) return -E_AGAIN;
            while (!ps2_kbd_read_event(&ev))
                __asm__ __volatile__("pause");
        }
        if (!ev.pressed)
            continue;

        char tmp[8];
        int len = kbd_event_to_tty(&ev, tmp, sizeof(tmp));
        if (len <= 0)
            continue;

        for (int i = 0; i < len && n < count; i++)
            buf[n++] = tmp[i];

        if (tmp[0] == '\n' || n >= count)
            break;
    }
    return (ssize_t)n;
}

static ssize_t devtty_write(struct file* file, const char* buf, size_t count, loff_t* offset) {
    RET_IF(!file || !buf, -E_INVAL);
    
    ktty_write(buf, count);
    
    if (offset)
    *offset += count;

return count;
}

static int devtty_ioctl(struct file* fil, int op, unsigned long arg) {
    switch (op) {
        case IOCTL_TCGETS: {
            struct termios* pr = (struct termios*)arg;
            
        }
    }
}

static struct file_operations devtty_fops = {
    .open = vfs_kernel_node_open,
    .read = devtty_read,
    .write = devtty_write,
    .release = vfs_kernel_node_release,
    .lseek = chardev_lseek,
    // .ioctl = 
};

VFS_KERNEL_NODE(tty, "/dev/tty", &devtty_fops, 0666 | S_IFCHR)
