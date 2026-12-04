#include <stdint.h>
#define FILE_PORT 0x0278
#define TEST_PORT 0xEA
struct file_chan
{
	uint64_t operation;
	uint64_t fId;
	uint64_t fpath;
	uint64_t content;
	uint64_t content_size;
	uint64_t h_ret;
	uint64_t init;
};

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
static char msg[] = "This message is printed by acessing the pointer directly";



static struct file_chan chan;

static void chan_init() {
    outPtr(FILE_PORT, &chan);
}

static int g_fopen(const char *path) {
    chan.operation = 1;
    chan.fpath = (uint64_t)(uintptr_t)path;
    outPtr(FILE_PORT, &chan);
    if (chan.h_ret != 0) return -1;
    return (int)chan.fId;
}

static int g_fread(int fid, void *buf, uint64_t size) {
    chan.operation = 2;
    chan.fId = fid;
    chan.content = (uint64_t)(uintptr_t)buf;
    chan.content_size = size;
    outPtr(FILE_PORT, &chan);
    return (int)chan.h_ret;
}

static int g_fwrite(int fid, void *buf, uint64_t size) {
    chan.operation = 3;
    chan.fId = fid;
    chan.content = (uint64_t)(uintptr_t)buf;
    chan.content_size = size;
    outPtr(FILE_PORT, &chan);
    return (int)chan.h_ret;
}

static int g_fclose(int fid) {
    chan.operation = 4;
    chan.fId = fid;
    outPtr(FILE_PORT, &chan);
    return (int)chan.h_ret;
}

static int string_fwrite(int fid, const char *str) {
    uint64_t len = 0;
    while (str[len]) len++;
    return g_fwrite(fid, (void*)str, len);
}

void
	__attribute__((noreturn))
	__attribute__((section(".start")))
	_start(void)
{
	chan_init();  

    int fd = g_fopen("./flower.txt");
	void* a;
    if (fd >= 0) {
        char buf[128];
        //g_fread(fd, buf, 5);
		
		//outPtr(TEST_PORT,a);
        //g_fwrite(fd, "i give my life for pakistan", 25);
		//string_fwrite(fd,"i give my life for pakistan in fajl2\nAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAEEEEEEEEEA\nGSFGDFGSFGSDFGSDgfsgsdgsdgsdg");
		//string_fwrite(fd,"trunc?");
		g_fread(fd, buf, 5);
		a = (void*) buf;
		outPtr(TEST_PORT,a);
		string_fwrite(fd,"trunc?");
		string_fwrite(fd,"babababaaaaaaaaaaaasdsadasdasasasasasasasasasasasasasasasasasas");
		g_fread(fd, buf, 18);
		a = (void*) buf;
		outPtr(TEST_PORT,a);
        g_fclose(fd);
    }

    for (;;) asm("hlt");
}