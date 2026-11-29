/**
 * @file setting_page.c
 * @brief 设置页: 用 Card 组件做开关列表, 测试 Card 组件
 *
 * 与其它页面相同的 C 式继承: base 必须是第一个成员。
 * 卡片由 Comp/card 组件创建; 本页只负责布局、注册变化回调与底部状态显示。
 */

#include "setting_page.h"
#include "user_home_page.h"
#include "page_manager.h"
#include "view.h"
#include "view_edge_back.h"
#include "container_of.h"
#include "card.h"
#include "lvgl.h"

#include <string.h>

/*********************
 *      DEFINES
 *********************/
#define SETTING_COL_TOP     52      /* 卡片列距屏幕顶部的偏移(px) */
#define SETTING_ROW_GAP     10      /* 卡片之间的竖向间距(px) */

/* 测试用的开关条目 */
#define SETTING_ITEM_CNT    5

/**********************
 *      TYPEDEFS
 **********************/

typedef struct
{
    const char *name;               /* 卡片左侧描述文本 */
    bool        on;                 /* 控件初始状态 */
    card_ctrl_t ctrl;               /* 右侧控件样式: 开关/复选框 */
} setting_item_t;

/* 派生视图: base必须是第一个成员(C式继承) + LCD界面对象 */
typedef struct
{
    view_t base;                    /* Framework基类(必须放第一位) */

    lv_obj_t *screen;               /* 设置页屏幕 */
    lv_obj_t *status;               /* 底部状态栏: 显示最近一次开关变化 */
    lv_obj_t *cards[SETTING_ITEM_CNT];
} setting_page_ui_t;

/**********************
 *  STATIC PROTOTYPES
 **********************/
static void setting_page_create(view_t *self);
static void setting_page_destroy(view_t *self);
static void setting_page_on_start(view_t *self);
static void setting_page_on_resume(view_t *self);
static void setting_page_on_stop(view_t *self);
static void setting_page_on_click(view_t *self, const char *click_id, intptr_t user_data);

/**********************
 *   STATIC VARIABLES
 **********************/

static const setting_item_t s_items[SETTING_ITEM_CNT] =
{
    { "WiFi",      true,  CARD_CTRL_SWITCH   },
    { "Bluetooth", false, CARD_CTRL_SWITCH   },
    { "自动亮度",  true,  CARD_CTRL_CHECKBOX },
    { "夜间模式",  false, CARD_CTRL_CHECKBOX },
    { "声音",      true,  CARD_CTRL_SWITCH   },
};

static setting_page_ui_t s_ui =
{
    .base =
    {
        .id        = SETTING_PAGE_ID,
        .name      = "setting",
        .init      = setting_page_create,
        .deinit    = setting_page_destroy,
        .on_start  = setting_page_on_start,
        .on_resume = setting_page_on_resume,
        .on_stop   = setting_page_on_stop,
        .on_click  = setting_page_on_click,
    },
};

/**********************
 *   界面回调
 **********************/

/* 由基类指针还原派生视图 */
static inline setting_page_ui_t *setting_ui(view_t *self)
{
    return container_of(self, setting_page_ui_t, base);
}

/* 某张卡片的开关变化: 在底部状态栏显示 */
static void setting_card_changed(lv_obj_t *card, bool on, intptr_t user_data)
{
    uint32_t idx = (uint32_t)user_data;

    (void)card;

    if (s_ui.status != NULL && idx < SETTING_ITEM_CNT)
    {
        lv_label_set_text_fmt(s_ui.status, "%s: %s",
                              s_items[idx].name, on ? "ON" : "OFF");
    }
}

/**********************
 *   界面创建/销毁
 **********************/

/* 创建页面控件(幂等) */
static void setting_page_create(view_t *self)
{
    setting_page_ui_t *ui = setting_ui(self);
    lv_obj_t *title;
    lv_obj_t *col;
    uint32_t i;

    if (ui->screen != NULL)
    {
        return;
    }

    ui->screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(ui->screen, lv_color_black(), LV_PART_MAIN);

    /* 标题 */
    title = lv_label_create(ui->screen);
    lv_label_set_text(title, "SETTINGS");
    lv_obj_set_style_text_color(title, lv_color_white(), LV_PART_MAIN);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 12);

    /* 卡片列: 竖向flex, 卡片之间留间距 */
    col = lv_obj_create(ui->screen);
    lv_obj_set_width(col, lv_pct(90));
    lv_obj_set_height(col, LV_SIZE_CONTENT);
    lv_obj_align(col, LV_ALIGN_TOP_MID, 0, SETTING_COL_TOP);
    lv_obj_set_style_bg_opa(col, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(col, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(col, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_row(col, SETTING_ROW_GAP, LV_PART_MAIN);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_clear_flag(col, LV_OBJ_FLAG_SCROLLABLE);

    /* 每张卡片: 左侧描述 + 右侧开关, 注册变化回调 */
    for (i = 0; i < SETTING_ITEM_CNT; i++)
    {
        lv_obj_t *card = card_create(col, s_items[i].name, s_items[i].on, s_items[i].ctrl);
        card_set_changed_cb(card, setting_card_changed, (intptr_t)i);
        ui->cards[i] = card;
    }

    /* 底部状态栏 */
    ui->status = lv_label_create(ui->screen);
    lv_obj_set_style_text_color(ui->status, lv_color_hex(0x33FF33), LV_PART_MAIN);
    lv_obj_align(ui->status, LV_ALIGN_BOTTOM_MID, 0, -14);
    lv_label_set_text(ui->status, "tap a switch to test");

    /* 左右边缘滑动返回 */
    view_edge_back_attach(ui->screen, "back");
}

/* 销毁页面控件 */
static void setting_page_destroy(view_t *self)
{
    setting_page_ui_t *ui = setting_ui(self);

    if (ui->screen == NULL)
    {
        return;
    }

    lv_obj_del(ui->screen);
    ui->screen = NULL;
    ui->status = NULL;
    memset(ui->cards, 0, sizeof(ui->cards));
}

/**********************
 *   页面生命周期
 **********************/

/* 首次进入 */
static void setting_page_on_start(view_t *self)
{
    setting_page_ui_t *ui = setting_ui(self);

    setting_page_create(self);
    lv_scr_load(ui->screen);
    lv_obj_invalidate(ui->screen);
}

/* 从挂起恢复 */
static void setting_page_on_resume(view_t *self)
{
    setting_page_ui_t *ui = setting_ui(self);

    if (ui->screen != NULL)
    {
        lv_scr_load(ui->screen);
        lv_obj_invalidate(ui->screen);
    }
}

/* 停止页面: 销毁控件 */
static void setting_page_on_stop(view_t *self)
{
    setting_page_destroy(self);
}

/* 点击分发: 返回主界面 */
static void setting_page_on_click(view_t *self, const char *click_id, intptr_t user_data)
{
    (void)self;
    (void)user_data;

    if (click_id != NULL && strcmp(click_id, "back") == 0)
    {
        manager_gopage(USER_HOME_PAGE_ID);
    }
}

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

void setting_page_init(void)
{
    page_manager_init();
    page_register(&s_ui.base);
}
