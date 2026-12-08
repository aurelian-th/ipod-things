# SPDX-License-Identifier: GPL-3.0-only
ID := pvz
NAME := Plants vs. Zombies
VERSION ?= 1.1.0
KIND ?= game
SOURCES := main.c pvz_gfx.c pvz_game.c
ICON := icon_55.png
HEAP_KIB := 5120
FILES := \
	assets/bg0.bin \
	assets/bg1.bin \
	assets/bg2.bin \
	assets/bg3.bin \
	assets/bg4.bin \
	assets/bg5.bin \
	assets/sprites.pak \
	assets/bgm.wav \
	assets/s00.wav \
	assets/s01.wav \
	assets/s02.wav \
	assets/s03.wav \
	assets/s04.wav \
	assets/s05.wav \
	assets/s06.wav \
	assets/s07.wav \
	assets/s08.wav \
	assets/s09.wav \
	assets/s10.wav \
	assets/s11.wav \
	assets/s12.wav \
	assets/s13.wav

SDK ?= ../eapp-sdk
CROSS_COMPILE ?= arm-elf-eabi-

include $(SDK)/eapp.mk
