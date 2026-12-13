#ifndef _QNXSTUB_STDIO_H
#define _QNXSTUB_STDIO_H
#include <stddef.h>
#include <stdarg.h>
typedef struct _Filedesc FILE;
extern FILE *stdin, *stdout, *stderr;
int printf(const char *, ...) __attribute__((format(printf, 1, 2)));
int fprintf(FILE *, const char *, ...) __attribute__((format(printf, 2, 3)));
int snprintf(char *, size_t, const char *, ...) __attribute__((format(printf, 3, 4)));
int vsnprintf(char *, size_t, const char *, va_list);
FILE *fopen(const char *, const char *);
int fclose(FILE *);
char *fgets(char *, int, FILE *);
size_t fread(void *, size_t, size_t, FILE *);
size_t fwrite(const void *, size_t, size_t, FILE *);
int fflush(FILE *);
#define _IOFBF 0
#define _IOLBF 1
#define _IONBF 2
int setvbuf(FILE *, char *, int, size_t);
int fputs(const char *, FILE *);
int fputc(int, FILE *);
int putchar(int);
int puts(const char *);
int sscanf(const char *, const char *, ...);
int vfprintf(FILE *, const char *, va_list);
int rename(const char *, const char *);
int remove(const char *);
void perror(const char *);
#define EOF (-1)
#endif
