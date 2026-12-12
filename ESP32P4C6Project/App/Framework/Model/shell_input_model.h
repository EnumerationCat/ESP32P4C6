/**
 * @file shell_input_model.h
 * @brief 串口输入源(model): 安装UART0驱动并把收到的字节投递给shell_core
 */

#ifndef SHELL_INPUT_MODEL_H
#define SHELL_INPUT_MODEL_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief       通过BSP安装UART0驱动并启动采集任务
 * @note        在 shell_core_init() 之后调用; UART硬件参数配置在BSP层(uart_device_init),
 *              本层只负责取字节并通过 shell_core_input_push_wait() 投递给shell任务
 * @param       无
 * @retval      无
 */
void shell_input_model_init(void);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* SHELL_INPUT_MODEL_H */
