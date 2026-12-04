#include <stdint.h>


static void outb(uint16_t port, uint8_t value)
{
	asm("outb %0,%1" : /* empty */ : "a"(value), "Nd"(port) : "memory");
}
static inline void outl(uint16_t port, uint32_t val)
{
    asm volatile("outl %0, %1" : : "a"(val), "Nd"(port) : "memory");
}
static void outPtr(uint16_t port, void *v_ptr)
{
	uint32_t ptr = (uint32_t)(uintptr_t)v_ptr;
	outl(port,ptr);
}


static char msg[] = "This message is printed by accessing the pointer directly.";

void
	__attribute__((noreturn))
	__attribute__((section(".start")))
	_start(void)
{
	const char *p;
	char* a = "asdadasdasdasdasdasd";
	uint16_t port = 0xE9;
	uint16_t testport = 0xEA;
		for (p = "Hello from guest 1!!!!!!!\n"; *p; ++p)
			outb(0xE9, *p);
	outPtr(testport,(void*)a);
	for (;;)
		asm("hlt");
}