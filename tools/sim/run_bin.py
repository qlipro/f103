#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
run_bin.py —— 用 Unicorn 在 PC 上跑编译好的 STM32F103 固件（.bin）

只做"把 CPU 跑起来 + 外设寄存器打桩"，用来观察固件能推进到哪一步。
USART2 的输出、SPI2 写出的字节数都会统计（SPI 字节就是本来要发给 ST7735S 的）。

用法：
    set PYTHONPATH=%TEMP%\\unicorn_pkg
    py tools\\sim\\run_bin.py Debug\\f103.bin --max-insn 500000
"""
import argparse
import collections
import ctypes
import struct

from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_MODE_MCLASS
from unicorn import UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE
from unicorn import UC_HOOK_MEM_READ_UNMAPPED, UC_HOOK_MEM_WRITE_UNMAPPED
from unicorn.arm_const import UC_ARM_REG_PC, UC_ARM_REG_SP, UC_ARM_REG_LR

FLASH = 0x08000000
RAM = 0x20000000
RAM_SIZE = 0x10000
PERIPH = 0x40000000
PERIPH_SIZE = 0x00080000
SYSTEM = 0xE0000000
SYSTEM_SIZE = 0x00100000

UWTICK = 0x200007c4

RCC_CR = 0x40021000
RCC_CFGR = 0x40021004
GPIOA_IDR = 0x40010808
GPIOB_IDR = 0x40010C08
GPIOC_IDR = 0x40011008
SPI2_SR = 0x40003808
SPI2_DR = 0x4000380C
USART2_SR = 0x40004400
USART2_DR = 0x40004404
TIM1_CNT = 0x40012C24
I2C1_SR1 = 0x40005414
RTC_CRL = 0x40002804
FLASH_SR = 0x4002200C
SYST_CSR = 0xE000E010

STUBS = {
    RCC_CR: 0x03030F83,
    RCC_CFGR: 0x0000000A,
    GPIOA_IDR: 0xFFFFFFFF,
    GPIOB_IDR: 0xFFFFFFFF,
    GPIOC_IDR: 0xFFFFFFFF,
    SPI2_SR: 0x0002,
    USART2_SR: 0x00C0,
    I2C1_SR1: 0x0004,
    RTC_CRL: 0x0040,
    FLASH_SR: 0x0000,
    SYST_CSR: 0x0000,
}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('bin')
    ap.add_argument('--max-insn', type=int, default=500000)
    ap.add_argument('--chunk', type=int, default=50000)
    ap.add_argument('--stop-at', type=lambda s: int(s, 0), default=0)
    args = ap.parse_args()

    data = open(args.bin, 'rb').read()
    print('bin: %d bytes' % len(data))

    uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
    uc.mem_map(FLASH, 0x40000)
    uc.mem_map(RAM, RAM_SIZE)
    uc.mem_map(PERIPH, PERIPH_SIZE)
    uc.mem_map(SYSTEM, SYSTEM_SIZE)
    uc.mem_write(FLASH, data)

    sp = struct.unpack('<I', data[0:4])[0]
    pc = struct.unpack('<I', data[4:8])[0]
    print('entry: SP=0x%08X PC=0x%08X' % (sp, pc))

    st = {
        'reads': 0, 'writes': 0,
        'usart': bytearray(),
        'spi_bytes': 0,
        'pc_hist': collections.Counter(),
        'hot_writes': collections.Counter(),
        'unmapped': collections.Counter(),
        'fault': '',
    }

    def on_read(uc, access, address, size, value, ud):
        st['reads'] += 1
        v = STUBS.get(address, 0)
        if address == TIM1_CNT:
            v = (st['writes'] // 4) & 0xFFFF
        try:
            ctypes.cast(value, ctypes.POINTER(ctypes.c_uint32))[0] = v & 0xFFFFFFFF
        except Exception:
            pass
        return True

    def on_write(uc, access, address, size, value, ud):
        st['writes'] += 1
        st['hot_writes'][address] += 1
        if address == USART2_DR:
            st['usart'].append(value & 0xFF)
        elif address == SPI2_DR:
            st['spi_bytes'] += 1
        return True

    def on_um(uc, access, address, size, value, ud):
        st['unmapped'][address & ~0xFFF] += 1
        return True

    uc.hook_add(UC_HOOK_MEM_READ, on_read, begin=PERIPH, end=PERIPH + PERIPH_SIZE - 1)
    uc.hook_add(UC_HOOK_MEM_WRITE, on_write, begin=PERIPH, end=PERIPH + PERIPH_SIZE - 1)
    uc.hook_add(UC_HOOK_MEM_READ_UNMAPPED, on_um)
    uc.hook_add(UC_HOOK_MEM_WRITE_UNMAPPED, on_um)

    done = 0
    tick = 0
    while done < args.max_insn:
        try:
            until = args.stop_at if args.stop_at else 0
            uc.emu_start(pc | 1, until, count=args.chunk)
        except Exception as e:
            st['fault'] = str(e)
            print('!! stopped: %s' % e)
            try:
                print('   PC=0x%08X LR=0x%08X' % (uc.reg_read(UC_ARM_REG_PC), uc.reg_read(UC_ARM_REG_LR)))
            except Exception:
                pass
            break
        pc = uc.reg_read(UC_ARM_REG_PC)
        st['pc_hist'][pc & ~1] += 1
        done += args.chunk
        tick += 1
        uc.mem_write(UWTICK, struct.pack('<I', tick & 0xFFFFFFFF))

    out = bytes(st['usart'])
    print('--- 统计')
    print('  约执行 %d 条指令' % done)
    print('  外设读 %d / 写 %d，SPI 字节 %d，USART 输出 %d' %
          (st['reads'], st['writes'], st['spi_bytes'], len(out)))
    if out:
        print('  USART: %r' % out[:160])
    if st['unmapped']:
        print('--- 未映射地址（页）')
        for a, n in st['unmapped'].most_common(8):
            print('  0x%08X  %d' % (a, n))
    print('--- 热点 PC')
    for p, n in st['pc_hist'].most_common(6):
        print('  0x%08X  %d' % (p, n))
    print('--- 写最多的寄存器')
    for a, n in st['hot_writes'].most_common(8):
        print('  0x%08X  %d' % (a, n))


if __name__ == '__main__':
    main()
