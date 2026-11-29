/**
 * @file view_bind.h
 * @brief 控件点击/拖拽绑定(View层): 把 LVGL 输入事件转成框架的 manager_click / manager_drag
 *
 * 点击链路: 控件 LV_EVENT_CLICKED -> view_bind 的适配回调 -> manager_click()
 *           -> 当前页 on_click(self, click_id, user_data)
 * 拖拽链路: 控件 PRESSED/PRESSING/RELEASED -> view_bind 适配 -> manager_drag()
 *           -> 当前页 on_drag(self, drag_id, BEGIN/MOVE/END, dx, dy, user_data)
 *
 * 与 on_event 的分工:
 *  - on_click : 用户输入(按钮/列表行), 在LVGL任务中同步派发;
 *  - on_drag  : 用户拖拽(连续三阶段), 在LVGL任务中同步派发;
 *  - on_event : 异步事件(Service/后端经 app_event 投递)。
 */

#ifndef VIEW_BIND_H
#define VIEW_BIND_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* LVGL控件(定义见 lvgl.h); 这里只前置声明, 避免头文件依赖LVGL */
struct _lv_obj_t;

/**
 * @brief       给控件绑定点击ID(覆盖已有的 user_data)
 * @note        只能在LVGL任务中调用; user_data 存在控件的 user_data 里,
 *              若控件本身需要 user_data 请改用其它方式传参
 * @param       obj      : 控件(通常是 lv_btn)
 * @param       click_id : 点击ID(必须是长生命周期字符串, 建议字面量)
 * @param       user_data: 附加参数(如列表行号), 无则传0
 * @retval      无
 */
void view_bind_click(struct _lv_obj_t *obj, const char *click_id, intptr_t user_data);

/**
 * @brief       给控件绑定拖拽ID(覆盖已有的 user_data)
 * @note        只能在LVGL任务中调用; 必须在子控件都创建完成后调用(会递归给后代
 *              打开事件冒泡); 拖拽越过启动阈值才产生 BEGIN/MOVE/END, 单纯点按
 *              不会产生拖拽事件; 拖拽后随之而来的 CLICKED 会被自动吞掉
 * @param       obj      : 控件(通常是页面屏幕 screen)
 * @param       drag_id  : 拖拽ID(必须是长生命周期字符串, 建议字面量)
 * @param       user_data: 附加参数, 无则传0
 * @retval      无
 */
void view_bind_drag(struct _lv_obj_t *obj, const char *drag_id, intptr_t user_data);

#ifdef __cplusplus
}
#endif

#endif /* VIEW_BIND_H */
