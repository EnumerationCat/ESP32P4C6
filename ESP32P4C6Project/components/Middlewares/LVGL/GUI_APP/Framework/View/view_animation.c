/**
 * @file view_animation.c
 * @brief 页面左右滑动转场: 二阶弹簧系统 / 三次贝塞尔两种缓动可切换
 *
 * 原理:
 *  - 先用 manager_gopage() 完成页面生命周期切换(新页 on_start/on_resume 会
 *    lv_scr_load 自己的屏幕, 旧页只是挂起, 屏幕对象仍存活);
 *  - 再把旧屏幕挂到 display->prev_scr(渲染器会在新屏幕底下一起绘制),
 *    把新屏幕移到屏幕外, 用一个 lv_anim 把它的 x 从屏幕外滑到 0;
 *  - 缓动由 path_cb 决定: 弹簧(二阶系统阶跃响应)或三次贝塞尔。
 */

#include "view_animation.h"
#include "page_manager.h"
#include "lvgl.h"

#include <math.h>

/* 缓动选择: 改这一行切换效果 */
#define VIEW_ANIMATION_EFFECT_SPRING    1
#define VIEW_ANIMATION_EFFECT_BEZIER    2

#define VIEW_ANIMATION_EFFECT           VIEW_ANIMATION_EFFECT_BEZIER

#define VIEW_ANIMATION_TIME_MS          200     /* 转场时长(配合面板60Hz, 约12帧) */

/* 弹簧参数(归一化时间下单自由度二阶系统) */
#define SPRING_ZETA                 0.50f   /* 阻尼比: 越小回弹越明显 */
#define SPRING_WN                   10.0f   /* 无阻尼自然频率 */

/* 贝塞尔控制值(0..1024, ease-out 手感) */
#define BEZIER_C1                   800
#define BEZIER_C2                   950

static bool s_sliding = false;

/* 作用在新屏幕x坐标上的执行回调 */
static void slide_set_x(void *obj, int32_t v)
{
    lv_obj_t *scr = (lv_obj_t *)obj;

    /* lv_obj_set_x 内部会同时标脏移动前后的旧/新区域; 渲染器在整屏刷新时会先画
     * prev_scr 再画本屏, 露出的旧页自动补上, 无需再手动整屏标脏 prev_scr */
    lv_obj_set_x(scr, v);
    lv_obj_invalidate(scr);
}

/* 动画结束: 复位位置并解除旧屏幕 */
static void slide_ready(lv_anim_t *a)
{
    lv_obj_t *scr = (lv_obj_t *)a->var;
    lv_disp_t *d = lv_obj_get_disp(scr);

    lv_obj_set_x(scr, 0);
    d->prev_scr = NULL;
    s_sliding = false;

    lv_obj_invalidate(scr);
}

#if (VIEW_ANIMATION_EFFECT == VIEW_ANIMATION_EFFECT_BEZIER)
/* 三次贝塞尔缓动: t由 act_time 归一化, 经典 ease-out 控制值 */
static int32_t slide_path_bezier(const lv_anim_t *a)
{
    uint32_t t = lv_map(a->act_time, 0, a->time, 0, LV_BEZIER_VAL_MAX);
    int32_t  step = lv_bezier3(t, 0, BEZIER_C1, BEZIER_C2, LV_BEZIER_VAL_MAX);
    int32_t  v;

    v = step * (a->end_value - a->start_value);
    v >>= LV_BEZIER_VAL_SHIFT;
    v += a->start_value;

    return v;
}
#endif /* VIEW_ANIMATION_EFFECT_BEZIER */

#if (VIEW_ANIMATION_EFFECT == VIEW_ANIMATION_EFFECT_SPRING)
/* 二阶弹簧系统阶跃响应(y可超过1, 形成回弹过冲) */
static int32_t slide_path_spring(const lv_anim_t *a)
{
    float t = (a->time == 0) ? 1.0f : (float)a->act_time / (float)a->time;
    float wd;
    float e;
    float p;

    if (t >= 1.0f)
    {
        p = 1.0f;                       /* 收尾精确停在终点 */
    }
    else
    {
        wd = SPRING_WN * sqrtf(1.0f - SPRING_ZETA * SPRING_ZETA);
        e  = expf(-SPRING_ZETA * SPRING_WN * t);
        p  = 1.0f - e * (cosf(wd * t) + (SPRING_ZETA * SPRING_WN / wd) * sinf(wd * t));
    }

    return a->start_value + (int32_t)((float)(a->end_value - a->start_value) * p);
}
#endif /* VIEW_ANIMATION_EFFECT_SPRING */

void view_animation_gopage(uint16_t page_id, bool move_left)
{
    lv_obj_t *old_scr;
    lv_obj_t *new_scr;
    lv_disp_t *d;
    int32_t w;
    int32_t start;
    lv_anim_t a;

    if (s_sliding)
    {
        return;                         /* 上一个转场还没结束, 忽略 */
    }

    old_scr = lv_scr_act();

    if (!manager_gopage(page_id))
    {
        return;
    }

    new_scr = lv_scr_act();

    if (new_scr == NULL || new_scr == old_scr)
    {
        return;
    }

    d = lv_obj_get_disp(new_scr);
    w = lv_disp_get_hor_res(d);
    start = move_left ? w : -w;         /* 左滑: 从右侧进来; 右滑: 从左侧进来 */

    /* 旧屏幕垫在底下, 新屏幕先移到屏幕外 */
    d->prev_scr = old_scr;
    lv_obj_set_x(new_scr, start);
    lv_obj_invalidate(old_scr);
    lv_obj_invalidate(new_scr);

    lv_anim_init(&a);
    lv_anim_set_var(&a, new_scr);
    lv_anim_set_exec_cb(&a, slide_set_x);
    lv_anim_set_values(&a, start, 0);
    lv_anim_set_time(&a, VIEW_ANIMATION_TIME_MS);
#if (VIEW_ANIMATION_EFFECT == VIEW_ANIMATION_EFFECT_SPRING)
    lv_anim_set_path_cb(&a, slide_path_spring);
#else
    lv_anim_set_path_cb(&a, slide_path_bezier);
#endif
    lv_anim_set_ready_cb(&a, slide_ready);

    s_sliding = true;
    lv_anim_start(&a);
}

bool view_animation_is_sliding(void)
{
    return s_sliding;
}
