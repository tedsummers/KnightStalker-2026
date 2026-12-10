#ifndef KS_COMPAT_H
#define KS_COMPAT_H

#include <ctype.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <malloc.h>
#include <windows.h>

typedef INIT_ONCE          ks_once_t;
#define KS_ONCE_INIT       INIT_ONCE_STATIC_INIT

static BOOL CALLBACK ks_once_trampoline(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once; (void)ctx;
    void (*fn)(void) = (void (*)(void))(uintptr_t)param;
    fn();
    return TRUE;
}

static inline void ks_call_once(ks_once_t *once, void (*fn)(void)) {
    InitOnceExecuteOnce(once, ks_once_trampoline, (PVOID)(uintptr_t)fn, nullptr);
}

typedef SRWLOCK            ks_mutex_t;
#define KS_MUTEX_INIT      SRWLOCK_INIT
static inline void ks_mutex_lock(ks_mutex_t *m)   { AcquireSRWLockExclusive(m); }
static inline void ks_mutex_unlock(ks_mutex_t *m) { ReleaseSRWLockExclusive(m); }

typedef CONDITION_VARIABLE ks_cond_t;
#define KS_COND_INIT       CONDITION_VARIABLE_INIT
static inline void ks_cond_wait(ks_cond_t *cv, ks_mutex_t *m) {
    SleepConditionVariableSRW(cv, m, INFINITE, 0);
}
static inline void ks_cond_broadcast(ks_cond_t *cv) {
    WakeAllConditionVariable(cv);
}

typedef HANDLE ks_thread_t;

typedef struct {
    void *(*fn)(void *);
    void *arg;
} KsThreadStart;

static DWORD WINAPI ks_thread_trampoline(LPVOID param) {
    KsThreadStart *s = (KsThreadStart *)param;
    void *(*fn)(void *) = s->fn;
    void *arg = s->arg;
    free(s);
    (void)fn(arg);
    return 0;
}

static inline bool ks_thread_create(ks_thread_t *t, void *(*fn)(void *), void *arg) {
    KsThreadStart *s = (KsThreadStart *)malloc(sizeof(KsThreadStart));
    if (!s) return false;
    s->fn  = fn;
    s->arg = arg;
    HANDLE h = CreateThread(nullptr, 0, ks_thread_trampoline, s, 0, nullptr);
    if (!h) {
        free(s);
        return false;
    }
    *t = h;
    return true;
}

static inline void ks_thread_join(ks_thread_t t) {
    WaitForSingleObject(t, INFINITE);
    CloseHandle(t);
}

static inline int64_t ks_now_ms(void) {
    return (int64_t)GetTickCount64();
}

static inline void *ks_aligned_alloc(size_t align, size_t size) {
    return _aligned_malloc(size, align);
}

static inline void ks_aligned_free(void *ptr) {
    _aligned_free(ptr);
}

static inline void *ks_tt_alloc(size_t bytes) {
    return VirtualAlloc(nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
}

static inline void ks_tt_free(void *ptr) {
    if (ptr) VirtualFree(ptr, 0, MEM_RELEASE);
}

#else /* POSIX: Linux, macOS, Android */

#include <pthread.h>
#include <time.h>

typedef pthread_once_t     ks_once_t;
#define KS_ONCE_INIT       PTHREAD_ONCE_INIT
static inline void ks_call_once(ks_once_t *once, void (*fn)(void)) {
    pthread_once(once, fn);
}

typedef pthread_mutex_t    ks_mutex_t;
#define KS_MUTEX_INIT      PTHREAD_MUTEX_INITIALIZER
static inline void ks_mutex_lock(ks_mutex_t *m)   { pthread_mutex_lock(m); }
static inline void ks_mutex_unlock(ks_mutex_t *m) { pthread_mutex_unlock(m); }

typedef pthread_cond_t     ks_cond_t;
#define KS_COND_INIT       PTHREAD_COND_INITIALIZER
static inline void ks_cond_wait(ks_cond_t *cv, ks_mutex_t *m) {
    pthread_cond_wait(cv, m);
}
static inline void ks_cond_broadcast(ks_cond_t *cv) {
    pthread_cond_broadcast(cv);
}

typedef pthread_t ks_thread_t;

static inline bool ks_thread_create(ks_thread_t *t, void *(*fn)(void *), void *arg) {
    return pthread_create(t, nullptr, fn, arg) == 0;
}

static inline void ks_thread_join(ks_thread_t t) {
    pthread_join(t, nullptr);
}

static inline int64_t ks_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000LL + (int64_t)(ts.tv_nsec / 1000000LL);
}

static inline void *ks_aligned_alloc(size_t align, size_t size) {
    void *ptr = nullptr;
    if (posix_memalign(&ptr, align, size) != 0) return nullptr;
    return ptr;
}

static inline void ks_aligned_free(void *ptr) {
    free(ptr);
}

static inline void *ks_tt_alloc(size_t bytes) {
    void *mem = nullptr;
    if (bytes >= (size_t)64u * 1024u * 1024u) {
        mem = calloc(1, bytes);
        if (mem && (((uintptr_t)mem & 63u) != 0)) {
            free(mem);
            mem = nullptr;
        }
    }
    if (!mem) {
        if (posix_memalign(&mem, 64, bytes) == 0 && mem) {
            memset(mem, 0, bytes);
        } else {
            mem = nullptr;
        }
    }
    return mem;
}

static inline void ks_tt_free(void *ptr) {
    free(ptr);
}

#endif /* _WIN32 */

/* ---- Portable String & Line-Reading Helpers ---- */

static inline int ks_strcasecmp(const char *a, const char *b) {
    while (*a && *b) {
        int ca = tolower((unsigned char)*a++);
        int cb = tolower((unsigned char)*b++);
        if (ca != cb) return ca - cb;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

static inline int ks_strncasecmp(const char *a, const char *b, size_t n) {
    while (n-- > 0) {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb || ca == 0) return ca - cb;
        a++;
        b++;
    }
    return 0;
}

static inline char *ks_strtok_r(char *str, const char *delim, char **saveptr) {
    char *p = str ? str : *saveptr;
    if (!p) return nullptr;
    p += strspn(p, delim);
    if (*p == '\0') {
        *saveptr = nullptr;
        return nullptr;
    }
    char *tok = p;
    p += strcspn(p, delim);
    if (*p != '\0') {
        *p++ = '\0';
        *saveptr = p;
    } else {
        *saveptr = nullptr;
    }
    return tok;
}

static inline char *ks_strdup(const char *s) {
    size_t len = strlen(s) + 1;
    char *dup = (char *)malloc(len);
    if (dup) memcpy(dup, s, len);
    return dup;
}

/* Portable dynamic line reader (replaces POSIX getline on Windows/macOS/Linux) */
static inline bool ks_read_line(FILE *fp, char **buf, size_t *cap) {
    if (!*buf || *cap == 0) {
        *cap = 1024;
        *buf = (char *)malloc(*cap);
        if (!*buf) return false;
    }
    size_t len = 0;
    for (;;) {
        int ch = fgetc(fp);
        if (ch == EOF) {
            if (len == 0) return false;
            break;
        }
        if (len + 2 >= *cap) {
            size_t new_cap = *cap * 2;
            char *nb = (char *)realloc(*buf, new_cap);
            if (!nb) return false;
            *buf = nb;
            *cap = new_cap;
        }
        (*buf)[len++] = (char)ch;
        if (ch == '\n') break;
    }
    (*buf)[len] = '\0';
    return true;
}

#endif /* KS_COMPAT_H */
