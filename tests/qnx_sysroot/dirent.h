#ifndef _QNXSTUB_DIRENT_H
#define _QNXSTUB_DIRENT_H
#include <sys/types.h>
typedef struct _dir DIR;
struct dirent { uint64_t d_ino; off_t d_offset; int16_t d_reclen; int16_t d_namelen; char d_name[1]; };
DIR *opendir(const char *);
struct dirent *readdir(DIR *);
int closedir(DIR *);
#endif
