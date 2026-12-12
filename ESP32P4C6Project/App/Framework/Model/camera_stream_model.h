/**
 * @file camera_stream_model.h
 * @brief 摄像头采集数据层(model): 双缓冲采集任务
 *
 * 分层约定:
 *  - 本层不发布 app_event, 采集异常经 camera_stream_error_cb_t 回调上报,
 *    由 Framework/Service/camera_event_service 桥接成 "cam_error" 事件;
 *  - 采集任务(core 0)循环 mipi_cam_frame_read() 把画面写入"非显示中"的缓冲,
 *    同时更新 ready 下标; 任务内不触碰任何 LVGL 对象;
 *  - 消费者(LVGL 任务)用 camera_stream_model_take_frame() 取走最新帧交给 lv_img,
 *    本层只保证"正在显示的缓冲"和"ready 的缓冲"不会被采集任务覆盖。
 *
 * 页面职责只剩显示和订阅事件, 不再持有采集任务/缓冲。
 */

#ifndef CAMERA_STREAM_MODEL_H
#define CAMERA_STREAM_MODEL_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief       开流 + 分配双缓冲 + 启动采集任务(幂等)
 * @param       无
 * @retval      true:采集已启动(或已在运行); false:摄像头不可用/内存不足
 */
bool camera_stream_model_start(void);

/**
 * @brief       停止采集任务并关流(阻塞到任务自行收尾)
 * @param       无
 * @retval      无
 */
void camera_stream_model_stop(void);

/**
 * @brief       查询图像尺寸(即面板分辨率)
 * @param       w/h: 输出尺寸; 需在 camera_stream_model_start 成功后调用
 * @retval      true:有效
 */
bool camera_stream_model_frame_size(uint16_t *w, uint16_t *h);

/**
 * @brief       单帧字节数(RGB565)
 * @param       无
 * @retval      字节数; 未启动时返回 0
 */
uint32_t camera_stream_model_frame_bytes(void);

/**
 * @brief       取最新帧(只能在 LVGL 任务中调用)
 * @param       无
 * @retval      NULL:暂无新帧; 否则为可直接作 lv_img 数据源的缓冲
 */
const void *camera_stream_model_take_frame(void);

/**
 * @brief       每采集到一帧时回调(在采集任务上下文执行, 必须尽快返回)
 * @param       rgb565: 帧缓冲(面板分辨率 RGB565); w/h: 尺寸
 * @note        回调期间持有内部互斥锁, 不得阻塞; 传 NULL 取消并等待进行中的回调返回。
 */
typedef void (*camera_stream_frame_cb_t)(const void *rgb565, uint16_t w, uint16_t h);

/**
 * @brief       注册/取消帧回调
 * @param       cb: NULL 表示取消
 */
void camera_stream_model_set_frame_cb(camera_stream_frame_cb_t cb);

/**
 * @brief       采集异常回调(连续取帧失败到阈值时触发一次, 采集任务上下文)
 * @param       cb: NULL 表示不关心
 * @note        必须在 camera_stream_model_start 之前设置, 运行期间不修改。
 */
typedef void (*camera_stream_error_cb_t)(void);

/**
 * @brief       注册/取消异常回调
 * @param       cb: NULL 表示取消
 */
void camera_stream_model_set_error_cb(camera_stream_error_cb_t cb);

#ifdef __cplusplus
}
#endif

#endif /* CAMERA_STREAM_MODEL_H */
