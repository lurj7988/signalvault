#pragma once

#include "rf_control.h"

/**
 * F115 发射模块硬件调试工具
 *
 * 测试层级：
 * 1. f115_test_gpio_toggle  — GPIO 翻转，万用表验证连线
 * 2. f115_test_carrier      — 持续拉高，发射载波，用接收模块验证
 * 3. f115_test_send_pt2262  — RMT 发送 PT2262 编码，完整链路测试
 * 4. f115_test_send_pulse   — RMT 发送原始方波，验证 RMT 通道
 */

/**
 * @brief GPIO 电平翻转测试，用万用表测 F115 DATA 引脚
 */
void f115_test_gpio_toggle(int tx_gpio, int count);

/**
 * @brief 持续发射载波（DATA 拉高），用另一个接收模块或收音机验证
 */
void f115_test_carrier(int tx_gpio, uint32_t duration_ms);

/**
 * @brief 通过 RMT 发送 PT2262 编码，完整链路测试
 */
void f115_test_send_pt2262(rf_control_t *rf, uint16_t code, int repeat);

/**
 * @brief 通过 RMT 发送原始方波脉冲，验证 RMT TX 通道
 */
void f115_test_send_pulse(rf_control_t *rf, uint32_t pulse_us, int count);

/**
 * @brief 运行全部 F115 测试（自动依次执行 1-4）
 */
void f115_test_all(rf_control_t *rf, int tx_gpio);
