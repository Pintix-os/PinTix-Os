#!/bin/sh
set -e
cp kernel.elf iso/boot/kernel.elf
grub-mkrescue -o pintix.iso iso
echo "ISO Is Ready (created)  (Try running: qemu-system-x86_64 -cdrom pintix.iso -m 128)"
