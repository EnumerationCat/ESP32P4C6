/**
 * @file remote_cam_page.h
 * @brief 远程摄像头页面: 显示 iot_tcp_cam_pull_service 收到的另一台 ESP32-CAM 画面
 */

#ifndef __REMOTE_CAM_PAGE_H
#define __REMOTE_CAM_PAGE_H

#define REMOTE_CAM_PAGE_ID   12      /* 页面ID(page_manager注册表主键) */

void remote_cam_page_init(void);

#endif /* __REMOTE_CAM_PAGE_H */
