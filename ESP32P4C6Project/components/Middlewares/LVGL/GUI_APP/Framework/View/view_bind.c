/**
 * @file view_bind.c
 * @brief 控件绑定辅助实现: LVGL点击/拖拽 -> manager_click / manager_drag
 */

#include "view_bind.h"
#include "page_manager.h"
#include "view_swipe_horizontal.h"
#include "view_gesture.h"
#include "lvgl.h"

#include <string.h>

#define DRAG_START_PX   12      /* 单轴位移超过该像素才算一次拖拽 */

/* 本次按下的拖拽状态(同一时刻只有一次触摸, 模块级单例即可) */
typedef struct
{
    bool    begun;      /* 已越过启动阈值并派发过 BEGIN */
    bool    moved;      /* 自上次 PRESSED 以来发生过拖拽(用于吞点击) */
    bool    allow_pull; /* 本次手势是否允许负一屏下拉(命中的滚动容器未到顶才允许) */
    int32_t sx;         /* 按下点 */
    int32_t sy;
    int32_t dx;         /* 最近一次位移(PRESS_LOST 兜底用) */
    int32_t dy;
} view_drag_state_t;

static view_drag_state_t s_drag;

static inline int32_t iabs32(int32_t v)
{
    return (v < 0) ? -v : v;
}

/* 点击适配: click_id 放在事件 user_data, user_data 放在控件 user_data */
static void view_click_cb(lv_event_t *e)
{
    lv_obj_t *obj = lv_event_get_current_target(e);
    const char *click_id = (const char *)lv_event_get_user_data(e);
    intptr_t user_data = (intptr_t)lv_obj_get_user_data(obj);

    /* 拖拽换页松手后紧随而来的 CLICKED 需要丢弃; 吸附动画期间的点击也丢弃 */
    if (s_drag.moved || view_swipe_horizontal_is_animating())
    {
        return;
    }

    manager_click(click_id, user_data);
}

/* 取本次事件所属屏幕上的绑定参数(拖拽ID在事件user_data, 附加参数在控件user_data) */
static inline const char *drag_id_of(lv_event_t *e)
{
    return (const char *)lv_event_get_user_data(e);
}

static inline intptr_t drag_user_of(lv_event_t *e)
{
    return (intptr_t)lv_obj_get_user_data(lv_event_get_current_target(e));
}

/* 下拉是否允许负一屏接管: 从命中控件向上找可滚动容器, 只要有一个尚未到顶
 * (上方仍有内容被滚出)就说明用户想滚动列表, 不应抢成负一屏下拉 */
static bool drag_allows_pull(lv_event_t *e, const char *drag_id)
{
    lv_obj_t *obj;

    if (drag_id == NULL || strcmp(drag_id, "page") != 0)
    {
        return false;
    }

    obj = lv_event_get_target(e);
    while (obj != NULL)
    {
        if (lv_obj_has_flag(obj, LV_OBJ_FLAG_SCROLLABLE) &&
            lv_obj_get_scroll_top(obj) > 0)
        {
            return false;
        }
        obj = lv_obj_get_parent(obj);
    }

    return true;
}

/* "page" 拖拽同时分发给全局手势(横向换页 / 负一屏下拉) */
static void drag_dispatch(const char *drag_id, view_drag_phase_t phase,
                          int32_t dx, int32_t dy)
{
    if (drag_id != NULL && strcmp(drag_id, "page") == 0)
    {
        view_gesture_dispatch(phase, dx, dy, s_drag.allow_pull);
    }
}

static void view_drag_pressed_cb(lv_event_t *e)
{
    lv_indev_t *indev = lv_indev_get_act();
    lv_point_t p;
    const char *drag_id = drag_id_of(e);

    s_drag.begun      = false;
    s_drag.moved      = false;
    s_drag.allow_pull = drag_allows_pull(e, drag_id);
    s_drag.dx         = 0;
    s_drag.dy         = 0;

    if (indev != NULL)
    {
        lv_indev_get_point(indev, &p);
        s_drag.sx = p.x;
        s_drag.sy = p.y;
    }
}

static void view_drag_pressing_cb(lv_event_t *e)
{
    lv_indev_t *indev = lv_indev_get_act();
    lv_point_t p;
    int32_t dx;
    int32_t dy;
    const char *drag_id = drag_id_of(e);
    intptr_t user_data  = drag_user_of(e);

    if (indev == NULL)
    {
        return;
    }

    lv_indev_get_point(indev, &p);
    dx = p.x - s_drag.sx;
    dy = p.y - s_drag.sy;

    if (!s_drag.begun)
    {
        if (iabs32(dx) <= DRAG_START_PX && iabs32(dy) <= DRAG_START_PX)
        {
            return;                 /* 还没越过启动阈值: 仍视为点按 */
        }

        s_drag.begun = true;
        s_drag.moved = true;
        s_drag.dx    = dx;
        s_drag.dy    = dy;
        manager_drag(drag_id, VIEW_DRAG_BEGIN, dx, dy, user_data);
        drag_dispatch(drag_id, VIEW_DRAG_BEGIN, dx, dy);
    }

    s_drag.dx = dx;
    s_drag.dy = dy;
    manager_drag(drag_id, VIEW_DRAG_MOVE, dx, dy, user_data);
    drag_dispatch(drag_id, VIEW_DRAG_MOVE, dx, dy);
}

static void view_drag_released_cb(lv_event_t *e)
{
    lv_indev_t *indev = lv_indev_get_act();
    lv_point_t p;
    int32_t dx = s_drag.dx;
    int32_t dy = s_drag.dy;
    const char *drag_id = drag_id_of(e);
    intptr_t user_data  = drag_user_of(e);

    if (indev != NULL)
    {
        lv_indev_get_point(indev, &p);
        dx = p.x - s_drag.sx;
        dy = p.y - s_drag.sy;
    }

    /* 单纯点按没越过阈值: 不产生 END */
    if (!s_drag.begun)
    {
        return;
    }

    s_drag.dx    = dx;
    s_drag.dy    = dy;
    s_drag.begun = false;

    manager_drag(drag_id, VIEW_DRAG_END, dx, dy, user_data);
    drag_dispatch(drag_id, VIEW_DRAG_END, dx, dy);

    /* moved 标志保留到下一次 PRESSED, 用来吞掉紧随的 CLICKED */
}

/* 按下过程中被系统夺走(LVGL 发 PRESS_LOST): 用最近一次位移收尾, 避免卡在拖拽态 */
static void view_drag_press_lost_cb(lv_event_t *e)
{
    if (!s_drag.begun)
    {
        return;
    }

    s_drag.begun = false;
    manager_drag(drag_id_of(e), VIEW_DRAG_END,
                 s_drag.dx, s_drag.dy, drag_user_of(e));
    drag_dispatch(drag_id_of(e), VIEW_DRAG_END, s_drag.dx, s_drag.dy);
}

/* 递归给屏幕下所有后代加 EVENT_BUBBLE, 让子按钮上的 PRESSED/PRESSING/RELEASED
 * 都能冒泡到屏幕统一处理(点击本身仍由按钮自己的 CLICKED 回调负责) */
static void enable_bubble(lv_obj_t *obj)
{
    uint32_t i;
    uint32_t cnt = lv_obj_get_child_cnt(obj);

    for (i = 0; i < cnt; i++)
    {
        lv_obj_t *child = lv_obj_get_child(obj, i);

        lv_obj_add_flag(child, LV_OBJ_FLAG_EVENT_BUBBLE);
        enable_bubble(child);
    }
}

void view_bind_click(lv_obj_t *obj, const char *click_id, intptr_t user_data)
{
    if (obj == NULL || click_id == NULL)
    {
        return;
    }

    lv_obj_set_user_data(obj, (void *)user_data);
    lv_obj_add_event_cb(obj, view_click_cb, LV_EVENT_CLICKED, (void *)click_id);
}

void view_bind_drag(lv_obj_t *obj, const char *drag_id, intptr_t user_data)
{
    if (obj == NULL || drag_id == NULL)
    {
        return;
    }

    lv_obj_set_user_data(obj, (void *)user_data);

    /* 屏幕本身缺省没有 PRESS_LOCK, 拖动中会因重命中丢 RELEASED -> 手动加上 */
    lv_obj_add_flag(obj, LV_OBJ_FLAG_PRESS_LOCK);

    lv_obj_add_event_cb(obj, view_drag_pressed_cb,    LV_EVENT_PRESSED,    (void *)drag_id);
    lv_obj_add_event_cb(obj, view_drag_pressing_cb,   LV_EVENT_PRESSING,   (void *)drag_id);
    lv_obj_add_event_cb(obj, view_drag_released_cb,   LV_EVENT_RELEASED,   (void *)drag_id);
    lv_obj_add_event_cb(obj, view_drag_press_lost_cb, LV_EVENT_PRESS_LOST, (void *)drag_id);

    enable_bubble(obj);
}
