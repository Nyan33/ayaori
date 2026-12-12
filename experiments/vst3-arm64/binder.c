// SPDX-License-Identifier: GPL-3.0-only
// Allocate standard Android device nodes inside this runner's own binderfs.
#include <fcntl.h>
#include <linux/android/binderfs.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
int main(void) {
    int fd = open("binder-control", O_RDWR | O_CLOEXEC);
    if (fd < 0) { perror("binder-control"); return 1; }
    const char *names[] = {"binder", "hwbinder", "vndbinder"};
    for (int i=0; i<3; ++i) {
        if (access(names[i], F_OK) == 0) continue;
        struct binderfs_device dev = {0};
        strcpy(dev.name, names[i]);
        if (ioctl(fd, BINDER_CTL_ADD, &dev) != 0) { perror(dev.name); return 1; }
    }
    return close(fd);
}
