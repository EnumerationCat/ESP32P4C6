/**
 * @file card.h
 * @brief Card UI组件: 一张卡片, 左侧描述文本, 右侧开关或复选框
 *
 * 自包含的UI组件(不依赖View框架): 组件内部管理文本标签与右侧控件(开关/复选框),
 * 通过回调把状态变化通知给使用方。状态变化时回调:
 *     cb(card, on, user_data)
 * 其中 on 为变化后的状态(true=开/选中)。
 *
 * 右侧控件样式在创建时用 card_ctrl_t 选择(开关 lv_switch / 复选框 lv_checkbox)。
 *
 * 只能在LVGL任务中创建/访问。
 */

#ifndef CARD_H
#define CARD_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* LVGL控件(定义见 lvgl.h); 前置声明避免头文件依赖LVGL */
struct _lv_obj_t;

/* 右侧控件样式 */
typedef enum
{
    CARD_CTRL_SWITCH = 0,       /* 开关(lv_switch) */
    CARD_CTRL_CHECKBOX,         /* 复选框(lv_checkbox) */
} card_ctrl_t;

/* 状态变化回调: card为卡片对象, on为变化后的状态, user_data为注册时的附加参数 */
typedef void (*card_changed_cb_t)(struct _lv_obj_t *card, bool on, intptr_t user_data);

/**
 * @brief       创建一张卡片
 * @note        只能在LVGL任务中调用
 * @param       parent    : 父对象(通常是列表容器)
 * @param       text      : 左侧描述文本
 * @param       initial_on: 初始状态(true=开/选中)
 * @param       ctrl      : 右侧控件样式(CARD_CTRL_SWITCH / CARD_CTRL_CHECKBOX)
 * @retval      卡片对象(容器); 失败返回NULL
 */
struct _lv_obj_t *card_create(struct _lv_obj_t *parent, const char *text, bool initial_on,
                              card_ctrl_t ctrl);

/**
 * @brief       设置左侧描述文本
 * @param       card: 卡片对象
 * @param       text: 新文本
 * @retval      无
 */
void card_set_text(struct _lv_obj_t *card, const char *text);

/**
 * @brief       读取开关状态
 * @param       card: 卡片对象
 * @retval      true=开, false=关或对象无效
 */
bool card_get_state(struct _lv_obj_t *card);

/**
 * @brief       设置开关状态(会触发已注册的变化回调)
 * @param       card: 卡片对象
 * @param       on  : true=开, false=关
 * @retval      无
 */
void card_set_state(struct _lv_obj_t *card, bool on);

/**
 * @brief       注册开关状态变化回调(覆盖旧回调)
 * @param       card     : 卡片对象
 * @param       cb       : 变化回调, 传NULL则取消
 * @param       user_data: 回调附加参数(按值)
 * @retval      无
 */
void card_set_changed_cb(struct _lv_obj_t *card, card_changed_cb_t cb, intptr_t user_data);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* CARD_H */
