all: guest.img guest1.img mini_hypervisor

mini_hypervisor: mini_hypervisor.c
	gcc mini_hypervisor.c -o mini_hypervisor -lpthread

guest.img: guest.o
	ld -T guest.ld guest.o -o guest.img

guest1.img: guest1.o
	ld -T guest.ld guest1.o -o guest1.img

guest.o: guest.c
	$(CC) -m64 -ffreestanding -fno-pic -c -o $@ $^

guest1.o: guest1.c
	$(CC) -m64 -ffreestanding -fno-pic -c -o $@ $^

clean:
	rm -f mini_hypervisor guest.o guest.img guest1.o guest1.img
