/* config.h for libbacktrace on macOS (Mach-O), the file CMakeLists.txt generates there, written out by hand from its rules:
   Apple has no link.h or dl_iterate_phdr, and <mach-o/dyld.h> is there. Only the macros the sources test. */
#define BACKTRACE_ELF_SIZE 64
#define HAVE_ATOMIC_FUNCTIONS 1
#define HAVE_SYNC_FUNCTIONS 1
/* #undef HAVE_DL_ITERATE_PHDR */
/* #undef HAVE_LINK_H */
/* #undef HAVE_SYS_LINK_H */
#define HAVE_GETIPINFO 1
#define HAVE_READLINK 1
#define HAVE_LSTAT 1
#define HAVE_FCNTL 1
#define HAVE_MACH_O_DYLD_H 1
/* #undef HAVE_WINDOWS_H */
/* #undef HAVE_TLHELP32_H */
#define HAVE_DECL_STRNLEN 1
#define HAVE_DECL_GETPAGESIZE 1
#define HAVE_DECL__PGMPTR 0
