/**
 * @file user_one_page.c
 * @brief 弹窗测试页: 与主界面同级, 从主界面左滑进入, 右滑返回
 *
 * 与 user_home_page 相同的 C 式继承: base 必须是第一个成员。
 * 弹窗按钮从主界面搬到这里, 主界面只保留应用入口。
 */

#include "user_one_page.h"
#include "user_home_page.h"
#include "page_manager.h"
#include "view.h"
#include "view_bind.h"
#include "view_carousel.h"
#include "container_of.h"
#include "popup_notice.h"
#include "popup_confirm.h"
#include "popup_toast.h"
#include "lvgl.h"

#include <string.h>

/**********************
 *      TYPEDEFS
 **********************/

/* 派生视图: base必须是第一个成员(C式继承) + LCD界面对象 */
typedef struct
{
    view_t base;                /* Framework基类(必须放第一位) */
    lv_obj_t *screen;           /* 本页屏幕 */
} user_one_page_ui_t;

/**********************
 *    STATIC PROTOTYPES
 **********************/
static void one_page_create(view_t *self);
static void one_page_destroy(view_t *self);
static void one_page_on_start(view_t *self);
static void one_page_on_resume(view_t *self);
static void one_page_on_stop(view_t *self);
static void one_page_on_click(view_t *self, const char *click_id, intptr_t user_data);
static void one_page_on_drag(view_t *self, const char *drag_id, view_drag_phase_t phase,
                             int32_t dx, int32_t dy, intptr_t user_data);

static user_one_page_ui_t s_ui =
{
    .base =
    {
        .id        = USER_ONE_PAGE_ID,
        .name      = "one",
        .init      = one_page_create,
        .deinit    = one_page_destroy,
        .on_start  = one_page_on_start,
        .on_resume = one_page_on_resume,
        .on_stop   = one_page_on_stop,
        .on_click  = one_page_on_click,
        .on_drag   = one_page_on_drag,
    },
};

/**********************
 *   内部辅助
 **********************/

/* 由基类指针还原派生视图 */
static inline user_one_page_ui_t *one_ui(view_t *self)
{
    return container_of(self, user_one_page_ui_t, base);
}

/* 双按钮弹窗的按钮回调(在弹窗关闭前调用) */
static void popup_cancel_cb(void *user_data)
{
    (void)user_data;
}

static void popup_ok_cb(void *user_data)
{
    (void)user_data;
}

/**********************
 *   按钮点击
 **********************/

/* 点击分发: 弹窗测试按钮 */
static void one_page_on_click(view_t *self, const char *click_id, intptr_t user_data)
{
    (void)self;
    (void)user_data;

    if (click_id == NULL)
    {
        return;
    }

    if (strcmp(click_id, "notice") == 0)
    {
        popup_notice_show("System0 notice!", 2000);     /* 顶部提示, 2秒后自动收回 */
    }
    else if (strcmp(click_id, "dialog") == 0)
    {
        popup_confirm_show("Are you sure you want to continue?",
                           "Cancel", "OK", popup_cancel_cb, popup_ok_cb, NULL);
    }
    else if (strcmp(click_id, "toast") == 0)
    {
        popup_toast_show("System1 toast", 2000);        /* 中心toast, 2秒后自动收回 */
    }
    else if (strcmp(click_id, "notice2") == 0)
    {
        popup_notice_show("System0 notice", 2000);      /* 验证应用级弹窗盖不住系统级弹窗 */
    }
}

/* 拖拽分发: "page" 交给换页模块处理 */
static void one_page_on_drag(view_t *self, const char *drag_id, view_drag_phase_t phase,
                             int32_t dx, int32_t dy, intptr_t user_data)
{
    (void)user_data;

    if (drag_id == NULL)
    {
        return;
    }

    if (strcmp(drag_id, "page") == 0)
    {
        view_carousel_on_drag(self, phase, dx, dy);
    }
}

/**********************
 *   页面生命周期
 **********************/

/* 创建本页控件(幂等) */
static void one_page_create(view_t *self)
{
    user_one_page_ui_t *ui = one_ui(self);
    lv_obj_t *object;
    lv_obj_t *btn;
    lv_obj_t *label;
    lv_obj_t *title;
    lv_obj_t *hint;

    if (ui->screen != NULL)
    {
        return;
    }

    ui->screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(ui->screen, lv_color_black(), LV_PART_MAIN);

    /* 根容器(全屏, 方便统一坐标) */
    object = lv_obj_create(ui->screen);
    lv_obj_set_size(object, LV_HOR_RES, LV_VER_RES);
    lv_obj_set_style_border_width(object, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(object, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(object, 0, LV_PART_MAIN);
    lv_obj_clear_flag(object, LV_OBJ_FLAG_SCROLLABLE);

    /* 标题 */
    title = lv_label_create(object);
    lv_label_set_text(title, "POPUPS");
    lv_obj_set_style_text_color(title, lv_color_white(), LV_PART_MAIN);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 10);

    /* ==================== MSG (系统级 notice) ==================== */
    btn = lv_btn_create(object);
    lv_obj_set_size(btn, 60, 60);
    lv_obj_set_pos(btn, 35, 50);

    label = lv_label_create(btn);
    lv_label_set_text(label, "MSG");
    lv_obj_center(label);

    view_bind_click(btn, "notice", 0);

    /* ==================== DIALOG (应用级 confirm) ==================== */
    btn = lv_btn_create(object);
    lv_obj_set_size(btn, 60, 60);
    lv_obj_set_pos(btn, 130, 50);

    label = lv_label_create(btn);
    lv_label_set_text(label, "DIALOG");
    lv_obj_center(label);

    view_bind_click(btn, "dialog", 0);

    /* ==================== TOAST (系统级 toast) ==================== */
    btn = lv_btn_create(object);
    lv_obj_set_size(btn, 60, 60);
    lv_obj_set_pos(btn, 225, 50);

    label = lv_label_create(btn);
    lv_label_set_text(label, "TOAST");
    lv_obj_center(label);

    view_bind_click(btn, "toast", 0);

    /* ==================== MSG2 (系统级 notice, 第二行居中) ==================== */
    btn = lv_btn_create(object);
    lv_obj_set_size(btn, 60, 60);
    lv_obj_set_pos(btn, 130, 130);

    label = lv_label_create(btn);
    lv_label_set_text(label, "MSG2");
    lv_obj_center(label);

    view_bind_click(btn, "notice2", 0);

    /* 底部提示 */
    hint = lv_label_create(object);
    lv_label_set_text(hint, "swipe right to return");
    lv_obj_set_style_text_color(hint, lv_color_make(0x80, 0x80, 0x80), LV_PART_MAIN);
    lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -16);

    /* 挂上拖拽换页: 右滑拖回主界面 */
    view_carousel_setup(ui->screen, USER_ONE_PAGE_ID, 0, USER_HOME_PAGE_ID);
    view_bind_drag(ui->screen, "page", 0);
}

/* 销毁本页控件 */
static void one_page_destroy(view_t *self)
{
    user_one_page_ui_t *ui = one_ui(self);

    if (ui->screen == NULL)
    {
        return;
    }

    view_carousel_clear(USER_ONE_PAGE_ID);
    lv_obj_del(ui->screen);
    ui->screen = NULL;
}

/* 首次进入 */
static void one_page_on_start(view_t *self)
{
    user_one_page_ui_t *ui = one_ui(self);

    one_page_create(self);
    lv_scr_load(ui->screen);
    lv_obj_invalidate(ui->screen);

    view_carousel_prewarm(USER_HOME_PAGE_ID);   /* 进页即把邻页建好, 首次拖动不卡 */
}

/* 从挂起恢复 */
static void one_page_on_resume(view_t *self)
{
    user_one_page_ui_t *ui = one_ui(self);

    if (ui->screen != NULL)
    {
        lv_scr_load(ui->screen);
        lv_obj_invalidate(ui->screen);
    }

    view_carousel_prewarm(USER_HOME_PAGE_ID);
}

/* 停止页面 */
static void one_page_on_stop(view_t *self)
{
    one_page_destroy(self);
}

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

void user_one_page_init(void)
{
    page_manager_init();
    page_register(&s_ui.base);
}
