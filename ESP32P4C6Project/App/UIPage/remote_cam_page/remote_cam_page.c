/**
 * @file remote_cam_page.c
 * @brief 远程摄像头页: 显示服务器转发来的 ESP32-CAM 视频, 边缘滑动返回
 *
 * 与 camera_page 相同的结构: 接收/解码在 iot/iot_tcp_cam_pull_service,
 * 本页只负责把最新帧交给 lv_img 并显示连接状态。
 */

#include "remote_cam_page.h"

#include "user_home_page.h"
#include "page_manager.h"
#include "view.h"
#include "container_of.h"
#include "iot_tcp_cam_pull_service.h"
#include "lcd.h"
#include "lvgl.h"

#include <string.h>

#define RCAM_PAGE_TIMER_MS   20      /* LVGL 取新帧的轮询周期(ms) */

/* 派生视图: base 必须是第一个成员(C式继承) + 界面对象 */
typedef struct
{
    view_t base;                    /* Framework基类(必须放第一位) */

    lv_obj_t *screen;               /* 页面屏幕 */
    lv_obj_t *img;                  /* 显示画面的 lv_img */
    lv_obj_t *status;               /* 左上角连接状态 */
    lv_img_dsc_t dsc;               /* 指向当前显示缓冲的图像描述符 */
    lv_timer_t *timer;              /* 新帧轮询定时器(LVGL任务) */
    bool src_set;                   /* 是否已把 dsc 设置给 lv_img(首帧后才设置) */
    iot_tcp_cam_pull_state_t shown_state; /* 状态文字当前对应的状态 */
} remote_cam_page_ui_t;

/**********************
 *  STATIC PROTOTYPES
 **********************/
static void rcam_page_create(view_t *self);
static void rcam_page_destroy(view_t *self);
static void rcam_page_on_start(view_t *self);
static void rcam_page_on_pause(view_t *self);
static void rcam_page_on_resume(view_t *self);
static void rcam_page_on_stop(view_t *self);
static void rcam_page_on_click(view_t *self, const char *click_id, intptr_t user_data);

static void rcam_frame_timer_cb(lv_timer_t *timer);
static bool rcam_display_start(remote_cam_page_ui_t *ui);
static void rcam_display_stop(remote_cam_page_ui_t *ui);
static const char *rcam_state_text(iot_tcp_cam_pull_state_t state);

static remote_cam_page_ui_t s_ui =
{
    .base =
    {
        .id            = REMOTE_CAM_PAGE_ID,
        .name          = "remote_cam",
        .back_click_id = "back",
        .init          = rcam_page_create,
        .deinit        = rcam_page_destroy,
        .on_start      = rcam_page_on_start,
        .on_pause      = rcam_page_on_pause,
        .on_resume     = rcam_page_on_resume,
        .on_stop       = rcam_page_on_stop,
        .on_click      = rcam_page_on_click,
    },
    .dsc =
    {
        .header = { .cf = LV_IMG_CF_TRUE_COLOR, .w = 0, .h = 0 },
        .data_size = 0,
        .data = NULL,
    },
    .shown_state = IOT_TCP_CAM_PULL_OFF,
};

/* 由基类指针还原派生视图 */
static inline remote_cam_page_ui_t *rcam_ui(view_t *self)
{
    return container_of(self, remote_cam_page_ui_t, base);
}

/**********************
 *   显示
 **********************/

static const char *rcam_state_text(iot_tcp_cam_pull_state_t state)
{
    switch (state)
    {
    case IOT_TCP_CAM_PULL_STREAMING:  return "Connected";
    case IOT_TCP_CAM_PULL_NO_SIGNAL:  return "Camera offline";
    case IOT_TCP_CAM_PULL_ERROR:      return "Connection failed";
    case IOT_TCP_CAM_PULL_CONNECTING:
    default:              return "Connecting...";
    }
}

/* LVGL 定时器: 刷新状态文字, 有新帧就切换数据源并重绘 */
static void rcam_frame_timer_cb(lv_timer_t *timer)
{
    const void *frame;
    iot_tcp_cam_pull_state_t state;

    (void)timer;

    if (s_ui.screen == NULL) {
        return;
    }

    state = iot_tcp_cam_pull_state();
    if (state != s_ui.shown_state && s_ui.status != NULL) {
        s_ui.shown_state = state;
        lv_label_set_text(s_ui.status, rcam_state_text(state));
    }

    if (s_ui.img == NULL) {
        return;
    }

    frame = iot_tcp_cam_pull_take_frame();
    if (frame == NULL) {
        return;
    }

    s_ui.dsc.data = (void *)frame;

    if (!s_ui.src_set) {
        /* 首帧到达才把数据源交给 lv_img, 避免用 NULL 数据渲染 */
        lv_img_set_src(s_ui.img, &s_ui.dsc);
        s_ui.src_set = true;
        return;
    }

    lv_img_cache_invalidate_src(&s_ui.dsc);     /* 外部可变缓冲必须手动失效缓存 */
    lv_obj_invalidate(s_ui.img);
}

/* 启动接收并开始轮询; false=服务不可用 */
static bool rcam_display_start(remote_cam_page_ui_t *ui)
{
    uint32_t w;
    uint32_t h;

    if (!iot_tcp_cam_pull_start()) {
        return false;
    }

    w = lcddev.width;
    h = lcddev.height;
    ui->dsc.header.w  = w;
    ui->dsc.header.h  = h;
    ui->dsc.data_size = w * h * 2;

    if (ui->timer == NULL) {
        ui->timer = lv_timer_create(rcam_frame_timer_cb, RCAM_PAGE_TIMER_MS, NULL);
    }

    return true;
}

/* 停止轮询并停接收 */
static void rcam_display_stop(remote_cam_page_ui_t *ui)
{
    if (ui->timer != NULL) {
        lv_timer_del(ui->timer);
        ui->timer = NULL;
    }

    iot_tcp_cam_pull_stop();
}

/**********************
 *   界面
 **********************/

/* 创建页面控件(幂等) */
static void rcam_page_create(view_t *self)
{
    remote_cam_page_ui_t *ui = rcam_ui(self);

    if (ui->screen != NULL) {
        return;
    }

    ui->screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(ui->screen, lv_color_black(), LV_PART_MAIN);
    lv_obj_clear_flag(ui->screen, LV_OBJ_FLAG_SCROLLABLE);

    /* 画面: 尺寸由 dsc.header 决定, 首帧取到后才设置 src */
    ui->img = lv_img_create(ui->screen);
    lv_obj_align(ui->img, LV_ALIGN_CENTER, 0, 0);
    lv_obj_clear_flag(ui->img, LV_OBJ_FLAG_SCROLLABLE);

    /* 连接状态: 左上角 */
    ui->status = lv_label_create(ui->screen);
    lv_label_set_text(ui->status, rcam_state_text(IOT_TCP_CAM_PULL_CONNECTING));
    lv_obj_set_style_text_color(ui->status, lv_color_white(), LV_PART_MAIN);
    lv_obj_align(ui->status, LV_ALIGN_TOP_LEFT, 8, 6);
}

/* 销毁页面控件 */
static void rcam_page_destroy(view_t *self)
{
    remote_cam_page_ui_t *ui = rcam_ui(self);

    if (ui->timer != NULL) {
        lv_timer_del(ui->timer);
        ui->timer = NULL;
    }

    /* 页面真正销毁(非常规暂停)才彻底释放解码器与缓冲; 常规进出只走 on_pause/on_resume */
    iot_tcp_cam_pull_release();

    if (ui->screen == NULL) {
        return;
    }

    lv_obj_del(ui->screen);
    ui->screen = NULL;
    ui->img    = NULL;
    ui->status = NULL;
    ui->dsc.data = NULL;
    ui->src_set  = false;
    ui->shown_state = IOT_TCP_CAM_PULL_OFF;
}

/**********************
 *   页面生命周期
 **********************/

/* 首次进入: 建界面 + 启动接收 */
static void rcam_page_on_start(view_t *self)
{
    remote_cam_page_ui_t *ui = rcam_ui(self);

    rcam_page_create(self);
    lv_scr_load(ui->screen);
    lv_obj_invalidate(ui->screen);

    if (!rcam_display_start(ui)) {
        lv_label_set_text(ui->status, "Camera unavailable");
    }
}

/* 被其它页覆盖: 暂停接收 */
static void rcam_page_on_pause(view_t *self)
{
    rcam_display_stop(rcam_ui(self));
}

/* 恢复: 重新开始接收 */
static void rcam_page_on_resume(view_t *self)
{
    remote_cam_page_ui_t *ui = rcam_ui(self);

    if (ui->screen != NULL) {
        lv_scr_load(ui->screen);
        lv_obj_invalidate(ui->screen);

        if (!rcam_display_start(ui)) {
            lv_label_set_text(ui->status, "Camera unavailable");
        }
    }
}

/* 离开页面: 停接收并销毁控件(服务内缓冲保留复用) */
static void rcam_page_on_stop(view_t *self)
{
    rcam_display_stop(rcam_ui(self));
    rcam_page_destroy(self);
}

/* 点击分发: 返回主界面 */
static void rcam_page_on_click(view_t *self, const char *click_id, intptr_t user_data)
{
    (void)self;
    (void)user_data;

    if (click_id != NULL && strcmp(click_id, "back") == 0) {
        manager_gopage(USER_HOME_PAGE_ID);
    }
}

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

void remote_cam_page_init(void)
{
    page_manager_init();
    page_register(&s_ui.base);
}
