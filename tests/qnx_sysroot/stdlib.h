#ifndef _QNXSTUB_STDLIB_H
#define _QNXSTUB_STDLIB_H
#include <stddef.h>
void *malloc(size_t);
void *calloc(size_t, size_t);
void *realloc(void *, size_t);
void free(void *);
char *getenv(const char *);
int setenv(const char *, const char *, int);
int unsetenv(const char *);
int atoi(const char *);
long strtol(const char *, char **, int);
unsigned long strtoul(const char *, char **, int);
void exit(int) __attribute__((noreturn));
void qsort(void *, size_t, size_t, int (*)(const void *, const void *));
double strtod(const char *, char **);
unsigned long long strtoull(const char *, char **, int);
long long strtoll(const char *, char **, int);
int rand(void);
void srand(unsigned);
void abort(void) __attribute__((noreturn));
int abs(int);
double atof(const char *);
#endif
