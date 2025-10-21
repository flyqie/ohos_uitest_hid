#include "queue.h"
#include <stdlib.h>

#include "queue.h"
#include <stdlib.h>

Queue *queue_create(void) {
    Queue *q = (Queue *)malloc(sizeof(Queue));
    if (!q) return NULL;

    q->head = q->tail = NULL;
    q->stopped = false;
    pthread_mutex_init(&q->lock, NULL);
    pthread_cond_init(&q->not_empty, NULL);
    return q;
}

void queue_push(Queue *q, void *data) {
    if (!q) return;

    pthread_mutex_lock(&q->lock);
    if (q->stopped) {
        pthread_mutex_unlock(&q->lock);
        return; // 队列已停止，忽略新数据
    }

    QueueNode *node = (QueueNode *)malloc(sizeof(QueueNode));
    node->data = data;
    node->next = NULL;

    if (q->tail)
        q->tail->next = node;
    else
        q->head = node;

    q->tail = node;
    pthread_cond_signal(&q->not_empty); // 唤醒一个等待的消费者
    pthread_mutex_unlock(&q->lock);
}

void *queue_pop(Queue *q) {
    if (!q) return NULL;
    pthread_mutex_lock(&q->lock);

    // 若队列为空且未停止，则阻塞等待
    while (!q->head && !q->stopped)
        pthread_cond_wait(&q->not_empty, &q->lock);

    // 如果队列被停止，立即退出
    if (q->stopped) {
        pthread_mutex_unlock(&q->lock);
        return NULL;
    }

    QueueNode *n = q->head;
    q->head = n->next;
    if (!q->head)
        q->tail = NULL;

    void *data = n->data;
    free(n);

    pthread_mutex_unlock(&q->lock);
    return data;
}

size_t queue_stop(Queue *q) {
    if (!q) return 0;
    pthread_mutex_lock(&q->lock);

    q->stopped = true;

    // 清空队列
    size_t cleared = 0;
    QueueNode *cur = q->head;
    while (cur) {
        QueueNode *next = cur->next;
        free(cur);
        cur = next;
        cleared++;
    }
    q->head = q->tail = NULL;

    // 唤醒所有阻塞的消费者
    pthread_cond_broadcast(&q->not_empty);

    pthread_mutex_unlock(&q->lock);
    return cleared;
}

bool queue_empty(Queue *q) {
    pthread_mutex_lock(&q->lock);
    bool empty = (q->head == NULL);
    pthread_mutex_unlock(&q->lock);
    return empty;
}

void queue_destroy(Queue *q) {
    if (!q) return;
    pthread_mutex_lock(&q->lock);

    QueueNode *cur = q->head;
    while (cur) {
        QueueNode *next = cur->next;
        free(cur);
        cur = next;
    }

    pthread_mutex_unlock(&q->lock);
    pthread_mutex_destroy(&q->lock);
    pthread_cond_destroy(&q->not_empty);
    free(q);
}