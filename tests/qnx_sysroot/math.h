#ifndef _QNXSTUB_MATH_H
#define _QNXSTUB_MATH_H
double sqrt(double); float sqrtf(float);
double exp(double); float expf(float);
double log(double); float logf(float);
double log10(double); float log10f(float);
double fabs(double); float fabsf(float);
double pow(double, double); float powf(float, float);
double sin(double); double cos(double); float sinf(float); float cosf(float);
double floor(double); double ceil(double); double round(double);
double tanh(double); float tanhf(float);
double fmax(double, double); float fmaxf(float, float);
#define INFINITY (__builtin_inff())
#define NAN (__builtin_nanf(""))
#define isnan(x) __builtin_isnan(x)
#define isfinite(x) __builtin_isfinite(x)
#endif
