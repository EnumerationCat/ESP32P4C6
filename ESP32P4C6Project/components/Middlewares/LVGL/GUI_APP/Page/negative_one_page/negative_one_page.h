/**
 * @file negative_one_page.h
 * @brief 负一屏页面: 从任意页面下拉打开, 覆盖在上一层之上; 返回回到上一层
 *
 * 与其它页面一样是普通 view_t, 由 page_manager 管理:
 *  打开/关闭 -> view_neg_drawer 接管(页面屏幕跟手拖拽, 松手吸附, 提交走 gopage);
 *  返回 -> 边缘返回/上滑, 本页 on_click("back") 触发 view_neg_drawer_request_close()。
 */

#ifndef NEGATIVE_ONE_PAGE_H
#define NEGATIVE_ONE_PAGE_H

#ifdef __cplusplus
extern "C" {
#endif

#define NEGATIVE_ONE_PAGE_ID    11      /* 页面ID(page_manager注册表主键) */

/**
 * @brief       注册负一屏页面(幂等)
 * @param       无
 * @retval      无
 */
void negative_one_page_init(void);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* NEGATIVE_ONE_PAGE_H */
