/*
 * printf.c
 *
 *  Created on: 2026年3月5日
 *      Author: jt
 */

#include "printf.h"
#include "LCD.h"
#include "cursor.h"
#include "spi.h"
#include <stdarg.h>
#include <stdio.h>






// ==================== 内部辅助函数 ====================

/**
 * @brief 在指定物理位置显示单个字符（不修改历史记录）
 */
void LCD_ShowChar(uint8_t x, uint8_t y, char ch,
                          uint16_t color, uint16_t bg_color,
                          const ASCIIFont *font) {
    if (!font) return;

    uint8_t char_width = font->w;
    uint8_t char_height = font->h;
    uint8_t bytes_per_char = char_height;

    // 处理不可见字符
    if (ch < 32 || ch > 126) {
        ch = '?';
    }

    // 设置显示窗口
    set_window(x, y, x + char_width - 1, y + char_height - 1);

    // 获取字模数据指针
    uint8_t (*font_data)[bytes_per_char] = (uint8_t (*)[bytes_per_char])font->chars;

    uint8_t high = color >> 8;
    uint8_t low = color & 0xFF;
    uint8_t bg_high = bg_color >> 8;
    uint8_t bg_low = bg_color & 0xFF;

    // 计算缓冲区大小并分配
    uint16_t buffer_size = char_width * char_height * 2;
    uint8_t buffer[buffer_size];
    uint16_t idx = 0;

    for (uint8_t row = 0; row < char_height; row++) {
        for (uint8_t col = 0; col < char_width; col++) {
            uint8_t row_data = font_data[ch - 32][row];
            uint8_t bit_mask = (char_width == 6) ? (0x40 >> col) : (0x80 >> col);

            if (row_data & bit_mask) {
                buffer[idx++] = high;
                buffer[idx++] = low;
            } else {
                buffer[idx++] = bg_high;
                buffer[idx++] = bg_low;
            }
        }
    }

    // 发送数据
    DC_SET1();
    CS_SET0();
    HAL_SPI_Transmit(&hspi2, buffer, buffer_size, HAL_MAX_DELAY);
    CS_SET1();
}



// ==================== 核心同步函数 ====================

void LCD_SyncCursor(void) {
    if (!lcd_ctx.font) return;

    uint8_t char_width = lcd_ctx.font->w;
    uint8_t char_height = lcd_ctx.font->h;

    // 1. 边界检查
    if (lcd_ctx.current_line >= MAX_HISTORY_LINES) {
        lcd_ctx.current_line = MAX_HISTORY_LINES - 1;
    }

    if (lcd_ctx.current_line_pos > lcd_ctx.max_charsperline) {
        lcd_ctx.current_line_pos = lcd_ctx.max_charsperline;
    }

    // 2. 确保字符串终止
//    lcd_ctx.history[lcd_ctx.current_page][lcd_ctx.current_line][lcd_ctx.current_line_pos] = '\0';

    // 3. 计算当前行在显示区域中的位置
    int16_t display_line = lcd_ctx.current_line - lcd_ctx.history_head;

    if (display_line >= 0 && display_line < lcd_ctx.line_count) {
        // 当前行在显示区域内
        lcd_ctx.cursor_y = lcd_ctx.start_y + display_line * char_height;
    } else
    	// 当前行不在显示区域，自动调整 history_head
    	if (lcd_ctx.current_line < lcd_ctx.history_head) {
        // 当前行在显示区域上方，自动滚动
        lcd_ctx.history_head = lcd_ctx.current_line;
        lcd_ctx.cursor_y = lcd_ctx.start_y;
    } else {
        // 当前行在显示区域下方，自动滚动

        if (lcd_ctx.history_count > lcd_ctx.line_count) {
            lcd_ctx.history_head = lcd_ctx.current_line - lcd_ctx.line_count + 1;
        } else {
            lcd_ctx.history_head = 0;
        }
        lcd_ctx.cursor_y = lcd_ctx.start_y + (lcd_ctx.line_count - 1) * char_height;
    }


    // 4. 更新X坐标
    lcd_ctx.cursor_x = LEFT_MARGIN + lcd_ctx.current_line_pos * char_width;
}

void LCD_RefreshDisplay(void) {
    if (!lcd_ctx.font) return;

    uint8_t char_width = lcd_ctx.font->w;
    uint8_t char_height = lcd_ctx.font->h;

    // 调整history_head
    if (lcd_ctx.history_count > lcd_ctx.line_count) {
        if (lcd_ctx.history_head > lcd_ctx.history_count - lcd_ctx.line_count) {
            lcd_ctx.history_head = lcd_ctx.history_count - lcd_ctx.line_count;
        }
    } else {
        lcd_ctx.history_head = 0;
    }

    // 清除显示区域
    LCD_ClearArea(LEFT_MARGIN, lcd_ctx.start_y,
                  lcd_ctx.width, lcd_ctx.height, lcd_ctx.bg_color);

    // 显示历史记录

    for (uint8_t i = 0; i < lcd_ctx.line_count; i++) {
        uint16_t history_idx = lcd_ctx.history_head + i;
        if (history_idx >= lcd_ctx.history_count) break;

        char *line = lcd_ctx.history[lcd_ctx.current_page][history_idx];
        if (line[0] == '\0') continue;

        uint8_t y = lcd_ctx.start_y + i * char_height;

        for (uint8_t j = 0; j < lcd_ctx.max_charsperline && line[j] != '\0'; j++) {
            uint8_t x = LEFT_MARGIN + j * char_width;
            LCD_ShowChar(x, y, line[j],
                          lcd_ctx.text_color, lcd_ctx.bg_color, lcd_ctx.font);
        }
    }

    // 同步光标位置
//    LCD_SyncCursor();

}

// ==================== 历史记录操作函数 ====================

/* 满行插入：插入 ch，溢出的字符逐行往后挤；返回 0 表示页面满、放不下。
 * out_line / out_pos 返回插入完成后光标应在的位置。 */
static uint8_t LCD_ReflowInsert(uint16_t line, uint8_t col, char ch,
                                uint16_t *out_line, uint8_t *out_pos)
{
    uint16_t page = lcd_ctx.current_page;
    uint8_t max = lcd_ctx.max_charsperline;
    char carry = ch;
    uint8_t shifted = 0;

    // 预判会不会挤到页面末尾之外：从插入行到页尾全是满行
    uint8_t need_new = 1;
    for (uint16_t l = line; l < lcd_ctx.history_count; l++) {
        if (strlen(lcd_ctx.history[page][l]) < max) {
            need_new = 0;
            break;
        }
    }
    if (need_new) {
        if (page != 0) {
            return 0;                 // 正式页满：放不下
        }
        if (lcd_ctx.history_count >= MAX_HISTORY_LINES && line == 0) {
            return 0;                 // 草稿页满且正在改最旧那行：不能把它丢了
        }
    }

    for (uint16_t l = line; ; l++) {
        char *ln = lcd_ctx.history[page][l];
        uint8_t len = (uint8_t)strlen(ln);
        uint8_t at = (l == line) ? col : 0;

        // 插入 carry
        memmove(&ln[at + 1], &ln[at], (size_t)(len - at) + 1);
        ln[at] = carry;

        if (strlen(ln) <= max) {
            break;                    // 这行装得下，结束
        }

        // 第 9 个字符往下一行挤
        carry = ln[max];
        ln[max] = '\0';

        if (l + 1 < lcd_ctx.history_count) {
            continue;
        }

        // 已经到页尾：新开一行
        if (lcd_ctx.history_count < MAX_HISTORY_LINES) {
            uint16_t nl = lcd_ctx.history_count++;
            lcd_ctx.history[page][nl][0] = carry;
            lcd_ctx.history[page][nl][1] = '\0';
            break;
        }

        // 草稿页满：丢掉最旧一行，整体上移
        for (uint16_t i = 1; i < lcd_ctx.history_count; i++) {
            strcpy(lcd_ctx.history[page][i - 1], lcd_ctx.history[page][i]);
        }
        char *last = lcd_ctx.history[page][lcd_ctx.history_count - 1];
        last[0] = carry;
        last[1] = '\0';
        if (lcd_ctx.history_head > 0) {
            lcd_ctx.history_head--;
        }
        shifted = 1;
        break;
    }

    // 光标：插在行内就停在原行下一格；插在行尾（pos==max）则跟到下一行开头
    if (out_line) {
        *out_line = (uint16_t)((col < max ? line : line + 1) - shifted);
    }
    if (out_pos) {
        *out_pos = (col < max) ? (uint8_t)(col + 1) : 1;
    }
    return 1;
}

void LCD_InsertChar(char ch) {
    if (!lcd_ctx.font) return;

    char *line = lcd_ctx.history[lcd_ctx.current_page][lcd_ctx.current_line];
    uint8_t len = (uint8_t)strlen(line);
    uint8_t pos = lcd_ctx.current_line_pos;

    if (len >= lcd_ctx.max_charsperline) {
        if (pos >= lcd_ctx.max_charsperline &&
            lcd_ctx.current_line >= lcd_ctx.history_count - 1) {
            // 页面最后一行的行尾继续输出：走正常换行（草稿页滚动 / 正式页翻页）
            LCD_NewLine();
            line = lcd_ctx.history[lcd_ctx.current_page][lcd_ctx.current_line];
            len = 0;
            pos = 0;
        } else {
            // 满行：把后面的字符整体往后挤
            uint16_t new_line;
            uint8_t new_pos;

            if (pos > lcd_ctx.max_charsperline) {
                pos = lcd_ctx.max_charsperline;
            }
            if (!LCD_ReflowInsert(lcd_ctx.current_line, pos, ch,
                                  &new_line, &new_pos)) {
                LCD_SyncCursor();
                return;               // 页面满，放不下
            }
            lcd_ctx.current_line = new_line;
            lcd_ctx.current_line_pos = new_pos;
            LCD_SyncCursor();
            LCD_RefreshDisplay();     // 后面的行可能整体挪了位
            return;
        }
    } else if (pos >= lcd_ctx.max_charsperline) {
        // 光标停在行尾空白（行未满）：最多补到最后一个可见格
        pos = lcd_ctx.max_charsperline - 1;
    }

    lcd_ctx.current_line_pos = pos;

    // 光标停在原文本末尾之外：先把中间补成空格，字符才能落在那个位置
    if (pos > len) {
        for (uint8_t i = len; i < pos; i++) {
            line[i] = ' ';
        }
        len = pos;
        line[len] = '\0';
    }

    {
        uint8_t col = pos;
        uint8_t mid = (col < len);    // 是否插在文本中间

        // 真正的插入：col 之后的文本（含结尾 '\0'）整体右移一格
        memmove(&line[col + 1], &line[col], (size_t)(len - col) + 1);
        line[col] = ch;
        lcd_ctx.current_line_pos++;

        uint16_t old_head = lcd_ctx.history_head;

        // 同步并显示
        LCD_SyncCursor();

        int16_t row = (int16_t)lcd_ctx.current_line - (int16_t)lcd_ctx.history_head;
        if (mid || lcd_ctx.history_head != old_head ||
            row < 0 || row >= lcd_ctx.line_count) {
            LCD_RefreshDisplay();     // 中间插入时后半行都变了
        } else {
            LCD_ShowChar(LEFT_MARGIN + col * lcd_ctx.font->w,
                         lcd_ctx.start_y + row * lcd_ctx.font->h,
                         ch, lcd_ctx.text_color, lcd_ctx.bg_color, lcd_ctx.font);
        }
    }
}

void LCD_Backspace(void) {
    if (!lcd_ctx.font) return;

    if (lcd_ctx.current_line_pos > 0) {
        // 当前行退格：删掉光标前一个字符，后面的文本整体左移（支持中间退格）
        char *line = lcd_ctx.history[lcd_ctx.current_page][lcd_ctx.current_line];
        uint8_t len = (uint8_t)strlen(line);
        uint8_t pos = lcd_ctx.current_line_pos;

        if (pos > len) {
            // 光标停在文本末尾之外的空白处：只左移，不删任何文本
            lcd_ctx.current_line_pos = pos - 1;
        } else {
            uint8_t was_full = (len >= lcd_ctx.max_charsperline);
            memmove(&line[pos - 1], &line[pos], (size_t)(len - pos) + 1);
            lcd_ctx.current_line_pos = pos - 1;

            // 原来这行是满的：后面的文本整体前移一格补上空位
            if (was_full) {
                uint16_t l = lcd_ctx.current_line;
                uint8_t page = lcd_ctx.current_page;

                while (l + 1 < lcd_ctx.history_count) {
                    char *cur = lcd_ctx.history[page][l];
                    char *nxt = lcd_ctx.history[page][l + 1];
                    uint8_t clen = (uint8_t)strlen(cur);
                    uint8_t nlen = (uint8_t)strlen(nxt);

                    if (clen >= lcd_ctx.max_charsperline || nlen == 0) {
                        break;
                    }
                    cur[clen] = nxt[0];
                    cur[clen + 1] = '\0';
                    memmove(nxt, nxt + 1, nlen);
                    l++;
                    if (nlen < lcd_ctx.max_charsperline) {
                        break;    // 被借的行本来没满，说明到这里为止
                    }
                }

                // 末尾被搬空的行回收
                while (lcd_ctx.history_count > 1 &&
                       lcd_ctx.history[page][lcd_ctx.history_count - 1][0] == '\0') {
                    lcd_ctx.history_count--;
                }
            }
        }
    } else if (lcd_ctx.current_line > 0) {
        // 合并到上一行
        uint8_t prev_line_len = strlen(lcd_ctx.history[lcd_ctx.current_page][lcd_ctx.current_line - 1]);
        uint8_t current_line_len = strlen(lcd_ctx.history[lcd_ctx.current_page][lcd_ctx.current_line]);

        // 检查是否会超出最大长度
        if (prev_line_len + current_line_len <= lcd_ctx.max_charsperline) {
            // 将当前行内容追加到上一行
            strcat(lcd_ctx.history[lcd_ctx.current_page][lcd_ctx.current_line - 1],
                   lcd_ctx.history[lcd_ctx.current_page][lcd_ctx.current_line]);

            // 删除当前行
            for (uint16_t i = lcd_ctx.current_line; i < lcd_ctx.history_count - 1; i++) {
                strcpy(lcd_ctx.history[lcd_ctx.current_page][i], lcd_ctx.history[lcd_ctx.current_page][i + 1]);
            }
            lcd_ctx.history_count--;
            lcd_ctx.current_line--;
            lcd_ctx.current_line_pos = prev_line_len + current_line_len;
        }
    }

    // 同步并显示
    LCD_SyncCursor();
    LCD_RefreshDisplay();
}

// ==================== 分页状态保存 / 恢复 ====================

/* 把当前页的行数、滚动位置、光标位置存进这一页自己的槽位 */
static void LCD_SavePageState(void)
{
    lcd_ctx.page_line_count[lcd_ctx.current_page] = lcd_ctx.history_count;
    lcd_ctx.page_head[lcd_ctx.current_page]       = lcd_ctx.history_head;
    lcd_ctx.page_cur_line[lcd_ctx.current_page]   = lcd_ctx.current_line;
    lcd_ctx.page_cur_pos[lcd_ctx.current_page]    = lcd_ctx.current_line_pos;
}

/* 切到某一页时恢复它的状态；从没用过的页初始化为空白页 */
static void LCD_LoadPageState(uint16_t page)
{
    if (lcd_ctx.page_line_count[page] == 0) {
        lcd_ctx.history_count = 1;
        lcd_ctx.history_head = 0;
        lcd_ctx.current_line = 0;
        lcd_ctx.current_line_pos = 0;
        lcd_ctx.history[page][0][0] = '\0';

        lcd_ctx.page_line_count[page] = 1;
        lcd_ctx.page_head[page] = 0;
        lcd_ctx.page_cur_line[page] = 0;
        lcd_ctx.page_cur_pos[page] = 0;
    } else {
        lcd_ctx.history_count    = lcd_ctx.page_line_count[page];
        lcd_ctx.history_head     = lcd_ctx.page_head[page];
        lcd_ctx.current_line     = lcd_ctx.page_cur_line[page];
        lcd_ctx.current_line_pos = lcd_ctx.page_cur_pos[page];
    }
}

/* 把 page 页从 (line,pos) 起追加的文本搬到草稿页，并把该页还原到命令前。
 * page 必须是正式页（≥1）；count/head 是命令开始时的快照值。 */
void LCD_MoveTailToDraft(uint16_t page, uint16_t line, uint8_t pos,
                         uint16_t count, uint16_t head)
{
    char text[MAX_HISTORY_LINES * (MAX_CHARS_PER_LINE + 1) + 32];
    uint16_t n = 0;
    uint16_t cur_page = lcd_ctx.current_page;
    uint16_t src_count;

    if (page == 0 || page >= MAX_PAGES) {
        return;
    }

    src_count = (cur_page == page) ? lcd_ctx.history_count : lcd_ctx.page_line_count[page];
    if (src_count < 1 || line >= src_count) {
        return;
    }

    /* 1. 收集追加的文本（行间补 '\n'） */
    {
        char *first = lcd_ctx.history[page][line];
        uint16_t len = (uint16_t)strlen(first);

        for (uint16_t i = pos; i < len && n < sizeof(text) - 2U; i++) {
            text[n++] = first[i];
        }
        for (uint16_t l = line + 1; l < src_count; l++) {
            if (n < sizeof(text) - 2U) {
                text[n++] = '\n';
            }
            char *ln = lcd_ctx.history[page][l];
            for (uint16_t i = 0; ln[i] && n < sizeof(text) - 2U; i++) {
                text[n++] = ln[i];
            }
        }
        text[n] = '\0';

        /* 2. 还原源页 */
        first[pos] = '\0';
    }
    for (uint16_t l = count; l < MAX_HISTORY_LINES; l++) {
        lcd_ctx.history[page][l][0] = '\0';
    }
    if (cur_page == page) {
        lcd_ctx.history_count = count;
        lcd_ctx.history_head = head;
        lcd_ctx.current_line = line;
        lcd_ctx.current_line_pos = pos;
    } else {
        lcd_ctx.page_line_count[page] = count;
        lcd_ctx.page_head[page] = head;
        lcd_ctx.page_cur_line[page] = line;
        lcd_ctx.page_cur_pos[page] = pos;
    }

    /* 3. 追加到草稿页（第 0 页） */
    if (n > 0) {
        LCD_SavePageState();               /* 保存当前页状态 */
        lcd_ctx.current_page = 0;
        LCD_LoadPageState(0);
        if (text[0] == '\n') {
            LCD_Printf("%s", text);
        } else {
            LCD_Printf("\n%s", text);
        }
        LCD_SavePageState();               /* 保存草稿页状态 */
        lcd_ctx.current_page = cur_page;
        LCD_LoadPageState(cur_page);
    }

    LCD_SyncCursor();
    LCD_RefreshDisplay();
}

void LCD_NewLine(void) {
    if (!lcd_ctx.font) return;

    // 结束当前行
    lcd_ctx.history[lcd_ctx.current_page][lcd_ctx.current_line][lcd_ctx.current_line_pos] = '\0';

    // 非草稿页写满 25 行：直接翻页，保留该页内容
    if (lcd_ctx.current_page > 0 && lcd_ctx.history_count >= MAX_HISTORY_LINES) {
        LCD_FormFeed();
        return;
    }

    // 草稿页（第 0 页）写满：整页上移一行，丢掉最旧一行，为末尾腾位置
    if (lcd_ctx.history_count >= MAX_HISTORY_LINES) {
        for (uint16_t i = 1; i < MAX_HISTORY_LINES; i++) {
            strcpy(lcd_ctx.history[lcd_ctx.current_page][i - 1],
                   lcd_ctx.history[lcd_ctx.current_page][i]);
        }
        lcd_ctx.history_count = MAX_HISTORY_LINES - 1;
        if (lcd_ctx.current_line > 0) lcd_ctx.current_line--;
        if (lcd_ctx.history_head > 0) lcd_ctx.history_head--;
    }

    // 增加新行
    lcd_ctx.history_count++;
    lcd_ctx.current_line = lcd_ctx.history_count - 1;
    lcd_ctx.current_line_pos = 0;
    lcd_ctx.history[lcd_ctx.current_page][lcd_ctx.current_line][0] = '\0';

    // 同步光标：只有发生滚屏才整块重画，否则只清掉新行这一条
    uint16_t old_head = lcd_ctx.history_head;
    LCD_SyncCursor();

    int16_t row = (int16_t)lcd_ctx.current_line - (int16_t)lcd_ctx.history_head;
    if (lcd_ctx.history_head != old_head || row < 0 || row >= lcd_ctx.line_count) {
        LCD_RefreshDisplay();
    } else {
        LCD_ClearArea(LEFT_MARGIN,
                      (uint8_t)(lcd_ctx.start_y + row * lcd_ctx.font->h),
                      lcd_ctx.width, lcd_ctx.font->h, lcd_ctx.bg_color);
    }
}

void LCD_CarriageReturn(void) {
    if (!lcd_ctx.font) return;

    lcd_ctx.current_line_pos = 0;


    // 同步并显示
    LCD_SyncCursor();
    LCD_RefreshDisplay();
}

void LCD_Tab(void) {
    if (!lcd_ctx.font) return;

    uint8_t tab_stop = 4;
    uint8_t current_pos = lcd_ctx.current_line_pos;
    uint8_t next_tab = ((current_pos / tab_stop) + 1) * tab_stop;

    if (next_tab < lcd_ctx.max_charsperline) {
        // 插入空格到下一个制表位
        for (uint8_t i = current_pos; i < next_tab; i++) {
            lcd_ctx.history[lcd_ctx.current_page][lcd_ctx.current_line][i] = ' ';
        }
        lcd_ctx.current_line_pos = next_tab;
        lcd_ctx.history[lcd_ctx.current_page][lcd_ctx.current_line][next_tab] = '\0';
    } else {
        // 超出最大长度，换行
        LCD_NewLine();
    }


    // 同步并显示
    LCD_SyncCursor();
    LCD_RefreshDisplay();
}

/* 显示当前页码；草稿页（第 0 页）只显示 500ms，之后擦掉 */
static void LCD_ShowPageLabel(void)
{
    char page_buf[30];

    if (lcd_ctx.current_page == 0) {
        sprintf(page_buf, "Page: Draft");
        LCD_ShowString(8, 15, page_buf, CYAN, &afont8x6);
        HAL_Delay(500);
        LCD_ClearArea(8, 15, 11 * 6, 8, CYAN);   // "Page: Draft" 共 11 个字符
    } else {
        sprintf(page_buf, "Page: %d/%d", lcd_ctx.current_page, lcd_ctx.page_count - 1);
        LCD_ShowString(8, 15, page_buf, CYAN, &afont8x6);
    }
}

void LCD_FormFeed(void) {
    if (!lcd_ctx.font) return;

    // 结束当前行
    lcd_ctx.history[lcd_ctx.current_page][lcd_ctx.current_line][lcd_ctx.current_line_pos] = '\0';

    // 保存当前页，切到下一页（各页内容保留）
    LCD_SavePageState();

    // 创建新页
    lcd_ctx.current_page++;

    // 如果超出最大页数，循环覆盖
    if (lcd_ctx.current_page >= MAX_PAGES) {
        lcd_ctx.current_page = 0;
    }

    // 更新页计数
    if (lcd_ctx.current_page >= lcd_ctx.page_count) {
        lcd_ctx.page_count = lcd_ctx.current_page + 1;
    }

    // 恢复目标页（没用过的页初始化为空白页）
    LCD_LoadPageState(lcd_ctx.current_page);
    lcd_ctx.page_history_head = 0;

    // 清屏并显示新页
    LCD_ClearArea(LEFT_MARGIN, lcd_ctx.start_y,
                  lcd_ctx.width, lcd_ctx.height, lcd_ctx.bg_color);

    lcd_ctx.cursor_x = LEFT_MARGIN;
    lcd_ctx.cursor_y = lcd_ctx.start_y;

        // 同步并显示
    LCD_SyncCursor();
    LCD_RefreshDisplay();

    // 显示页码
    LCD_ShowPageLabel();
}

void LCD_VerticalTab(void) {
    if (!lcd_ctx.font) return;

    // 已经在最后一行：按换行处理（滚动/翻页），避免写越界
    if (lcd_ctx.current_line + 1 >= MAX_HISTORY_LINES) {
        LCD_NewLine();
        return;
    }

    // 向下移动一行
    lcd_ctx.current_line++;
    lcd_ctx.current_line_pos = 0;

    // 确保有这一行
    if (lcd_ctx.current_line >= lcd_ctx.history_count) {
        lcd_ctx.history_count = lcd_ctx.current_line + 1;
        lcd_ctx.history[lcd_ctx.current_page][lcd_ctx.current_line][0] = '\0';
    }

    // 同步并显示
    LCD_SyncCursor();
    LCD_RefreshDisplay();
}

// ==================== 初始化函数 ====================

void LCD_InitContext(uint8_t y, uint8_t count_of_line,
                     const ASCIIFont *font,
                     uint16_t text_color,
                     uint16_t bg_color) {

    uint8_t h = count_of_line * font->h;
    uint8_t w = X_MAX_PIXEL - 16;
    if (h > 96) { h = 96; }

    // 初始化所有字段
    lcd_ctx.font = font;
    lcd_ctx.text_color = text_color;
    lcd_ctx.bg_color = bg_color;
    lcd_ctx.start_y = y;
    lcd_ctx.line_count = count_of_line;
    lcd_ctx.width = w;
    lcd_ctx.height = h;
    lcd_ctx.auto_wrap = 1;
    lcd_ctx.max_charsperline = 112/lcd_ctx.font->w-1;

    // 页管理默认值（结构体是 .bss，这里统一初始化）
    lcd_ctx.current_page = 0;
    lcd_ctx.page_count = 1;
    lcd_ctx.page_history_head = 0;

    // 初始化历史记录
    lcd_ctx.history_count = 1;
    lcd_ctx.history_head = 0;
    lcd_ctx.current_line = 0;
    lcd_ctx.current_line_pos = 0;
    for (uint16_t page = 0; page < MAX_PAGES; page++) {
        lcd_ctx.history[page][0][0] = '\0';
        lcd_ctx.page_line_count[page] = 0;
        lcd_ctx.page_head[page] = 0;
        lcd_ctx.page_cur_line[page] = 0;
        lcd_ctx.page_cur_pos[page] = 0;
    }
    // 当前页标记为已使用（空白页，一行）
    lcd_ctx.page_line_count[lcd_ctx.current_page] = 1;
    // 同步光标位置
    LCD_SyncCursor();

    // 绘制边框
    LCD_ClearArea(6, y-2, w+4, h+4, WHITE);
    LCD_ClearArea(X_MAX_PIXEL-7, y-1, 1, h+2, GRAY1);
    LCD_ClearArea(6, y-2, 1, h+4, GRAY0);
    LCD_ClearArea(7, y+1+h, w+3, 1, GRAY2);

    // 清除显示区域
    LCD_RefreshDisplay();
}


// ==================== 打印函数 ====================

void LCD_PrintString(const char *str) {
    if (!str || !lcd_ctx.font) return;

    while (*str) {
        char ch = *str++;

        switch (ch) {
            case '\n':  LCD_NewLine();          break;
            case '\b':  LCD_Backspace();        break;
            case '\r':  LCD_CarriageReturn();   break;
            case '\t':  LCD_Tab();              break;
            case '\f':  LCD_FormFeed();         break;
            case '\v':  LCD_VerticalTab();      break;
            default:    LCD_InsertChar(ch);     break;
        }
    }
}

void LCD_Printf(const char *format, ...) {
    if (!lcd_ctx.font) return;

    char buffer[256];
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);

    LCD_PrintString(buffer);
}

/* 用 text 替换“当前行”的内容（不增删行、不换行），用于实时读数。
 * 例如 servo 模式转旋钮时反复刷新同一行角度，不堆历史行。 */
void LCD_SetCurrentLine(const char *text) {
    if (!lcd_ctx.font || !text) return;

    char *line = lcd_ctx.history[lcd_ctx.current_page][lcd_ctx.current_line];
    uint8_t max = lcd_ctx.max_charsperline;
    uint8_t len = (uint8_t)strlen(text);

    if (len > max) len = max;
    memcpy(line, text, len);
    line[len] = '\0';
    lcd_ctx.current_line_pos = len;
    LCD_SyncCursor();

    int16_t row = (int16_t)lcd_ctx.current_line - (int16_t)lcd_ctx.history_head;
    if (row < 0 || row >= (int16_t)lcd_ctx.line_count) {
        LCD_RefreshDisplay();
        return;
    }

    uint8_t y = (uint8_t)(lcd_ctx.start_y + (uint8_t)row * lcd_ctx.font->h);
    LCD_ClearArea(LEFT_MARGIN, y, lcd_ctx.width, lcd_ctx.font->h, lcd_ctx.bg_color);
    LCD_ShowStringBG(LEFT_MARGIN, y, line, lcd_ctx.text_color, lcd_ctx.bg_color,
                     lcd_ctx.font);
}

void LCD_Pageto(uint16_t page){

	if (!lcd_ctx.font) return;
	if (lcd_ctx.page_count == 0) return;

	uint16_t target = page % lcd_ctx.page_count;

	// 已经在这一页：保留原状，不重置
	if (target == lcd_ctx.current_page) return;

	// 保存当前页状态，切到目标页并恢复
	LCD_SavePageState();
	lcd_ctx.current_page = target;
	LCD_LoadPageState(target);
	lcd_ctx.page_history_head = 0;

    // 清屏并显示
    LCD_ClearArea(LEFT_MARGIN, lcd_ctx.start_y,
                  lcd_ctx.width, lcd_ctx.height, lcd_ctx.bg_color);

    lcd_ctx.cursor_x = LEFT_MARGIN;
    lcd_ctx.cursor_y = lcd_ctx.start_y;

        // 同步并显示
    LCD_SyncCursor();
    LCD_RefreshDisplay();

    // 显示页码
    LCD_ShowPageLabel();
}
