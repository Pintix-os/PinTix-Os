img:
	sh build_img.sh
iso: img
	sh build_iso.sh
run-img: img
	qemu-system-x86_64 -drive file=pintix.img,format=raw -m 128
run-iso: iso
	qemu-system-x86_64 -cdrom pintix.iso -m 128
clean:
	rm -f *.o kernel.elf kernel.bin mbr.bin pintix.img pintix.iso iso/boot/kernel.elf
