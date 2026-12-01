/**
 * @file view_swipe_vertical.h
 * @brief 负一屏抽屉(View层): 仍是 page_manager 管理的普通页面, 但用"页面屏幕跟手拖拽"打开/关闭
 *
 * 与早期遮罩版的手感一致:
 *  - 普通页下拉越过启动阈值后, 立即切到负一屏页(manager_gopage), 但把这个页面的屏幕
 *    先放在顶部之外(y=-H), 旧页挂到 display->prev_scr 垫在下面; 之后屏幕 y 随手指移动
 *    (y=clamp(-H+dy,-H,0)), 松手按"露出>30% / 快速甩动"决定吸附打开还是弹回;
 *  - 负一屏页打开时上滑: 当前屏幕 y 随手指上移(y=clamp(dy,-H,0)), 松手决定关闭或回弹;
 *  - 打开/关闭的提交通过 manager_gopage 完成, 因此返回语义与其它页面一致。
 *
 * 由 view_gesture_dispatch 统一路由, 页面不需要直接调用。
 */

#ifndef VIEW_SWIPE_VERTICAL_H
#define VIEW_SWIPE_VERTICAL_H

#include "view.h"

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief       处理一次全局"page"拖拽(下拉打开 / 上滑关闭负一屏)
 * @note        只能在LVGL任务中调用; 内部按阶段维护跟手与吸附状态
 * @param       phase    : 拖拽阶段(BEGIN/MOVE/END)
 * @param       dx/dy    : 相对按下点的位移(像素)
 * @param       allow_pull: 本次手势是否允许下拉打开(命中的滚动容器未到顶才允许)
 * @retval      无
 */
void view_swipe_vertical_on_drag(view_drag_phase_t phase, int32_t dx, int32_t dy, bool allow_pull);

/**
 * @brief       请求关闭负一屏(供边缘返回/点击返回复用)
 * @note        只能在LVGL任务中调用; 若当前是跟手打开的负一屏, 播放上滑关闭并回到上一层;
 *              否则兜底 page_back()。动画进行中会被忽略。
 * @param       无
 * @retval      无
 */
void view_swipe_vertical_request_close(void);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* VIEW_SWIPE_VERTICAL_H */
