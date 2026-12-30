# sys-linux-setup

Made by tools/api/api.py, see [README](README.md).

## neo/sys/linux/setup/brandelf.c

- function `static const char * iselftype(int elftype)`
- function `static int elftype(const char *elfstrtype)`
- function `static void printelftypes()`
- function `static void usage()`
- macro `#define ELFOSABI_FREEBSD`
- macro `#define ELFOSABI_HURD`
- macro `#define ELFOSABI_LINUX`
- macro `#define ELFOSABI_SOLARIS`
- macro `#define ELFOSABI_SYSV` These are defined on FreeBSD, but not on Linux
