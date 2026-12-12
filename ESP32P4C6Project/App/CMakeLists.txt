set(src_dirs
				 Page/user_home_page/user_home_page.c
				 Page/user_one_page/user_one_page.c
				 Page/negative_page/negative_page.c
				 Page/shell_page/shell_page.c
				 Page/video_page/video_page.c
				 Page/usb_disk_page/usb_disk_page.c
				 Page/recorder_page/recorder_page.c
				 Page/recorder_play_page/recorder_play_page.c
				 Page/wifi_page/wifi_page.c
				 Page/camera_page/camera_page.c
				 Page/remote_cam_page/remote_cam_page.c
				 Page/setting_page/setting_page.c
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
				 Framework/shell_core.c
				 Framework/command.c
				 Framework/Model/shell_input_model.c
				 Framework/Model/wifi_scan_model.c
				 Framework/Model/camera_stream_model.c
				 Framework/Model/file_list_model.c
)

set(include_dirs
				 Framework
				 Framework/Model
				 Framework/View
				 Framework/Manage
				 Framework/POPUP
				 Framework/Service
				 Page/shell_page
				 Page/user_home_page
				 Page/user_one_page
				 Page/negative_page
				 Framework/View/gesture
				 Framework/View/anim
				 Page/video_page
				 Page/usb_disk_page
				 Page/recorder_page
				 Page/recorder_play_page
				 Page/wifi_page
				 Page/camera_page
				 Page/remote_cam_page
				 Page/setting_page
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
