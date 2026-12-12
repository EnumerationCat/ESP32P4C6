/**
 * @file iot_tcp_cam_push_service.c
 * @brief 本地摄像头推流实现: 帧回调 -> 硬件 JPEG 编码 -> TCP 推送到网关
 *
 * 线程模型:
 *  - 帧回调: 运行在 camera_stream_service 的采集任务里, 持采集侧互斥锁;
 *    只做节流 + memcpy + give 信号量, 未连接或上一帧未编码完则直接丢弃。
 *  - 推送任务: 等 WiFi -> connect -> AUTH -> 循环编码并发送 [4B len][JPEG];
 *    出错则关闭连接, 3s 后重连。
 *  - 帧回调由 App 层注册到 camera_stream_service(调用 iot_tcp_cam_push_on_frame),
 *    本组件不直接依赖 App 的头文件; 停止时由 App 先注销回调, 再调用 stop(),
 *    编码器与缓冲在任务退出时释放。
 */

#include "iot_tcp_cam_push_service.h"

#include "wifi_manager.h"
#include "mipi_cam.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"

#include "driver/jpeg_encode.h"

#include "lwip/sockets.h"
#include "lwip/inet.h"
#include "lwip/tcp.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static const char *TAG = "pcam";

#define IOT_CAM_PUSH_TASK_STACK           8192
#define IOT_CAM_PUSH_TASK_PRIO            5
#define IOT_CAM_PUSH_RETRY_MS             3000    /* 连接失败/断开后的重试间隔 */
#define IOT_CAM_PUSH_CONNECT_TIMEOUT_MS   3000    /* TCP connect 超时 */
#define IOT_CAM_PUSH_SEND_TIMEOUT_MS      3000    /* 发送超时 */
#define IOT_CAM_PUSH_ENC_TIMEOUT_MS       200     /* 单帧编码超时 */
#define IOT_CAM_PUSH_MIN_INTERVAL_US      (1000000 / IOT_CAM_PUSH_FPS)

/**
 * @brief       推流服务运行时上下文
 * @note        帧回调(采集任务)、推送任务与停止接口共享; 跨任务字段用 volatile。
 */
typedef struct {
    /* 编码缓冲(由 jpeg_alloc_encoder_mem 分配: 16 字节对齐、未加密 PSRAM) */
    uint8_t *in_buf;            /* RGB565 输入 */
    size_t   in_size;
    uint8_t *jpg_buf;           /* JPEG 输出 */
    size_t   jpg_size;

    uint16_t w;
    uint16_t h;

    jpeg_encoder_handle_t enc;

    TaskHandle_t      task;         /* 推送任务句柄, 退出后置 NULL */
    SemaphoreHandle_t frame_sem;    /* 有新帧待编码(二值) */
    SemaphoreHandle_t wake_sem;     /* 打断任务中的等待, 退出时立即唤醒 */
    SemaphoreHandle_t lock;         /* 保护 pending / in_buf */

    volatile bool running;          /* 任务运行标志 */
    volatile bool connected;        /* AUTH 已完成, 回调可以送帧 */
    volatile int  sock;             /* 当前 socket, 供停止时 shutdown */
    volatile bool pending;          /* in_buf 中有一帧尚未编码 */
    volatile int64_t last_cb_us;    /* 上一次接受回调的时间(节流用) */
} push_ctx_t;

static push_ctx_t s_push = {
    .sock = -1,
};

static bool send_all(int fd, const uint8_t *src, size_t len)
{
    while (len > 0) {
        int r = send(fd, src, len, 0);
        if (r <= 0) {
            return false;
        }
        src += r;
        len -= (size_t)r;
    }
    return true;
}

/* 可被 iot_tcp_cam_push_stop() 立即唤醒的等待, 避免退出页面时卡在长延时里 */
static void push_delay(uint32_t ms)
{
    if (s_push.wake_sem != NULL) {
        xSemaphoreTake(s_push.wake_sem, pdMS_TO_TICKS(ms));
    } else {
        vTaskDelay(pdMS_TO_TICKS(ms));
    }
}

/**
 * @brief       帧回调: 由 App 层注册给 camera_stream_service, 采集任务上下文, 必须尽快返回
 * @note        签名与 camera_stream_frame_cb_t 一致; Middlewares 不直接依赖 App 的头文件
 */
void iot_tcp_cam_push_on_frame(const void *rgb565, uint16_t w, uint16_t h)
{
    if (!s_push.running || !s_push.connected ||
        s_push.in_buf == NULL || w != s_push.w || h != s_push.h) {
        return;
    }

    int64_t now = esp_timer_get_time();
    if (s_push.last_cb_us != 0 && now - s_push.last_cb_us < IOT_CAM_PUSH_MIN_INTERVAL_US) {
        return;
    }

    /* 上一帧还在编码时丢弃本帧, 不阻塞采集任务 */
    if (xSemaphoreTake(s_push.lock, 0) != pdTRUE) {
        return;
    }
    if (s_push.pending) {
        xSemaphoreGive(s_push.lock);
        return;
    }

    memcpy(s_push.in_buf, rgb565, (size_t)w * h * 2);
    s_push.pending = true;
    s_push.last_cb_us = now;
    xSemaphoreGive(s_push.lock);

    xSemaphoreGive(s_push.frame_sem);
}

/**
 * @brief       连接推流端口并完成 AUTH
 * @retval      socket; 失败返回 -1
 */
static int push_connect(void)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        return -1;
    }
    s_push.sock = fd;

    /* 非阻塞 connect + select, 保证停止时不会被长时间阻塞 */
    int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);

    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port   = htons(IOT_CAM_PUSH_PORT);
    sa.sin_addr.s_addr = inet_addr(IOT_CAM_PUSH_HOST);

    if (connect(fd, (struct sockaddr *)&sa, sizeof(sa)) != 0) {
        if (errno != EINPROGRESS) {
            goto fail;
        }

        fd_set wf;
        fd_set ef;
        struct timeval tv = {
            .tv_sec  = IOT_CAM_PUSH_CONNECT_TIMEOUT_MS / 1000,
            .tv_usec = (IOT_CAM_PUSH_CONNECT_TIMEOUT_MS % 1000) * 1000,
        };
        FD_ZERO(&wf);
        FD_SET(fd, &wf);
        FD_ZERO(&ef);
        FD_SET(fd, &ef);

        if (select(fd + 1, NULL, &wf, &ef, &tv) <= 0) {
            goto fail;
        }

        int soerr = 0;
        socklen_t slen = sizeof(soerr);
        if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &soerr, &slen) != 0 || soerr != 0) {
            goto fail;
        }
    }

    fcntl(fd, F_SETFL, flags);      /* 恢复阻塞 */

    struct timeval snd = {
        .tv_sec  = IOT_CAM_PUSH_SEND_TIMEOUT_MS / 1000,
        .tv_usec = (IOT_CAM_PUSH_SEND_TIMEOUT_MS % 1000) * 1000,
    };
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &snd, sizeof(snd));
    struct timeval rcv = snd;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &rcv, sizeof(rcv));

    /* 关 Nagle: 帧头和 JPEG 分两次 send, 避免小包等待 ACK 拖慢每帧 */
    int nodelay = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));

    char auth[64];
    int n = snprintf(auth, sizeof(auth), "AUTH %s\n", IOT_CAM_PUSH_TOKEN);
    if (n <= 0 || (size_t)n >= sizeof(auth) ||
        !send_all(fd, (const uint8_t *)auth, (size_t)n)) {
        goto fail;
    }

    char line[16];
    int len = 0;
    while (len < (int)sizeof(line) - 1) {
        char c;
        if (recv(fd, &c, 1, 0) != 1) {
            goto fail;
        }
        if (c == '\n') {
            break;
        }
        line[len++] = c;
    }
    line[len] = '\0';
    if (strncmp(line, "OK", 2) != 0) {
        ESP_LOGW(TAG, "auth rejected: %s", line);
        goto fail;
    }

    return fd;

fail:
    close(fd);
    s_push.sock = -1;
    return -1;
}

static void push_clear_pending(void)
{
    if (xSemaphoreTake(s_push.lock, portMAX_DELAY) == pdTRUE) {
        s_push.pending = false;
        xSemaphoreGive(s_push.lock);
    }
}

/**
 * @brief       推送任务: 自带动线重连
 */
static void push_task(void *arg)
{
    int wifi_waits = 0;
    bool logged_first = false;

    (void)arg;

    while (s_push.running) {
        if (!wifi_manager_is_connect()) {
            if (wifi_waits == 0) {
                ESP_LOGW(TAG, "waiting for wifi");
            }
            wifi_waits = (wifi_waits + 1) % 5;  /* 每 15s 提示一次 */
            push_delay(IOT_CAM_PUSH_RETRY_MS);
            continue;
        }
        wifi_waits = 0;

        int fd = push_connect();
        if (fd < 0) {
            if (s_push.running) {
                ESP_LOGW(TAG, "connect/auth failed, retry in %d ms", IOT_CAM_PUSH_RETRY_MS);
                push_delay(IOT_CAM_PUSH_RETRY_MS);
            }
            continue;
        }

        s_push.connected = true;
        push_clear_pending();       /* 丢弃断线期间残留帧 */
        ESP_LOGI(TAG, "connected %s:%d (%ux%u)", IOT_CAM_PUSH_HOST, IOT_CAM_PUSH_PORT,
                 s_push.w, s_push.h);

        while (s_push.running) {
            if (xSemaphoreTake(s_push.frame_sem, pdMS_TO_TICKS(200)) != pdTRUE) {
                continue;
            }

            /* pending 为 true 期间回调不会改写输入缓冲, 可安全编码 */
            static jpeg_encode_cfg_t cfg = {
                .height        = 0,
                .width         = 0,
                .src_type      = JPEG_ENCODE_IN_FORMAT_RGB565,
                .sub_sample    = JPEG_DOWN_SAMPLING_YUV422,
                .image_quality = IOT_CAM_PUSH_QUALITY,
                .pixel_reverse = false,
            };
            cfg.width  = s_push.w;
            cfg.height = s_push.h;

            uint32_t out_len = 0;
            esp_err_t err = jpeg_encoder_process(s_push.enc, &cfg,
                                                 s_push.in_buf, (uint32_t)s_push.in_size,
                                                 s_push.jpg_buf, (uint32_t)s_push.jpg_size,
                                                 &out_len);

            /* 编码已读完输入缓冲, 允许回调写入下一帧 */
            push_clear_pending();

            if (err != ESP_OK || out_len == 0) {
                ESP_LOGW(TAG, "jpeg encode failed: %s", esp_err_to_name(err));
                continue;
            }

            uint8_t hdr[4] = {
                (uint8_t)(out_len >> 24),
                (uint8_t)(out_len >> 16),
                (uint8_t)(out_len >> 8),
                (uint8_t)out_len,
            };
            if (!send_all(fd, hdr, sizeof(hdr)) ||
                !send_all(fd, s_push.jpg_buf, out_len)) {
                break;
            }

            if (!logged_first) {
                ESP_LOGI(TAG, "streaming (%u bytes/frame)", (unsigned)out_len);
                logged_first = true;
            }
        }

        s_push.connected = false;
        logged_first = false;
        close(fd);
        s_push.sock = -1;
        push_clear_pending();       /* 下次连接从新帧开始 */

        if (s_push.running) {
            ESP_LOGW(TAG, "disconnected, retry in %d ms", IOT_CAM_PUSH_RETRY_MS);
            push_delay(IOT_CAM_PUSH_RETRY_MS);
        }
    }

    /* 任务退出时释放编码器与缓冲 */
    if (s_push.enc != NULL) {
        jpeg_del_encoder_engine(s_push.enc);
        s_push.enc = NULL;
    }
    if (s_push.in_buf != NULL) {
        heap_caps_free(s_push.in_buf);
        s_push.in_buf = NULL;
        s_push.in_size = 0;
    }
    if (s_push.jpg_buf != NULL) {
        heap_caps_free(s_push.jpg_buf);
        s_push.jpg_buf = NULL;
        s_push.jpg_size = 0;
    }

    s_push.sock = -1;
    s_push.task = NULL;
    vTaskDelete(NULL);
}

bool iot_tcp_cam_push_start(void)
{
    if (s_push.task != NULL) {
        return true;
    }

    uint16_t w;
    uint16_t h;
    if (!mipi_cam_frame_size(&w, &h) || w == 0 || h == 0) {
        ESP_LOGE(TAG, "camera frame size unknown");
        return false;
    }

    if (s_push.frame_sem == NULL) {
        s_push.frame_sem = xSemaphoreCreateBinary();
    }
    if (s_push.wake_sem == NULL) {
        s_push.wake_sem = xSemaphoreCreateBinary();
    }
    if (s_push.lock == NULL) {
        s_push.lock = xSemaphoreCreateMutex();
    }
    if (s_push.frame_sem == NULL || s_push.wake_sem == NULL || s_push.lock == NULL) {
        ESP_LOGE(TAG, "create semaphore failed");
        return false;
    }

    if (s_push.in_buf == NULL) {
        jpeg_encode_memory_alloc_cfg_t in_mem = {
            .buffer_direction = JPEG_ENC_ALLOC_INPUT_BUFFER,
        };
        s_push.in_buf = jpeg_alloc_encoder_mem((size_t)w * h * 2, &in_mem, &s_push.in_size);
    }
    if (s_push.jpg_buf == NULL) {
        jpeg_encode_memory_alloc_cfg_t out_mem = {
            .buffer_direction = JPEG_ENC_ALLOC_OUTPUT_BUFFER,
        };
        s_push.jpg_buf = jpeg_alloc_encoder_mem((size_t)w * h * 2, &out_mem, &s_push.jpg_size);
    }
    if (s_push.in_buf == NULL || s_push.jpg_buf == NULL) {
        ESP_LOGE(TAG, "alloc jpeg buffers failed (%ux%u)", w, h);
        goto fail;
    }

    if (s_push.enc == NULL) {
        jpeg_encode_engine_cfg_t eng_cfg = {
            .intr_priority = 0,
            .timeout_ms    = IOT_CAM_PUSH_ENC_TIMEOUT_MS,
        };
        if (jpeg_new_encoder_engine(&eng_cfg, &s_push.enc) != ESP_OK) {
            ESP_LOGE(TAG, "create jpeg encoder failed");
            s_push.enc = NULL;
            goto fail;
        }
    }

    s_push.w = w;
    s_push.h = h;
    s_push.pending = false;
    s_push.last_cb_us = 0;
    s_push.sock = -1;
    s_push.connected = false;
    s_push.running = true;

    if (xTaskCreatePinnedToCore(push_task, "pcam", IOT_CAM_PUSH_TASK_STACK,
                                NULL, IOT_CAM_PUSH_TASK_PRIO, &s_push.task, 0) != pdPASS) {
        ESP_LOGE(TAG, "create task failed");
        s_push.running = false;
        goto fail;
    }

    ESP_LOGI(TAG, "push started %ux%u @%dfps q%d", w, h, IOT_CAM_PUSH_FPS, IOT_CAM_PUSH_QUALITY);
    return true;

fail:
    if (s_push.enc != NULL) {
        jpeg_del_encoder_engine(s_push.enc);
        s_push.enc = NULL;
    }
    if (s_push.in_buf != NULL) {
        heap_caps_free(s_push.in_buf);
        s_push.in_buf = NULL;
        s_push.in_size = 0;
    }
    if (s_push.jpg_buf != NULL) {
        heap_caps_free(s_push.jpg_buf);
        s_push.jpg_buf = NULL;
        s_push.jpg_size = 0;
    }
    s_push.sock = -1;
    return false;
}

void iot_tcp_cam_push_stop(void)
{
    if (s_push.task == NULL) {
        return;
    }

    /* 调用方需先注销帧回调(会等进行中的回调返回), 这里不再直接依赖 App 侧接口 */

    s_push.running = false;
    s_push.connected = false;

    int fd = s_push.sock;
    if (fd >= 0) {
        shutdown(fd, SHUT_RDWR);    /* 让阻塞的 connect/recv/send 立即返回 */
    }
    if (s_push.frame_sem != NULL) {
        xSemaphoreGive(s_push.frame_sem);   /* 唤醒等帧中的推送任务 */
    }
    if (s_push.wake_sem != NULL) {
        xSemaphoreGive(s_push.wake_sem);    /* 打断 wifi/重连等待 */
    }

    for (int i = 0; i < 300 && s_push.task != NULL; i++) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    if (s_push.task != NULL) {
        ESP_LOGW(TAG, "push task did not exit in time");
    }
}
