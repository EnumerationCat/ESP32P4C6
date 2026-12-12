/**
 * @file iot_tcp_cam_pull_service.c
 * @brief IoT TCP 摄像头接收服务实现
 *
 * 任务流程: 等 WiFi -> 连接服务器订阅端口 -> AUTH -> 收 [4B len][JPEG] ->
 * 硬件 JPEG 解码为 RGB565 -> 等比缩放居中写入"非显示中"的整屏缓冲。
 * 显示端(LVGL 任务)通过 ready/disp 双缓冲取帧, 与 camera_stream_model 相同。
 */

#include "iot_tcp_cam_pull_service.h"

#include "wifi_manager.h"
#include "lcd.h"
#include "mjpeg.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"

#include "driver/jpeg_decode.h"

#include "lwip/sockets.h"
#include "lwip/inet.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static const char *TAG = "rcam";

#define IOT_TCP_CAM_PULL_TASK_STACK           8192
#define IOT_TCP_CAM_PULL_TASK_PRIO            5
#define IOT_TCP_CAM_PULL_RETRY_MS             3000    /* 连接失败后的重试间隔 */
#define IOT_TCP_CAM_PULL_CONNECT_TIMEOUT_MS   3000    /* TCP connect 超时 */
#define IOT_TCP_CAM_PULL_RECV_TIMEOUT_MS      4000    /* 收帧超时(心跳间隔 2s) */
#define IOT_TCP_CAM_PULL_NO_SIGNAL_MS         3000    /* 收到心跳但这么久没有帧 -> 摄像头离线 */
#define IOT_TCP_CAM_PULL_FRAME_MAX            (512 * 1024)

/**
 * @brief       远程摄像头服务运行时上下文
 * @note        任务、显示端(LVGL)与停止接口共享; 跨任务字段用 volatile。
 */
typedef struct {
    /* 显示缓冲: 双缓冲, 整屏 RGB565 */
    uint8_t *buf[2];
    size_t   buf_size;          /* 单缓冲字节数 */
    uint16_t scr_w;
    uint16_t scr_h;

    uint8_t *rx;                /* 接收 JPEG 的暂存缓冲 */

    TaskHandle_t          task;     /* 接收任务句柄, 退出后置 NULL */
    SemaphoreHandle_t     wake_sem; /* 打断任务中的等待, 退出时立即唤醒 */
    volatile bool         running;  /* 任务运行标志 */
    volatile int          sock;     /* 当前 socket, 供停止时 shutdown */
    volatile iot_tcp_cam_pull_state_t state;

    volatile int ready;         /* 任务刚写完的缓冲下标(-1=无新帧) */
    volatile int disp;          /* 当前显示中的缓冲下标 */

    jpeg_decoder_handle_t jpgd;     /* 硬件 JPEG 解码器 */
    uint8_t *dec_buf;               /* 解码输出缓冲 */
    size_t   dec_size;
    uint16_t frame_w;               /* 当前解码尺寸 */
    uint16_t frame_h;
} rcam_ctx_t;

static rcam_ctx_t s_cam = {
    .sock  = -1,
    .state = IOT_TCP_CAM_PULL_OFF,
    .ready = -1,
};

/**
 * @brief       从 JPEG 的 SOF 段解析宽高
 * @param       d/n: JPEG 数据
 * @param       w/h: 输出宽高
 * @retval      true:解析成功
 */
static bool jpeg_frame_size(const uint8_t *d, size_t n, uint16_t *w, uint16_t *h)
{
    size_t i = 2;

    if (n < 4 || d[0] != 0xFF || d[1] != 0xD8) {
        return false;
    }

    while (i + 9 < n) {
        if (d[i] != 0xFF) {
            i++;
            continue;
        }

        uint8_t m = d[i + 1];
        if (m == 0xFF) {
            i++;
            continue;
        }
        /* 无长度字段的标记 */
        if (m == 0xD8 || m == 0xD9 || (m >= 0xD0 && m <= 0xD7) || m == 0x01) {
            i += 2;
            continue;
        }

        size_t seglen = ((size_t)d[i + 2] << 8) | d[i + 3];
        if (seglen < 2 || i + 2 + seglen > n) {
            return false;
        }

        /* SOF0..SOF3 / SOF5..SOF7 / SOF9..SOF11 / SOF13..SOF15 */
        bool sof = (m >= 0xC0 && m <= 0xC3) || (m >= 0xC5 && m <= 0xC7) ||
                   (m >= 0xC9 && m <= 0xCB) || (m >= 0xCD && m <= 0xCF);
        if (sof) {
            if (seglen < 7) {
                return false;
            }
            *h = ((uint16_t)d[i + 5] << 8) | d[i + 6];
            *w = ((uint16_t)d[i + 7] << 8) | d[i + 8];
            return *w > 0 && *h > 0;
        }

        i += 2 + seglen;
    }

    return false;
}

/**
 * @brief       按帧尺寸准备解码器与输出缓冲(尺寸变化时重建)
 */
static bool decoder_prepare(uint16_t w, uint16_t h)
{
    if (s_cam.jpgd != NULL && s_cam.frame_w == w && s_cam.frame_h == h) {
        return true;
    }

    if (s_cam.jpgd != NULL) {
        jpeg_del_decoder_engine(s_cam.jpgd);
        s_cam.jpgd = NULL;
    }
    if (s_cam.dec_buf != NULL) {
        heap_caps_free(s_cam.dec_buf);
        s_cam.dec_buf = NULL;
        s_cam.dec_size = 0;
    }

    jpeg_decode_engine_cfg_t eng_cfg = {
        .intr_priority = 0,
        .timeout_ms    = -1,
    };
    if (jpeg_new_decoder_engine(&eng_cfg, &s_cam.jpgd) != ESP_OK) {
        ESP_LOGE(TAG, "create jpeg decoder failed");
        s_cam.jpgd = NULL;
        return false;
    }

    jpeg_decode_memory_alloc_cfg_t mem_cfg = {
        .buffer_direction = JPEG_DEC_ALLOC_OUTPUT_BUFFER,
    };
    uint32_t bw = (w + 31) & ~31u;
    uint32_t bh = (h + 31) & ~31u;
    s_cam.dec_buf = jpeg_alloc_decoder_mem(bw * bh * 2, &mem_cfg, &s_cam.dec_size);
    if (s_cam.dec_buf == NULL) {
        ESP_LOGE(TAG, "alloc decoder output failed (%ux%u)", w, h);
        jpeg_del_decoder_engine(s_cam.jpgd);
        s_cam.jpgd = NULL;
        return false;
    }

    s_cam.frame_w = w;
    s_cam.frame_h = h;
    ESP_LOGI(TAG, "jpeg %ux%u (out %u bytes)", w, h, (unsigned)s_cam.dec_size);
    return true;
}

/**
 * @brief       解码一帧并写入非显示缓冲; 上一帧未取走时丢弃
 */
static bool publish_frame(const uint8_t *jpg, uint32_t len)
{
    static jpeg_decode_cfg_t cfg = {
        .output_format = JPEG_DECODE_OUT_FORMAT_RGB565,
        .rgb_order     = JPEG_DEC_RGB_ELEMENT_ORDER_BGR,
    };
    uint16_t w;
    uint16_t h;
    uint32_t out_size = 0;

    if (s_cam.ready >= 0) {
        return false;
    }
    if (!jpeg_frame_size(jpg, len, &w, &h) || !decoder_prepare(w, h)) {
        return false;
    }
    if (jpeg_decoder_process(s_cam.jpgd, &cfg, jpg, len, s_cam.dec_buf,
                             (uint32_t)s_cam.dec_size, &out_size) != ESP_OK || out_size == 0) {
        return false;
    }

    int idx = 1 - s_cam.disp;
    uint16_t *dst = (uint16_t *)s_cam.buf[idx];

    /* 黑边: 每帧先整屏清黑, 再把画面居中画进去 */
    memset(dst, 0, s_cam.buf_size);

    uint32_t dw = s_cam.scr_w;
    uint32_t dh = (uint32_t)((uint64_t)h * s_cam.scr_w / w);
    if (dh > s_cam.scr_h) {
        dh = s_cam.scr_h;
        dw = (uint32_t)((uint64_t)w * s_cam.scr_h / h);
    }
    int dx = ((int)s_cam.scr_w - (int)dw) / 2;
    int dy = ((int)s_cam.scr_h - (int)dh) / 2;

    uint32_t sstride = (w + 15) & ~15u;    /* JPEG 输出行按 MCU 对齐 */
    rgb565_scale_nn((const uint16_t *)s_cam.dec_buf, sstride, w, h,
                    dst + (size_t)dy * s_cam.scr_w + dx, s_cam.scr_w, dw, dh);

    s_cam.ready = idx;
    return true;
}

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

static bool recv_all(int fd, uint8_t *dst, size_t len)
{
    while (len > 0) {
        int r = recv(fd, dst, len, 0);
        if (r <= 0) {
            return false;
        }
        dst += r;
        len -= (size_t)r;
    }
    return true;
}

/**
 * @brief       连接订阅端口并完成 AUTH
 * @retval      socket; 失败返回 -1
 */
static int itcam_connect(void)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        return -1;
    }
    s_cam.sock = fd;

    /* 非阻塞 connect + select, 保证停止时不会被长时间阻塞 */
    int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);

    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port   = htons(IOT_TCP_CAM_PULL_SERVER_PORT);
    sa.sin_addr.s_addr = inet_addr(IOT_TCP_CAM_PULL_SERVER_IP);

    if (connect(fd, (struct sockaddr *)&sa, sizeof(sa)) != 0) {
        if (errno != EINPROGRESS) {
            goto fail;
        }

        fd_set wf;
        fd_set ef;
        struct timeval tv = {
            .tv_sec  = IOT_TCP_CAM_PULL_CONNECT_TIMEOUT_MS / 1000,
            .tv_usec = (IOT_TCP_CAM_PULL_CONNECT_TIMEOUT_MS % 1000) * 1000,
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

    struct timeval rcv = {
        .tv_sec  = IOT_TCP_CAM_PULL_RECV_TIMEOUT_MS / 1000,
        .tv_usec = 0,
    };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &rcv, sizeof(rcv));

    char auth[64];
    int n = snprintf(auth, sizeof(auth), "AUTH %s\n", IOT_TCP_CAM_PULL_TOKEN);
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
        goto fail;
    }

    return fd;

fail:
    close(fd);
    s_cam.sock = -1;
    return -1;
}

/* 可被 iot_tcp_cam_pull_stop() 立即唤醒的等待, 避免退出页面时卡在长延时里 */
static void rcam_delay(uint32_t ms)
{
    if (s_cam.wake_sem != NULL) {
        xSemaphoreTake(s_cam.wake_sem, pdMS_TO_TICKS(ms));
    } else {
        vTaskDelay(pdMS_TO_TICKS(ms));
    }
}

/**
 * @brief       接收任务: 自带动线重连
 */
static void iot_tcp_cam_pull_task(void *arg)
{
    uint8_t hdr[4];
    int64_t last_frame_ms = 0;

    (void)arg;

    while (s_cam.running) {
        if (!wifi_manager_is_connect()) {
            s_cam.state = IOT_TCP_CAM_PULL_CONNECTING;
            rcam_delay(IOT_TCP_CAM_PULL_RETRY_MS);
            continue;
        }

        s_cam.state = IOT_TCP_CAM_PULL_CONNECTING;
        int fd = itcam_connect();
        if (fd < 0) {
            if (s_cam.running) {
                ESP_LOGW(TAG, "connect/auth failed");
                s_cam.state = IOT_TCP_CAM_PULL_ERROR;
                rcam_delay(IOT_TCP_CAM_PULL_RETRY_MS);
            }
            continue;
        }

        ESP_LOGI(TAG, "subscriber connected");
        last_frame_ms = esp_timer_get_time() / 1000;

        while (s_cam.running) {
            if (!recv_all(fd, hdr, sizeof(hdr))) {
                break;
            }

            uint32_t n = ((uint32_t)hdr[0] << 24) | ((uint32_t)hdr[1] << 16) |
                         ((uint32_t)hdr[2] << 8) | (uint32_t)hdr[3];
            if (n == 0) {
                /* 心跳: 服务器在线, 但摄像头可能没推流 */
                if (esp_timer_get_time() / 1000 - last_frame_ms > IOT_TCP_CAM_PULL_NO_SIGNAL_MS) {
                    s_cam.state = IOT_TCP_CAM_PULL_NO_SIGNAL;
                }
                continue;
            }
            if (n > IOT_TCP_CAM_PULL_FRAME_MAX) {
                ESP_LOGW(TAG, "frame too large (%u), reconnect", (unsigned)n);
                break;
            }
            if (!recv_all(fd, s_cam.rx, n)) {
                break;
            }

            last_frame_ms = esp_timer_get_time() / 1000;
            s_cam.state = IOT_TCP_CAM_PULL_STREAMING;
            publish_frame(s_cam.rx, n);
        }

        close(fd);
        s_cam.sock = -1;

        if (s_cam.running) {
            ESP_LOGW(TAG, "disconnected, retry in %d ms", IOT_TCP_CAM_PULL_RETRY_MS);
            s_cam.state = IOT_TCP_CAM_PULL_ERROR;
            rcam_delay(IOT_TCP_CAM_PULL_RETRY_MS);
        }
    }

    /* 解码引擎与解码输出缓冲跨"暂停/恢复"保留复用, 不在此处释放。
     * 远程摄像头页用 manager_gopage 进出, 命中 on_pause/on_resume, 并不销毁页面;
     * 若每次暂停都删除硬件 JPEG 解码器, 反复的 acquire/release (连带 dma2d 池与
     * 中断) 既慢, 也是 internal 堆每次缓慢泄漏的来源。这里只停网络、保解码器。 */

    s_cam.sock = -1;
    s_cam.state = IOT_TCP_CAM_PULL_OFF;
    s_cam.task = NULL;
    vTaskDelete(NULL);
}

bool iot_tcp_cam_pull_start(void)
{
    if (s_cam.task != NULL) {
        return true;
    }
    if (lcddev.width == 0 || lcddev.height == 0) {
        return false;
    }

    if (s_cam.wake_sem == NULL) {
        s_cam.wake_sem = xSemaphoreCreateBinary();
        if (s_cam.wake_sem == NULL) {
            ESP_LOGE(TAG, "create wake sem failed");
            return false;
        }
    }

    s_cam.scr_w = (uint16_t)lcddev.width;
    s_cam.scr_h = (uint16_t)lcddev.height;
    s_cam.buf_size = (size_t)s_cam.scr_w * s_cam.scr_h * 2;

    if (s_cam.buf[0] == NULL) {
        for (int i = 0; i < 2; i++) {
            s_cam.buf[i] = heap_caps_malloc(s_cam.buf_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (s_cam.buf[i] == NULL) {
                ESP_LOGE(TAG, "alloc display buffer %d failed (%u bytes)",
                         i, (unsigned)s_cam.buf_size);
                heap_caps_free(s_cam.buf[0]);
                s_cam.buf[0] = NULL;
                return false;
            }
            memset(s_cam.buf[i], 0, s_cam.buf_size);
        }
    }

    if (s_cam.rx == NULL) {
        s_cam.rx = heap_caps_malloc(IOT_TCP_CAM_PULL_FRAME_MAX, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (s_cam.rx == NULL) {
            ESP_LOGE(TAG, "alloc rx buffer failed");
            return false;
        }
    }

    s_cam.ready = -1;
    s_cam.disp  = 0;
    s_cam.state = IOT_TCP_CAM_PULL_CONNECTING;
    s_cam.running = true;

    if (xTaskCreatePinnedToCore(iot_tcp_cam_pull_task, "rcam", IOT_TCP_CAM_PULL_TASK_STACK,
                                NULL, IOT_TCP_CAM_PULL_TASK_PRIO, &s_cam.task, 0) != pdPASS) {
        ESP_LOGE(TAG, "create task failed");
        s_cam.running = false;
        s_cam.state = IOT_TCP_CAM_PULL_OFF;
        return false;
    }

    return true;
}

void iot_tcp_cam_pull_stop(void)
{
    if (s_cam.task == NULL) {
        s_cam.state = IOT_TCP_CAM_PULL_OFF;
        return;
    }

    s_cam.running = false;

    int fd = s_cam.sock;
    if (fd >= 0) {
        shutdown(fd, SHUT_RDWR);    /* 让阻塞的 connect/recv 立即返回 */
    }
    if (s_cam.wake_sem != NULL) {
        xSemaphoreGive(s_cam.wake_sem); /* 打断 wifi/重连等待 */
    }

    for (int i = 0; i < 300 && s_cam.task != NULL; i++) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    s_cam.state = IOT_TCP_CAM_PULL_OFF;
}

void iot_tcp_cam_pull_release(void)
{
    if (s_cam.task != NULL) {
        iot_tcp_cam_pull_stop();
    }

    if (s_cam.jpgd != NULL) {
        jpeg_del_decoder_engine(s_cam.jpgd);
        s_cam.jpgd = NULL;
    }
    if (s_cam.dec_buf != NULL) {
        heap_caps_free(s_cam.dec_buf);
        s_cam.dec_buf = NULL;
        s_cam.dec_size = 0;
    }
    s_cam.frame_w = 0;
    s_cam.frame_h = 0;

    for (int i = 0; i < 2; i++) {
        if (s_cam.buf[i] != NULL) {
            heap_caps_free(s_cam.buf[i]);
            s_cam.buf[i] = NULL;
        }
    }
    if (s_cam.rx != NULL) {
        heap_caps_free(s_cam.rx);
        s_cam.rx = NULL;
    }

    s_cam.ready = -1;
    s_cam.disp  = 0;
    s_cam.state = IOT_TCP_CAM_PULL_OFF;
}

const void *iot_tcp_cam_pull_take_frame(void)
{
    int idx = s_cam.ready;

    if (idx < 0) {
        return NULL;
    }

    /* 先登记新的显示缓冲, 再清 ready, 避免任务立刻覆盖刚取走的那块 */
    s_cam.disp  = idx;
    s_cam.ready = -1;

    return s_cam.buf[idx];
}

iot_tcp_cam_pull_state_t iot_tcp_cam_pull_state(void)
{
    return s_cam.state;
}
