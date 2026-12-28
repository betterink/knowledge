#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define DIR_FLAGS (O_RDONLY | O_DIRECTORY | O_NOFOLLOW)

static int stage(void) {
    const char *name = ".write-recovery";
    mkdir(name, 0700);
    int root = open(".", DIR_FLAGS), dir = open(name, DIR_FLAGS);
    if (root < 0 || fsync(root) || close(root)) return -1;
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

static int install(int dir, const char *slot, int parent, const char *name, int exchange) {
#if defined(__APPLE__)
    return renameatx_np(dir, slot, parent, name, exchange ? RENAME_SWAP : RENAME_EXCL);
#elif defined(__linux__)
    return renameat2(dir, slot, parent, name, exchange ? RENAME_EXCHANGE : RENAME_NOREPLACE);
#else
    return -1;
#endif
}

// Never replaces a note that appears first.
static int create(int parent, const char *name, size_t size) {
    int dir = stage();
    char partial[] = "partial-XXXXXX";
    int file = dir < 0 || fchdir(dir) ? -1 : mkstemp(partial);
    if (file < 0) return 1;
    mode_t mask = umask(0);
    if (fchmod(file, 0666 & ~mask) || write_source(file, size) || close(file) || install(dir, partial, parent, name, 0)) {
        unlinkat(dir, partial, 0);
        return 1;
    }
    return fsync(parent) || fsync(dir) ? 2 : 0;
}

// Arguments: note, slot, size and optional companion name, or --create for a missing note.
// Exits 1 when nothing was installed, 2 when durability is unknown.
int main(int argc, char **argv) {
    if (argc < 4 || argc > 5 || strchr(argv[2], '/') || (argc == 5 && strchr(argv[4], '/'))) return 1;
    char *path = argv[1], *slot = argv[2], *part;
    int creates = argc == 5 && !strcmp(argv[4], "--create");
    int parent = open(".", DIR_FLAGS);
    while ((part = strsep(&path, "/")) && path) {
        if (!*part || !strcmp(part, "..") || !strcmp(part, ".")) return 1;
        if (creates && mkdirat(parent, part, 0777) && errno != EEXIST) return 1;
        int child = openat(parent, part, DIR_FLAGS);
        if (child < 0) return 1;
        close(parent);
        parent = child;
    }
    if (creates) return create(parent, part, strtoul(argv[3], NULL, 10));
    int note = openat(parent, part, O_RDWR | O_NOFOLLOW | O_NONBLOCK);
    struct stat original, latest;
    if (note < 0 || fstat(note, &original) || !S_ISREG(original.st_mode) || original.st_nlink != 1) return 1;

    int dir = stage();
    char partial[] = "partial-XXXXXX";
    int file = dir < 0 || fchdir(dir) ? -1 : mkstemp(partial);
    if (file < 0 || fchown(file, original.st_uid, original.st_gid) || fchmod(file, original.st_mode & 0777)) return 1;
    if (write_source(file, strtoul(argv[3], NULL, 10)) || close(file)) return 1;
    if (install(dir, partial, dir, slot, 0) || fsync(dir)) return 1;

    if (fstatat(parent, part, &latest, AT_SYMLINK_NOFOLLOW) ||
        latest.st_dev != original.st_dev || latest.st_ino != original.st_ino) return 1;
    if (install(dir, slot, parent, argc == 5 ? argv[4] : part, argc == 4)) return 1;
    return fsync(parent) || fsync(dir) ? 2 : 0;
}
