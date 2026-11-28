#ifndef STC8G1K08A_H
#define STC8G1K08A_H

/* 寄存器地址来自 STC8G 系列技术手册中 STC8G1K08A 的 SFR 表。 */
__sfr __at(0x88) TCON;
__sfr __at(0x89) TMOD;
__sfr __at(0x8a) TL0;
__sfr __at(0x8b) TL1;
__sfr __at(0x8c) TH0;
__sfr __at(0x8d) TH1;
__sfr __at(0x8e) AUXR;
__sfr __at(0xa8) IE;
__sfr __at(0xb0) P3;
__sfr __at(0xb1) P3M1;
__sfr __at(0xb2) P3M0;
__sfr __at(0xb7) IPH;
__sfr __at(0xb8) IP;
__sfr __at(0xba) P_SW2;
__sfr __at(0xc1) WDT_CONTR;

__sbit __at(0x8a) IT1;
__sbit __at(0x8b) IE1;
__sbit __at(0x8c) TR0;
__sbit __at(0x8e) TR1;
__sbit __at(0xa9) ET0;
__sbit __at(0xaa) EX1;
__sbit __at(0xab) ET1;
__sbit __at(0xaf) EA;
__sbit __at(0xb0) PPM_PIN;
__sbit __at(0xb3) SBUS_PIN;

/* 扩展寄存器须先置 P_SW2.EAXFR。 */
#define P3PU (*(__xdata volatile unsigned char *)0xfe13)
#define P3IE (*(__xdata volatile unsigned char *)0xfe33)
#define CLKDIV (*(__xdata volatile unsigned char *)0xfe01)

#endif
