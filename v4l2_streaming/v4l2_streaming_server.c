#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <linux/videodev2.h>

#define TCP_PORT    5088 // 카메라 스트리밍 전용 포트
#define VIDEO_DEVICE "/dev/video0"
#define WIDTH        640
#define HEIGHT       480

volatile sig_atomic_t is_running = 1;

void signal_handler(int signum) {
    if (signum == SIGINT) {
        printf("\n종료 신호(Ctrl+C) 수신. 서버를 안전하게 종료합니다...\n");
        is_running = 0;
    }
}

// 네트워크로 데이터를 모두 보내는 함수
int send_all(int sock, const void *data, size_t len) {
    const char *p = data;
    while (len > 0) {
        int sent = send(sock, p, len, MSG_NOSIGNAL); // SIGPIPE 방지 옵션 추가
        if (sent <= 0) {
            if (sent < 0 && (errno == EINTR || errno == EAGAIN)) {
                continue; // 시그널에 의해 중단되었으면 재시도
            }
            if (sent < 0) perror("send()");
            return -1;
        }
        p += sent;
        len -= sent;
    }
    return 0;
}

int main(int argc, char** argv) {
    // 종료 시그널 핸들러 추가
    signal(SIGINT, signal_handler);
    signal(SIGPIPE, SIG_IGN); // 클라이언트가 연결을 끊은 소켓에 send할 때 발생하는 SIGPIPE 시그널을 무시

    int listen_sock, client_sock;
    struct sockaddr_in servaddr, cliaddr;
    socklen_t clen = sizeof(cliaddr);

    // TCP 서버 소켓 설정
    if ((listen_sock = socket(AF_INET, SOCK_STREAM, 0)) < 0) {
        perror("socket()"); return -1;
    }
    int opt = 1;
    setsockopt(listen_sock, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    memset(&servaddr, 0, sizeof(servaddr));
    servaddr.sin_family = AF_INET;
    servaddr.sin_addr.s_addr = htonl(INADDR_ANY);
    servaddr.sin_port = htons(TCP_PORT);

    if (bind(listen_sock, (struct sockaddr*)&servaddr, sizeof(servaddr)) < 0) {
        perror("bind()"); return -1;
    }
    if (listen(listen_sock, 5) < 0) {
        perror("listen()"); return -1;
    }

    printf("카메라 서버 시작. 종료하려면 Ctrl+C를 누르세요.\n");
    // 메인 루프: 클라이언트 연결 대기 및 데이터 전송
    while (is_running) {
        fd_set read_fds;
        struct timeval tv;
        int retval;

        FD_ZERO(&read_fds);
        FD_SET(listen_sock, &read_fds);

        // 타임아웃을 1초로 설정
        tv.tv_sec = 1;
        tv.tv_usec = 0;
        
        // listen_sock에 읽을 데이터(연결 요청)가 생길 때까지 최대 1초간 대기
        retval = select(listen_sock + 1, &read_fds, NULL, NULL, &tv);

        printf("클라이언트 연결 대기 중... (Port: %d)(1초 타임아웃)\n", TCP_PORT);

        if (retval == -1) {
            if (errno == EINTR) continue; // 시그널 인터럽트는 무시하고 다시 루프
            perror("select()");
            is_running = 0; // 심각한 에러 발생 시 종료
            continue;
        } else if (retval == 0) {
            // 타임아웃 발생, 아무런 연결 요청이 없었음.
            // is_running 플래그를 확인할 기회를 가짐.
            continue;
        }

        // retval > 0: listen_sock에 변화가 감지됨 (연결 요청 도착)
        if (FD_ISSET(listen_sock, &read_fds)) {
            client_sock = accept(listen_sock, (struct sockaddr*)&cliaddr, &clen);
            if (client_sock < 0) {
                perror("accept()");
                continue;
            }
        } else {
            continue;
        }

        char client_ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &cliaddr.sin_addr, client_ip, sizeof(client_ip));
        printf("클라이언트 연결됨: %s\n", client_ip);

        // 1. 클라이언트가 연결될 때마다 카메라를 새로 연다
        int v4l2_fd = open(VIDEO_DEVICE, O_RDWR);
        if (v4l2_fd == -1) {
            perror("카메라 장치를 열 수 없습니다");
            close(client_sock);
            continue; // 다음 연결을 기다림
        }

        struct v4l2_format fmt;
        memset(&fmt, 0, sizeof(fmt));
        fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        fmt.fmt.pix.width = WIDTH;
        fmt.fmt.pix.height = HEIGHT;
        fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_YUYV;
        fmt.fmt.pix.field = V4L2_FIELD_NONE;
        if (ioctl(v4l2_fd, VIDIOC_S_FMT, &fmt) == -1) {
            perror("비디오 포맷 설정 실패");
            close(v4l2_fd);
            close(client_sock);
            continue;
        }
        size_t frame_size = fmt.fmt.pix.sizeimage;
        if (frame_size == 0) frame_size = WIDTH * HEIGHT * 2;
        char *buffer = malloc(frame_size);
        if (!buffer) {
            perror("메모리 할당 실패");
            close(v4l2_fd);
            close(client_sock);
            continue;
        }

        printf("카메라 스트리밍 시작...\n");
        // 스트리밍 루프
        while (is_running) {
            int ret = read(v4l2_fd, buffer, frame_size);
            if (ret <= 0) {
                perror("카메라에서 프레임 읽기 실패");
                break;
            }
            if (send_all(client_sock, buffer, frame_size) == -1) {
                fprintf(stderr, "클라이언트로 프레임 전송 실패 (연결 종료됨).\n");
                break;
            }
        }

        // 2. 스트리밍 루프가 끝나면, 이번 연결에 사용된 모든 리소스를 정리한다
        printf("스트리밍 종료 및 리소스 정리...\n");
        free(buffer);
        close(v4l2_fd);   // 카메라 장치 닫기
        close(client_sock); // 클라이언트 소켓 닫기
        printf("클라이언트 연결 종료됨.\n\n");
    }

    printf("서버 정리 중...\n");
    close(listen_sock);
    return 0;
}