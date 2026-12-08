/* genseq — plain atomic loads and stores for values the Apple layer shares between threads
 * (the plug-in's macros, written by the host's parameter thread or the render thread, read by the render thread).
 * Lock-free and allocation-free: safe on the real-time thread. */
#ifndef GENSEQ_ATOMIC_C_H
#define GENSEQ_ATOMIC_C_H

#ifdef __cplusplus
extern "C" {
#endif

static inline void gs_atomic_store_double(double* p, double v) { __atomic_store(p, &v, __ATOMIC_RELEASE); }
static inline double gs_atomic_load_double(const double* p) { double v; __atomic_load(p, &v, __ATOMIC_ACQUIRE); return v; }
static inline void gs_atomic_add_long(long* p, long d) { (void)__atomic_fetch_add(p, d, __ATOMIC_ACQ_REL); }
static inline long gs_atomic_load_long(const long* p) { return __atomic_load_n(p, __ATOMIC_ACQUIRE); }

#ifdef __cplusplus
}
#endif

#endif
