/**
 * @file user_one_page.h
 * @brief 弹窗测试页(user_one_page): 与主界面同级, 从主界面左滑进入
 *
 * 页面本身是 view_t(Framework/View/view.h), 注册到 page_manager 后按ID切换:
 *   manager_gopage(USER_ONE_PAGE_ID) 进入/恢复本页
 * 主界面左滑 -> 本页, 本页右滑 -> 主界面(USER_HOME_PAGE_ID)。
 */

#ifndef USER_ONE_PAGE_H
#define USER_ONE_PAGE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**********************
 *      DEFINES
 **********************/
#define USER_ONE_PAGE_ID   9       /* 页面ID(page_manager注册表主键) */

/**********************
 * GLOBAL PROTOTYPES
 **********************/

/**
 * @brief       注册弹窗测试页到page_manager(可重复调用)
 * @note        不调用LVGL接口, 可在lv_init()之前调用
 * @param       无
 * @retval      无
 */
void user_one_page_init(void);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /*USER_ONE_PAGE_H*/
