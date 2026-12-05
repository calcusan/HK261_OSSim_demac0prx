
#include "timer.h"
#include <inttypes.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>

static pthread_t _timer;

struct timer_id_container_t {
	struct timer_id_t id;
	struct timer_id_container_t * next;
};

static struct timer_id_container_t * dev_list = NULL;

static _Atomic uint64_t _time;

static int timer_started = 0;


static void * timer_routine(void * args) {
	while (1) {
		printf("Time slot %3" PRIu64 "\n", current_time());
		int fsh = 0;
		int event = 0;
		/* Wait for all devices have done the job in current
		 * time slot */
		struct timer_id_container_t * temp;
		for (temp = dev_list; temp != NULL; temp = temp->next) {
			pthread_mutex_lock(&temp->id.event_lock);
			while (!temp->id.done && !temp->id.fsh) {
				pthread_cond_wait(
					&temp->id.event_cond,
					&temp->id.event_lock
				);
			}
			if (temp->id.fsh) {
				fsh++;
			}
			event++;
			pthread_mutex_unlock(&temp->id.event_lock);
		}

		/* Increase the time slot */
		atomic_fetch_add(&_time, 1);
		
		/* Let devices continue their job */
		for (temp = dev_list; temp != NULL; temp = temp->next) {
			pthread_mutex_lock(&temp->id.event_lock);
			temp->id.done = 0;
			pthread_cond_signal(&temp->id.timer_cond);
			pthread_mutex_unlock(&temp->id.event_lock);
		}
		if (fsh == event) {
			break;
		}
	}
	pthread_exit(args);
}

void next_slot(struct timer_id_t * timer_id) {
	/* Tell to timer that we have done our job in current slot */
	pthread_mutex_lock(&timer_id->event_lock);
	timer_id->done = 1;
	pthread_cond_signal(&timer_id->event_cond);

	/* Wait for going to next slot */
	while (timer_id->done) {
		pthread_cond_wait(
			&timer_id->timer_cond,
			&timer_id->event_lock
		);
	}
	pthread_mutex_unlock(&timer_id->event_lock);
}

uint64_t current_time(void) {
	return atomic_load(&_time);
}

int start_timer(void) {
	atomic_store(&_time, 0);
	int result = pthread_create(&_timer, NULL, timer_routine, NULL);
	timer_started = result == 0;
	return result;
}

void detach_event(struct timer_id_t * event) {
	pthread_mutex_lock(&event->event_lock);
	event->fsh = 1;
	pthread_cond_signal(&event->event_cond);
	pthread_mutex_unlock(&event->event_lock);
}

struct timer_id_t *attach_event(void) {
	if (timer_started)
		return NULL;
	struct timer_id_container_t *container = calloc(1, sizeof(*container));
	if (container == NULL)
		return NULL;
	if (pthread_mutex_init(&container->id.event_lock, NULL) != 0) {
		free(container);
		return NULL;
	}
	if (pthread_cond_init(&container->id.event_cond, NULL) != 0) {
		pthread_mutex_destroy(&container->id.event_lock);
		free(container);
		return NULL;
	}
	if (pthread_cond_init(&container->id.timer_cond, NULL) != 0) {
		pthread_cond_destroy(&container->id.event_cond);
		pthread_mutex_destroy(&container->id.event_lock);
		free(container);
		return NULL;
	}
	container->next = dev_list;
	dev_list = container;
	return &container->id;
}

void stop_timer(void) {
	if (timer_started) {
		pthread_join(_timer, NULL);
		timer_started = 0;
	}
	while (dev_list != NULL) {
		struct timer_id_container_t * temp = dev_list;
		dev_list = dev_list->next;
		pthread_cond_destroy(&temp->id.event_cond);
		pthread_mutex_destroy(&temp->id.event_lock);
		pthread_cond_destroy(&temp->id.timer_cond);
		free(temp);
	}
}




