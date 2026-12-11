#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <link.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

/* Patch DefaultFrameView::NonClientTopBorderHeight() in libcef.so so the
 * titlebar is tall enough (~36-41 DIPs) for full 24px GNOME Adwaita buttons.
 * Unique 15-byte signature in libcef.so:
 *   41 80 f7 01             xor    $0x1, %r15b
 *   41 0f b6 c7             movzbl %r15b, %eax
 *   8d 04 85 13 00 00 00    lea    0x13(,%rax,4), %eax   (19 -> 34 = 0x22)
 */
static int phdr_callback(struct dl_phdr_info *info, size_t size, void *data) {
    (void)size;
    (void)data;
    if (!info->dlpi_name) return 0;
    size_t nlen = strlen(info->dlpi_name);
    if (nlen < 9 || strcmp(info->dlpi_name + nlen - 9, "libcef.so") != 0) {
        return 0;
    }

    static const uint8_t sig[15] = {
        0x41, 0x80, 0xf7, 0x01,
        0x41, 0x0f, 0xb6, 0xc7,
        0x8d, 0x04, 0x85, 0x13, 0x00, 0x00, 0x00
    };

    uint8_t *match = NULL;

    /* Fast path: check known offset 0x9db6eb9 first */
    const uintptr_t fast_off = 0x9db6eb9;
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];
        if (ph->p_type == PT_LOAD && (ph->p_flags & PF_X)) {
            if (fast_off >= ph->p_vaddr && fast_off + sizeof(sig) <= ph->p_vaddr + ph->p_memsz) {
                uint8_t *cand = (uint8_t *)(info->dlpi_addr + fast_off);
                if (memcmp(cand, sig, sizeof(sig)) == 0) {
                    match = cand;
                }
                break;
            }
        }
    }

    /* Fallback: dynamic scan across all executable PT_LOAD segments (update-resilient) */
    if (!match) {
        int count = 0;
        for (int i = 0; i < info->dlpi_phnum; i++) {
            const ElfW(Phdr) *ph = &info->dlpi_phdr[i];
            if (ph->p_type != PT_LOAD || !(ph->p_flags & PF_X) || ph->p_memsz < sizeof(sig)) {
                continue;
            }
            uint8_t *seg_start = (uint8_t *)(info->dlpi_addr + ph->p_vaddr);
            size_t rem = ph->p_memsz;
            uint8_t *cur = seg_start;
            while (rem >= sizeof(sig)) {
                uint8_t *found = (uint8_t *)memmem(cur, rem, sig, sizeof(sig));
                if (!found) break;
                match = found;
                count++;
                if (count > 1) return 1; /* Abort if ambiguous */
                size_t adv = (size_t)(found - cur) + 1;
                cur += adv;
                rem -= adv;
            }
        }
        if (count != 1) return 1;
    }

    long pagesize = sysconf(_SC_PAGESIZE);
    if (pagesize <= 0) pagesize = 4096;
    uintptr_t page_start = ((uintptr_t)(match + 11)) & ~((uintptr_t)pagesize - 1);
    if (mprotect((void *)page_start, (size_t)pagesize, PROT_READ | PROT_WRITE | PROT_EXEC) == 0) {
        match[11] = 0x22; /* 34 DIPs -> ~36px maximized / ~41px restored */
        mprotect((void *)page_start, (size_t)pagesize, PROT_READ | PROT_EXEC);
    }
    return 1;
}

__attribute__((constructor))
static void init_spotify_gnome_patch(void) {
    dl_iterate_phdr(phdr_callback, NULL);
}

static const char *PAK100_SUFFIX = "/chrome_100_percent.pak";
static const char *PAK200_SUFFIX = "/chrome_200_percent.pak";

static int is_pak_fresh(const char *orig_path, const char *theme_dir, const char *filename) {
    struct stat st;
    if (stat(orig_path, &st) != 0) {
        return 1; /* Outside sandbox test */
    }
    char meta_path[512];
    snprintf(meta_path, sizeof(meta_path), "%s/source_sizes.txt", theme_dir);
    FILE *(*real_fopen)(const char *, const char *) = dlsym(RTLD_NEXT, "fopen");
    if (!real_fopen) return 1;
    FILE *f = real_fopen(meta_path, "r");
    if (!f) return 1;

    char line[256];
    int fresh = 0;
    size_t flen = strlen(filename);
    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, filename, flen) == 0 && line[flen] == '=') {
            long long expected = strtoll(line + flen + 1, NULL, 10);
            if (expected == (long long)st.st_size) {
                fresh = 1;
            }
            break;
        }
    }
    fclose(f);
    return fresh;
}

static const char *redirect_path(const char *path, char *buf, size_t buflen) {
    if (!path || strncmp(path, "/app/", 5) != 0) {
        return path;
    }

    const char *filename = NULL;
    size_t len = strlen(path);
    size_t s1 = strlen(PAK100_SUFFIX);
    size_t s2 = strlen(PAK200_SUFFIX);

    if (len >= s1 && strcmp(path + len - s1, PAK100_SUFFIX) == 0) {
        filename = "chrome_100_percent.pak";
    } else if (len >= s2 && strcmp(path + len - s2, PAK200_SUFFIX) == 0) {
        filename = "chrome_200_percent.pak";
    } else {
        return path;
    }

    char theme_dir[448];
    const char *xdg = getenv("XDG_CONFIG_HOME");
    if (xdg && xdg[0] != '\0') {
        snprintf(theme_dir, sizeof(theme_dir), "%s/gnome-theme", xdg);
    } else {
        const char *home = getenv("HOME");
        if (!home) return path;
        snprintf(theme_dir, sizeof(theme_dir), "%s/.var/app/com.spotify.Client/config/gnome-theme", home);
    }

    if (!is_pak_fresh(path, theme_dir, filename)) {
        return path;
    }

    snprintf(buf, buflen, "%s/%s", theme_dir, filename);
    if (access(buf, R_OK) == 0) {
        return buf;
    }
    return path;
}

int open(const char *pathname, int flags, ...) {
    static int (*real_open)(const char *, int, ...) = NULL;
    if (!real_open) real_open = dlsym(RTLD_NEXT, "open");

    char buf[512];
    const char *target = redirect_path(pathname, buf, sizeof(buf));

    if (flags & (O_CREAT | O_TMPFILE)) {
        va_list ap;
        va_start(ap, flags);
        mode_t mode = va_arg(ap, mode_t);
        va_end(ap);
        return real_open(target, flags, mode);
    }
    return real_open(target, flags);
}

int open64(const char *pathname, int flags, ...) {
    static int (*real_open64)(const char *, int, ...) = NULL;
    if (!real_open64) real_open64 = dlsym(RTLD_NEXT, "open64");

    char buf[512];
    const char *target = redirect_path(pathname, buf, sizeof(buf));

    if (flags & (O_CREAT | O_TMPFILE)) {
        va_list ap;
        va_start(ap, flags);
        mode_t mode = va_arg(ap, mode_t);
        va_end(ap);
        return real_open64(target, flags, mode);
    }
    return real_open64(target, flags);
}

int openat(int dirfd, const char *pathname, int flags, ...) {
    static int (*real_openat)(int, const char *, int, ...) = NULL;
    if (!real_openat) real_openat = dlsym(RTLD_NEXT, "openat");

    char buf[512];
    const char *target = redirect_path(pathname, buf, sizeof(buf));

    if (flags & (O_CREAT | O_TMPFILE)) {
        va_list ap;
        va_start(ap, flags);
        mode_t mode = va_arg(ap, mode_t);
        va_end(ap);
        return real_openat(dirfd, target, flags, mode);
    }
    return real_openat(dirfd, target, flags);
}

int openat64(int dirfd, const char *pathname, int flags, ...) {
    static int (*real_openat64)(int, const char *, int, ...) = NULL;
    if (!real_openat64) real_openat64 = dlsym(RTLD_NEXT, "openat64");

    char buf[512];
    const char *target = redirect_path(pathname, buf, sizeof(buf));

    if (flags & (O_CREAT | O_TMPFILE)) {
        va_list ap;
        va_start(ap, flags);
        mode_t mode = va_arg(ap, mode_t);
        va_end(ap);
        return real_openat64(dirfd, target, flags, mode);
    }
    return real_openat64(dirfd, target, flags);
}

FILE *fopen(const char *pathname, const char *mode) {
    static FILE *(*real_fopen)(const char *, const char *) = NULL;
    if (!real_fopen) real_fopen = dlsym(RTLD_NEXT, "fopen");

    char buf[512];
    const char *target = redirect_path(pathname, buf, sizeof(buf));
    return real_fopen(target, mode);
}

FILE *fopen64(const char *pathname, const char *mode) {
    static FILE *(*real_fopen64)(const char *, const char *) = NULL;
    if (!real_fopen64) real_fopen64 = dlsym(RTLD_NEXT, "fopen64");

    char buf[512];
    const char *target = redirect_path(pathname, buf, sizeof(buf));
    return real_fopen64(target, mode);
}
