/**
 * @file view_swipe_horizontal.h
 * @brief 拖拽换页(View层): 手指左右拖动, 当前页与相邻页一起跟手平移, 松手吸附
 *
 * 本模块只负责"屏幕平移 + 吸附"的数学, 输入事件由框架的 on_drag 统一送来:
 *  - 页面用 view_bind_drag(screen, "page", 0) 绑定拖拽;
 *  - 页面在 on_drag 里把 "page" 转发给 view_swipe_horizontal_on_drag(self, phase, dx, dy);
 *  - 拖动时利用 lv_disp.prev_scr 把相邻页垫在当前页下面, 两屏随手指同步 set_x;
 *  - 松手后用一个 lv_anim 把两屏吸附到某一侧, 需要切页时再 manager_gopage() 提交。
 *
 * 每个参与拖拽的页面需要在建好屏幕后调用 view_swipe_horizontal_setup() 声明自己的左右邻页,
 * 并在进页时 view_swipe_horizontal_prewarm() 邻页(离屏建好, 第一次拖动不卡)。
 */

#ifndef VIEW_SWIPE_HORIZONTAL_H
#define VIEW_SWIPE_HORIZONTAL_H

#include <stdint.h>
#include <stdbool.h>

#include "view.h"

#ifdef __cplusplus
extern "C" {
#endif

/* LVGL控件前置声明, 避免头文件依赖LVGL */
struct _lv_obj_t;

/**
 * @brief       声明某个页面参与拖拽换页
 * @note        只能在LVGL任务中调用; 需在页面屏幕创建后调用
 * @param       screen : 本页屏幕对象(lv_obj_create(NULL) 创建的那个)
 * @param       self_id: 本页ID
 * @param       next_id: 手指左滑(内容左移)后进入的页ID, 无则传0
 * @param       prev_id: 手指右滑(内容右移)后进入的页ID, 无则传0
 * @retval      无
 */
void view_swipe_horizontal_setup(struct _lv_obj_t *screen, uint16_t self_id,
                         uint16_t next_id, uint16_t prev_id);

/**
 * @brief       页面销毁时清除登记(把表项屏幕指针置空)
 * @param       self_id: 本页ID
 * @retval      无
 */
void view_swipe_horizontal_clear(uint16_t self_id);

/**
 * @brief       确保某页屏幕已经离屏创建(不 load), 供拖动时预取
 * @note        若该页尚未创建, 会调用其 init 回调仅建控件; 已存在则无操作
 * @param       id: 页面ID
 * @retval      无
 */
void view_swipe_horizontal_prewarm(uint16_t id);

/**
 * @brief       驱动一次拖拽(由页面的 on_drag 转发而来)
 * @note        只能在LVGL任务中调用; self 必须是已 setup 的页面
 * @param       self : 当前页面(基类指针)
 * @param       phase: 拖拽阶段(BEGIN/MOVE/END)
 * @param       dx/dy: 相对按下点的位移(像素)
 * @retval      无
 */
void view_swipe_horizontal_on_drag(view_t *self, view_drag_phase_t phase,
                           int32_t dx, int32_t dy);

/**
 * @brief       吸附动画是否进行中
 * @note        供 view_bind 在动画期间丢弃点击
 * @retval      true=正在吸附, false=空闲
 */
bool view_swipe_horizontal_is_animating(void);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* VIEW_SWIPE_HORIZONTAL_H */
