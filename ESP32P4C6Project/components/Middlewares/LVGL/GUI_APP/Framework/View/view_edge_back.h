/**
 * @file view_edge_back.h
 * @brief 边缘返回手势(View层): 从屏幕左/右边缘向内滑动, 拉出一块"叶片"式深色提示带箭头
 *        (深度轮廓用双曲正割 sech, 中心近抛物线、两侧指数衰减, 处处平滑), 跟手展开(临界阻尼), 达到阈值松手退出当前页
 *
 * 全面屏手机式的返回手势:
 *  - 屏幕左右两侧各铺一条透明"热区"(宽约16px), 从边缘向内滑即可触发;
 *  - 拖动时从边缘拉出一块叶片: 深度(向内突起量)用 sech(k·u) 轮廓 —— 中心抛物线、两侧指数衰减,
 *    平滑过渡; 中心最深、上下两端收回到屏幕边缘形成拖尾; 填深色半透明色块, 竖向跟随手指位置;
 *    叶片内一个白色 chevron 箭头(横向居中于拉出深度)指向返回方向; 内突深度随手指展开;
 *  - 跟手与松手均采用临界阻尼(critically damped, ζ=1)运动, 无过冲: 未达阈值松手平滑收敛到
 *    消失, 达阈值则绷满并退出当前页。
 *
 * 返回动作复用页面已有的点击处理: 动画收尾时调用 manager_click(back_click_id, 0),
 * 各页在 on_click 里照旧按 "back"/"home" 走 manager_gopage(...) 即可。
 */

#ifndef VIEW_EDGE_BACK_H
#define VIEW_EDGE_BACK_H

#ifdef __cplusplus
extern "C" {
#endif

/* LVGL控件前置声明, 避免头文件依赖LVGL */
struct _lv_obj_t;

/**
 * @brief       给某个页面屏幕挂上边缘返回手势
 * @note        只能在LVGL任务中调用; 必须在屏幕的子控件都创建完成之后调用
 *              (热区条与突起会被置于最上层)。可重复调用(按屏幕去重)。
 * @param       screen       : 本页屏幕对象(lv_obj_create(NULL) 创建的那个)
 * @param       back_click_id: 触发后派发的点击ID(如 "back"/"home")
 * @retval      无
 */
void view_edge_back_attach(struct _lv_obj_t *screen, const char *back_click_id);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* VIEW_EDGE_BACK_H */
