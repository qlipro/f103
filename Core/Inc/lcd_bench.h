#ifndef INC_LCD_BENCH_H_
#define INC_LCD_BENCH_H_

/* 1 = 编译进 LCD 刷屏性能测量（临时诊断代码，测完改 0 或删除） */
#define LCD_BENCH 0

/* 用 DWT 周期计数器测一遍刷屏耗时，结果从 USART2(115200) 输出 */
void LCD_Bench(void);

#endif /* INC_LCD_BENCH_H_ */
