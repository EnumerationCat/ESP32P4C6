/**
 * @file camera_stream_model.c
 * @brief 摄像头双缓冲采集实现
 *
 * 采集任务与显示方(LVGL 任务)通过 ready/disp 两个下标交接缓冲:
 *  - 采集任务只在 ready < 0 时写入 1 - disp 缓冲;
 *  - 显示方取走帧时先更新 disp, 再清 ready, 保证采集任务不会立刻覆盖刚取走的缓冲。
 *
 * 本层不发布 app_event: 采集异常只回调 camera_stream_error_cb_t,
 * 由 Framework/Service/camera_event_service 桥接成 "cam_error" 事件。
 */

#include "camera_stream_model.h"
#include "mipi_cam.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "esp_heap_caps.h"
#include "esp_log.h"

static const char *TAG = "cam_stream";

#define CAM_STREAM_TASK_STACK   4096
#define CAM_ERR_THRESHOLD       30      /* 连续取帧失败次数阈值(约300ms) */

/**
 * @brief       采集服务运行时状态
 * @note        采集任务、LVGL 任务与启停接口共享; 跨任务字段用 volatile。
 */
typedef struct
{
    /* 双缓冲与帧格式(首次启动时确定, 之后复用) */
    uint8_t *buf[2];            /* 双缓冲: 面板分辨率 RGB565 */
    size_t   buf_size;          /* 单缓冲大小(已按cache行对齐) */
    uint32_t data_size;         /* 单帧字节数(w*h*2) */
    uint16_t w;
    uint16_t h;

    /* 任务与缓冲交接 */
    TaskHandle_t  task;         /* 采集任务句柄, 退出后置NULL */
    volatile bool running;      /* 采集任务运行标志 */
    volatile int  ready;        /* 采集任务刚写完的缓冲下标(-1=无新帧) */
    volatile int  disp;         /* 当前显示中的缓冲下标 */

    /* 帧回调(供推流等服务订阅) */
    camera_stream_frame_cb_t frame_cb;  /* 每帧回调(可空) */
    SemaphoreHandle_t        cb_lock;   /* 保护回调指针 + 回调执行 */

    /* 异常回调(供事件桥接) */
    camera_stream_error_cb_t error_cb;  /* 连续取帧失败到阈值时上报(可空) */
} cam_stream_ctx_t;

static cam_stream_ctx_t s_cam = {
    .ready = -1,
};

/**
 * @brief       分配双缓冲(只在首次进入时分配, 之后复用)
 * @param       无
 * @retval      true:缓冲可用
 */
static bool buffers_alloc(void)
{
    uint16_t w;
    uint16_t h;

    if (!mipi_cam_frame_size(&w, &h))
    {
        return false;
    }

    s_cam.w = w;
    s_cam.h = h;
    s_cam.buf_size = mipi_cam_frame_buf_size();
    s_cam.data_size = (uint32_t)w * h * 2;

    if (s_cam.buf[0] != NULL && s_cam.buf[1] != NULL)
    {
        return true;
    }

    size_t align = mipi_cam_frame_buf_align();

    for (int i = 0; i < 2; i++)
    {
        s_cam.buf[i] = heap_caps_aligned_alloc(align, s_cam.buf_size,
                                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (s_cam.buf[i] == NULL)
        {
            ESP_LOGE(TAG, "alloc frame buffer %d failed (%u bytes)", i, (unsigned)s_cam.buf_size);
            heap_caps_free(s_cam.buf[0]);
            s_cam.buf[0] = NULL;
            return false;
        }
    }

    return true;
}

/**
 * @brief       采集任务: 把画面写进"非显示中"的缓冲, 等 LVGL 任务来取
 * @param       arg: 未使用
 * @retval      无
 */
static void capture_task(void *arg)
{
    int fails = 0;              /* 连续取帧失败次数 */
    bool err_reported = false;  /* 本轮错误是否已上报 */

    (void)arg;

    while (s_cam.running)
    {
        /* 上一帧还没被取走时先等: 保证显示中的缓冲和 ready 的缓冲都不会被覆盖 */
        if (s_cam.ready >= 0)
        {
            vTaskDelay(pdMS_TO_TICKS(2));
            continue;
        }

        int idx = 1 - s_cam.disp;

        if (mipi_cam_frame_read(s_cam.buf[idx], s_cam.buf_size) == ESP_OK)
        {
            s_cam.ready = idx;
            fails = 0;
            err_reported = false;

            /* 持锁回调: 让 set_frame_cb(NULL) 能等到进行中的回调返回 */
            if (s_cam.cb_lock != NULL && xSemaphoreTake(s_cam.cb_lock, portMAX_DELAY) == pdTRUE)
            {
                camera_stream_frame_cb_t cb = s_cam.frame_cb;
                if (cb != NULL)
                {
                    cb(s_cam.buf[idx], s_cam.w, s_cam.h);
                }
                xSemaphoreGive(s_cam.cb_lock);
            }
        }
        else
        {
            vTaskDelay(pdMS_TO_TICKS(10));

            /* 连续失败到阈值才上报一次, 避免刷屏; 恢复出帧后允许再次上报 */
            if (++fails >= CAM_ERR_THRESHOLD && !err_reported)
            {
                err_reported = true;
                if (s_cam.error_cb != NULL)
                {
                    s_cam.error_cb();
                }
            }
        }
    }

    mipi_cam_frame_end();
    s_cam.task = NULL;
    vTaskDelete(NULL);
}

bool camera_stream_model_start(void)
{
    if (s_cam.task != NULL)
    {
        return true;
    }

    if (!buffers_alloc())
    {
        ESP_LOGE(TAG, "camera not ready");
        return false;
    }

    if (s_cam.cb_lock == NULL)
    {
        s_cam.cb_lock = xSemaphoreCreateMutex();
        if (s_cam.cb_lock == NULL)
        {
            ESP_LOGE(TAG, "create callback mutex failed");
            return false;
        }
    }

    if (mipi_cam_frame_begin() != ESP_OK)
    {
        ESP_LOGE(TAG, "camera stream start failed");
        return false;
    }

    s_cam.ready   = -1;
    s_cam.disp    = 0;
    s_cam.running = true;

    if (xTaskCreatePinnedToCore(capture_task, "cam stream", CAM_STREAM_TASK_STACK,
                                NULL, 4, &s_cam.task, 0) != pdPASS)
    {
        ESP_LOGE(TAG, "create capture task failed");
        s_cam.running = false;
        mipi_cam_frame_end();
        return false;
    }

    return true;
}

void camera_stream_model_stop(void)
{
    s_cam.running = false;

    for (int i = 0; i < 100 && s_cam.task != NULL; i++)
    {
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    if (s_cam.task != NULL)
    {
        /* 阻塞在取帧里: 关流让 DQBUF 返回错误, 再等它退出 */
        mipi_cam_frame_end();
        for (int i = 0; i < 50 && s_cam.task != NULL; i++)
        {
            vTaskDelay(pdMS_TO_TICKS(10));
        }
    }
}

const void *camera_stream_model_take_frame(void)
{
    int idx = s_cam.ready;

    if (idx < 0)
    {
        return NULL;
    }

    /* 先登记新的显示缓冲, 再清 ready: 否则采集任务可能马上覆盖刚取走的那块 */
    s_cam.disp  = idx;
    s_cam.ready = -1;

    return s_cam.buf[idx];
}

bool camera_stream_model_frame_size(uint16_t *w, uint16_t *h)
{
    if (w == NULL || h == NULL || s_cam.w == 0 || s_cam.h == 0)
    {
        return false;
    }

    *w = s_cam.w;
    *h = s_cam.h;
    return true;
}

uint32_t camera_stream_model_frame_bytes(void)
{
    return s_cam.data_size;
}

void camera_stream_model_set_frame_cb(camera_stream_frame_cb_t cb)
{
    if (s_cam.cb_lock == NULL)
    {
        s_cam.frame_cb = cb;
        return;
    }

    /* 持锁替换回调: 若采集任务正在执行旧回调, 这里会等它返回 */
    xSemaphoreTake(s_cam.cb_lock, portMAX_DELAY);
    s_cam.frame_cb = cb;
    xSemaphoreGive(s_cam.cb_lock);
}

void camera_stream_model_set_error_cb(camera_stream_error_cb_t cb)
{
    /* 约定在 start 前设置, 运行期间不修改, 无需加锁 */
    s_cam.error_cb = cb;
}
