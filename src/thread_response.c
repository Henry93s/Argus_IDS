// thread_response.c
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <arpa/inet.h>
#include <stdbool.h>
#include <ctype.h> // isprint() 함수 사용
#include "thread_response.h"
#include "ts_alert_queue.h"

static FILE* logfp = NULL;

// IP 4바이트를 dotted string으로 변환
static void ip_to_str(const unsigned char ip[4], char *buf, size_t buflen) {
    snprintf(buf, buflen, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
}

// 페이로드를 hexdump 형태로 로그에 출력
static void hex_dump_to_fp(FILE *fp, const unsigned char *data, unsigned len, unsigned max_show) {
    unsigned show = (len < max_show) ? len : max_show;
    for (unsigned i = 0; i < show; ++i) {
        fprintf(fp, "%02x ", data[i]);
        if ((i+1) % 16 == 0) fputc('\n', fp);
    }
    if (len > show) {
        fprintf(fp, "...(+%u bytes)\n", len - show);
    } else {
        fputc('\n', fp);
    }
}

int log_open(const char* filename) {
    logfp = fopen(filename, "a");  // append 모드
    if (!logfp) {
        perror("fopen");
        return -1;
    }
    return 0;
}

void log_close() {
    if (logfp) {
        fclose(logfp);
        logfp = NULL;
    }
}

void log_alert(const AlertContent* a) {
    if (!logfp) return;

    char srcip[16], dstip[16];
    snprintf(srcip, sizeof(srcip), "%u.%u.%u.%u",
             a->srcIp[0], a->srcIp[1], a->srcIp[2], a->srcIp[3]);
    snprintf(dstip, sizeof(dstip), "%u.%u.%u.%u",
             a->dstIp[0], a->dstIp[1], a->dstIp[2], a->dstIp[3]);

    fprintf(logfp,
        "[%s] %s:%u -> %s:%u proto=%u sev=%d len=%u msg=\"%s\"\n",
        a->time,
        srcip, a->srcPort,
        dstip, a->dstPort,
        a->proto,
        a->severity,
        a->len,
        a->msg
    );

    if (a->data && a->len > 0) {
        fprintf(logfp, "Payload(hex): ");
        for (unsigned i = 0; i < a->len && i < 32; i++) {
            fprintf(logfp, "%02x ", a->data[i]);
        }
        if (a->len > 32) fprintf(logfp, "...(+%u bytes)", a->len - 32);
        fputc('\n', logfp);
    }

    fprintf(logfp, "----------------------------------------\n");
    fflush(logfp);  // 즉시 디스크 반영
}

void *response_thread_main(void *args)
{
    ThreadArgs* thread_args = (ThreadArgs*)args;
    AlertQueue* alertQueue = thread_args->alertQueue;

    volatile sig_atomic_t* isRunning = thread_args->isRunning;

    printf(" -> [OK] 후처리/로깅 스레드가 동작을 시작합니다.\n");

    if (log_open("alerts.log") != 0) {
        fprintf(stderr, "로그 파일 열기 실패\n");
        return NULL;
    }

    while(1){
        // queue lock
        pthread_mutex_lock(&alertQueue->lock);
        while(isEmpty_alertQueue(alertQueue) && *isRunning){
            pthread_cond_wait(&alertQueue->cond, &alertQueue->lock);
        }
        if (!*isRunning) {  
            pthread_mutex_unlock(&alertQueue->lock);
            break; // 즉시 종료
        }
        AlertContent* topAlert = peek_alertQueue(alertQueue);
        
        if(topAlert == NULL){
            if(!(*isRunning)) break;
            continue;
        }

        pthread_mutex_unlock(&alertQueue->lock);

        // 로그 기록
        log_alert(topAlert);


        // 큐에서 pop까지 해줘야 중복 기록 방지
        pop_alertQueue(alertQueue);
    }

    return NULL;
}