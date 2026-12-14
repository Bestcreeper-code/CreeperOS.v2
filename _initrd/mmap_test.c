#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/mman.h>
#include <unistd.h>

#define WIDTH  1280
#define HEIGHT 800
#define PITCH  (WIDTH * 4)   // bytes per row
#define SCALE  4

static const uint8_t glyph_O[7] = {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
static const uint8_t glyph_I[7] = {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x1F};

static void draw_glyph(uint8_t* fb, int x, int y,
                       const uint8_t* glyph, uint32_t color)
{
    for (int dy = 0; dy < 7 * SCALE; dy++) {
        if (y + dy >= HEIGHT)
            break;
        uint32_t* row = (uint32_t*)(fb + (size_t)(y + dy) * PITCH);

        for (int dx = 0; dx < 5 * SCALE; dx++) {
            if (x + dx >= WIDTH)
                break;
            if (glyph[dy / SCALE] & (0x10 >> (dx / SCALE)))
                row[x + dx] = color;
        }
    }
}

int main(void)
{
    int fd = open("/dev/fb", O_RDWR);
    if (fd < 0) {
        perror("open /dev/fb");
        return 1;
    }

    size_t size = (size_t)PITCH * HEIGHT;
    uint8_t* fb = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (fb == MAP_FAILED) {
        perror("mmap");
        close(fd);
        return 1;
    }

    static const uint32_t colors[] = {
        0xFF0000, 0x00FF00, 0x0000FF, 0xFFFF00, 0xFF00FF, 0x00FFFF
    };

    for (int frame = 0; frame < 120; frame++) {
        int n = frame;
        for (int y = 0; y < HEIGHT; y += 9 * SCALE) {
            for (int x = 0; x < WIDTH; x += 14 * SCALE) {
                uint32_t c = colors[n++ % 6];
                draw_glyph(fb, x, y, glyph_O, c);
                draw_glyph(fb, x + 6 * SCALE, y, glyph_I, c);
            }
        }
        printf("oi %d\n", frame);
    }

    munmap(fb, size);
    close(fd);
    return 0;
}