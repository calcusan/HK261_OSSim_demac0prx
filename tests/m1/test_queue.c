#include <assert.h>
#include <stdio.h>
#include "queue.h"

int main(void)
{
	struct queue_t queue;
	queue.size = 0;
	struct pcb_t first = {.pid = 1};
	struct pcb_t second = {.pid = 2};
	struct pcb_t third = {.pid = 3};

	enqueue(&queue, &first);
	enqueue(&queue, &second);
	enqueue(&queue, &third);
	assert(queue.size == 3);
	assert(dequeue(&queue) == &first);
	assert(purgequeue(&queue, &third) == &third);
	assert(queue.size == 1);
	assert(dequeue(&queue) == &second);
	assert(queue.size == 0);
	assert(dequeue(&queue) == NULL);

	puts("test_queue: PASS");
	return 0;
}
