#include "ts_alert_queue.h"
#include "common.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void clear_alert(AlertContent *alertPtr)
{
   
}

void print_alert(const AlertContent *alertPtr)
{
    // printf("%d\n", *alertPtr);
}

void copy_alert(AlertContent *dst, const AlertContent *src)
{
    memcpy(dst, src, sizeof(AlertContent));
}

void tsAlertqInit(AlertQueue *list, volatile sig_atomic_t *isRunningFlag)
{
    initialize_linkedList((LinkedList*)list);
    list->isRunning = isRunningFlag;

    // 뮤텍스와 조건 변수 초기화
    if (pthread_mutex_init(&list->lock, NULL) != 0) {
        perror("AlertQueue 뮤텍스 초기화 실패");
        exit(EXIT_FAILURE);
    }
    if (pthread_cond_init(&list->cond, NULL) != 0) {
        perror("AlertQueue 조건 변수 초기화 실패");
        exit(EXIT_FAILURE); 
    }
}

int getSize_alertQueue(AlertQueue *queue)
{
    return getSize_linkedList((LinkedList*)queue);
}

int isEmpty_alertQueue(AlertQueue *queue)
{
    return isEmpty_linkedList((LinkedList*)queue);
}

void pop_alertQueue(AlertQueue *queue)
{
    pop_back_linkedList((LinkedList*)queue);
}

void push_alertQueue(AlertQueue *queue, const AlertContent* content)
{
    AlertNode* newAlert = (AlertNode*)malloc(sizeof(AlertNode));

    copy_alert(&newAlert->content, content);

    push_front_linkedList((LinkedList*)queue, (Node*)newAlert);
}

AlertContent *peek_alertQueue(AlertQueue *queue)
{
    return &((AlertNode*)peek_back_linkedList((LinkedList*)queue))->content;
}

AlertContent *peek_front_alertQueue(AlertQueue *queue)
{
    return &((AlertNode*)peek_front_linkedList((LinkedList*)queue))->content;
}

void printList_alertQueue(AlertQueue *list)
{
    AlertNode* present = NULL;
    present = (AlertNode*)peek_front_linkedList((LinkedList*)list);

    while(present != NULL){
        print_alert(&present->content);
        present = (AlertNode*)(present->baseNode.next);
    }
}

void tsAlertqDestroy(AlertQueue *q)
{
    pthread_mutex_lock(&q->lock);
    while(!isEmpty_alertQueue(q)){
        AlertContent* peeked = peek_front_alertQueue(q);
        clear_alert(peeked);
        AlertNode* toDelete = (AlertNode*)peek_back_linkedList((LinkedList*)q);
        pop_alertQueue(q);
    }

    pthread_mutex_unlock(&q->lock);

    // 뮤텍스와 조건 변수 파괴
    pthread_mutex_destroy(&q->lock);
    pthread_cond_destroy(&q->cond);
}

void tsAlertqSignalExit(AlertQueue *q)
{
    if (q == NULL) return;
    
    // 대기 중인 소비자 스레드(tsPacketqPop)를 모두 깨우기 위해
    pthread_mutex_lock(&q->lock);
    // 뮤텍스를 잠시 잡고 조건 변수에 브로드캐스트 신호를 보냄
    pthread_cond_broadcast(&q->cond);
    pthread_mutex_unlock(&q->lock);
}
