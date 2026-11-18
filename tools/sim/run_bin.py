#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
run_bin.py -- run a compiled STM32F103 .bin under Unicorn on the PC.

This is a smoke-test runner: it starts the CPU, stubs the peripheral registers
the firmware touches (RCC ready bits, SPI/USART always idle, GPIO inputs high,
TIM counter counting), and reports where execution ends up.

ASCII only on purpose: this file is edited from PowerShell, and non-ASCII text
gets mangled by Get-Content/WriteAllLines on PS 5.1.

Usage:
    set PYTHONPATH=%TEMP%/unicorn_pkg
    py tools/sim/run_bin.py Debug\f103.bin --max-insn 300000
    py tools/sim/run_bin.py Debug\f103.bin --watch 0x08004fe0-0x08005006
"""
import argparse
import collections
import ctypes
import struct

from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_MODE_MCLASS
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE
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
    0x40021020: 0x00008103,   # RCC_BDCR: LSEON|LSERDY|RTCSEL=1|RTCEN
    0x40007000: 0x00000100,   # PWR_CR: DBP (backup domain access)
}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('bin')
    ap.add_argument('--max-insn', type=int, default=500000)
    ap.add_argument('--chunk', type=int, default=50000)
    ap.add_argument('--watch', default='', help='LO-HI: log peripheral reads in this PC range')
    ap.add_argument('--trace', action='store_true')
    args = ap.parse_args()

    data = open(args.bin, 'rb').read()
    print('bin: %d bytes' % len(data))

    uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
    uc.mem_map(FLASH, 0x40000)
    uc.mem_map(RAM, RAM_SIZE)
    uc.mem_map(PERIPH, PERIPH_SIZE)
    uc.mem_map(SYSTEM, SYSTEM_SIZE)
    uc.mem_write(FLASH, data)

    def prefill():
        for a, v in STUBS.items():
            uc.mem_write(a, struct.pack('<I', v))
    prefill()

    sp = struct.unpack('<I', data[0:4])[0]
    pc = struct.unpack('<I', data[4:8])[0]
    print('entry: SP=0x%08X PC=0x%08X' % (sp, pc))
    uc.reg_write(UC_ARM_REG_SP, sp)      # Unicorn does not load SP from the vector table

    st = {
        'reads': 0, 'writes': 0,
        'usart': bytearray(),
        'spi_bytes': 0,
        'pc_hist': collections.Counter(),
        'hot_writes': collections.Counter(),
        'unmapped': collections.Counter(),
    }

    watch = [0, 0, 0]
    if args.watch:
        a, b = args.watch.split('-')
        watch = [int(a, 0), int(b, 0), 60]

    def on_read(uc, access, address, size, value, ud):
        st['reads'] += 1
        v = STUBS.get(address, 0)
        if address == TIM1_CNT:
            v = (st['writes'] // 4) & 0xFFFF
        if watch[2] > 0:
            pcv = uc.reg_read(UC_ARM_REG_PC)
            if watch[0] <= pcv <= watch[1]:
                watch[2] -= 1
                print('  PC=0x%08X  R[0x%08X] size=%d -> 0x%08X' % (pcv, address, size, v))
        if size == 4:
            try:
                ctypes.cast(value, ctypes.POINTER(ctypes.c_uint32))[0] = v & 0xFFFFFFFF
            except Exception:
                pass
        if args.trace:
            print('  R 0x%08X -> 0x%08X' % (address, v))
        return True

    def on_write(uc, access, address, size, value, ud):
        st['writes'] += 1
        st['hot_writes'][address] += 1
        # 固件写 RCC 时把''就绪位''补回去，否则它 RMW 写 CR/CFGR 会把桩值冲掉
        if address == RCC_CR:
            uc.mem_write(RCC_CR, struct.pack('<I', (value | 0x03030003) & 0xFFFFFFFF))
        elif address == RCC_CFGR:
            uc.mem_write(RCC_CFGR, struct.pack('<I', (value | 0x00000008) & 0xFFFFFFFF))
        if address == USART2_DR:
            st['usart'].append(value & 0xFF)
        elif address == SPI2_DR:
            st['spi_bytes'] += 1
        if args.trace:
            print('  W 0x%08X <- 0x%08X' % (address, value))
        return True

    def on_um(uc, access, address, size, value, ud):
        st['unmapped'][address & ~0xFFF] += 1
        return True

    uc.hook_add(UC_HOOK_MEM_READ, on_read, begin=PERIPH, end=PERIPH + PERIPH_SIZE - 1)
    uc.hook_add(UC_HOOK_MEM_WRITE, on_write, begin=PERIPH, end=PERIPH + PERIPH_SIZE - 1)
    def on_err(uc, address, size, ud):
        print('  [Error_Handler] LR=0x%08X' % uc.reg_read(UC_ARM_REG_LR))
        return False

    uc.hook_add(UC_HOOK_CODE, on_err, begin=0x08005008, end=0x08005008)
    uc.hook_add(UC_HOOK_MEM_READ_UNMAPPED, on_um)
    uc.hook_add(UC_HOOK_MEM_WRITE_UNMAPPED, on_um)

    done = 0
    tick = 0
    while done < args.max_insn:
        try:
            prefill()
            uc.emu_start(pc | 1, 0, count=args.chunk)
        except Exception as e:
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
    print('--- stats')
    print('  ran about %d instructions' % done)
    print('  periph reads %d / writes %d, SPI bytes %d, USART bytes %d' %
          (st['reads'], st['writes'], st['spi_bytes'], len(out)))
    if out:
        print('  USART: %r' % out[:160])
    if st['unmapped']:
        print('--- unmapped pages')
        for a, n in st['unmapped'].most_common(8):
            print('  0x%08X  %d' % (a, n))
    print('--- hot PCs')
    for p, n in st['pc_hist'].most_common(8):
        print('  0x%08X  %d' % (p, n))
    print('--- most written registers')
    for a, n in st['hot_writes'].most_common(10):
        print('  0x%08X  %d' % (a, n))


if __name__ == '__main__':
    main()
