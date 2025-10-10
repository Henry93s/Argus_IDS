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
#include <json-c/json.h>
#include <unistd.h>
extern AlertQueue alertQueue;
extern pthread_mutex_t client_sockets_mutex;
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

        // 큐에서 pop까지 해줘야 중복 기록 방지
        pop_alertQueue(alertQueue);

        pthread_mutex_unlock(&alertQueue->lock);

        // 로그 기록
        log_alert(topAlert);
        

    }

    return NULL;
}
/*
// 각 클라이언트와의 통신을 전담하는 스레드 함수
void* handle_client_comm(void* arg) {
    int client_sock = *(int*)arg;
    // 동적 할당된 메모리 해제
    free(arg);
    char buffer[BUFSIZ];
    int read_len;

    // 서버의 각 통신 스레드는 자신만의 클라이언트와 계속 통신
    while ((read_len = read(client_sock, buffer, sizeof(buffer) - 1)) > 0) {
        buffer[read_len] = '\0';
        printf("[Client %d] 메시지 수신: %s", client_sock, buffer);

        // Todo list 5주차 예정 (직접 명령 받을 때 추가 json 받고 파싱) : 여기서 수신된 JSON 명령을 파싱하고,
        // AlertQueue나 다른 메커니즘을 통해 다른 스레드에 작업을 요청해야 함.
        // (예: "스트리밍 시작" 명령을 받으면, 홈캠 서버로 전달)

        // 명령 처리 후 응답처리 (간단하게 일단.. 첫 싲ㅏㄱ이므로 !)
        AlertContent* alert = peek_alertQueue(&alertQueue);

        json_object* alertObj = json_object_new_object();

        json_object_object_add(alertObj, "data", json_object_new_string(alert->data));
        json_object_object_add(alertObj, "dstIp0", json_object_new_int(alert->dstIp[0]));
        json_object_object_add(alertObj, "dstIp1", json_object_new_int(alert->dstIp[1]));
        json_object_object_add(alertObj, "dstIp2", json_object_new_int(alert->dstIp[2]));
        json_object_object_add(alertObj, "dstIp3", json_object_new_int(alert->dstIp[3]));
        json_object_object_add(alertObj, "dstPort", json_object_new_int(alert->dstPort));
        json_object_object_add(alertObj, "len", json_object_new_int(alert->len));
        json_object_object_add(alertObj, "msg", json_object_new_string(alert->msg));
        json_object_object_add(alertObj, "proto", json_object_new_int(alert->proto));
        json_object_object_add(alertObj, "severity", json_object_new_int(alert->severity));
        json_object_object_add(alertObj, "srcIp0", json_object_new_int(alert->srcIp[0]));
        json_object_object_add(alertObj, "srcIp0", json_object_new_int(alert->srcIp[1]));
        json_object_object_add(alertObj, "srcIp0", json_object_new_int(alert->srcIp[2]));
        json_object_object_add(alertObj, "srcIp0", json_object_new_int(alert->srcIp[3]));
        json_object_object_add(alertObj, "dstPort", json_object_new_int(alert->srcPort));
        json_object_object_add(alertObj, "time", json_object_new_string(alert->time));

        const char* alertObjStr = json_object_to_json_string(alertObj);

        if (write(client_sock, alertObjStr, strlen(alertObjStr)) < 0) {
            perror("write_all");
        }

//        (void)write(client_sock, "명령 수신 완료\n", strlen("명령 수신 완료\n"));
    }

    // read()가 0 이하를 반환하면 클라이언트 연결이 끊긴 것
    printf("관제 클라이언트(%d) 연결 종료.\n", client_sock);
    
    // 전역 소켓 배열에서 자신을 제거 (뮤텍스로 보호)
    // pthread_mutex_lock(&client_sockets_mutex);
    // for (int i = 0; i < MAX_CLIENTS; i++) {
    //     if (client_sockets[i] == client_sock) {
    //         client_sockets[i] = 0; // 슬롯 비우기
    //         break;
    //     }
    // }
    pthread_mutex_unlock(&client_sockets_mutex);

    close(client_sock);
    return NULL;
}
    */