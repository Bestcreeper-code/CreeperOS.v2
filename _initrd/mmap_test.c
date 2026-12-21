#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>

#define FB_W  1280
#define FB_H  800
#define SCALE 4

#define F "/tmp/st_file"
#define D "/tmp/st_dir"
#define R "/tmp/st_res"

static int passed, failed, skipped;

#define CHECK(c) do { \
    if (c) passed++; \
    else { failed++; printf("  FAIL line %d: %s\n", __LINE__, #c); } \
    fflush(stdout); \
} while (0)

/* Raw syscalls, so broken libc sysdeps don't affect results. */
static long sc6(long n, long a, long b, long c, long d, long e, long f)
{
    register long r10 __asm__("r10") = d;
    register long r8 __asm__("r8") = e;
    register long r9 __asm__("r9") = f;
    long ret;
    __asm__ volatile("syscall" : "=a"(ret)
        : "a"(n), "D"(a), "S"(b), "d"(c), "r"(r10), "r"(r8), "r"(r9)
        : "rcx", "r11", "memory");
    return ret;
}
#define sc(n, ...) sc_(n, ##__VA_ARGS__, 0, 0, 0, 0, 0, 0)
#define sc_(n, a, b, c, d, e, f, ...) \
    sc6(n, (long)(a), (long)(b), (long)(c), (long)(d), (long)(e), (long)(f))

static int wait_code(long pid)
{
    int st = 0;
    if (pid <= 0 || sc(61, pid, &st, 0, 0) != pid)
        return -1;
    return (st & 0x7f) ? -1 : (st >> 8) & 0xff;
}

static void test_file(void)
{
    char buf[16] = {0};
    long fd = sc(2, F, O_CREAT | O_RDWR | O_TRUNC, 0600);
    CHECK(fd >= 0);
    CHECK(sc(1, fd, "hello", 5) == 5);
    CHECK(sc(8, fd, 0, 0) == 0);
    CHECK(sc(0, fd, buf, 5) == 5 && !memcmp(buf, "hello", 5));

    long d = sc(32, fd);
    CHECK(d >= 0 && d != fd);
    CHECK(sc(33, fd, 20) == 20);
    CHECK(sc(8, 20, 0, 1) == 5);
    CHECK(sc(3, 20) == 0);
    CHECK(sc(3, d) == 0);
    CHECK(sc(3, fd) == 0);
    CHECK(sc(0, fd, buf, 1) < 0);

    CHECK(sc(21, F, 0) == 0);
    CHECK(sc(87, F) == 0);
    CHECK(sc(21, F, 0) < 0);

    fd = sc(85, F, 0600);
    CHECK(fd >= 0);
    sc(3, fd);
    CHECK(sc(87, F) == 0);
}

struct dirent64_k {
    uint64_t ino;
    int64_t off;
    uint16_t reclen;
    uint8_t type;
    char name[];
};

static void test_dirs(void)
{
    char old[256] = {0}, cwd[256] = {0};
    _Alignas(8) char buf[1024];

    CHECK(sc(83, D, 0700) == 0);
    CHECK(sc(79, old, sizeof(old)) > 0);
    CHECK(sc(80, D) == 0);
    CHECK(sc(79, cwd, sizeof(cwd)) > 0 && !strcmp(cwd, D));
    CHECK(sc(80, old) == 0);

    long fd = sc(257, -100, D "/f", O_CREAT | O_RDWR, 0600);
    CHECK(fd >= 0);
    sc(3, fd);

    int found = 0;
    long n;
    fd = sc(2, D, O_RDONLY, 0);
    CHECK(fd >= 0);
    while ((n = sc(217, fd, buf, sizeof(buf))) > 0) {
        for (long p = 0; p < n;) {
            struct dirent64_k *e = (void *)(buf + p);
            if (!e->reclen)
                break;
            found |= !strcmp(e->name, "f");
            p += e->reclen;
        }
    }
    CHECK(n == 0 && found);
    sc(3, fd);

    CHECK(sc(263, -100, D "/f", 0) == 0);
    CHECK(sc(84, D) == 0);
    CHECK(sc(258, -100, D, 0700) == 0);
    CHECK(sc(263, -100, D, 0x200) == 0);  /* AT_REMOVEDIR */
}

static void test_anon(void)
{
    long r = sc(9, 0, 8192, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHECK(r > 0 && !(r & 0xfff));
    if (r <= 0)
        return;

    volatile char *p = (void *)r;
    CHECK(p[0] == 0 && p[8191] == 0);
    p[0] = 'a';
    p[8191] = 'z';
    CHECK(p[0] == 'a' && p[8191] == 'z');

    CHECK(sc(10, r, 8192, PROT_READ) == 0);
    CHECK(p[0] == 'a');
    CHECK(sc(10, r, 8192, PROT_READ | PROT_WRITE) == 0);
    p[0] = 'b';
    CHECK(p[0] == 'b');
    CHECK(sc(11, r, 8192) == 0);
}

static void test_brk(void)
{
    long cur = sc(12, 0);
    CHECK(cur > 0);
    if (cur <= 0)
        return;
    CHECK(sc(12, cur + 4096) == cur + 4096);
    if (sc(12, 0) == cur + 4096) {
        *(volatile char *)cur = 1;
        CHECK(*(volatile char *)cur == 1);
    }
    CHECK(sc(12, cur) == cur);
}

/* Top-right "OI" only, so the console text on the left stays readable. */
static void test_fb(void)
{
    static const uint8_t glyphs[2][7] = {
        {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E},
        {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x1F},
    };
    static const uint32_t colors[] = {0xFFFF0000, 0xFF00FF00, 0xFF0000FF};
    size_t size = (size_t)FB_W * FB_H * 4;

    long fd = sc(2, "/dev/fb", O_RDWR, 0);
    CHECK(fd >= 0);
    if (fd < 0)
        return;

    long r = sc(9, 0, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    CHECK(r > 0 && !(r & 0xfff));
    if (r > 0) {
        volatile uint32_t *fb = (void *)r;
        int x0 = FB_W - 11 * SCALE;

        for (int frame = 0; frame < 120; frame++)
            for (int g = 0; g < 2; g++)
                for (int y = 0; y < 7 * SCALE; y++)
                    for (int x = 0; x < 5 * SCALE; x++)
                        if (glyphs[g][y / SCALE] & (0x10 >> (x / SCALE)))
                            fb[(size_t)y * FB_W + x0 + g * 6 * SCALE + x] = colors[frame % 3];

        /* Top row of 'O', second column; 0xFFFFFF ignores alpha. */
        CHECK((fb[x0 + SCALE] & 0xFFFFFF) == (colors[119 % 3] & 0xFFFFFF));
        CHECK(sc(11, r, size) == 0);
    }
    CHECK(sc(3, fd) == 0);
}

static void test_ids(void)
{
    struct { char f[6][65]; } un;  /* Linux writes 6 fields */
    struct timespec a, b;
    unsigned int groups[64];

    CHECK(sc(39) > 0);
    CHECK(sc(186) > 0);
    CHECK(sc(102) >= 0);
    CHECK(sc(104) >= 0);
    CHECK(sc(63, &un) == 0 && un.f[0][0]);
    CHECK(sc(115, 64, groups) >= 0);
    CHECK(sc(228, 1, &a) == 0);  /* CLOCK_MONOTONIC */
    CHECK(sc(228, 1, &b) == 0);
    CHECK(b.tv_sec > a.tv_sec || (b.tv_sec == a.tv_sec && b.tv_nsec >= a.tv_nsec));
    CHECK(sc(24) == 0);
}

static void test_fork(void)
{
    volatile int x = 1;
    long pid = sc(57);
    if (pid == 0) {
        x = 2;
        sc(60, 7);
    }
    CHECK(wait_code(pid) == 7);
    CHECK(x == 1);
}

static void test_exec(const char *self)
{
    long pid = sc(57);
    if (pid == 0) {
        char *argv[] = {(char *)self, "child", 0};
        char *envp[] = {0};
        sc(59, self, argv, envp);
        sc(60, 1);
    }
    CHECK(wait_code(pid) == 42);

}

static void test_creds(void)
{
    long pid = sc(57);
    if (pid == 0) {
        unsigned int groups[64];
        long n = sc(115, 64, groups);
        long uid = sc(102), gid = sc(104);
        int code = 0;
        if (n < 0 || sc(116, n, groups) != 0) code |= 1;
        if (sc(106, gid) != 0) code |= 2;
        if (sc(105, uid) != 0) code |= 4;
        sc(60, code);
    }
    CHECK(wait_code(pid) == 0);
}

static void test_prctl(void)
{
    long pid = sc(57);
    if (pid == 0) {
        static uint64_t tls = 0x1234;
        uint64_t v = 0;
        if (sc(158, 0x1002, &tls) != 0)
            sc(60, 1);
        __asm__ volatile("mov %%fs:0, %0" : "=r"(v));
        sc(60, v == 0x1234 ? 0 : 2);
    }
    CHECK(wait_code(pid) == 0);
}

/* The child saves its counts to R; no counts means it crashed. */
static void run(const char *name, void (*test)(void))
{
    int res[2] = {0, 0};

    printf("[test] %s\n", name);
    fflush(stdout);
    sc(87, R);

    long pid = sc(57);
    if (pid == 0) {
        passed = failed = 0;
        test();
        res[0] = passed;
        res[1] = failed;
        long fd = sc(2, R, O_CREAT | O_WRONLY | O_TRUNC, 0600);
        sc(1, fd, res, sizeof(res));
        sc(3, fd);
        sc(60, 0);
    }

    int st;
    if (pid < 0 || sc(61, pid, &st, 0, 0) != pid) {
        printf("  SKIP %s: fork/wait4 failed\n", name);
        skipped++;
        return;
    }

    long fd = sc(2, R, O_RDONLY, 0);
    if (fd >= 0 && sc(0, fd, res, sizeof(res)) == sizeof(res)) {
        passed += res[0];
        failed += res[1];
    } else {
        printf("  SKIP %s: crashed or result not saved\n", name);
        skipped++;
    }
    if (fd >= 0)
        sc(3, fd);
}

static const char *self_path;

static void test_exec_self(void)
{
    test_exec(self_path);
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "child"))
        return 42;

    sc(87, F);
    sc(87, D "/f");
    sc(84, D);

    self_path = argv[0];

    run("file", test_file);
    run("dirs", test_dirs);
    run("anon mmap/mprotect/munmap", test_anon);
    run("brk", test_brk);
    run("fb mmap", test_fb);
    run("ids/time/uname/yield", test_ids);
    run("fork", test_fork);
    run("exec", test_exec_self);
    run("creds", test_creds);
    run("arch_prctl", test_prctl);
    sc(87, R);

    printf("[test] passed=%d failed=%d skipped=%d\n", passed, failed, skipped);
    return failed || skipped;
}