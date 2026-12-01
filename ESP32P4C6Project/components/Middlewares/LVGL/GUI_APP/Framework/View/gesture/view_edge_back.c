/**
 * @file view_edge_back.c
 * @brief 边缘返回手势: 左右透明热区捕获边缘按下, 从边缘拉出一块深色半透明的"叶片"式
 *        返回提示(深度轮廓用双曲正割 sech, 中心近抛物线、两侧指数衰减, 处处平滑)并带箭头,
 *        跟手展开(临界阻尼), 达阈值松手退出当前页面
 *
 * 形态:
 *  - 叶片贴住屏幕边缘, 竖向跟随手指位置; 深度(向内突起量)以竖直归一化坐标 u=|y-cy|/hh 为自变量:
 *    用 sech(k·u) 归一化到 g(0)=1、g(1)=0 —— 天然中心抛物线、两侧指数衰减且处处 C∞ 平滑;
 *    中心向内最深 D, 上下两端收回到屏幕边缘形成拖尾; 填深色半透明色块(逐行水平线填充);
 *  - 叶片内一个白色 chevron 箭头(横向居中于拉出深度 depth/2、纵向居中), 指向返回方向。
 *
 * 动画(临界阻尼, critically damped, ζ=1):
 *  - 跟手阶段: 每个 PRESSING 用解析解把叶片深度"临界阻尼"逼近手指位移(无过冲);
 *  - 松手阶段: lv_anim 配合自定义临界阻尼 path 回调, 平滑收敛到 0(取消)或绷满(提交);
 *  - 提交在动画结束时 manager_click(back_id) 退出本页(复用页面 on_click)。
 *
 * 结构: 每屏 2 条透明热区(全高、可点、PRESS_LOCK) + 1 个自定义绘制的叶片对象。
 */

#include "view_edge_back.h"
#include "page_manager.h"
#include "lvgl.h"

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**********************
 *      DEFINES
 **********************/
#define EB_MAX_PAGES     12     /* 最多登记几个页面屏幕(含负一屏共9个 + 余量) */
#define EB_EDGE_W        16     /* 边缘热区宽度(px) */
#define EB_ENGAGE_PX     8      /* 横向越过该像素并朝内侧才开始接合 */
#define EB_ARC_MAX       36     /* 叶片最大内突深度(px), 也是可拉深度上限 */
#define EB_ARC_HH        90     /* 叶片半高(px), 全高约 220px, 竖向跟随手指位置 */
#define EB_TAIL_K        1.5f   /* 深度轮廓 sech(k·u) 锐度: 越小峰越矮胖、拖尾越长越缓 */
#define EB_COMMIT_PCT    85     /* 内拉达到 最大深度*85% 提交 */
#define EB_FLICK_SPEED   650    /* 轻扫速度阈值(px/s): 距离不够但够快也提交 */
#define EB_SPRING_MS     340    /* 回弹动画时长 */
#define EB_COMMIT_MS     150    /* 提交绷满动画时长 */
#define EB_FOLLOW_W      16.0f  /* 跟手阶段的临界阻尼自然频率(rad/s) */

#define EB_OBJ_W         (EB_ARC_MAX + 8)   /* 叶片对象宽(深度 + 余量) */

/**********************
 *      TYPEDEFS
 **********************/
typedef struct
{
    lv_obj_t   *screen;
    lv_obj_t   *strip_l;
    lv_obj_t   *strip_r;
    lv_obj_t   *bump;           /* 叶片(自定义绘制) */
    int32_t     depth;          /* 当前内突深度(px, 绘制用) */
    int32_t     hh;             /* 叶片半高(px), 挂载时按屏高计算 */
    int         side;           /* -1 左边缘, +1 右边缘 */
    const char *back_id;        /* 提交时派发的点击ID(切页场景) */
} eb_page_t;

typedef struct
{
    bool        engaged;        /* 是否已进入跟手状态 */
    bool        animating;      /* 回弹/提交动画进行中 */
    int         side;           /* -1 左, +1 右 */

    int32_t     sx;             /* 按下点 */
    int32_t     sy;

    int32_t     prev_dx;        /* 手指速度估计用 */
    uint32_t    prev_tick;
    int32_t     vx;             /* px/s */

    uint32_t    spr_tick;       /* 临界阻尼跟手积分用 */
    float       fdepth;         /* 临界阻尼跟手: 当前深度(浮点) */
    float       fvel;           /* 临界阻尼跟手: 当前速度 */

    eb_page_t  *pg;             /* 当前手势所属页面 */
    int32_t     depth_from;     /* 动画起止深度 */
    int32_t     depth_to;
    bool        commit;         /* true: 提交返回; false: 回弹 */
} eb_gesture_t;

/**********************
 *   STATIC VARIABLES
 **********************/
static eb_page_t    s_pages[EB_MAX_PAGES];
static int          s_page_cnt = 0;
static eb_gesture_t s_g;

/**********************
 *   STATIC FUNCTIONS
 **********************/
static inline int32_t iabs32(int32_t v)
{
    return (v < 0) ? -v : v;
}

static int32_t clamp32(int32_t v, int32_t lo, int32_t hi)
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

static int32_t roundf_i(float v)
{
    return (int32_t)((v >= 0.0f) ? (v + 0.5f) : (v - 0.5f));
}

static eb_page_t *eb_find(lv_obj_t *screen)
{
    int i;

    for (i = 0; i < s_page_cnt; i++)
    {
        if (s_pages[i].screen == screen)
        {
            return &s_pages[i];
        }
    }

    return NULL;
}

/* ---------- 自定义绘制: 抛物线->指数递减的深度轮廓填充叶片 + 白色 chevron 箭头 ---------- */
static void eb_bump_draw_cb(lv_event_t *e)
{
    lv_obj_t *obj = lv_event_get_current_target(e);
    eb_page_t *pg = (eb_page_t *)lv_obj_get_user_data(obj);
    lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(e);
    lv_area_t c;
    lv_draw_line_dsc_t fill;
    lv_draw_line_dsc_t arrow;
    int32_t depth;
    int32_t hh;
    int32_t cy;
    int32_t apex;
    lv_point_t p1;
    lv_point_t p2;
    lv_point_t tip;
    lv_point_t a1;
    lv_point_t a2;

    if (pg == NULL || pg->depth <= 0 || pg->hh <= 0)
    {
        return;
    }

    depth = clamp32(pg->depth, 0, EB_ARC_MAX);
    hh    = pg->hh;
    lv_obj_get_coords(obj, &c);
    cy    = c.y1 + hh;              /* 叶片竖直居中于对象 */

    /*
     * 深度轮廓: 双曲正割 sech —— 中心天然近似抛物线(sech x≈1-x^2/2),
     *   两侧天然指数衰减(sech x≈2e^-x), 且处处 C∞ 光滑, 无需拼接。
     *   归一化: g(u) = (sech(k·u) - sech(k)) / (1 - sech(k)),  u=|y-cy|/hh ∈ [0,1]
     *   使 g(0)=1(中心最深), g(1)=0(两端收回屏幕边缘); 单个 k 控制峰宽与拖尾长度。
     * 逐行扫描线填充 + 边界抗锯齿:
     *   每行边界 xb=g*depth(浮点), 整像素部分满不透明, 边界那 1px 按覆盖 frac 降透明度补一笔,
     *   避免逐行硬填充导致的曲面锯齿。
     */
    lv_draw_line_dsc_init(&fill);
    fill.color       = lv_color_black();
    fill.width       = 1;
    fill.round_start = 0;
    fill.round_end   = 0;

    {
        const float k  = EB_TAIL_K;
        const lv_opa_t base_opa = LV_OPA_50;    /* 内部满覆盖透明度 */
        float ek  = expf(k);
        float sk  = 2.0f / (ek + 1.0f / ek);    /* sech(k) */
        float den = 1.0f - sk;                   /* 归一化分母 */
        int32_t row;

        for (row = 0; row <= hh * 2; row++)
        {
            int32_t y = cy - hh + row;
            float u   = fabsf((float)(y - cy)) / (float)hh;
            float e;
            float g;
            float xb;
            int32_t ni;
            float frac;
            int32_t e0;
            int32_t e1;
            int32_t col;

            if (u > 1.0f)
            {
                u = 1.0f;
            }

            e = expf(k * u);                         /* e^(k·u) */
            g = (2.0f / (e + 1.0f / e) - sk) / den;  /* sech(k·u) 归一化 */
            if (g <= 0.0f)
            {
                continue;
            }

            xb   = g * (float)depth;      /* 该行向内延伸量(浮点) */
            ni   = (int32_t)xb;           /* 完整覆盖的像素数 */
            frac = xb - (float)ni;        /* 边界像素覆盖率 0..1 */

            /* 完整像素: 从边缘画到 edge±ni */
            if (ni > 0)
            {
                e0 = (pg->side < 0) ? c.x1        : c.x2;
                e1 = (pg->side < 0) ? (c.x1 + ni) : (c.x2 - ni);
                fill.opa = base_opa;
                p1.x = e0; p1.y = y;
                p2.x = e1; p2.y = y;
                lv_draw_line(ctx, &fill, &p1, &p2);
            }

            /* 边界像素: 用 frac 覆盖率做抗锯齿(单像素, 降透明度) */
            if (frac > 0.03f)
            {
                col = (pg->side < 0) ? (c.x1 + ni) : (c.x2 - ni - 1);
                fill.opa = (lv_opa_t)((float)base_opa * frac + 0.5f);
                p1.x = col;     p1.y = y;
                p2.x = col + 1; p2.y = y;
                lv_draw_line(ctx, &fill, &p1, &p2);
            }
        }
    }

    /* 箭头: 横向居中于拉出深度(depth/2)、纵向居中(cy), 指向返回方向 */
    if (depth > 24)
    {
        lv_draw_line_dsc_init(&arrow);
        arrow.color       = lv_color_white();
        arrow.width       = 2;
        arrow.opa         = LV_OPA_COVER;
        arrow.round_start = 1;
        arrow.round_end   = 1;

        if (pg->side < 0)
        {
            apex  = c.x1 + depth / 2;
            tip.x = apex - 5;  tip.y = cy;
            a1.x  = apex + 5;  a1.y  = cy - 6;
            a2.x  = apex + 5;  a2.y  = cy + 6;
        }
        else
        {
            apex  = c.x2 - depth / 2;
            tip.x = apex + 5;  tip.y = cy;
            a1.x  = apex - 5;  a1.y  = cy - 6;
            a2.x  = apex - 5;  a2.y  = cy + 6;
        }

        lv_draw_line(ctx, &arrow, &tip, &a1);
        lv_draw_line(ctx, &arrow, &tip, &a2);
    }
}

/* ---------- 临界阻尼 path(ζ=1): s(t)=1-(1+ωt)e^{-ωt}, 归一化到 s(1)=1 ---------- */
static int32_t eb_path_critical(const lv_anim_t *a)
{
    const float w = 7.0f;
    float t = (a->time > 0) ? ((float)a->act_time / (float)a->time) : 1.0f;
    float sn = 1.0f - (1.0f + w) * expf(-w);
    float s  = (1.0f - (1.0f + w * t) * expf(-w * t)) / sn;

    if (s < 0.0f)
    {
        s = 0.0f;
    }
    else if (s > 1.0f)
    {
        s = 1.0f;
    }

    return a->start_value + (int32_t)((float)(a->end_value - a->start_value) * s);
}

/* ---------- 动画 ---------- */
static void eb_anim_exec(void *var, int32_t v)
{
    eb_gesture_t *g = (eb_gesture_t *)var;

    if (g->pg == NULL || g->pg->bump == NULL)
    {
        return;
    }

    g->pg->depth = v;
    lv_obj_invalidate(g->pg->bump);
}

static void eb_anim_ready(lv_anim_t *a)
{
    eb_gesture_t *g = (eb_gesture_t *)a->var;
    eb_page_t *pg = g->pg;
    const char *back_id = (pg != NULL) ? pg->back_id : NULL;
    bool commit = g->commit;

    g->animating = false;
    g->engaged   = false;
    g->commit    = false;

    if (pg != NULL && pg->bump != NULL)
    {
        lv_obj_add_flag(pg->bump, LV_OBJ_FLAG_HIDDEN);
        pg->depth = 0;
    }

    g->pg = NULL;

    /* 提交: 复用页面 on_click 退出本页(manager_gopage 只挂起旧页, 屏幕保留) */
    if (commit && back_id != NULL)
    {
        manager_click(back_id, 0);
    }
}

/* 取消正在跑的动画并复位(新按下时使用) */
static void eb_cancel_anim(void)
{
    if (!s_g.animating)
    {
        return;
    }

    lv_anim_del(&s_g, NULL);

    if (s_g.pg != NULL && s_g.pg->bump != NULL)
    {
        lv_obj_add_flag(s_g.pg->bump, LV_OBJ_FLAG_HIDDEN);
        s_g.pg->depth = 0;
    }

    s_g.animating = false;
    s_g.engaged   = false;
    s_g.commit    = false;
    s_g.pg        = NULL;
}

/* 从当前位置用临界阻尼收敛到 0(取消)或绷满(提交) */
static void eb_snap(bool commit)
{
    lv_anim_t a;

    if (s_g.pg == NULL)
    {
        return;
    }

    s_g.depth_from = roundf_i(s_g.fdepth);
    s_g.depth_to   = commit ? EB_ARC_MAX : 0;
    s_g.commit     = commit;
    s_g.engaged    = false;
    s_g.animating  = true;

    lv_anim_init(&a);
    lv_anim_set_var(&a, &s_g);
    lv_anim_set_exec_cb(&a, eb_anim_exec);
    lv_anim_set_values(&a, s_g.depth_from, s_g.depth_to);
    lv_anim_set_time(&a, commit ? EB_COMMIT_MS : EB_SPRING_MS);
    lv_anim_set_path_cb(&a, eb_path_critical);
    lv_anim_set_ready_cb(&a, eb_anim_ready);
    lv_anim_start(&a);
}

/* 临界阻尼跟手: 用解析解把深度向 target 逼近(无过冲) */
static void eb_follow_step(float target, uint32_t now_ms)
{
    float w = EB_FOLLOW_W;
    float dt;
    float a;
    float b;
    float ex;
    float nd;
    float nv;

    dt = (float)(now_ms - s_g.spr_tick) / 1000.0f;
    s_g.spr_tick = now_ms;
    if (dt <= 0.0f)
    {
        dt = 0.005f;
    }
    else if (dt > 0.05f)
    {
        dt = 0.05f;
    }

    a  = s_g.fdepth - target;
    b  = s_g.fvel + w * a;
    ex = expf(-w * dt);

    nd = target + (a + b * dt) * ex;
    nv = (b - w * (a + b * dt)) * ex;

    if (nd < 0.0f)
    {
        nd = 0.0f;
        if (nv < 0.0f)
        {
            nv = 0.0f;
        }
    }
    else if (nd > (float)EB_ARC_MAX)
    {
        nd = (float)EB_ARC_MAX;
        if (nv > 0.0f)
        {
            nv = 0.0f;
        }
    }

    s_g.fdepth = nd;
    s_g.fvel   = nv;
}

/**********************
 *   输入事件回调
 **********************/
static void eb_pressed_cb(lv_event_t *e)
{
    eb_page_t *pg = (eb_page_t *)lv_event_get_user_data(e);
    lv_obj_t *target = lv_event_get_current_target(e);
    lv_indev_t *indev = lv_indev_get_act();
    lv_point_t p;

    eb_cancel_anim();

    s_g.engaged   = false;
    s_g.side      = (target == pg->strip_l) ? -1 : +1;
    s_g.prev_dx   = 0;
    s_g.vx        = 0;
    s_g.prev_tick = lv_tick_get();
    s_g.spr_tick  = s_g.prev_tick;
    s_g.fdepth    = 0.0f;
    s_g.fvel      = 0.0f;
    s_g.pg        = pg;
    s_g.commit    = false;

    if (indev != NULL)
    {
        lv_indev_get_point(indev, &p);
        s_g.sx = p.x;
        s_g.sy = p.y;
    }
}

static void eb_pressing_cb(lv_event_t *e)
{
    eb_page_t *pg = (eb_page_t *)lv_event_get_user_data(e);
    lv_indev_t *indev = lv_indev_get_act();
    lv_point_t p;
    int32_t dx;
    int32_t dy;
    int32_t dir;
    int32_t pull;
    int32_t w;
    int32_t h;
    int32_t bx;
    int32_t by;
    uint32_t now;
    uint32_t dt;

    if (indev == NULL)
    {
        return;
    }

    lv_indev_get_point(indev, &p);
    dx = p.x - s_g.sx;
    dy = p.y - s_g.sy;

    if (!s_g.engaged)
    {
        if (iabs32(dx) <= iabs32(dy))
        {
            return;                 /* 以竖向动作为主, 不拦截 */
        }

        if (s_g.side < 0)
        {
            if (dx < EB_ENGAGE_PX)
            {
                return;             /* 左边缘: 必须向右滑 */
            }
        }
        else
        {
            if (dx > -EB_ENGAGE_PX)
            {
                return;             /* 右边缘: 必须向左滑 */
            }
        }

        pg->side  = s_g.side;
        pg->depth = 0;
        lv_obj_clear_flag(pg->bump, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(pg->bump);

        s_g.engaged = true;
        s_g.pg      = pg;

        now          = lv_tick_get();
        s_g.prev_dx  = dx;
        s_g.prev_tick = now;
        s_g.spr_tick = now;
        s_g.vx       = 0;
        s_g.fdepth   = 0.0f;
        s_g.fvel     = 0.0f;
    }

    /* 内拉位移(沿返回反方向为正), 钳制在最大深度 */
    dir  = (s_g.side < 0) ? 1 : -1;
    pull = dir * dx;
    if (pull < 0)
    {
        pull = 0;
    }
    if (pull > EB_ARC_MAX)
    {
        pull = EB_ARC_MAX;
    }

    now = lv_tick_get();

    /* 临界阻尼跟手(无过冲) */
    eb_follow_step((float)pull, now);
    pg->depth = roundf_i(s_g.fdepth);

    /* 叶片贴边、竖向跟随手指位置(夹在屏内) */
    w  = lv_disp_get_hor_res(lv_obj_get_disp(pg->screen));
    h  = lv_disp_get_ver_res(lv_obj_get_disp(pg->screen));
    bx = (s_g.side < 0) ? 0 : (w - EB_OBJ_W);
    by = clamp32(p.y - pg->hh, 0, h - pg->hh * 2);
    lv_obj_set_pos(pg->bump, bx, by);

    lv_obj_invalidate(pg->bump);

    /* 手指速度估计(px/s), 供轻扫判提交 */
    dt = now - s_g.prev_tick;
    if (dt >= 8)
    {
        s_g.vx = (int32_t)((dx - s_g.prev_dx) * 1000 / (int32_t)dt);
        s_g.prev_dx   = dx;
        s_g.prev_tick = now;
    }
}

static void eb_released_cb(lv_event_t *e)
{
    lv_indev_t *indev = lv_indev_get_act();
    lv_point_t p;
    int32_t dx;
    int32_t dir;
    int32_t pull;
    bool commit = false;

    (void)e;

    if (!s_g.engaged)
    {
        return;                     /* 点按边缘: 什么都不做 */
    }

    dx = s_g.prev_dx;
    if (indev != NULL)
    {
        lv_indev_get_point(indev, &p);
        dx = p.x - s_g.sx;
    }

    dir  = (s_g.side < 0) ? 1 : -1;
    pull = dir * dx;

    if (pull >= EB_ARC_MAX * EB_COMMIT_PCT / 100)
    {
        commit = true;
    }
    else if (dir * s_g.vx > EB_FLICK_SPEED)
    {
        commit = true;              /* 内拉方向轻扫 */
    }

    eb_snap(commit);
}

static void eb_press_lost_cb(lv_event_t *e)
{
    (void)e;

    if (!s_g.engaged)
    {
        return;
    }

    eb_snap(false);                 /* 被夺走: 按未达阈值回弹 */
}

/**********************
 *   GLOBAL FUNCTIONS
 **********************/
void view_edge_back_attach(lv_obj_t *screen, const char *back_click_id)
{
    eb_page_t *pg;
    lv_disp_t *disp;
    int32_t w;
    int32_t h;
    int i;

    if (screen == NULL || back_click_id == NULL)
    {
        return;
    }

    pg = eb_find(screen);
    if (pg != NULL)
    {
        pg->back_id = back_click_id;    /* 同一屏幕重复挂: 只更新ID */
        return;
    }

    if (s_page_cnt >= EB_MAX_PAGES)
    {
        return;
    }

    disp = lv_obj_get_disp(screen);
    w = lv_disp_get_hor_res(disp);
    h = lv_disp_get_ver_res(disp);

    pg = &s_pages[s_page_cnt++];
    pg->screen  = screen;
    pg->back_id = back_click_id;
    pg->depth   = 0;
    pg->side    = -1;

    /* 左/右热区条: 透明、全高、可点, 接管边缘按下 */
    for (i = 0; i < 2; i++)
    {
        lv_obj_t *strip = lv_obj_create(screen);

        lv_obj_set_size(strip, EB_EDGE_W, h);
        lv_obj_set_pos(strip, (i == 0) ? 0 : (w - EB_EDGE_W), 0);
        lv_obj_set_style_bg_opa(strip, LV_OPA_TRANSP, LV_PART_MAIN);
        lv_obj_set_style_border_width(strip, 0, LV_PART_MAIN);
        lv_obj_set_style_radius(strip, 0, LV_PART_MAIN);
        lv_obj_set_style_pad_all(strip, 0, LV_PART_MAIN);
        lv_obj_clear_flag(strip, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(strip, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(strip, LV_OBJ_FLAG_PRESS_LOCK);

        lv_obj_add_event_cb(strip, eb_pressed_cb,    LV_EVENT_PRESSED,    (void *)pg);
        lv_obj_add_event_cb(strip, eb_pressing_cb,   LV_EVENT_PRESSING,   (void *)pg);
        lv_obj_add_event_cb(strip, eb_released_cb,   LV_EVENT_RELEASED,   (void *)pg);
        lv_obj_add_event_cb(strip, eb_press_lost_cb, LV_EVENT_PRESS_LOST, (void *)pg);

        lv_obj_move_foreground(strip);

        if (i == 0)
        {
            pg->strip_l = strip;
        }
        else
        {
            pg->strip_r = strip;
        }
    }

    /* 叶片半高: 固定小尺寸, 竖向跟随手指位置 */
    pg->hh = EB_ARC_HH;

    /* 叶片对象: 透明容器 + 自定义绘制, 默认隐藏, 不可点(输入落到热区条) */
    pg->bump = lv_obj_create(screen);
    lv_obj_set_size(pg->bump, EB_OBJ_W, pg->hh * 2);
    lv_obj_set_pos(pg->bump, 0, (h - pg->hh * 2) / 2);
    lv_obj_set_style_bg_opa(pg->bump, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(pg->bump, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(pg->bump, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(pg->bump, 0, LV_PART_MAIN);
    lv_obj_clear_flag(pg->bump, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(pg->bump, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_user_data(pg->bump, pg);
    lv_obj_add_event_cb(pg->bump, eb_bump_draw_cb, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_flag(pg->bump, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(pg->bump);
}
