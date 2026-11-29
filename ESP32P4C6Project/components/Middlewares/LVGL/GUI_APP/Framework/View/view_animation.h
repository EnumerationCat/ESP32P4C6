/**
 * @file view_animation.h
 * @brief 页面左右滑动转场(View层): 自定义缓动把新页面滑入
 *
 * 与 view_bind 一样, 这里只做"LVGL控件/动画"适配, 页面不直接碰动画细节。
 * 转场使用二阶弹簧系统 / 三次贝塞尔两种缓动, 用 VIEW_ANIMATION_EFFECT 切换。
 *
 * 用法:
 *   view_animation_gopage(USER_ONE_PAGE_ID, true);   // 左滑: 新页面从右侧滑入
 *   view_animation_gopage(USER_HOME_PAGE_ID, false); // 右滑: 新页面从左侧滑入
 */

#ifndef VIEW_ANIMATION_H
#define VIEW_ANIMATION_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief       切页并播放滑动转场
 * @note        只能在LVGL任务中调用; 转场进行中再次调用会被忽略
 * @param       page_id : 目标页面ID(page_manager注册表主键)
 * @param       move_left: true=新页面从右侧滑入(手指左滑),
 *                         false=新页面从左侧滑入(手指右滑)
 * @retval      无
 */
void view_animation_gopage(uint16_t page_id, bool move_left);

/**
 * @brief       是否有切页转场进行中(横向滑动)
 * @retval      true=转场中
 */
bool view_animation_is_sliding(void);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /*VIEW_ANIMATION_H*/
