/**
 * @file lv_port_disp.c
 * @brief LVGL display port for the 3.5" ST7796U MIPI-DSI panel (320x480, RGB565)
 *
 * 使用全屏刷新(full_refresh) + 面板自带的双帧缓冲(双缓冲直接寻址):
 *  - 面板(num_fbs=2)的两块帧缓冲直接从 esp_lcd_dpi_panel_get_frame_buffer 取出,
 *    作为 LVGL 的两块全屏绘制缓冲;
 *  - LVGL 每帧把整屏渲染进其中一块(非正在扫描的那块), flush 时驱动识别到
 *    绘制缓冲就是面板帧缓冲, 只做 cache 回写并切换扫描缓冲 -> 无撕裂/无残影;
 *  - 与摄像头/视频页(同样直接往面板帧缓冲写整帧)使用同一套缓冲, 但不会同时使用,
 *    切换页面时 LVGL 重启全屏刷新即可覆盖。
 */

/*********************
 *      INCLUDES
 *********************/
#include "lv_port_disp.h"
#include "lvgl.h"
#include "lcd.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/**********************
 *  STATIC PROTOTYPES
 **********************/
static void disp_flush(lv_disp_drv_t *disp_drv, const lv_area_t *area, lv_color_t *color_p);

/**********************
 *   GLOBAL FUNCTIONS
 **********************/
void lv_port_disp_init(void)
{
    static lv_disp_draw_buf_t draw_buf;
    static lv_disp_drv_t disp_drv;
    void *fb0 = NULL;
    void *fb1 = NULL;

    if (lcddev.lcd_panel_handle == NULL)
    {
        ESP_LOGE("lv_port_disp", "LCD panel is not initialized");
        return;
    }

    /* 直接拿面板的两块全屏帧缓冲作为 LVGL 双缓冲, 实现撕裂-free 双缓冲 */
    if (esp_lcd_dpi_panel_get_frame_buffer(lcddev.lcd_panel_handle, 2, &fb0, &fb1) != ESP_OK)
    {
        ESP_LOGE("lv_port_disp", "get panel frame buffer failed");
        return;
    }

    lv_disp_draw_buf_init(&draw_buf, fb0, fb1, lcddev.width * lcddev.height);

    lv_disp_drv_init(&disp_drv);
    disp_drv.hor_res = lcddev.width;
    disp_drv.ver_res = lcddev.height;
    disp_drv.flush_cb = disp_flush;
    disp_drv.draw_buf = &draw_buf;
    /* 全屏刷新: 每帧整屏渲染进当前绘制缓冲, 配合双帧缓冲由驱动切换扫描缓冲 */
    disp_drv.full_refresh = 1;

    lv_disp_drv_register(&disp_drv);
}

/**********************
 *   STATIC FUNCTIONS
 **********************/
static void disp_flush(lv_disp_drv_t *disp_drv, const lv_area_t *area, lv_color_t *color_p)
{
    /*
     * full_refresh 下 area 即整屏, color_p 就是面板帧缓冲之一。
     * esp_lcd_panel_draw_bitmap() 检测到绘制缓冲位于帧缓冲范围内时, 不做拷贝,
     * 只回写 cache 并把扫描缓冲切换过去(cur_fb_index)。结束坐标是开区间(独占)。
     */
    esp_lcd_panel_draw_bitmap(lcddev.lcd_panel_handle,
                              area->x1,
                              area->y1,
                              area->x2 + 1,
                              area->y2 + 1,
                              color_p);

    /*
     * 关键: 驱动的扫描缓冲(cur_fb_index)要到下一个帧边界才真正切换。
     * 这里等一个帧边界, 确保扫描已经切到刚渲染完的这块, LVGL 下一帧再往
     * 另一块渲染时那块才不会被正在扫描 -> 消除整屏换帧撕裂(残影)。
     */
    uint32_t seq = lcd_get_frame_seq();
    TickType_t start = xTaskGetTickCount();
    while (lcd_get_frame_seq() == seq)
    {
        if ((xTaskGetTickCount() - start) > pdMS_TO_TICKS(50))
        {
            break;      /* 面板未刷新时超时保护, 避免卡死 */
        }
        vTaskDelay(1);
    }

    lv_disp_flush_ready(disp_drv);
}
