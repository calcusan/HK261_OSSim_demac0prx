/* Force-included into libmem.c by run_race_demo.sh: turns its mutexes into no-ops */
#include <pthread.h>
#define pthread_mutex_lock(m)   ((void)(m), 0)
#define pthread_mutex_unlock(m) ((void)(m), 0)
