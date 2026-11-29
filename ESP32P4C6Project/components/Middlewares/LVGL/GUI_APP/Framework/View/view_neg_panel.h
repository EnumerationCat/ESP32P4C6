/**
 * @file view_neg_panel.h
 * @brief 负一屏遮罩面板(View层): 从屏幕顶部下滑、覆盖当前页(主界面保持不动)
 *
 * 采用顶层遮罩: 面板挂在 lv_layer_top()(在所有屏幕之上), 平时停靠在屏幕上方
 * (y=-H)不可见; 手指在主界面下拉时面板跟手滑下盖住主界面, 松手吸附全开或收回;
 * 打开后再上滑可收回。主界面本身不平移。
 *
 * 打开链路: 主界面 on_drag 把 "page" 转给 view_neg_panel_on_drag();
 * 关闭链路: 面板自身监听 PRESSED/PRESSING/RELEASED(打开时它在上层接收触摸)。
 */

#ifndef VIEW_NEG_PANEL_H
#define VIEW_NEG_PANEL_H

#include <stdint.h>
#include <stdbool.h>

#include "view.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief       确保负一屏面板已创建(幂等)
 * @note        只能在LVGL任务中调用; 内部按需调用(首次下拉时自动创建)
 * @param       无
 * @retval      无
 */
void view_neg_panel_init(void);

/**
 * @brief       驱动"打开"下拉(由主界面的 on_drag 转发而来)
 * @note        只处理竖向向下的拖拽, 其它交给横向 carousel
 * @param       self : 当前页面(基类指针)
 * @param       phase: 拖拽阶段
 * @param       dx/dy: 相对按下点的位移(像素)
 * @retval      无
 */
void view_neg_panel_on_drag(view_t *self, view_drag_phase_t phase,
                            int32_t dx, int32_t dy);

/**
 * @brief       面板当前是否完全展开
 * @retval      true=已展开(覆盖主界面), false=收起
 */
bool view_neg_panel_is_open(void);

/**
 * @brief       强制收起面板(立即, 无动画)
 * @note        主界面销毁/切走时调用, 避免残留的遮罩盖住其它页面
 * @param       无
 * @retval      无
 */
void view_neg_panel_reset(void);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* VIEW_NEG_PANEL_H */
