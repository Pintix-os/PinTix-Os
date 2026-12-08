#!/bin/sh
set -e
CF="-ffreestanding -fno-pic -fno-pie -fno-stack-protector -mno-red-zone -mno-sse -mno-mmx -fno-tree-loop-distribute-patterns -O2"
as --64 boot.S -o boot.o
gcc $CF -c kernel.c -o kernel.o
ld -n -z max-page-size=0x1000 -T linker.ld -o kernel.elf boot.o kernel.o 2>/dev/null
objcopy -O binary kernel.elf kernel.bin
KENTRY=$(readelf -h kernel.elf | awk '/Entry/{print $4}')
END=$(nm kernel.elf | awk '/ _end$/{print "0x"$1}')
KBIN=$(stat -c %s kernel.bin)
KSECT=$(( (KBIN + 511) / 512 ))
KCOPY=$(( (KBIN + 3) / 4 ))
KZERO=$(( (END - 1048576 - KCOPY*4 + 3) / 4 ))
as --32 --defsym KSECT=$KSECT --defsym KENTRY=$KENTRY --defsym KCOPY=$KCOPY --defsym KZERO=$KZERO mbr.S -o mbr.o
ld -m elf_i386 -Ttext 0x7C00 --oformat binary -o mbr.bin mbr.o
dd if=/dev/zero of=pintix.img bs=512 count=2880 2>/dev/null
dd if=mbr.bin of=pintix.img conv=notrunc 2>/dev/null
dd if=kernel.bin of=pintix.img bs=512 seek=1 conv=notrunc 2>/dev/null
cp kernel.elf iso/boot/kernel.elf
rm -f boot.o kernel.o mbr.o
echo "pintix.img IMG Creado(Created): $KSECT sectores de kernel (kernel sectors), entrada $KENTRY, bss hasta $END"
