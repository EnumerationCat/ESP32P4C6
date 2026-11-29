/**
 * @file user_home_page.c
 * @brief 主界面页面: 控件创建 + 生命周期回调
 *
 * 与 shell_page 相同的C式继承: base必须是第一个成员, 用 container_of 还原派生视图。
 * 本文件只在LVGL任务中访问控件。
 */

#include "user_home_page.h"
#include "shell_page.h"
#include "video_page.h"
#include "usb_disk_page.h"
#include "recorder_page.h"
#include "wifi_page.h"
#include "setting_page.h"
#include "user_one_page.h"
#include "page_manager.h"
#include "view.h"
#include "view_bind.h"
#include "view_carousel.h"
#include "view_neg_panel.h"
#include "container_of.h"
#include "lvgl.h"

#include <string.h>

/**********************
 *      TYPEDEFS
 **********************/

/* 派生视图: base必须是第一个成员(C式继承) + LCD界面对象 */
typedef struct
{
    view_t base;                            /* Framework基类(必须放第一位) */
    lv_obj_t *screen;                       /* 主界面屏幕 */
} user_home_page_ui_t;

/**********************
 *    STATIC PROTOTYPES
 **********************/
static void home_init(view_t *self);
static void home_deinit(view_t *self);
static void home_on_start(view_t *self);
static void home_on_resume(view_t *self);
static void home_on_stop(view_t *self);
static void home_on_click(view_t *self, const char *click_id, intptr_t user_data);
static void home_on_drag(view_t *self, const char *drag_id, view_drag_phase_t phase,
                         int32_t dx, int32_t dy, intptr_t user_data);

/**********************
 *   STATIC VARIABLES
 **********************/
static user_home_page_ui_t s_ui =
{
    .base =
    {
        .id        = USER_HOME_PAGE_ID,
        .name      = "home",
        .init      = home_init,
        .deinit    = home_deinit,
        .on_start  = home_on_start,
        .on_resume = home_on_resume,
        .on_stop   = home_on_stop,
        .on_click  = home_on_click,
        .on_drag   = home_on_drag,
    },
};

static user_home_page_camera_cb_t s_camera_cb = NULL;

/**********************
 *   LVGL 控件操作
 **********************/

/* 由基类指针还原派生视图 */
static inline user_home_page_ui_t *home_ui(view_t *self)
{
    return container_of(self, user_home_page_ui_t, base);
}

/* 创建主界面控件(幂等) */
static void home_init(view_t *self)
{
    user_home_page_ui_t *ui = home_ui(self);

    if (ui->screen != NULL)
    {
        return;
    }

    ui->screen = lv_obj_create(NULL);

    /* 根容器(全屏, 方便管理控件) */
    lv_obj_t *object = lv_obj_create(ui->screen);
    lv_obj_set_size(object, LV_HOR_RES, LV_VER_RES);
    lv_obj_set_style_border_width(object, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(object, 0, LV_PART_MAIN);
    /* 主题的card样式默认有16px内边距, 会把子控件整体右/下偏移, 这里清零,
     * 保证 set_pos 的坐标就是相对屏幕左上角 */
    lv_obj_set_style_pad_all(object, 0, LV_PART_MAIN);
    /* 不参与滚动, 避免滑动被容器吃掉(手势优先) */
    lv_obj_clear_flag(object, LV_OBJ_FLAG_SCROLLABLE);

    /* ==================== 相机启动按钮 ==================== */
    lv_obj_t *camera_btn = lv_btn_create(object);
    lv_obj_set_size(camera_btn, 60, 60);
    lv_obj_set_pos(camera_btn, 35, 210);

    lv_obj_t *camera_label = lv_label_create(camera_btn);
    lv_label_set_text(camera_label, "CAM");
    lv_obj_center(camera_label);

    view_bind_click(camera_btn, "cam", 0);

    /* ==================== 命令行页面按钮 ==================== */
    lv_obj_t *shell_btn = lv_btn_create(object);
    lv_obj_set_size(shell_btn, 60, 60);
    lv_obj_set_pos(shell_btn, 130, 210);

    lv_obj_t *shell_label = lv_label_create(shell_btn);
    lv_label_set_text(shell_label, "shell");
    lv_obj_center(shell_label);

    view_bind_click(shell_btn, "shell", 0);

    /* ==================== 视频页面按钮 ==================== */
    lv_obj_t *video_btn = lv_btn_create(object);
    lv_obj_set_size(video_btn, 60, 60);
    lv_obj_set_pos(video_btn, 225, 210);

    lv_obj_t *video_label = lv_label_create(video_btn);
    lv_label_set_text(video_label, "VIDEO");
    lv_obj_center(video_label);

    view_bind_click(video_btn, "video", 0);

    /* ==================== U盘模式按钮 ==================== */
    lv_obj_t *usb_btn = lv_btn_create(object);
    lv_obj_set_size(usb_btn, 60, 60);
    lv_obj_set_pos(usb_btn, 35, 290);

    lv_obj_t *usb_label = lv_label_create(usb_btn);
    lv_label_set_text(usb_label, "USB");
    lv_obj_center(usb_label);

    view_bind_click(usb_btn, "usb", 0);

    /* ==================== 录音页按钮 ==================== */
    lv_obj_t *recorder_btn = lv_btn_create(object);
    lv_obj_set_size(recorder_btn, 60, 60);
    lv_obj_set_pos(recorder_btn, 130, 290);

    lv_obj_t *recorder_label = lv_label_create(recorder_btn);
    lv_label_set_text(recorder_label, "REC");
    lv_obj_center(recorder_label);

    view_bind_click(recorder_btn, "rec", 0);

    /* ==================== WiFi连接页按钮 ==================== */
    lv_obj_t *wifi_btn = lv_btn_create(object);
    lv_obj_set_size(wifi_btn, 60, 60);
    lv_obj_set_pos(wifi_btn, 225, 290);

    lv_obj_t *wifi_label = lv_label_create(wifi_btn);
    lv_label_set_text(wifi_label, "WIFI");
    lv_obj_center(wifi_label);

    view_bind_click(wifi_btn, "wifi", 0);

    /* ==================== 设置页按钮(测试Card组件) ==================== */
    lv_obj_t *setting_btn = lv_btn_create(object);
    lv_obj_set_size(setting_btn, 90, 44);
    lv_obj_align(setting_btn, LV_ALIGN_BOTTOM_MID, 0, -12);

    lv_obj_t *setting_label = lv_label_create(setting_btn);
    lv_label_set_text(setting_label, "SET");
    lv_obj_center(setting_label);

    view_bind_click(setting_btn, "set", 0);

    /* 挂上拖拽换页: 左滑到弹窗测试页(横向), 下拉滑出负一屏遮罩(竖向) */
    view_carousel_setup(ui->screen, USER_HOME_PAGE_ID, USER_ONE_PAGE_ID, 0);
    view_neg_panel_init();
    view_bind_drag(ui->screen, "page", 0);
}

/* 销毁主界面控件 */
static void home_deinit(view_t *self)
{
    user_home_page_ui_t *ui = home_ui(self);

    if (ui->screen == NULL)
    {
        return;
    }

    view_carousel_clear(USER_HOME_PAGE_ID);
    view_neg_panel_reset();
    lv_obj_del(ui->screen);
    ui->screen = NULL;
}

/**********************
 *   生命周期回调
 **********************/

/* 首次进入: 创建控件并载入屏幕 */
static void home_on_start(view_t *self)
{
    user_home_page_ui_t *ui = home_ui(self);

    home_init(self);

    lv_scr_load(ui->screen);
    lv_obj_invalidate(ui->screen);

    view_carousel_prewarm(USER_ONE_PAGE_ID);    /* 进页即把邻页建好, 首次拖动不卡 */
}

/* 从挂起恢复: 资源还在, 只需重新载入屏幕 */
static void home_on_resume(view_t *self)
{
    user_home_page_ui_t *ui = home_ui(self);

    if (ui->screen != NULL)
    {
        lv_scr_load(ui->screen);
        lv_obj_invalidate(ui->screen);
    }

    view_carousel_prewarm(USER_ONE_PAGE_ID);
}

/* 停止页面 */
static void home_on_stop(view_t *self)
{
    home_deinit(self);
}

/* 点击分发: 所有按钮点击在此按 click_id 字符串统一处理 */
static void home_on_click(view_t *self, const char *click_id, intptr_t user_data)
{
    (void)self;
    (void)user_data;

    if (click_id == NULL)
    {
        return;
    }

    if (strcmp(click_id, "cam") == 0)
    {
        if (s_camera_cb != NULL)
        {
            s_camera_cb();          /* 进入摄像头页 */
        }
    }
    else if (strcmp(click_id, "shell") == 0)
    {
        manager_gopage(SHELL_PAGE_ID);
    }
    else if (strcmp(click_id, "video") == 0)
    {
        manager_gopage(VIDEO_PAGE_ID);
    }
    else if (strcmp(click_id, "usb") == 0)
    {
        manager_gopage(USB_DISK_PAGE_ID);
    }
    else if (strcmp(click_id, "rec") == 0)
    {
        manager_gopage(RECORDER_PAGE_ID);
    }
    else if (strcmp(click_id, "wifi") == 0)
    {
        manager_gopage(WIFI_PAGE_ID);
    }
    else if (strcmp(click_id, "set") == 0)
    {
        manager_gopage(SETTING_PAGE_ID);
    }
}

/* 拖拽分发: "page" 交给换页模块处理, 其它拖拽ID各页自行扩展 */
static void home_on_drag(view_t *self, const char *drag_id, view_drag_phase_t phase,
                         int32_t dx, int32_t dy, intptr_t user_data)
{
    (void)user_data;

    if (drag_id == NULL)
    {
        return;
    }

    if (strcmp(drag_id, "page") == 0)
    {
        /* 横向交给 carousel, 竖向下拉交给负一屏遮罩, 二者按主方向各自接合 */
        view_carousel_on_drag(self, phase, dx, dy);
        view_neg_panel_on_drag(self, phase, dx, dy);
    }
}

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

void user_home_page_init(void)
{
    page_manager_init();
    page_register(&s_ui.base);
}

void user_home_page_set_camera_cb(user_home_page_camera_cb_t cb)
{
    s_camera_cb = cb;
}
