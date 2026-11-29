/**
 * @file view_gesture.h
 * @brief 全局手势装配/路由(Framework): 跨页一致的边缘返回、负一屏下拉、横向换页
 *
 * 设计原则: 页面只"声明"能力(view_t.back_click_id 等), 由框架在切页时统一把
 * 全局手势装到当前活动屏幕, 并通过 view_gesture_dispatch() 把归一化拖拽分发给
 * 各手势模块。页面不再逐个调用 view_edge_back_attach/view_bind_drag。
 *
 * 装配时机: page_manager 在页面 on_start(新屏)/on_resume(恢复)后调用 apply()。
 */

#ifndef VIEW_GESTURE_H
#define VIEW_GESTURE_H

#include <stdint.h>
#include <stdbool.h>

#include "view.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief       把全局手势装配到当前活动屏幕(切页时由 page_manager 调用)
 * @note        只能在LVGL任务中调用; 任何切页都会顺带收起残留的负一屏遮罩
 * @param       view : 当前页面(其 back_click_id 决定是否装配边缘返回)
 * @param       fresh: true=页面屏幕是新建的(绑输入/建热区); false=从挂起恢复(沿用)
 * @retval      无
 */
void view_gesture_apply(view_t *view, bool fresh);

/**
 * @brief       把一次归一化拖拽分发给全局手势(carousel 换页 / 负一屏下拉)
 * @note        由 view_bind 在派发"page"拖拽时调用
 * @param       phase     : 拖拽阶段
 * @param       dx/dy     : 相对按下点的位移(像素)
 * @param       allow_pull: true=允许负一屏接管(列表未到顶时才为true)
 * @retval      无
 */
void view_gesture_dispatch(view_drag_phase_t phase, int32_t dx, int32_t dy, bool allow_pull);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* VIEW_GESTURE_H */
