/* Stub <dlfcn.h> for `make qnx-check`, from the dlopen(), dlsym(), dlerror()
 * and dlclose() synopses in the QNX SDP 8.0 C Library Reference (libc).
 * The RTLD_* values are placeholders: only the names are checked. */
#ifndef _DLFCN_H_INCLUDED
#define _DLFCN_H_INCLUDED

#define RTLD_LAZY   0x0001
#define RTLD_NOW    0x0002
#define RTLD_GLOBAL 0x0100
#define RTLD_LOCAL  0x0200

void *dlopen(const char *pathname, int mode);
void *dlsym(void *handle, const char *name);
char *dlerror(void);
int   dlclose(void *handle);

#endif
