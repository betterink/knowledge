#define _GNU_SOURCE
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define DIR_FLAGS (O_RDONLY | O_DIRECTORY | O_NOFOLLOW)

static int stage(void) {
    const char *name = ".knowledge-publication";
    if (mkdir(name, 0700) == 0) {
        int root = open(".", DIR_FLAGS);
        if (root < 0 || fsync(root)) return -1;
        close(root);
    }
    int dir = open(name, DIR_FLAGS);
    struct stat st;
    if (dir < 0 || fstat(dir, &st) || st.st_uid != geteuid() || (st.st_mode & 0077)) return -1;
    return dir;
}

static int write_source(int file, size_t remaining) {
    char buf[16384];
    while (remaining) {
        size_t count = remaining < sizeof buf ? remaining : sizeof buf;
        ssize_t n = read(STDIN_FILENO, buf, count);
        if (n <= 0 || write(file, buf, n) != n) return -1;
        remaining -= n;
    }
    return read(STDIN_FILENO, buf, 1) == 0 ? fsync(file) : -1;
}

int main(int argc, char **argv) {
    if (argc != 5 || strchr(argv[3], '/') || !*argv[3]) return 1;
    int exchange = strcmp(argv[1], "exchange") == 0;
    if (!exchange && strcmp(argv[1], "create") != 0) return 1;
    char *path = argv[2], *part;
    int parent = open(".", DIR_FLAGS);
    while ((part = strsep(&path, "/")) && path) {
        if (!*part || !strcmp(part, "..") || !strcmp(part, ".")) return 1;
        int child = openat(parent, part, DIR_FLAGS);
        if (child < 0) return 1;
        close(parent);
        parent = child;
    }
    if (!part || !*part) return 1;
    int note = openat(parent, part, O_NOFOLLOW | O_NONBLOCK | (exchange ? O_RDWR : O_RDONLY));
    struct stat original, latest;
    if (note < 0 || fstat(note, &original) || !S_ISREG(original.st_mode) || original.st_nlink != 1) return 1;

    int dir = exchange ? stage() : parent;
    int file = openat(dir, argv[3], O_CREAT | O_EXCL | O_NOFOLLOW | O_WRONLY, 0600);
    if (file < 0 || (exchange && fchmod(file, original.st_mode & 0777))) return 1;
    if (write_source(file, strtoul(argv[4], NULL, 10)) || close(file) || fsync(dir)) return 1;
    if (!exchange) return 0;

    if (fstatat(parent, part, &latest, AT_SYMLINK_NOFOLLOW) ||
        latest.st_dev != original.st_dev || latest.st_ino != original.st_ino) return 1;
#if defined(__APPLE__)
    if (renameatx_np(dir, argv[3], parent, part, RENAME_SWAP)) return 1;
#elif defined(__linux__)
    if (renameat2(dir, argv[3], parent, part, RENAME_EXCHANGE)) return 1;
#else
    return 1;
#endif
    return fsync(parent) || fsync(dir);
}
