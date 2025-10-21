#ifndef UITEST_AGENT_HID_QUEUE_H
#define UITEST_AGENT_HID_QUEUE_H

#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>

typedef struct QueueNode {
    void *data;
    struct QueueNode *next;
} QueueNode;

typedef struct {
    QueueNode *head;
    QueueNode *tail;
    pthread_mutex_t lock;
    pthread_cond_t not_empty;
    bool stopped;
} Queue;

Queue *queue_create(void);

void queue_push(Queue *q, void *data);

void *queue_pop(Queue *q);

size_t queue_stop(Queue *q);

bool queue_empty(Queue *q);

void queue_destroy(Queue *q);

#endif //UITEST_AGENT_HID_QUEUE_H