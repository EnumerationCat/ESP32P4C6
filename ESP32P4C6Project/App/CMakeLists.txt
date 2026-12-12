set(src_dirs
				 UIPage/user_home_page/user_home_page.c
				 UIPage/user_one_page/user_one_page.c
				 UIPage/negative_page/negative_page.c
				 UIPage/shell_page/shell_page.c
				 UIPage/video_page/video_page.c
				 UIPage/usb_disk_page/usb_disk_page.c
				 UIPage/recorder_page/recorder_page.c
				 UIPage/recorder_play_page/recorder_play_page.c
				 UIPage/wifi_page/wifi_page.c
				 UIPage/camera_page/camera_page.c
				 UIPage/remote_cam_page/remote_cam_page.c
				 UIPage/setting_page/setting_page.c
				 UIComp/card.c
				 Framework/POPUP/popup_notice.c
				 Framework/POPUP/popup_confirm.c
				 Framework/POPUP/popup_toast.c
				 Framework/Manage/popup_manager.c
				 Framework/Manage/list_head.c
				 Framework/Manage/page_manager.c
				 Framework/Manage/page_init.c
				 Framework/View/view_bind.c
				 Framework/View/anim/view_animation.c
				 Framework/View/gesture/view_swipe_horizontal.c
				 Framework/View/gesture/view_edge_back.c
				 Framework/View/gesture/view_swipe_vertical.c
				 Framework/View/view_gesture.c
				 Framework/Service/app_event.c
				 Framework/Service/recorder_event_service.c
				 Framework/Service/wifi_event_service.c
				 Framework/Service/camera_event_service.c
				 Framework/Service/video_event_service.c
				 Framework/Model/shell_core_model.c
				 Framework/Shell/command.c
				 Framework/Model/wifi_scan_model.c
				 Framework/Model/camera_stream_model.c
				 Framework/Model/file_list_model.c
)

set(include_dirs
				 Framework
				 Framework/Model
				 Framework/Shell
				 Framework/View
				 Framework/Manage
				 Framework/POPUP
				 Framework/Service
				 UIPage/shell_page
				 UIPage/user_home_page
				 UIPage/user_one_page
				 UIPage/negative_page
				 Framework/View/gesture
				 Framework/View/anim
				 UIPage/video_page
				 UIPage/usb_disk_page
				 UIPage/recorder_page
				 UIPage/recorder_play_page
				 UIPage/wifi_page
				 UIPage/camera_page
				 UIPage/remote_cam_page
				 UIPage/setting_page
				 UIComp
)

set(requires driver
			 esp_lcd
			 esp_driver_uart
			 esp_driver_jpeg
			 esp_wifi
			 esp_event
			 esp_http_server
			 cjson
			 spiffs
			 mqtt
			 app_update
			 lwip
			 BSP
			 Middlewares
)

idf_component_register(SRCS ${src_dirs}
					   INCLUDE_DIRS ${include_dirs}
					   REQUIRES ${requires}
)

component_compile_options(-ffast-math -O3 -Wno-error=format=-Wno-format -Wno-error=cast-function-type)
