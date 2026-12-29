#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

static int bit(const unsigned char *b, int n) { return (b[n / 8] >> (n % 8)) & 1; }

static int find_mouse(void) {
    char path[64], name[128];
    for (int i = 0; i < 64; i++) {
        unsigned char rel[REL_MAX / 8 + 1] = {0}, key[KEY_MAX / 8 + 1] = {0};
        snprintf(path, sizeof path, "/dev/input/event%d", i);
        int fd = open(path, O_RDONLY);
        if (fd < 0) continue;
        ioctl(fd, EVIOCGBIT(EV_REL, sizeof rel), rel);
        ioctl(fd, EVIOCGBIT(EV_KEY, sizeof key), key);
        if (bit(rel, REL_X) && bit(rel, REL_Y) && bit(key, BTN_LEFT)) {
            memset(name, 0, sizeof name);
            ioctl(fd, EVIOCGNAME(sizeof name - 1), name);
            printf("Мышь найдена: %s (%s)\n", name, path);
            return fd;
        }
        close(fd);
    }
    return -1;
}

static void emit(int fd, int type, int code, int value) {
    struct input_event e;
    memset(&e, 0, sizeof e);
    e.type = type;
    e.code = code;
    e.value = value;
    if (write(fd, &e, sizeof e) != sizeof e) perror("write");
}

static int make_virtual(void) {
    int fd = open("/dev/uinput", O_WRONLY);
    if (fd < 0) return -1;
    ioctl(fd, UI_SET_EVBIT, EV_KEY);
    ioctl(fd, UI_SET_EVBIT, EV_REL);
    for (int k = BTN_LEFT; k <= BTN_TASK; k++) ioctl(fd, UI_SET_KEYBIT, k);
    ioctl(fd, UI_SET_RELBIT, REL_X);
    ioctl(fd, UI_SET_RELBIT, REL_Y);
    ioctl(fd, UI_SET_RELBIT, REL_WHEEL);
    ioctl(fd, UI_SET_RELBIT, REL_HWHEEL);
    struct uinput_setup s;
    memset(&s, 0, sizeof s);
    s.id.bustype = BUS_USB;
    s.id.vendor = 0x1234;
    s.id.product = 0x5678;
    strcpy(s.name, "Rotated mouse");
    if (ioctl(fd, UI_DEV_SETUP, &s) < 0 || ioctl(fd, UI_DEV_CREATE) < 0) return -1;
    return fd;
}

int main(int argc, char **argv) {
    int mode = argc > 1 ? atoi(argv[1]) : 1; /* 1 или 2: направление поворота */
    setvbuf(stdout, NULL, _IONBF, 0);
    int in = find_mouse();
    if (in < 0) {
        printf("Мышь не найдена или нет доступа.\n");
        return 1;
    }
    sleep(2); /* чтобы кнопки успели отпуститься */
    if (ioctl(in, EVIOCGRAB, 1) < 0) {
        printf("Перехват запрещён: %s\n", strerror(errno));
        return 1;
    }
    int out = make_virtual();
    if (out < 0) {
        printf("Виртуальная мышь не создана: %s\n", strerror(errno));
        return 1;
    }
    printf("Работает, режим %d. Колесо + правый клик: вкл/выкл поворот.\n", mode);

    int on = 1, middle = 0, swallow = 0, dx = 0, dy = 0;
    struct input_event e;
    while (read(in, &e, sizeof e) == sizeof e) {
        if (e.type == EV_REL && e.code == REL_X) {
            dx += e.value;
        } else if (e.type == EV_REL && e.code == REL_Y) {
            dy += e.value;
        } else if (e.type == EV_SYN && e.code == SYN_REPORT) {
            int x = dx, y = dy;
            if (on) {
                x = mode == 1 ? dy : -dy;
                y = mode == 1 ? -dx : dx;
            }
            if (x) emit(out, EV_REL, REL_X, x);
            if (y) emit(out, EV_REL, REL_Y, y);
            emit(out, EV_SYN, SYN_REPORT, 0);
            dx = dy = 0;
        } else if (e.type == EV_KEY) {
            if (e.code == BTN_MIDDLE) middle = e.value;
            if (e.code == BTN_RIGHT && e.value == 1 && middle) {
                on = !on;
                swallow = 1;
                printf("Поворот %s\n", on ? "включён" : "выключен");
            } else if (e.code == BTN_RIGHT && swallow) {
                if (e.value == 0) swallow = 0;
            } else {
                emit(out, EV_KEY, e.code, e.value);
            }
        } else if (e.type == EV_REL) {
            emit(out, EV_REL, e.code, e.value);
        }
    }
    printf("Мышь отключена, выход.\n");
    return 0;
}
