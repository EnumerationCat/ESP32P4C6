/**
 * @file view_swipe_horizontal.c
 * @brief 拖拽换页实现: 利用 lv_disp.prev_scr 让相邻页与当前页一起跟手平移
 *
 * 原理:
 *  - 渲染器每帧先画 disp->prev_scr 再画 disp->act_scr(lv_refr.c), LVGL 自带的
 *    MOVE 转场也是用 lv_obj_set_x 移动这两块屏幕, 所以这里沿用同一套机制:
 *    拖动时 act_scr 仍是当前页, prev_scr 挂相邻页, 两屏同步 set_x;
 *  - 松手后用一个 lv_anim 把两屏吸附到某一侧, 需要切页时在动画结束时
 *    manager_gopage() 提交(on_start/on_resume 里的 lv_scr_load 会切换 act_scr);
 *  - lv_scr_load 只切 act_scr, 不会复位坐标/不碰 prev_scr, 所以提交后必须自己
 *    把两屏 set_pos(0,0) 并把 prev_scr 清空, 否则残留的 prev_scr 会在该页
 *    on_stop 删屏后变成悬垂指针。
 *
 * 输入来自框架 on_drag: 页面在 on_drag 里把 "page" 转发到 view_swipe_horizontal_on_drag,
 * 本模块据此完成"接合 -> 跟手 -> 吸附提交"全过程。
 */

#include "view_swipe_horizontal.h"
#include "page_manager.h"
#include "view.h"
#include "lvgl.h"

/**********************
 *      DEFINES
 **********************/
#define VC_MAX_PAGES        4       /* 最多几个页面参与拖拽 */
#define VC_DRAG_THRESHOLD   12      /* 横向拖动超过该像素才开始跟手 */
#define VC_SNAP_RATIO_NUM   28      /* 位移超过 宽*28/100 就提交切页 */
#define VC_SNAP_RATIO_DEN   100
#define VC_FLICK_SPEED      500     /* 轻扫速度阈值(px/s): 距离不够但够快也提交 */
#define VC_SNAP_TIME_MS     180     /* 吸附动画时长 */

/**********************
 *      TYPEDEFS
 **********************/
typedef struct
{
    uint16_t  id;
    uint16_t  next;                 /* 手指左滑(内容左移)后进入的页 */
    uint16_t  prev;                 /* 手指右滑(内容右移)后进入的页 */
    lv_obj_t *scr;                  /* 该页屏幕(离屏创建也算) */
} vc_page_t;

typedef struct
{
    lv_obj_t *act;
    lv_obj_t *nb;
    int32_t   act_from;
    int32_t   act_to;
    int32_t   nb_from;
    int32_t   nb_to;
    uint16_t  commit_id;            /* 0 表示回弹(不切页) */
} vc_anim_t;

/**********************
 *   STATIC VARIABLES
 **********************/
static vc_page_t s_pages[VC_MAX_PAGES];
static int       s_page_cnt = 0;

/* 单次拖拽的运行时状态(同一时刻只允许一次拖拽) */
typedef struct
{
    bool      engaged;              /* 是否已进入跟手状态 */
    bool      animating;            /* 吸附动画进行中 */

    lv_obj_t *act;                  /* 当前页屏幕(仍是 act_scr) */
    lv_obj_t *nb;                   /* 相邻页屏幕(作为 prev_scr) */
    uint16_t  nb_id;
    int32_t   nb_base;              /* 相邻页起始 x: 右邻=+W, 左邻=-W */

    int32_t   prev_dx;              /* 速度估计用 */
    uint32_t  prev_tick;
    int32_t   vx;                   /* px/s */

    vc_anim_t anim;
} vc_run_t;

static vc_run_t s_run;

/**********************
 *   STATIC PROTOTYPES
 **********************/
static void vc_anim_exec(void *var, int32_t v);
static void vc_anim_ready(lv_anim_t *a);

/**********************
 *   STATIC FUNCTIONS
 **********************/
static inline int32_t iabs(int32_t v)
{
    return (v < 0) ? -v : v;
}

static vc_page_t *vc_find(uint16_t id)
{
    int i;

    for (i = 0; i < s_page_cnt; i++)
    {
        if (s_pages[i].id == id)
        {
            return &s_pages[i];
        }
    }

    return NULL;
}

/* 确保某页屏幕已离屏创建并返回它; 未创建则调用其 init(只建控件, 不 load) */
static lv_obj_t *vc_ensure_screen(uint16_t id)
{
    vc_page_t *pg = vc_find(id);
    lv_obj_t *scr;
    view_t *v;

    if (pg != NULL && pg->scr != NULL)
    {
        return pg->scr;
    }

    v = page_find(id);
    if (v == NULL || v->init == NULL)
    {
        return NULL;
    }

    v->init(v);                     /* 只创建控件; 不会 lv_scr_load */

    pg = vc_find(id);               /* init 里会调用 view_swipe_horizontal_setup 注册屏幕 */
    scr = (pg != NULL) ? pg->scr : NULL;

    return scr;
}

/* 放弃当前拖拽并复位(异步切页等异常打断时使用) */
static void vc_abort(void)
{
    lv_disp_t *d = (s_run.act != NULL) ? lv_obj_get_disp(s_run.act) : NULL;

    if (d != NULL)
    {
        d->prev_scr = NULL;
    }

    if (s_run.act != NULL)
    {
        lv_obj_set_pos(s_run.act, 0, 0);
    }
    if (s_run.nb != NULL)
    {
        lv_obj_set_pos(s_run.nb, 0, 0);
    }

    if (s_run.act != NULL)
    {
        lv_obj_invalidate(s_run.act);
    }

    s_run.act      = NULL;
    s_run.nb       = NULL;
    s_run.nb_id    = 0;
    s_run.engaged  = false;
    s_run.animating = false;
}

/* BEGIN: 横向拖动越过阈值后接合, 把相邻页挂到 prev_scr 上 */
static void vc_begin(uint16_t self_id, int32_t dx, int32_t dy)
{
    vc_page_t *pg;
    uint16_t nb_id;
    lv_obj_t *act;
    lv_obj_t *nb;
    lv_disp_t *d;
    int32_t w;

    if (s_run.animating || s_run.engaged)
    {
        return;
    }

    if (iabs(dx) <= iabs(dy))
    {
        return;                     /* 以竖向动作为主, 不拦截 */
    }

    pg = vc_find(self_id);
    if (pg == NULL)
    {
        return;
    }

    nb_id = (dx < 0) ? pg->next : pg->prev;
    if (nb_id == 0)
    {
        return;                     /* 该方向没有邻页, 不接合 */
    }

    nb  = vc_ensure_screen(nb_id);
    act = lv_scr_act();
    if (act == NULL || nb == NULL || nb == act)
    {
        return;
    }

    d = lv_obj_get_disp(act);
    w = lv_disp_get_hor_res(d);

    s_run.act     = act;
    s_run.nb      = nb;
    s_run.nb_id   = nb_id;
    s_run.nb_base = (dx < 0) ? w : -w;
    s_run.engaged = true;

    d->prev_scr = s_run.nb;             /* 先挂 prev_scr, 再移动/失效 */

    s_run.prev_dx   = dx;
    s_run.prev_tick = lv_tick_get();
    s_run.vx        = 0;
}

/* MOVE: 两屏跟手平移 */
static void vc_move(int32_t dx)
{
    lv_disp_t *d;
    int32_t w;
    uint32_t now;
    uint32_t dt;

    if (!s_run.engaged)
    {
        return;
    }

    if (lv_scr_act() != s_run.act)
    {
        vc_abort();                 /* 被异步切页/弹窗打断, 放弃 */
        return;
    }

    d = lv_obj_get_disp(s_run.act);
    w = lv_disp_get_hor_res(d);

    if (dx > w)
    {
        dx = w;
    }
    if (dx < -w)
    {
        dx = -w;
    }

    /* 只朝相邻页方向拖动: 拖过原点就钳到 0, 避免露出另一侧空白 */
    if (s_run.nb_base > 0 && dx > 0)
    {
        dx = 0;
    }
    else if (s_run.nb_base < 0 && dx < 0)
    {
        dx = 0;
    }

    /* 速度估计(px/s), 供轻扫判提交 */
    now = lv_tick_get();
    dt  = now - s_run.prev_tick;
    if (dt >= 8)
    {
        s_run.vx = (int32_t)((dx - s_run.prev_dx) * 1000 / (int32_t)dt);
        s_run.prev_dx   = dx;
        s_run.prev_tick = now;
    }

    lv_obj_set_x(s_run.act, dx);
    lv_obj_set_x(s_run.nb, s_run.nb_base + dx);
    lv_obj_invalidate(s_run.act);
    lv_obj_invalidate(s_run.nb);
}

/* END: 按位移/速度决定提交或回弹, 启动吸附动画 */
static void vc_end(int32_t dx)
{
    lv_disp_t *d;
    int32_t w;
    bool commit = false;

    if (!s_run.engaged)
    {
        return;
    }

    if (lv_scr_act() != s_run.act)
    {
        vc_abort();
        return;
    }

    d = lv_obj_get_disp(s_run.act);
    w = lv_disp_get_hor_res(d);

    if (dx > w)
    {
        dx = w;
    }
    if (dx < -w)
    {
        dx = -w;
    }

    /* 与 move 一致: 只朝相邻页方向, 拖过原点钳到 0 */
    if (s_run.nb_base > 0 && dx > 0)
    {
        dx = 0;
    }
    else if (s_run.nb_base < 0 && dx < 0)
    {
        dx = 0;
    }

    if (iabs(dx) > w * VC_SNAP_RATIO_NUM / VC_SNAP_RATIO_DEN)
    {
        commit = true;
    }
    else if (iabs(dx) > VC_DRAG_THRESHOLD)
    {
        if (dx < 0 && s_run.vx < -VC_FLICK_SPEED)
        {
            commit = true;
        }
        else if (dx > 0 && s_run.vx > VC_FLICK_SPEED)
        {
            commit = true;
        }
    }

    /* 启动吸附动画 */
    s_run.anim.act       = s_run.act;
    s_run.anim.nb        = s_run.nb;
    s_run.anim.act_from  = dx;
    s_run.anim.nb_from   = s_run.nb_base + dx;
    s_run.anim.commit_id = commit ? s_run.nb_id : 0;

    if (commit)
    {
        s_run.anim.act_to = -s_run.nb_base; /* 当前页滑出 */
        s_run.anim.nb_to  = 0;          /* 相邻页滑入 */
    }
    else
    {
        s_run.anim.act_to = 0;          /* 回弹 */
        s_run.anim.nb_to  = s_run.nb_base;
    }

    s_run.animating = true;
    s_run.engaged   = false;

    {
        lv_anim_t a;

        lv_anim_init(&a);
        lv_anim_set_var(&a, &s_run.anim);
        lv_anim_set_exec_cb(&a, vc_anim_exec);
        lv_anim_set_values(&a, 0, 1000);
        lv_anim_set_time(&a, VC_SNAP_TIME_MS);
        lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
        lv_anim_set_ready_cb(&a, vc_anim_ready);
        lv_anim_start(&a);
    }
}

/**********************
 *   吸附动画
 **********************/
static void vc_anim_exec(void *var, int32_t v)
{
    vc_anim_t *c = (vc_anim_t *)var;

    if (c->act != NULL)
    {
        lv_obj_set_x(c->act, c->act_from + (c->act_to - c->act_from) * v / 1000);
        lv_obj_invalidate(c->act);
    }

    if (c->nb != NULL)
    {
        lv_obj_set_x(c->nb, c->nb_from + (c->nb_to - c->nb_from) * v / 1000);
        lv_obj_invalidate(c->nb);
    }
}

static void vc_anim_ready(lv_anim_t *a)
{
    vc_anim_t *c = (vc_anim_t *)a->var;
    lv_disp_t *d;

    /* 提交切页: on_start/on_resume -> lv_scr_load 把相邻页切成 act_scr */
    if (c->commit_id != 0)
    {
        manager_gopage(c->commit_id);
    }

    d = (c->act != NULL) ? lv_obj_get_disp(c->act) : NULL;
    if (d != NULL)
    {
        d->prev_scr = NULL;         /* 必须清空, 否则残留 prev_scr 会悬垂 */
    }

    /* lv_scr_load 不复位坐标, 这里手动把两屏都归位 */
    if (c->act != NULL)
    {
        lv_obj_set_pos(c->act, 0, 0);
    }
    if (c->nb != NULL)
    {
        lv_obj_set_pos(c->nb, 0, 0);
    }

    lv_obj_invalidate(lv_scr_act());

    s_run.act       = NULL;
    s_run.nb        = NULL;
    s_run.nb_id     = 0;
    s_run.animating = false;
    s_run.engaged   = false;
}

/**********************
 *   GLOBAL FUNCTIONS
 **********************/
void view_swipe_horizontal_setup(lv_obj_t *screen, uint16_t self_id,
                         uint16_t next_id, uint16_t prev_id)
{
    vc_page_t *pg = vc_find(self_id);

    if (pg == NULL)
    {
        if (s_page_cnt >= VC_MAX_PAGES)
        {
            return;
        }
        pg = &s_pages[s_page_cnt++];
        pg->id = self_id;
        pg->scr = NULL;
    }

    pg->next = next_id;
    pg->prev = prev_id;
    pg->scr  = screen;
}

void view_swipe_horizontal_clear(uint16_t self_id)
{
    vc_page_t *pg = vc_find(self_id);

    if (pg != NULL)
    {
        pg->scr = NULL;
    }
}

void view_swipe_horizontal_prewarm(uint16_t id)
{
    (void)vc_ensure_screen(id);
}

void view_swipe_horizontal_on_drag(view_t *self, view_drag_phase_t phase,
                           int32_t dx, int32_t dy)
{
    if (self == NULL)
    {
        return;
    }

    if (s_run.animating)
    {
        return;                     /* 吸附动画期间不接新拖拽 */
    }

    switch (phase)
    {
    case VIEW_DRAG_BEGIN:
        vc_begin(self->id, dx, dy);
        break;

    case VIEW_DRAG_MOVE:
        vc_move(dx);
        break;

    case VIEW_DRAG_END:
        vc_end(dx);
        break;

    default:
        break;
    }
}

bool view_swipe_horizontal_is_animating(void)
{
    return s_run.animating;
}
