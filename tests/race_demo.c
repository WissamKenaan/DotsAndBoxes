/*
 * race_demo.c - A deliberately WRONG program, used only to show that
 * Valgrind's DRD thread checker really detects a missing lock.
 *
 * Two threads add 1 to the same variable `n` without a mutex.
 * `make drd-demo` runs DRD on it and MUST report "Conflicting" errors.
 * net.c avoids exactly this by locking `conn->lock` around the inbox.
 */
#include <pthread.h>
#include <stdio.h>

static int n;

static void *worker(void *arg)
{
    n++;                    /* no lock: races with main() below */
    return arg;
}

int main(void)
{
    pthread_t thread;

    pthread_create(&thread, NULL, worker, NULL);
    n++;                    /* no lock: races with worker() above */
    pthread_join(thread, NULL);
    printf("n = %d\n", n);
    return 0;
}
