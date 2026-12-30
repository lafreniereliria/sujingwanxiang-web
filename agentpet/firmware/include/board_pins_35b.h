#pragma once
/**
 * 微雪 Waveshare ESP32-S3-Touch-LCD-3.5B (QSPI AXS15231B) 核验引脚定义
 * 对照官方原理图: ESP32-S3-Touch-LCD-3.5B-Schematic.pdf
 */

// ---------------- 显示屏 (AXS15231B, 320x480, 4-line QSPI) ----------------
constexpr int LCD_WIDTH     = 320;
constexpr int LCD_HEIGHT    = 480;
constexpr int LCD_QSPI_CS   = 12;
constexpr int LCD_QSPI_CLK  = 5;
constexpr int LCD_QSPI_D0   = 1;
constexpr int LCD_QSPI_D1   = 2;
constexpr int LCD_QSPI_D2   = 3;
constexpr int LCD_QSPI_D3   = 4;
constexpr int LCD_BL_PIN    = 6;   // PWM 背光调光

// ---------------- 共享 I2C 总线 (Touch / TCA9554 / AXP2101 / ES8311 / QMI8658 / RTC) ----------------
constexpr int I2C_SDA_PIN   = 8;
constexpr int I2C_SCL_PIN   = 7;
constexpr uint8_t I2C_ADDR_TCA9554 = 0x20; // Pin 1 = LCD & Touch 复位
constexpr uint8_t I2C_ADDR_TOUCH   = 0x3B; // AXS15231B 集成电容触控
constexpr uint8_t I2C_ADDR_AXP2101 = 0x34; // 锂电池充放电与电量管理
constexpr uint8_t I2C_ADDR_ES8311  = 0x18; // 音频编解码
constexpr uint8_t I2C_ADDR_QMI8658 = 0x6B; // 六轴陀螺仪
constexpr uint8_t I2C_ADDR_RTC     = 0x51; // PCF85063 硬件时钟

constexpr uint8_t TCA_PIN_LCD_RST  = 1;
constexpr uint8_t TCA_PIN_PA_CTRL  = 7; // 高电平使能 NS4150B 功放

// ---------------- 音频 I2S (ES8311 + 8Ω 2W 腔体喇叭) ----------------
constexpr int I2S_MCLK_PIN   = 44; // 3.5B 通过 R61 连接 ESP_RXD；GPIO12 是 LCD_CS
constexpr int I2S_SCLK_PIN   = 13;
constexpr int I2S_ASDOUT_PIN = 14;
constexpr int I2S_LRCK_PIN   = 15;
constexpr int I2S_DSDIN_PIN  = 16;

// ---------------- 2.54mm 扩展排座外设 (无摄像头时 GPIO 17/18 完全空闲) ----------------
constexpr int PIN_WS2812B    = 17; // 顶部弧形柔光导光柱 (5 颗 WS2812B 5V)
constexpr int NUM_LEDS       = 5;
constexpr int PIN_SIDE_BTN   = 18; // 右侧暖杏橘实体药丸按键 (INPUT_PULLUP, 低电平触发)
