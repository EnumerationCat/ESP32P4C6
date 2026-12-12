/**
 * @file setting_page.h
 * @brief 设置页: 用 Card 组件搭建的开关列表(测试 Card 组件)
 *
 * 与其它页面相同的 view_t + page_manager 生命周期。
 * 页面内用 Comp/card 组件创建若干"描述文本+开关"卡片, 切换开关时在底部
 * 状态栏显示最近一次变化, 左右边缘滑动返回主界面。
 */

#ifndef SETTING_PAGE_H
#define SETTING_PAGE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SETTING_PAGE_ID     10      /* 页面ID(page_manager注册表主键) */

/**
 * @brief       注册设置页到page_manager(可重复调用)
 * @note        不调用LVGL接口, 可在lv_init()之前调用
 * @param       无
 * @retval      无
 */
void setting_page_init(void);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* SETTING_PAGE_H */
