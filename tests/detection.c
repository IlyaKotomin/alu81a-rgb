/* Exercise the CLI with fake sysfs entries and hidraw calls. */
#include <assert.h>
#include <dirent.h>
#include <fcntl.h>
#include <linux/hidraw.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <errno.h>

static const char *nodes[3];
static int next_entry, selected, writes, fail_write;

static DIR *fake_dir(const char *path)
{
    assert(!strcmp(path, "/sys/class/hidraw"));
    next_entry = 0;
    return (DIR *)&next_entry;
}

static struct dirent *fake_entry(DIR *dir)
{
    static struct dirent entry;
    (void)dir;
    if (next_entry == 3) return NULL;
    snprintf(entry.d_name, sizeof(entry.d_name), "hidraw%d", 2 - next_entry++);
    return &entry;
}

static FILE *fake_uevent(const char *path, const char *mode)
{
    static char id[] = "HID_ID=0003:0000342D:0000E40B\n";
    assert(strstr(path, "/device/uevent"));
    return fmemopen(id, sizeof(id), mode);
}

static int fake_open(const char *path, int flags)
{
    int index;
    assert(flags == O_RDWR);
    assert(sscanf(path, "/dev/hidraw%d", &index) == 1 && index >= 0 && index < 3);
    return index;
}

static int fake_ioctl(int fd, unsigned long request, void *arg)
{
    if (request == HIDIOCGRAWINFO) {
        struct hidraw_devinfo *info = arg;
        info->vendor = 0x342d;
        info->product = (short)0xe40b;
        return 0;
    }
    if (!nodes[fd]) {
        errno = EACCES;
        return -1;
    }
    FILE *file = fopen(nodes[fd], "r");
    assert(file);
    unsigned char bytes[HID_MAX_DESCRIPTOR_SIZE];
    unsigned len = 0;
    while (len < sizeof(bytes) && fscanf(file, "%hhx", &bytes[len]) == 1)
        len++;
    fclose(file);
    if (request == HIDIOCGRDESCSIZE) {
        *(int *)arg = len;
    } else {
        assert(request == HIDIOCGRDESC);
        struct hidraw_report_descriptor *desc = arg;
        assert(desc->size == len);
        memcpy(desc->value, bytes, len);
    }
    return 0;
}

static ssize_t fake_write(int fd, const unsigned char *buf, size_t len)
{
    assert(fd == selected && len == 32 && buf[0] == 7 + writes && buf[1] == 0x41);
    writes++;
    if (fail_write) {
        errno = EPIPE;
        return -1;
    }
    return len;
}

#define opendir fake_dir
#define readdir fake_entry
#define closedir(dir) ((void)(dir))
#define fopen fake_uevent
#define open fake_open
#define ioctl fake_ioctl
#define write fake_write
#define close(fd) ((void)(fd))
#define main cli
#include "../main.c"
#undef main

static void run(const char *a, const char *b, const char *c, int expected, int manual)
{
    nodes[0] = a;
    nodes[1] = b;
    nodes[2] = c;
    selected = expected;
    writes = 0;
    char *args[] = {"alu81a-rgb", "--color", "yellow", "--delay", "0", "--verbose",
                    "--device", "/dev/hidraw2", NULL};
    int result = cli(manual ? 8 : 6, args);
    assert((result != 0) == (expected < 0 || fail_write));
    assert(writes == (expected < 0 ? 0 : fail_write ? 1 : 2));
}

int main(void)
{
    const char *kbd = "tests/keyboard.hex", *raw = "tests/raw.hex";
    const char *other = "tests/composite.hex";
    run(kbd, raw, other, 1, 0);
    run(other, kbd, raw, 2, 0);
    run(raw, other, kbd, 0, 0);
    run(NULL, other, raw, 2, 0);
    run(kbd, NULL, other, -1, 0);
    run(raw, kbd, NULL, 2, 1);
    fail_write = 1;
    run(raw, raw, other, 0, 0);

    /* Extended Usage, split input, multi-byte count and global push/pop. */
    uint8_t alt[] = {0x0b,0x61,0,0x60,0xff,0xa1,1,0x75,8,0x96,32,0,
                     0xa4,0x95,16,0x81,2,0x81,2,0xb4,0x91,2,0xc0};
    assert(!check_descriptor(alt, sizeof(alt), 0));
    for (size_t i = 0; i < sizeof(alt); i++)
        assert(check_descriptor(alt, i, 0));
    alt[10] = 31;
    assert(check_descriptor(alt, sizeof(alt), 0));
    alt[10] = 32;
    alt[1] = 0x62;
    assert(check_descriptor(alt, sizeof(alt), 0));
    alt[1] = 0x61;
    alt[12] = 0xb4;
    assert(check_descriptor(alt, sizeof(alt), 0));
    puts("Detection tests passed");
}
