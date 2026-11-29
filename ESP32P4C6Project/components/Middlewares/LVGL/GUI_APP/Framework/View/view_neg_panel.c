/**
 * @file view_neg_panel.c
 * @brief 负一屏遮罩面板实现: 顶层(lv_layer_top)滑下覆盖主界面
 *
 * 两屏 prev_scr 平移做不到"覆盖"(被压住的那屏是不透明的, 会挡住后面),
 * 所以改用挂在 lv_layer_top() 上的面板:
 *  - 收起态面板停在屏幕上方(y=-H)、隐藏, 不占触摸;
 *  - 主界面下拉时, home 的 on_drag 把竖向位移转给本模块, 面板跟手下滑盖住主界面;
 *  - 松手按位移/速度吸附到全开(y=0)或收起(y=-H);
 *  - 面板全开时它在上层接收触摸, 自身监听 PRESSED/PRESSING/RELEASED 处理上滑收起。
 *
 * 主界面本身不平移, 面板就是一张盖在最上面的"抽屉"。
 */

#include "view_neg_panel.h"
#include "view.h"
#include "lvgl.h"

/**********************
 *      DEFINES
 **********************/
#define NP_DRAG_THRESHOLD   12      /* 位移超过该像素才算真正拖动 */
#define NP_SNAP_RATIO_NUM   30      /* 从起始边缘拖过 高*30/100 就切换开/合 */
#define NP_SNAP_RATIO_DEN   100
#define NP_FLICK_SPEED      500     /* 轻扫速度阈值(px/s) */
#define NP_SNAP_TIME_MS     200     /* 吸附动画时长 */
#define NP_BG_COLOR         0x101018

/**********************
 *      TYPEDEFS
 **********************/
typedef struct
{
    lv_obj_t *panel;            /* 遮罩面板(挂在 layer_top) */
    bool      open;             /* 当前是否全开 */
    bool      engaged;          /* 本次拖拽是否已接合 */
    bool      animating;        /* 吸附动画进行中 */
    bool      start_open;       /* 拖拽开始时面板是否已全开(决定吸附判据) */

    int32_t   base_y;           /* 拖拽开始时面板 y */
    int32_t   sy;               /* 面板自身手势: 按下点 y */
    int32_t   prev_y;           /* 速度估计用 */
    uint32_t  prev_tick;
    int32_t   vy;               /* px/s, 向下为正 */
} np_state_t;

typedef struct
{
    lv_obj_t *panel;
    int32_t   from;
    int32_t   to;
    bool      open_after;
} np_anim_t;

/**********************
 *   STATIC VARIABLES
 **********************/
static np_state_t s_np;
static np_anim_t  s_np_anim;
static lv_point_t s_np_pt;      /* 读取指针坐标的静态缓冲(不进栈, 规避 -Wdangling-pointer) */

/**********************
 *   STATIC PROTOTYPES
 **********************/
static void np_anim_exec(void *var, int32_t v);
static void np_anim_ready(lv_anim_t *a);

/* 面板自身手势(全开时它在上层接收触摸) */
static void np_panel_pressed_cb(lv_event_t *e);
static void np_panel_pressing_cb(lv_event_t *e);
static void np_panel_released_cb(lv_event_t *e);
static void np_panel_press_lost_cb(lv_event_t *e);

/**********************
 *   STATIC FUNCTIONS
 **********************/
static inline int32_t iabs(int32_t v)
{
    return (v < 0) ? -v : v;
}

static int32_t np_h(void)
{
    int32_t h = (int32_t)lv_disp_get_ver_res(NULL);

    return (h > 0) ? h : 480;
}

/* 读取当前指针坐标到静态缓冲: 不把栈上地址交给外部函数后继续使用,
 * 规避 GCC -Wdangling-pointer 的误报; indev 为空时返回 (0,0) */
static lv_point_t *np_point(lv_indev_t *indev)
{
    if (indev != NULL)
    {
        lv_indev_get_point(indev, &s_np_pt);
    }
    else
    {
        s_np_pt.x = 0;
        s_np_pt.y = 0;
    }

    return &s_np_pt;
}

/* 设置面板 y 并钳到 [-H, 0], 同时刷新 */
static void np_set_y(int32_t y)
{
    int32_t h;

    if (s_np.panel == NULL)
    {
        return;
    }

    h = np_h();
    if (y < -h)
    {
        y = -h;
    }
    if (y > 0)
    {
        y = 0;
    }

    lv_obj_set_y(s_np.panel, y);
    lv_obj_invalidate(s_np.panel);
}

/* 跟手: 估计速度后移动面板 */
static void np_follow(int32_t y)
{
    int32_t  h;
    uint32_t now;
    uint32_t dt;

    if (s_np.panel == NULL)
    {
        return;
    }

    h = np_h();
    if (y < -h)
    {
        y = -h;
    }
    if (y > 0)
    {
        y = 0;
    }

    now = lv_tick_get();
    dt  = now - s_np.prev_tick;
    if (dt >= 8)
    {
        s_np.vy = (int32_t)((y - s_np.prev_y) * 1000 / (int32_t)dt);
        s_np.prev_y    = y;
        s_np.prev_tick = now;
    }

    lv_obj_set_y(s_np.panel, y);
    lv_obj_invalidate(s_np.panel);
}

/* 开始一次拖拽: 记录基准 y 与速度初始值, 显示面板 */
static void np_engage(bool start_open)
{
    s_np.engaged    = true;
    s_np.start_open = start_open;
    s_np.base_y     = lv_obj_get_y(s_np.panel);
    s_np.prev_y     = s_np.base_y;
    s_np.prev_tick  = lv_tick_get();
    s_np.vy         = 0;

    lv_obj_move_foreground(s_np.panel);
    lv_obj_clear_flag(s_np.panel, LV_OBJ_FLAG_HIDDEN);
}

/* 松手: 按速度/位移决定吸附到全开或收起 */
static void np_end(void)
{
    int32_t h;
    int32_t y;
    int32_t from_closed;
    int32_t from_open;
    int32_t threshold;
    bool    open;

    if (!s_np.engaged || s_np.panel == NULL)
    {
        return;
    }

    s_np.engaged = false;

    h = np_h();
    y = lv_obj_get_y(s_np.panel);
    if (y < -h)
    {
        y = -h;
    }
    if (y > 0)
    {
        y = 0;
    }

    from_closed = y + h;        /* 距离收起态(=朝全开方向拖了多少) */
    from_open   = -y;           /* 距离全开态(=朝收起方向拖了多少) */
    threshold   = h * NP_SNAP_RATIO_NUM / NP_SNAP_RATIO_DEN;

    if (s_np.vy > NP_FLICK_SPEED)
    {
        open = true;
    }
    else if (s_np.vy < -NP_FLICK_SPEED)
    {
        open = false;
    }
    else if (s_np.start_open)
    {
        open = (from_open < threshold);     /* 向上拖了一大截才收起 */
    }
    else
    {
        open = (from_closed > threshold);   /* 向下拖了一大截才打开 */
    }

    /* 吸附动画 */
    s_np_anim.panel      = s_np.panel;
    s_np_anim.from       = y;
    s_np_anim.to         = open ? 0 : -h;
    s_np_anim.open_after = open;
    s_np.animating       = true;

    {
        lv_anim_t a;

        lv_anim_init(&a);
        lv_anim_set_var(&a, &s_np_anim);
        lv_anim_set_exec_cb(&a, np_anim_exec);
        lv_anim_set_values(&a, 0, 1000);
        lv_anim_set_time(&a, NP_SNAP_TIME_MS);
        lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
        lv_anim_set_ready_cb(&a, np_anim_ready);
        lv_anim_start(&a);
    }
}

/**********************
 *   吸附动画
 **********************/
static void np_anim_exec(void *var, int32_t v)
{
    np_anim_t *c = (np_anim_t *)var;

    if (c->panel != NULL)
    {
        lv_obj_set_y(c->panel, c->from + (c->to - c->from) * v / 1000);
        lv_obj_invalidate(c->panel);
    }
}

static void np_anim_ready(lv_anim_t *a)
{
    np_anim_t *c = (np_anim_t *)a->var;

    if (c->panel != NULL)
    {
        lv_obj_set_y(c->panel, c->to);
        lv_obj_invalidate(c->panel);

        if (c->open_after)
        {
            lv_obj_clear_flag(c->panel, LV_OBJ_FLAG_HIDDEN);
        }
        else
        {
            lv_obj_add_flag(c->panel, LV_OBJ_FLAG_HIDDEN);
        }
    }

    s_np.open      = c->open_after;
    s_np.animating = false;
    s_np.engaged   = false;
}

/**********************
 *   面板自身手势(收起)
 **********************/
static void np_panel_pressed_cb(lv_event_t *e)
{
    lv_indev_t *indev = lv_indev_get_act();

    (void)e;

    if (s_np.animating || s_np.panel == NULL)
    {
        s_np.engaged = false;
        return;
    }

    if (indev != NULL)
    {
        s_np.sy = np_point(indev)->y;
    }

    s_np.engaged    = false;        /* 越过阈值后才真正接合 */
    s_np.start_open = true;
    s_np.base_y     = lv_obj_get_y(s_np.panel);
    s_np.prev_y     = s_np.base_y;
    s_np.prev_tick  = lv_tick_get();
    s_np.vy         = 0;
}

static void np_panel_pressing_cb(lv_event_t *e)
{
    lv_indev_t *indev = lv_indev_get_act();
    int32_t     dy;

    (void)e;

    if (indev == NULL || s_np.panel == NULL || s_np.animating)
    {
        return;
    }

    dy = np_point(indev)->y - s_np.sy;

    if (!s_np.engaged)
    {
        if (iabs(dy) <= NP_DRAG_THRESHOLD)
        {
            return;
        }
        s_np.engaged = true;
        s_np.base_y  = lv_obj_get_y(s_np.panel);
        s_np.prev_y  = s_np.base_y;
    }

    np_follow(s_np.base_y + dy);
}

static void np_panel_released_cb(lv_event_t *e)
{
    (void)e;

    if (!s_np.engaged)
    {
        return;
    }

    np_end();
}

static void np_panel_press_lost_cb(lv_event_t *e)
{
    (void)e;

    if (!s_np.engaged)
    {
        return;
    }

    np_end();
}

/**********************
 *   面板创建
 **********************/
static void np_create(void)
{
    int32_t   h;
    int32_t   w;
    lv_obj_t *title;
    lv_obj_t *info;
    lv_obj_t *hint;

    if (s_np.panel != NULL)
    {
        return;
    }

    h = np_h();
    w = (int32_t)lv_disp_get_hor_res(NULL);

    s_np.panel = lv_obj_create(lv_layer_top());
    lv_obj_set_size(s_np.panel, w, h);
    lv_obj_set_pos(s_np.panel, 0, -h);

    lv_obj_set_style_bg_color(s_np.panel, lv_color_hex(NP_BG_COLOR), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_np.panel, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_np.panel, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(s_np.panel, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(s_np.panel, 0, LV_PART_MAIN);
    lv_obj_clear_flag(s_np.panel, LV_OBJ_FLAG_SCROLLABLE);

    /* 全开时由它接收触摸来上滑收起 */
    lv_obj_add_flag(s_np.panel, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(s_np.panel, LV_OBJ_FLAG_PRESS_LOCK);

    lv_obj_add_event_cb(s_np.panel, np_panel_pressed_cb,    LV_EVENT_PRESSED,    NULL);
    lv_obj_add_event_cb(s_np.panel, np_panel_pressing_cb,   LV_EVENT_PRESSING,   NULL);
    lv_obj_add_event_cb(s_np.panel, np_panel_released_cb,   LV_EVENT_RELEASED,   NULL);
    lv_obj_add_event_cb(s_np.panel, np_panel_press_lost_cb, LV_EVENT_PRESS_LOST, NULL);

    /* 标题 */
    title = lv_label_create(s_np.panel);
    lv_label_set_text(title, "NEGATIVE-1");
    lv_obj_set_style_text_color(title, lv_color_white(), LV_PART_MAIN);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 20);

    /* 占位内容 */
    info = lv_label_create(s_np.panel);
    lv_label_set_text(info, "Negative one panel\n\nDown from Home to open\nSwipe up to close");
    lv_obj_set_style_text_color(info, lv_color_hex(0xB0B0B0), LV_PART_MAIN);
    lv_obj_set_style_text_align(info, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_align(info, LV_ALIGN_CENTER, 0, 0);

    /* 底部提示 */
    hint = lv_label_create(s_np.panel);
    lv_label_set_text(hint, "swipe up to close");
    lv_obj_set_style_text_color(hint, lv_color_make(0x80, 0x80, 0x80), LV_PART_MAIN);
    lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -16);

    lv_obj_add_flag(s_np.panel, LV_OBJ_FLAG_HIDDEN);

    s_np.open    = false;
    s_np.engaged = false;
}

/**********************
 *   GLOBAL FUNCTIONS
 **********************/
void view_neg_panel_init(void)
{
    np_create();
}

void view_neg_panel_on_drag(view_t *self, view_drag_phase_t phase,
                            int32_t dx, int32_t dy)
{
    (void)self;

    if (s_np.panel == NULL)
    {
        if (phase != VIEW_DRAG_BEGIN)
        {
            return;
        }
        np_create();
        if (s_np.panel == NULL)
        {
            return;
        }
    }

    if (s_np.animating || s_np.open)
    {
        return;                     /* 动画中或已全开(此时触摸由面板自己处理) */
    }

    switch (phase)
    {
    case VIEW_DRAG_BEGIN:
        /* 只接管"以竖向向下为主"的下拉, 其它交给 carousel / 忽略 */
        if (dy <= 0 || iabs(dy) <= iabs(dx))
        {
            return;
        }
        np_engage(false);
        np_follow(s_np.base_y + dy);
        break;

    case VIEW_DRAG_MOVE:
        if (!s_np.engaged)
        {
            return;
        }
        np_follow(s_np.base_y + dy);
        break;

    case VIEW_DRAG_END:
        if (!s_np.engaged)
        {
            return;
        }
        np_follow(s_np.base_y + dy);
        np_end();
        break;

    default:
        break;
    }
}

bool view_neg_panel_is_open(void)
{
    return s_np.open;
}

void view_neg_panel_reset(void)
{
    if (s_np.panel == NULL)
    {
        return;
    }

    s_np.engaged   = false;
    s_np.animating = false;
    s_np.open      = false;

    lv_obj_set_y(s_np.panel, -np_h());
    lv_obj_add_flag(s_np.panel, LV_OBJ_FLAG_HIDDEN);
    lv_obj_invalidate(s_np.panel);
}
