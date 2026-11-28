#include <stdint.h>
#include "config.h"
#include "stc8g1k08a.h"

/* 25 字节帧与两组 PPM 值均置于 XRAM，留出内部 RAM 给中断与栈。 */
static __xdata uint8_t sbus_frame[SBUS_FRAME_BYTES];
static __xdata uint16_t ppm_bank[2][PPM_CHANNELS];

static volatile __data uint8_t rx_ready;
static volatile __data uint8_t rx_pos;
static volatile __data uint8_t rx_phase;
static volatile __data uint8_t rx_byte;
static volatile __data uint8_t rx_parity;
static volatile __data uint8_t rx_bad;
static volatile __data uint8_t rx_corrupt;

static volatile __data uint8_t ppm_active;
static volatile __data uint8_t ppm_pending;
static volatile __data uint8_t ppm_enabled;
static volatile __data uint8_t ppm_phase;
static volatile __data uint8_t ppm_channel;
static volatile __data uint16_t scheduled_us;
static volatile __data uint32_t uptime_us;

static uint32_t last_legal_us;
static uint32_t last_good_us;
static uint32_t loss_history;
static uint8_t loss_count;
static uint8_t normal_streak;
static volatile __data uint8_t rssi_percent;
static uint16_t rssi_us;
static uint16_t channels[PPM_CHANNELS];

/* T0：12T、16 位非自动重载；硬件溢出后重装下一个事件。 */
static void timer0_schedule(uint16_t us)
{
    uint16_t count;
    uint16_t elapsed;
    /* T0 溢出后继续从 0 计数，用已过去的计数补偿 ISR 延迟。 */
    elapsed = ((uint16_t)TH0 << 8) | TL0;
    count = (uint16_t)(elapsed - (uint16_t)(us << 1) + TIMER0_RELOAD_COMP_TICKS);
    TR0 = 0;
    TH0 = (uint8_t)(count >> 8);
    TL0 = (uint8_t)count;
    scheduled_us = us;
    TR0 = 1;
}

/* 读取 T0 的逻辑时间；最长 4 ms 的量化误差由同步间隔决定。 */
static uint32_t clock_snapshot(void)
{
    uint32_t value;
    EA = 0;
    value = uptime_us;
    EA = 1;
    return value;
}

static void stop_output(void)
{
    EA = 0;
    ppm_enabled = 0;
    ppm_pending = 0;
    PPM_PIN = 0;
    EA = 1;
    rssi_us = PPM_MIN_US;
    rssi_percent = 0;
    loss_history = 0;
    loss_count = 0;
    normal_streak = 0;
}

/* 1 号向量 000BH，PPM 输出仅在 T0 中断内发生。 */
void timer0_isr(void) __interrupt(1) __using(1)
{
    uint16_t interval = scheduled_us;
    /* 先翻转输出再做 32 位计时，缩短各类边沿之间的软件延迟差。 */
    if (!ppm_enabled || ppm_phase == 0 || ppm_phase == 3) PPM_PIN = 0;
    else PPM_PIN = 1;
    uptime_us += interval;

    if (!ppm_enabled) {
        ppm_phase = 2;
        timer0_schedule(IDLE_TICK_US);
        return;
    }

    if (ppm_phase == 0) {             /* 正脉冲结束 */
        ppm_phase = 1;
        interval = ppm_bank[ppm_active][ppm_channel] - PPM_PULSE_US;
    } else if (ppm_phase == 1 && ppm_channel == PPM_CHANNELS - 1u) {
        /* CH12 的周期结束后另发一个 300 us 同步脉冲，否则 INAV 少解一通道。 */
        ppm_phase = 3;
        interval = PPM_PULSE_US;
    } else if (ppm_phase == 3) {
        ppm_phase = 2;
        interval = PPM_SYNC_US - PPM_PULSE_US;
    } else {
        if (ppm_phase == 2) {         /* 帧边界只交换缓冲区索引 */
            ppm_channel = 0;
            if (ppm_pending) {
                ppm_active ^= 1u;
                ppm_pending = 0;
            }
        } else {
            ++ppm_channel;
        }
        ppm_phase = 0;
        interval = PPM_PULSE_US;
    }
    timer0_schedule(interval);
}

/* 2 号向量 0013H：INT1 双边沿；标准反相 SBUS 的起始位是上升沿。 */
void int1_isr(void) __interrupt(2) __using(2)
{
    if (!SBUS_PIN || rx_ready) return;
    EX1 = 0;
    rx_phase = 0;
    rx_byte = 0;
    rx_parity = 0;
    rx_bad = 0;
    TH1 = (uint8_t)(0u - SBUS_BIT_TICKS);
    TL1 = (uint8_t)(0u - SBUS_HALF_BIT_TICKS);
    TR1 = 1;
}

/* 3 号向量 001BH：T1 1T/8 位自动重载，逐位采样 8E2。 */
void timer1_isr(void) __interrupt(3) __using(3)
{
    uint8_t bit;
    uint8_t value;

    if (rx_phase == 0) {
        if (!SBUS_PIN) rx_bad = 1;            /* 起始位必须为高 */
    } else if (rx_phase <= 8) {
        bit = (uint8_t)!SBUS_PIN;            /* SBUS 物理电平反相 */
        rx_byte >>= 1;                      /* 每位常数时间，避免可变移位循环 */
        if (bit) rx_byte |= 0x80u;
        rx_parity ^= bit;
    } else if (rx_phase == 9) {
        rx_parity ^= (uint8_t)!SBUS_PIN;     /* 偶校验 */
    } else if (SBUS_PIN) {
        rx_bad = 1;                          /* 两个停止位均为低 */
    }

    if (++rx_phase != 12u) return;
    TR1 = 0;
    IE1 = 0;                               /* 清除接收期间积累的 INT1 边沿标志 */
    EX1 = 1;                               /* 尽早接收下一字节的起始上升沿 */
    if (rx_bad || rx_parity) {
        rx_pos = 0;
        rx_corrupt = 1;
    } else {
        value = rx_byte;
        if (rx_pos == 0) {
            if (value == SBUS_HEADER) sbus_frame[rx_pos++] = value;
        } else {
            sbus_frame[rx_pos++] = value;
            if (rx_pos == SBUS_FRAME_BYTES) {
                EX1 = 0;
                rx_pos = 0;
                rx_ready = 1;
                return;                      /* 主循环处理完后再开放 INT1 */
            }
        }
    }
}

static uint16_t map_channel(uint16_t raw)
{
    if (raw <= SBUS_RAW_MIN) return PPM_MIN_US;
    if (raw >= SBUS_RAW_MAX) return PPM_MAX_US;
    return (uint16_t)(PPM_MIN_US +
        ((uint32_t)(raw - SBUS_RAW_MIN) * 1000u + 819u) / 1639u);
}

/* SBUS 的前 16 个通道均为连续 11 位 little-endian 位流。 */
static uint16_t unpack_channel(uint8_t ch)
{
    uint16_t bit_offset = (uint16_t)ch * 11u;
    uint8_t byte_offset = (uint8_t)(bit_offset >> 3);
    uint8_t shift = (uint8_t)(bit_offset & 7u);
    uint32_t bits = (uint32_t)sbus_frame[1u + byte_offset]
                  | ((uint32_t)sbus_frame[2u + byte_offset] << 8)
                  | ((uint32_t)sbus_frame[3u + byte_offset] << 16);
    return (uint16_t)((bits >> shift) & 0x07ffu);
}

static void queue_channels(void)
{
    uint8_t bank;
    uint8_t i;
    if (ppm_pending) return;                  /* 当前待切换组不可写 */
    bank = ppm_active ^ 1u;
    for (i = 0; i < PPM_CHANNELS; ++i) ppm_bank[bank][i] = channels[i];
    ppm_pending = 1;                          /* 单字节提交，帧内数据一致 */
}

static void record_loss(uint8_t lost)
{
    loss_count -= (uint8_t)((loss_history >> 31) & 1u);
    loss_history = (loss_history << 1) | (uint32_t)lost;
    loss_count += lost;
    /* 未满 32 帧的空位按成功帧处理，启动后 RSSI 可立即使用。 */
    rssi_percent = (uint8_t)((((uint16_t)(RSSI_WINDOW_BITS - loss_count) * 100u) + 16u) / RSSI_WINDOW_BITS);
    rssi_us = (uint16_t)(PPM_MIN_US +
        (((uint16_t)(RSSI_WINDOW_BITS - loss_count) * 1000u + 16u) / RSSI_WINDOW_BITS));
    channels[PPM_CHANNELS - 1u] = rssi_us;
}

static void process_frame(void)
{
    uint8_t flags;
    uint8_t i;
    uint32_t now;

    /* 帧头已在接收 ISR 校验，此处核实帧尾和保留标志位。 */
    if (sbus_frame[0] != SBUS_HEADER || sbus_frame[24] != SBUS_FOOTER ||
        (sbus_frame[23] & 0xf0u)) {
        normal_streak = 0;
        return;
    }

    now = clock_snapshot();
    flags = sbus_frame[23];
    last_legal_us = now;
    if (flags & SBUS_FLAG_FAILSAFE) {
        stop_output();                     /* bit3 只执行保护，不进入 RSSI 窗口 */
        return;
    }

    record_loss((uint8_t)((flags & SBUS_FLAG_LOST) != 0));
    if (flags & SBUS_FLAG_LOST) {
        normal_streak = 0;                  /* 短时丢帧保持 CH1~CH11 */
    } else {
        last_good_us = now;
        if (normal_streak < RECOVERY_GOOD_FRAMES) ++normal_streak;
        for (i = 0; i < PPM_CHANNELS - 1u; ++i)
            channels[i] = map_channel(unpack_channel(i));
    }

    if (!ppm_enabled && normal_streak >= RECOVERY_GOOD_FRAMES) {
        /* 新一轮输出首帧直接使用完整的最新通道组。 */
        for (i = 0; i < PPM_CHANNELS; ++i) ppm_bank[ppm_active][i] = channels[i];
        ppm_channel = 0;
        ppm_phase = 2;
        ppm_enabled = 1;
    } else if (ppm_enabled) {
        queue_channels();
    }
}

static void hardware_init(void)
{
    uint8_t i;
    EA = 0;
    PPM_PIN = 0;
    /* P3.3 高阻输入、P3.0 推挽输出；P3.1 保持 ISP TXD 默认模式。 */
    P3M1 = (P3M1 & (uint8_t)~0x09u) | 0x08u;
    P3M0 = (P3M0 & (uint8_t)~0x09u) | 0x01u;
    P_SW2 |= 0x80u;
    P3PU &= (uint8_t)~0x08u;           /* 禁止 P3.3 内部上拉 */
    P3IE |= 0x08u;                     /* 打开 P3.3 数字输入 */
    CLKDIV = 0x00u;                    /* IRC 不分频；频率须由 ISP 设为 24 MHz */
    P_SW2 &= (uint8_t)~0x80u;

    for (i = 0; i < PPM_CHANNELS; ++i) {
        channels[i] = 1500u;
        ppm_bank[0][i] = 1500u;
        ppm_bank[1][i] = 1500u;
    }
    channels[PPM_CHANNELS - 1u] = PPM_MIN_US;
    ppm_bank[0][PPM_CHANNELS - 1u] = PPM_MIN_US;
    ppm_bank[1][PPM_CHANNELS - 1u] = PPM_MIN_US;
    rssi_us = PPM_MIN_US;
    rssi_percent = 0;

    TMOD = 0x21u;                     /* T1 mode2，T0 mode1 */
    AUXR = (AUXR & (uint8_t)~0xc0u) | 0x40u; /* T1=1T, T0=12T */
    IT1 = 0;                          /* INT1 双边沿，ISR 筛选高电平 */
    IE1 = 0;
    IP = 0x0au;                       /* T1:3，INT1:2，T0:1 */
    IPH = 0x0cu;
    ppm_phase = 2;
    timer0_schedule(IDLE_TICK_US);
    ET0 = 1;
    ET1 = 1;
    EX1 = 1;
    WDT_CONTR = 0x20u | WDT_PRESCALE;
    EA = 1;
}

void main(void)
{
    uint32_t now;
    hardware_init();
    for (;;) {
        if (rx_corrupt) {
            EA = 0;
            rx_corrupt = 0;
            EA = 1;
            normal_streak = 0;
        }
        if (rx_ready) {
            process_frame();
            rx_ready = 0;
            EX1 = 1;
        }
        now = clock_snapshot();
        if (ppm_enabled &&
            ((uint32_t)(now - last_legal_us) >= NO_FRAME_TIMEOUT_US ||
             (uint32_t)(now - last_good_us) >= LOST_TIMEOUT_US))
            stop_output();
        WDT_CONTR |= 0x10u;
    }
}
