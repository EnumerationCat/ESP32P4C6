/**
 * @file view_swipe_vertical.c
 * @brief 负一屏抽屉实现: 页面屏幕跟手拖拽 + 吸附/回弹 + gopage 提交
 *
 * 渲染: 切到负一屏页后, 把旧页挂到 display->prev_scr, 负一屏屏幕 y 从 -H 开始随手指
 *       移动, 覆盖旧页; 松手用短动画吸附到打开(0)或弹回(-H), 完成后再 gopage 提交。
 */

#include "view_swipe_vertical.h"
#include "page_manager.h"
#include "negative_page.h"
#include "view_swipe_horizontal.h"
#include "view_animation.h"
#include "lvgl.h"

/**********************
 *      DEFINES
 **********************/
#define ND_SNAP_TIME_MS   200       /* 吸附/回弹动画时长 */
#define ND_SNAP_RATIO     30        /* 打开/关闭超过屏高 30% 即提交 */
#define ND_FLICK          500       /* 快速甩动判定速度(px/s) */

/**********************
 *   STATIC VARIABLES
 **********************/
typedef struct
{
    lv_obj_t *neg;          /* 负一屏屏幕(打开时为当前前台) */
    lv_obj_t *under;        /* 底下那屏(垫在 prev_scr) */
    uint16_t  under_id;     /* 底下那页ID(关闭时 gopage 回去) */
    bool      open;         /* 负一屏已完全打开 */
    bool      engaged;      /* 本次拖拽已判定为开/关跟手 */
    bool      animating;    /* 吸附/回弹动画进行中 */
    int       mode;         /* 0 无, 1 下拉打开跟手, 2 上滑关闭跟手 */
    int32_t   prev_y;       /* 上一帧 y(估计速度用) */
    uint32_t  prev_tick;    /* 上一帧时间 */
    int32_t   vy;           /* 竖向速度(px/s, 向下为正) */
} nd_t;

static nd_t s_nd;

typedef struct
{
    int32_t from;
    int32_t to;
    bool    close_after;    /* 动画结束后是否回到上一层 */
} nd_anim_t;

static nd_anim_t s_anim;

/**********************
 *   STATIC FUNCTIONS
 **********************/
static inline int32_t iabs32(int32_t v)
{
    return (v < 0) ? -v : v;
}

static int32_t nd_clamp(int32_t v, int32_t lo, int32_t hi)
{
    if (v < lo)
    {
        return lo;
    }
    if (v > hi)
    {
        return hi;
    }
    return v;
}

static int32_t nd_h(void)
{
    return (int32_t)lv_disp_get_ver_res(NULL);
}

/* 把当前负一屏屏幕移到 y 并标脏 */
static void nd_set_y(int32_t y)
{
    lv_obj_t *scr = (s_nd.neg != NULL) ? s_nd.neg : lv_scr_act();

    if (scr == NULL)
    {
        return;
    }

    lv_obj_set_y(scr, y);
    lv_obj_invalidate(scr);
}

/* 跟手: 更新 y 并估算竖向速度 */
static void nd_follow(int32_t y)
{
    uint32_t now = lv_tick_get();
    int32_t  dt  = (int32_t)(now - s_nd.prev_tick);

    if (dt > 0)
    {
        s_nd.vy = (y - s_nd.prev_y) * 1000 / dt;
    }

    s_nd.prev_y    = y;
    s_nd.prev_tick = now;
    nd_set_y(y);
}

/* 关闭提交: 回到上一层(manager_gopage 保留负一屏页面屏幕) */
static void nd_finish_close(uint16_t under_id)
{
    lv_disp_t *d;

    if (under_id != 0 && manager_gopage(under_id))
    {
        /* on_resume 里 lv_scr_load 会把负一屏(已滑出)设为 prev_scr, 清掉避免残留 */
        d = lv_obj_get_disp(lv_scr_act());
        if (d != NULL)
        {
            d->prev_scr = NULL;
        }
        lv_obj_invalidate(lv_scr_act());
        return;
    }

    page_back();                /* 兜底: 没有记录上一层时按栈返回 */
}

/* 吸附/回弹动画: 作用在负一屏屏幕 y 上 */
static void nd_anim_exec(void *obj, int32_t v)
{
    lv_obj_t *scr = (lv_obj_t *)obj;

    lv_obj_set_y(scr, v);
    lv_obj_invalidate(scr);
}

static void nd_anim_ready(lv_anim_t *a)
{
    lv_obj_t *scr = (lv_obj_t *)a->var;
    lv_disp_t *d  = lv_obj_get_disp(scr);
    bool      close_after = s_anim.close_after;

    lv_obj_set_y(scr, s_anim.to);
    if (d != NULL)
    {
        d->prev_scr = NULL;
    }

    s_nd.animating = false;
    s_nd.mode      = 0;
    s_nd.engaged   = false;

    if (close_after)
    {
        uint16_t under_id = s_nd.under_id;

        s_nd.neg       = NULL;
        s_nd.under     = NULL;
        s_nd.under_id  = 0;
        s_nd.open      = false;

        nd_finish_close(under_id);
        return;
    }

    /* 打开完成: 负一屏页面常驻前台, 释放 prev_scr */
    s_nd.neg  = scr;
    s_nd.open = true;
    lv_obj_invalidate(scr);
}

static void nd_start_anim(int32_t from, int32_t to, bool close_after)
{
    lv_anim_t a;

    s_anim.from        = from;
    s_anim.to          = to;
    s_anim.close_after = close_after;

    s_nd.animating = true;

    lv_anim_del(s_nd.neg, NULL);
    lv_anim_init(&a);
    lv_anim_set_var(&a, s_nd.neg);
    lv_anim_set_exec_cb(&a, nd_anim_exec);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_time(&a, ND_SNAP_TIME_MS);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
    lv_anim_set_ready_cb(&a, nd_anim_ready);
    lv_anim_start(&a);
}

/* 下拉打开跟手: 切到负一屏页, 屏幕放在顶部之外, 旧屏垫底 */
static void nd_engage_open(int32_t dy)
{
    view_t    *cur = page_current();
    lv_disp_t *d;
    int32_t    h;

    if (cur == NULL)
    {
        return;
    }

    s_nd.under    = lv_scr_act();
    s_nd.under_id = cur->id;

    if (!manager_gopage(NEGATIVE_PAGE_ID))
    {
        s_nd.under    = NULL;
        s_nd.under_id = 0;
        return;
    }

    s_nd.neg = lv_scr_act();
    if (s_nd.neg == NULL || s_nd.neg == s_nd.under)
    {
        s_nd.under    = NULL;
        s_nd.under_id = 0;
        return;
    }

    d = lv_obj_get_disp(s_nd.neg);
    h = lv_disp_get_ver_res(d);

    d->prev_scr = s_nd.under;           /* 旧屏垫底 */
    lv_obj_invalidate(s_nd.under);

    s_nd.mode    = 1;
    s_nd.engaged = true;
    s_nd.open    = false;

    s_nd.prev_y    = -h;
    s_nd.prev_tick = lv_tick_get();
    s_nd.vy        = 0;

    nd_follow(nd_clamp(-h + dy, -h, 0));
}

/* 上滑关闭跟手: 负一屏页已在前台, 露出底下旧屏 */
static void nd_engage_close(int32_t dy)
{
    lv_disp_t *d;

    s_nd.neg = lv_scr_act();
    if (s_nd.neg == NULL)
    {
        return;
    }

    if (s_nd.under != NULL)
    {
        d = lv_obj_get_disp(s_nd.neg);
        if (d != NULL)
        {
            d->prev_scr = s_nd.under;
        }
        lv_obj_invalidate(s_nd.under);
    }

    s_nd.mode    = 2;
    s_nd.engaged = true;

    s_nd.prev_y    = 0;
    s_nd.prev_tick = lv_tick_get();
    s_nd.vy        = 0;

    nd_follow(nd_clamp(dy, -nd_h(), 0));
}

/* 松手判定: 按露出比例与甩动速度决定吸附方向 */
static void nd_snap(void)
{
    int32_t h = nd_h();

    if (!s_nd.engaged || s_nd.animating || s_nd.neg == NULL)
    {
        return;
    }

    if (s_nd.mode == 1)
    {
        int32_t y     = s_nd.prev_y;        /* clamp(-h..0) */
        int32_t shown = y + h;              /* 露出量 0..h */
        bool    commit;

        if (s_nd.vy < -ND_FLICK)
        {
            commit = false;                 /* 快速甩回 */
        }
        else if (s_nd.vy > ND_FLICK)
        {
            commit = true;                  /* 快速甩开 */
        }
        else
        {
            commit = (shown > h * ND_SNAP_RATIO / 100);
        }

        nd_start_anim(y, commit ? 0 : -h, !commit);
    }
    else if (s_nd.mode == 2)
    {
        int32_t y    = s_nd.prev_y;         /* clamp(-h..0) */
        int32_t gone = -y;                  /* 已上移量 0..h */
        bool    commit;

        if (s_nd.vy < -ND_FLICK)
        {
            commit = true;                  /* 快速上甩关闭 */
        }
        else if (s_nd.vy > ND_FLICK)
        {
            commit = false;                 /* 快速下甩取消 */
        }
        else
        {
            commit = (gone > h * ND_SNAP_RATIO / 100);
        }

        nd_start_anim(y, commit ? -h : 0, commit);
    }
    else
    {
        s_nd.engaged = false;
    }
}

/**********************
 *   GLOBAL FUNCTIONS
 **********************/
void view_swipe_vertical_on_drag(view_drag_phase_t phase, int32_t dx, int32_t dy, bool allow_pull)
{
    if (s_nd.animating || view_animation_is_sliding() || view_swipe_horizontal_is_animating())
    {
        if (phase == VIEW_DRAG_END)
        {
            s_nd.engaged = false;
        }
        return;
    }

    /* 当前页已不是负一屏时清除可能残留的打开状态(防止后续其它导航打乱) */
    if (s_nd.open)
    {
        view_t *cur = page_current();

        if (cur == NULL || cur->id != NEGATIVE_PAGE_ID)
        {
            s_nd.open     = false;
            s_nd.neg      = NULL;
            s_nd.under    = NULL;
            s_nd.under_id = 0;
        }
    }

    switch (phase)
    {
    case VIEW_DRAG_BEGIN:
        if (s_nd.engaged)
        {
            break;
        }

        if (s_nd.open)
        {
            /* 负一屏打开中: 上滑关闭 */
            if (dy < 0 && iabs32(dy) > iabs32(dx))
            {
                nd_engage_close(dy);
            }
        }
        else
        {
            /* 普通页: 下拉打开(命中滚动容器未到顶才允许) */
            if (allow_pull && dy > 0 && dy > iabs32(dx))
            {
                nd_engage_open(dy);
            }
        }
        break;

    case VIEW_DRAG_MOVE:
        if (!s_nd.engaged)
        {
            break;
        }
        {
            int32_t h = nd_h();

            if (s_nd.mode == 1)
            {
                nd_follow(nd_clamp(-h + dy, -h, 0));
            }
            else if (s_nd.mode == 2)
            {
                nd_follow(nd_clamp(dy, -h, 0));
            }
        }
        break;

    case VIEW_DRAG_END:
        if (!s_nd.engaged)
        {
            break;
        }
        {
            int32_t h = nd_h();

            if (s_nd.mode == 1)
            {
                nd_follow(nd_clamp(-h + dy, -h, 0));
            }
            else if (s_nd.mode == 2)
            {
                nd_follow(nd_clamp(dy, -h, 0));
            }
            nd_snap();
        }
        break;

    default:
        break;
    }
}

void view_swipe_vertical_request_close(void)
{
    int32_t h;

    if (s_nd.animating)
    {
        return;
    }

    if (!s_nd.open)
    {
        page_back();                    /* 不是跟手打开的负一屏: 按栈返回 */
        return;
    }

    if (s_nd.neg == NULL)
    {
        s_nd.neg = lv_scr_act();
    }
    if (s_nd.neg == NULL)
    {
        return;
    }

    if (s_nd.under != NULL)
    {
        lv_disp_t *d = lv_obj_get_disp(s_nd.neg);

        if (d != NULL)
        {
            d->prev_scr = s_nd.under;
        }
        lv_obj_invalidate(s_nd.under);
    }

    s_nd.mode = 2;
    h         = nd_h();

    nd_start_anim(lv_obj_get_y(s_nd.neg), -h, true);
}
