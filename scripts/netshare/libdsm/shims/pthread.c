#include "pthread.h"
#include <stdlib.h>
int pthread_mutex_lock(pthread_mutex_t *m) { AcquireSRWLockExclusive(m); return 0; }
int pthread_mutex_unlock(pthread_mutex_t *m) { ReleaseSRWLockExclusive(m); return 0; }
typedef struct { void *(*fn)(void *); void *arg; } Start;
static DWORD WINAPI tramp(LPVOID p) { Start s = *(Start *)p; free(p); return (DWORD)(ULONG_PTR)s.fn(s.arg); }
int pthread_create(pthread_t *t, const void *attr, void *(*fn)(void *), void *arg)
{
    (void)attr;
    Start *s = (Start *)malloc(sizeof(Start));
    s->fn = fn; s->arg = arg;
    *t = CreateThread(NULL, 0, tramp, s, 0, NULL);
    if (!*t) { free(s); return 1; }
    return 0;
}
int pthread_join(pthread_t t, void **ret) { WaitForSingleObject(t, INFINITE); CloseHandle(t); if (ret) *ret = NULL; return 0; }
