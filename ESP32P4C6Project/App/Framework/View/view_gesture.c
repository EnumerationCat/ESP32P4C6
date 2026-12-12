/**
 * @file view_gesture.c
 * @brief 全局手势装配/路由实现
 */

#include "view_gesture.h"
#include "view_bind.h"
#include "view_swipe_horizontal.h"
#include "view_swipe_vertical.h"
#include "view_edge_back.h"
#include "page_manager.h"
#include "lvgl.h"

/**********************
 *   GLOBAL FUNCTIONS
 **********************/
void view_gesture_apply(view_t *view, bool fresh)
{
    lv_obj_t *scr;

    if (view == NULL)
    {
        return;
    }

    if (!fresh)
    {
        return;                     /* 挂起恢复: 输入绑定与热区随屏幕保留, 无需重装 */
    }

    scr = lv_scr_act();
    if (scr == NULL)
    {
        return;
    }

    /* 先绑定全局拖拽输入(会递归给孩子打开 EVENT_BUBBLE), 再创建边缘热区:
     * 这样热区不冒泡到屏幕, 边缘返回与全局下拉/换页互不干扰 */
    view_bind_drag(scr, "page", 0);

    if (view->back_click_id != NULL)
    {
        view_edge_back_attach(scr, view->back_click_id);
    }
}

void view_gesture_dispatch(view_drag_phase_t phase, int32_t dx, int32_t dy, bool allow_pull)
{
    view_t *cur = page_current();

    if (cur == NULL)
    {
        return;
    }

    /* 横向换页: 只有配置了邻页的页面(carousel_setup)才会接合, 其它页内部忽略 */
    view_swipe_horizontal_on_drag(cur, phase, dx, dy);

    /* 竖向: 下拉打开负一屏 / 负一屏上滑关闭(页面屏幕跟手拖拽) */
    view_swipe_vertical_on_drag(phase, dx, dy, allow_pull);
}
