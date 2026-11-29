/**
 * @file negative_one_page.c
 * @brief 负一屏页面: 从任意页下拉打开, 覆盖在上一层之上; 返回回到上一层
 *
 * 与其它页面相同的 C 式继承: base 必须是第一个成员。
 * 它就是一张普通页面, 由 page_manager 用 manager_gopage 进出(屏幕保留,
 * 再次打开走 on_resume, 因此手势不会被重复装配):
 *  - 打开/关闭: 由 view_neg_drawer 接管(页面屏幕跟手拖拽, 松手吸附);
 *  - 返回: 边缘返回/上滑 -> 本页 on_click("back") -> view_neg_drawer_request_close()
 *    (上滑关闭后 manager_gopage 回上一层)。
 */

#include "negative_one_page.h"
#include "page_manager.h"
#include "view.h"
#include "view_neg_drawer.h"
#include "container_of.h"
#include "lvgl.h"

#include <string.h>

#define NEG_BG_COLOR    0x101018

/* 派生视图: base必须是第一个成员(C式继承) + LVGL控件 */
typedef struct
{
    view_t    base;             /* Framework基类(必须放第一位) */
    lv_obj_t *screen;           /* 本页屏幕(常驻, 反复开关复用) */
} negative_one_page_ui_t;

/**********************
 *  STATIC PROTOTYPES
 **********************/
static void neg_create(view_t *self);
static void neg_destroy(view_t *self);
static void neg_on_start(view_t *self);
static void neg_on_resume(view_t *self);
static void neg_on_stop(view_t *self);
static void neg_on_click(view_t *self, const char *click_id, intptr_t user_data);

static negative_one_page_ui_t s_ui =
{
    .base =
    {
        .id            = NEGATIVE_ONE_PAGE_ID,
        .name          = "negative_one",
        .back_click_id = "back",     /* 边缘返回由框架自动装配 -> on_click("back") */
        .init          = neg_create,
        .deinit        = neg_destroy,
        .on_start      = neg_on_start,
        .on_resume     = neg_on_resume,
        .on_stop       = neg_on_stop,
        .on_click      = neg_on_click,
    },
};

/**********************
 *   界面
 **********************/
static inline negative_one_page_ui_t *neg_ui(view_t *self)
{
    return container_of(self, negative_one_page_ui_t, base);
}

/* 创建本页控件(幂等) */
static void neg_create(view_t *self)
{
    negative_one_page_ui_t *ui = neg_ui(self);
    lv_obj_t *title;
    lv_obj_t *info;
    lv_obj_t *hint;

    if (ui->screen != NULL)
    {
        return;
    }

    ui->screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(ui->screen, lv_color_hex(NEG_BG_COLOR), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(ui->screen, LV_OPA_COVER, LV_PART_MAIN);

    /* 标题 */
    title = lv_label_create(ui->screen);
    lv_label_set_text(title, "NEGATIVE-1");
    lv_obj_set_style_text_color(title, lv_color_white(), LV_PART_MAIN);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 20);

    /* 占位内容 */
    info = lv_label_create(ui->screen);
    lv_label_set_text(info,
                      "Negative one page\n\n"
                      "Pull down from any page to open.\n"
                      "Swipe up or edge-swipe to go back.");
    lv_obj_set_style_text_color(info, lv_color_hex(0xB0B0B0), LV_PART_MAIN);
    lv_obj_set_style_text_align(info, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_align(info, LV_ALIGN_CENTER, 0, 0);

    /* 底部提示 */
    hint = lv_label_create(ui->screen);
    lv_label_set_text(hint, "swipe up / edge to go back");
    lv_obj_set_style_text_color(hint, lv_color_make(0x80, 0x80, 0x80), LV_PART_MAIN);
    lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -16);
}

/* 销毁本页控件(仅显式 deinit 时使用; 正常进出走 on_pause 保留屏幕) */
static void neg_destroy(view_t *self)
{
    negative_one_page_ui_t *ui = neg_ui(self);

    if (ui->screen == NULL)
    {
        return;
    }

    lv_obj_del(ui->screen);
    ui->screen = NULL;
}

/**********************
 *   生命周期
 **********************/

/* 首次进入: 创建控件, 归位并载入屏幕(跟手下拉/吸附由 view_neg_drawer 接手) */
static void neg_on_start(view_t *self)
{
    negative_one_page_ui_t *ui = neg_ui(self);

    neg_create(self);
    if (ui->screen != NULL)
    {
        lv_obj_set_y(ui->screen, 0);
        lv_scr_load(ui->screen);
        lv_obj_invalidate(ui->screen);
    }
}

/* 从挂起恢复: 屏幕沿用, 只需归位并重新载入 */
static void neg_on_resume(view_t *self)
{
    negative_one_page_ui_t *ui = neg_ui(self);

    if (ui->screen != NULL)
    {
        lv_obj_set_y(ui->screen, 0);
        lv_scr_load(ui->screen);
        lv_obj_invalidate(ui->screen);
    }
}

/* 离开页面: 保留屏幕(避免重复装配手势), 不销毁 */
static void neg_on_stop(view_t *self)
{
    (void)self;
}

/* 点击分发: 返回(边缘手势/上滑都会派发 "back") */
static void neg_on_click(view_t *self, const char *click_id, intptr_t user_data)
{
    (void)self;
    (void)user_data;

    if (click_id != NULL && strcmp(click_id, "back") == 0)
    {
        view_neg_drawer_request_close();
    }
}

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

void negative_one_page_init(void)
{
    page_manager_init();
    page_register(&s_ui.base);
}
