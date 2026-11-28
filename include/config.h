#ifndef CONFIG_H
#define CONFIG_H

/* 所有时间均以微秒为单位，时钟必须在 ISP 下载时设为 24 MHz IRC。 */
#define FOSC_HZ                  24000000UL
#define SBUS_BAUD                100000UL
#define SBUS_BIT_TICKS           240u      /* T1 为 1T，10 us */
#define SBUS_HALF_BIT_TICKS      120u      /* 起始位中央 */
#define SBUS_FRAME_BYTES         25u
#define SBUS_HEADER              0x0fu
#define SBUS_FOOTER              0x00u
#define SBUS_FLAG_LOST           0x04u
#define SBUS_FLAG_FAILSAFE       0x08u
#define SBUS_RAW_MIN             172u
#define SBUS_RAW_MAX             1811u

#define PPM_CHANNELS            12u
#define PPM_MIN_US               1000u
#define PPM_MAX_US               2000u
#define PPM_PULSE_US             300u
#define PPM_SYNC_US              4000u
#define IDLE_TICK_US             1000u
#define TIMER0_RELOAD_COMP_TICKS  0u       /* 实机测量后可微调 T0 重装停表开销 */

#define RSSI_WINDOW_BITS         32u
#define RECOVERY_GOOD_FRAMES     5u
#define NO_FRAME_TIMEOUT_US      100000UL
#define LOST_TIMEOUT_US          1200000UL
#define WDT_PRESCALE             5u       /* 24 MHz 时约 1.05 s */

#if FOSC_HZ != 24000000UL || SBUS_BAUD != 100000UL
#error Timer constants require 24 MHz and 100000 bps.
#endif
#if PPM_CHANNELS * PPM_MIN_US + PPM_SYNC_US != 16000u
#error PPM frame minimum must be 16 ms.
#endif
#if PPM_CHANNELS * PPM_MAX_US + PPM_SYNC_US != 28000u
#error PPM frame maximum must be 28 ms.
#endif

#endif
