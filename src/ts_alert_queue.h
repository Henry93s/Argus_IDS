#ifndef ALERTQUEUE_H
#define ALERTQUEUE_H

#include <pthread.h>
#include "linkedList.h"
#include "common.h"

typedef AlertData AlertContent;

typedef struct alertNode{
    Node baseNode;
    AlertContent content;
} AlertNode;

typedef struct alertQueue{
    LinkedList baseList;
    pthread_mutex_t lock;
    // 큐가 비어있거나 데이터가 추가될 때 대기/알림을 위한 조건 변수
    pthread_cond_t cond;
    volatile sig_atomic_t* isRunning;
} AlertQueue;

extern void clear_alert(AlertContent* alertPtr);
extern void print_alert(const AlertContent* alertPtr);
extern void copy_alert(AlertContent* dst, const AlertContent* src);

extern void tsAlertqInit(AlertQueue* list, volatile sig_atomic_t* isRunningFlag);
extern int getSize_alertQueue(AlertQueue* queue);
extern int isEmpty_alertQueue(AlertQueue* queue);
extern void pop_alertQueue(AlertQueue* queue);
extern void push_alertQueue(AlertQueue* queue, const AlertContent* content);
extern AlertContent* peek_alertQueue(AlertQueue* queue);
extern AlertContent* peek_front_alertQueue(AlertQueue* queue);

extern void printList_alertQueue(AlertQueue* list);

// 큐의 모든 자원을 해제하는 함수
extern void tsAlertqDestroy(AlertQueue* q);

// 프로그램 종료 시, 큐에서 대기 중인 스레드를 깨우는 함수
extern void tsAlertqSignalExit(AlertQueue* q);

#endif