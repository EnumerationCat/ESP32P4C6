/**
 * @file card.c
 * @brief Card UI组件实现: 圆角卡片 + 左侧文本 + 右侧开关/复选框
 *
 * 卡片内子对象按创建顺序固定:
 *   index 0 -> 描述文本(lv_label)
 *   index 1 -> 右侧控件(lv_switch 或 lv_checkbox, 由创建时的 card_ctrl_t 决定)
 * 因此通过 lv_obj_get_child(card, 0/1) 即可取回, 无需额外保存指针。
 *
 * 每个卡片的回调上下文(card_ctx_t)动态分配, 指针存在卡片对象的 user_data 里,
 * 同时作为右侧控件 VALUE_CHANGED 事件与卡片 DELETE 事件的事件参数; 卡片销毁时释放。
 */

#include "card.h"
#include "lvgl.h"

/*********************
 *      DEFINES
 *********************/
#define CARD_HEIGHT         56      /* 卡片高度(px) */
#define CARD_RADIUS         10      /* 圆角半径(px) */
#define CARD_BG_COLOR       0xFFFFFF    /* 卡片白色背景 */
#define CARD_LINE_COLOR     0xE0E0E0    /* 底部分隔线颜色(浅灰) */
#define CARD_PAD_H          14      /* 左右内边距(px) */

#define CARD_CHILD_LABEL    0       /* 子对象索引: 描述文本 */
#define CARD_CHILD_CTRL     1       /* 子对象索引: 右侧控件(开关/复选框) */

/**********************
 *      TYPEDEFS
 **********************/

/* 每张卡片的回调上下文 */
typedef struct
{
    card_changed_cb_t cb;           /* 状态变化回调(可为NULL) */
    intptr_t user_data;             /* 回调附加参数 */
} card_ctx_t;

/**********************
 *   STATIC FUNCTIONS
 **********************/

static inline lv_obj_t *card_label_of(lv_obj_t *card)
{
    return lv_obj_get_child(card, CARD_CHILD_LABEL);
}

static inline lv_obj_t *card_ctrl_of(lv_obj_t *card)
{
    return lv_obj_get_child(card, CARD_CHILD_CTRL);
}

/* 开关状态变化: 取出上下文并回调 */
static void card_value_changed_cb(lv_event_t *e)
{
    card_ctx_t *ctx = (card_ctx_t *)lv_event_get_user_data(e);
    lv_obj_t *ctl  = lv_event_get_current_target(e);
    lv_obj_t *card = lv_obj_get_parent(ctl);
    bool on = lv_obj_has_state(ctl, LV_STATE_CHECKED);

    if (ctx != NULL && ctx->cb != NULL)
    {
        ctx->cb(card, on, ctx->user_data);
    }
}

/* 卡片销毁: 释放回调上下文 */
static void card_delete_cb(lv_event_t *e)
{
    card_ctx_t *ctx = (card_ctx_t *)lv_event_get_user_data(e);

    if (ctx != NULL)
    {
        lv_mem_free(ctx);
    }
}

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

lv_obj_t *card_create(lv_obj_t *parent, const char *text, bool initial_on, card_ctrl_t ctrl)
{
    lv_obj_t *card;
    lv_obj_t *label;
    lv_obj_t *ctl;
    card_ctx_t *ctx;

    if (parent == NULL)
    {
        return NULL;
    }

    /* 卡片容器: 横向flex, 文本在左、控件在右 */
    card = lv_obj_create(parent);
    lv_obj_set_width(card, lv_pct(100));
    lv_obj_set_height(card, CARD_HEIGHT);
    lv_obj_set_style_radius(card, CARD_RADIUS, LV_PART_MAIN);
    /* 底部分隔线: 仅下边框1px浅灰 */
    lv_obj_set_style_border_width(card, 1, LV_PART_MAIN);
    lv_obj_set_style_border_side(card, LV_BORDER_SIDE_BOTTOM, LV_PART_MAIN);
    lv_obj_set_style_border_color(card, lv_color_hex(CARD_LINE_COLOR), LV_PART_MAIN);
    lv_obj_set_style_bg_color(card, lv_color_hex(CARD_BG_COLOR), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_pad_left(card, CARD_PAD_H, LV_PART_MAIN);
    lv_obj_set_style_pad_right(card, CARD_PAD_H, LV_PART_MAIN);
    lv_obj_set_style_pad_top(card, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_bottom(card, 0, LV_PART_MAIN);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_SPACE_BETWEEN,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    /* 左: 描述文本(占据剩余宽度, 把开关推到右侧) */
    label = lv_label_create(card);
    lv_label_set_text(label, text != NULL ? text : "");
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_color(label, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_flex_grow(label, 1);

    /* 右: 控件(按枚举选开关或复选框) */
    if (ctrl == CARD_CTRL_CHECKBOX)
    {
        ctl = lv_checkbox_create(card);
        lv_checkbox_set_text(ctl, "");      /* 清掉默认"Check box", 否则变宽并挤掉左侧文本 */
    }
    else
    {
        ctl = lv_switch_create(card);
    }
    if (initial_on)
    {
        lv_obj_add_state(ctl, LV_STATE_CHECKED);
    }

    /* 回调上下文(分配失败则退化为无回调, 不影响卡片显示) */
    ctx = (card_ctx_t *)lv_mem_alloc(sizeof(card_ctx_t));
    if (ctx != NULL)
    {
        ctx->cb        = NULL;
        ctx->user_data = 0;

        lv_obj_set_user_data(card, ctx);
        lv_obj_add_event_cb(ctl,  card_value_changed_cb, LV_EVENT_VALUE_CHANGED, ctx);
        lv_obj_add_event_cb(card, card_delete_cb,        LV_EVENT_DELETE,        ctx);
    }

    return card;
}

void card_set_text(lv_obj_t *card, const char *text)
{
    if (card == NULL)
    {
        return;
    }

    lv_label_set_text(card_label_of(card), text != NULL ? text : "");
}

bool card_get_state(lv_obj_t *card)
{
    if (card == NULL)
    {
        return false;
    }

    return lv_obj_has_state(card_ctrl_of(card), LV_STATE_CHECKED);
}

void card_set_state(lv_obj_t *card, bool on)
{
    lv_obj_t *ctl;

    if (card == NULL)
    {
        return;
    }

    ctl = card_ctrl_of(card);

    if (on)
    {
        lv_obj_add_state(ctl, LV_STATE_CHECKED);
    }
    else
    {
        lv_obj_clear_state(ctl, LV_STATE_CHECKED);
    }
}

void card_set_changed_cb(lv_obj_t *card, card_changed_cb_t cb, intptr_t user_data)
{
    card_ctx_t *ctx;

    if (card == NULL)
    {
        return;
    }

    ctx = (card_ctx_t *)lv_obj_get_user_data(card);
    if (ctx == NULL)
    {
        return;
    }

    ctx->cb        = cb;
    ctx->user_data = user_data;
}
