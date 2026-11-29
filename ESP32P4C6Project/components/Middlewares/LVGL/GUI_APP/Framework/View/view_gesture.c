/**
 * @file view_gesture.c
 * @brief 全局手势装配/路由实现
 */

#include "view_gesture.h"
#include "view_bind.h"
#include "view_carousel.h"
#include "view_edge_back.h"
#include "view_neg_panel.h"
#include "page_manager.h"
#include "lvgl.h"

void view_gesture_apply(view_t *view, bool fresh)
{
    lv_obj_t *scr;

    if (view == NULL)
    {
        return;
    }

    /* 任何切页都收起可能残留的负一屏遮罩 */
    view_neg_panel_reset();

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

    view_neg_panel_init();
}

void view_gesture_dispatch(view_drag_phase_t phase, int32_t dx, int32_t dy, bool allow_pull)
{
    view_t *cur = page_current();

    if (cur == NULL)
    {
        return;
    }

    /* 横向换页: 只有配置了邻页的页面(carousel_setup)才会接合, 其它页内部忽略 */
    view_carousel_on_drag(cur, phase, dx, dy);

    /* 负一屏下拉: 仅当命中区域允许(列表未到顶)时才交给负一屏, 避免抢滚动 */
    if (allow_pull)
    {
        view_neg_panel_on_drag(cur, phase, dx, dy);
    }
}
