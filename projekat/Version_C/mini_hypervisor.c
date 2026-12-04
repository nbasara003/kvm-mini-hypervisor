// Prevođenje:
//    make
// Pokretanje:
//    ./kvm_zadatak3 guest.img
//
// Koristan link: https://www.kernel.org/doc/html/latest/virt/kvm/api.html
//                https://docs.amd.com/v/u/en-US/24593_3.43
//
// Zadatak: Omogućiti ispravno izvršavanje gost C programa. Potrebno je pokrenuti gosta u long modu.
//          Podržati stranice veličine 4KB i 2MB.
//
#include <getopt.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <string.h>
#include <stdint.h>
#include <linux/kvm.h>
#include <pthread.h>

#define MEM_SIZE (2u * 1024u * 1024u) // Veličina memorije će biti 2MB

#define GUEST_START_ADDR 0x8000 // Početna adresa za učitavanje gosta
#define GUEST_START_ADDR_2MB 0x000000
// PDE bitovi
#define PDE64_PRESENT (1u << 0)
#define PDE64_RW (1u << 1)
#define PDE64_USER (1u << 2)
#define PDE64_PS (1u << 7)

// CR4 i CR0
#define CR0_PE (1u << 0)
#define CR0_PG (1u << 31)
#define CR4_PAE (1u << 5)

#define EFER_LME (1u << 8)
#define EFER_LMA (1u << 10)

#define F_PATH_LEN 512
#define MINI_FD_MAX_CNT 64

pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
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
struct mini_fd
{
    FILE *fptr;
    int shared;
    char *path;
};
struct vm_thr_args
{
    char *guest;
    unsigned long mem_size;
    unsigned int pg_size;
    struct mini_fd files[MINI_FD_MAX_CNT];
    unsigned int filecnt;
    unsigned int vm_id;
};
struct vm
{
    int kvm_fd;
    int vm_fd;
    int vcpu_fd;
    char *mem;
    size_t mem_size;
    size_t pg_size;
    struct kvm_run *run;
    int run_mmap_size;
};

int vm_init(struct vm *v, size_t mem_size, size_t pg_size)
{
    struct kvm_userspace_memory_region region;

    memset(v, 0, sizeof(*v));
    v->kvm_fd = v->vm_fd = v->vcpu_fd = -1;
    v->mem = MAP_FAILED;
    v->run = MAP_FAILED;
    v->run_mmap_size = 0;
    v->mem_size = mem_size;
    v->pg_size = pg_size;
    v->kvm_fd = open("/dev/kvm", O_RDWR);
    if (v->kvm_fd < 0)
    {
        perror("open /dev/kvm");
        return -1;
    }

    int api = ioctl(v->kvm_fd, KVM_GET_API_VERSION, 0);
    if (api != KVM_API_VERSION)
    {
        printf("KVM API mismatch: kernel=%d headers=%d\n", api, KVM_API_VERSION);
        return -1;
    }

    v->vm_fd = ioctl(v->kvm_fd, KVM_CREATE_VM, 0);
    if (v->vm_fd < 0)
    {
        perror("KVM_CREATE_VM");
        return -1;
    }

    v->mem = mmap(NULL, mem_size, PROT_READ | PROT_WRITE,
                  MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (v->mem == MAP_FAILED)
    {
        perror("mmap mem");
        return -1;
    }

    region.slot = 0;
    region.flags = 0;
    region.guest_phys_addr = 0;
    region.memory_size = v->mem_size;
    region.userspace_addr = (uintptr_t)v->mem;
    if (ioctl(v->vm_fd, KVM_SET_USER_MEMORY_REGION, &region) < 0)
    {
        perror("KVM_SET_USER_MEMORY_REGION");
        return -1;
    }

    v->vcpu_fd = ioctl(v->vm_fd, KVM_CREATE_VCPU, 0);
    if (v->vcpu_fd < 0)
    {
        perror("KVM_CREATE_VCPU");
        return -1;
    }

    v->run_mmap_size = ioctl(v->kvm_fd, KVM_GET_VCPU_MMAP_SIZE, 0);
    if (v->run_mmap_size <= 0)
    {
        perror("KVM_GET_VCPU_MMAP_SIZE");
        return -1;
    }

    v->run = mmap(NULL, v->run_mmap_size, PROT_READ | PROT_WRITE,
                  MAP_SHARED, v->vcpu_fd, 0);
    if (v->run == MAP_FAILED)
    {
        perror("mmap kvm_run");
        return -1;
    }

    return 0;
}

void vm_destroy(struct vm *v)
{
    if (v->run && v->run != MAP_FAILED)
    {
        munmap(v->run, (size_t)v->run_mmap_size);
        v->run = MAP_FAILED;
    }

    if (v->mem && v->mem != MAP_FAILED)
    {
        munmap(v->mem, v->mem_size);
        v->mem = MAP_FAILED;
    }

    if (v->vcpu_fd >= 0)
    {
        close(v->vcpu_fd);
        v->vcpu_fd = -1;
    }

    if (v->vm_fd >= 0)
    {
        close(v->vm_fd);
        v->vm_fd = -1;
    }

    if (v->kvm_fd >= 0)
    {
        close(v->kvm_fd);
        v->kvm_fd = -1;
    }
}

void prevediPokazivac(void **ptr, struct vm *v)
{
    char *p = (char *)v->run;
    uint32_t gva;
    memcpy(&gva, p + v->run->io.data_offset, sizeof(gva));
    struct kvm_translation tr;
    memset(&tr, 0, sizeof(tr));
    tr.linear_address = gva;
    if (ioctl(v->vcpu_fd, KVM_TRANSLATE, &tr) < 0)
    {
        perror("KVM_TRANSLATE greska");
    }
    else
    {
        *ptr = (void *)(v->mem + tr.physical_address);
    }
}
void prevediUint64ptr(void **ptr, uint64_t gva, struct vm *v)
{
    struct kvm_translation tr;
    memset(&tr, 0, sizeof(tr));
    tr.linear_address = gva;
    if (ioctl(v->vcpu_fd, KVM_TRANSLATE, &tr) < 0)
    {
        perror("KVM_TRANSLATE greska");
    }
    else
    {
        *ptr = (void *)(v->mem + tr.physical_address);
    }
}
static void setup_segments_64(struct kvm_sregs *sregs)
{
    // .selector = 0x8,
    struct kvm_segment code = {
        .base = 0,
        .limit = 0xffffffff,
        .present = 1, // Prisutan ili učitan u memoriji
        .type = 11,   // Code: execute, read, accessed
        .dpl = 0,     // Descriptor Privilage Level: 0 (0, 1, 2, 3)
        .db = 0,      // Default size - ima vrednost 0 u long modu
        .s = 1,       // Code/data tip segmenta
        .l = 1,       // Long mode - 1
        .g = 1,       // 4KB granularnost
    };
    struct kvm_segment data = code;
    data.type = 3; // Data: read, write, accessed
    data.l = 0;
    // data.selector = 0x10; // Data segment selector

    sregs->cs = code;
    sregs->ds = sregs->es = sregs->fs = sregs->gs = sregs->ss = data;
}

// Omogucavanje long moda.
// Vise od long modu mozete prociati o stranicenju u glavi 5:
// https://docs.amd.com/v/u/en-US/24593_3.43
// Pogledati figuru 5.1 na stranici 128.
static void setup_long_mode(struct vm *v, struct kvm_sregs *sregs)
{
    // Postavljanje 4 niva ugnjezdavanja.
    // Svaka tabela stranica ima 512 ulaza, a svaki ulaz je veličine 8B.
    // Odatle sledi da je veličina tabela stranica 4KB. Ove tabele moraju da budu poravnate na 4KB.
    uint64_t page = 0;
    uint64_t pml4_addr = 0x1000; // Adrese su proizvoljne.
    uint64_t *pml4 = (void *)(v->mem + pml4_addr);

    uint64_t pdpt_addr = 0x2000;
    uint64_t *pdpt = (void *)(v->mem + pdpt_addr);

    uint64_t pd_addr = 0x3000;
    uint64_t *pd = (void *)(v->mem + pd_addr);

    uint64_t pt_addr = 0x4000;
    uint64_t *pt = (void *)(v->mem + pt_addr);

    pml4[0] = PDE64_PRESENT | PDE64_RW | PDE64_USER | pdpt_addr;
    pdpt[0] = PDE64_PRESENT | PDE64_RW | PDE64_USER | pd_addr;
    if (v->pg_size == 2)
    {
        unsigned int pgcnt = v->mem_size / (v->pg_size * 1024u * 1024u);
        // 2MB page size
        page = 0;
        for (int i = 0; i < pgcnt; i++)
        {
            pd[i] = page | PDE64_PRESENT | PDE64_RW | PDE64_USER | PDE64_PS;
            page += 0x200000;
        }
    }
    else
    {
        // 4KB page size
        // -----------------------------------------------------
        pd[0] = PDE64_PRESENT | PDE64_RW | PDE64_USER | pt_addr;
        // PC vrednost se mapira na ovu stranicu.
        pt[0] = GUEST_START_ADDR | PDE64_PRESENT | PDE64_RW | PDE64_USER;
        // SP vrednost se mapira na ovu stranicu. Vrednost 0x6000 je proizvoljno tu postavljena.
        unsigned int pgcnt = v->mem_size / (v->pg_size * 1024u); // ovde pgsize uvek 4
        pt[pgcnt - 1] = 0x6000 | PDE64_PRESENT | PDE64_RW | PDE64_USER;

        // FOR petlja služi tome da mapiramo celu memoriju sa stranicama 4KB.
        // Zašti je uslov i < 512? Odgovor: jer je memorija veličine 2MB.
        page = 0;
        for (int i = 1; i < pgcnt; i++)
        {
            pt[i] = page | PDE64_PRESENT | PDE64_RW | PDE64_USER;
            page += 0x1000;
        }
    }

    // -----------------------------------------------------

    // Registar koji ukazuje na PML4 tabelu stranica. Odavde kreće mapiranje VA u PA.
    sregs->cr3 = pml4_addr;
    sregs->cr4 = CR4_PAE;              // "Physical Address Extension" mora biti 1 za long mode.
    sregs->cr0 = CR0_PE | CR0_PG;      // Postavljanje "Protected Mode" i "Paging"
    sregs->efer = EFER_LME | EFER_LMA; // Postavljanje  "Long Mode Active" i "Long Mode Enable"

    // Inicijalizacija segmenata za 64-bitni mod rada.
    setup_segments_64(sregs);
}

int load_guest_image(struct vm *v, const char *image_path, uint64_t load_addr)
{
    FILE *f = fopen(image_path, "rb");
    if (!f)
    {
        perror("Failed to open guest image");
        return -1;
    }

    if (fseek(f, 0, SEEK_END) < 0)
    {
        perror("Failed to seek to end of guest image");
        fclose(f);
        return -1;
    }

    long fsz = ftell(f);
    if (fsz < 0)
    {
        perror("Failed to get size of guest image");
        fclose(f);
        return -1;
    }
    rewind(f);

    if ((uint64_t)fsz > v->mem_size - load_addr)
    {
        printf("Guest image is too large for the VM memory\n");
        fclose(f);
        return -1;
    }

    if (fread((uint8_t *)v->mem + load_addr, 1, (size_t)fsz, f) != (size_t)fsz)
    {
        perror("Failed to read guest image");
        fclose(f);
        return -1;
    }
    fclose(f);

    return 0;
}

void *vm_instance(void *arg)
{
    struct vm_thr_args *args = (struct vm_thr_args *)arg;
    struct vm v;
    struct kvm_sregs sregs;
    struct kvm_regs regs;
    struct file_chan *comm;
    int init = 0;
    int stop = 0;
    int ret = 0;
    unsigned long A_memsize;
    unsigned int filecnt = 0;
    FILE *img;

    A_memsize = args->mem_size * (1024u * 1024u);
    if (vm_init(&v, A_memsize, args->pg_size))
    {
        printf("Failed to init the VM\n");
        return NULL;
    }

    if (ioctl(v.vcpu_fd, KVM_GET_SREGS, &sregs) < 0)
    {
        perror("KVM_GET_SREGS");
        vm_destroy(&v);
        return NULL;
    }

    setup_long_mode(&v, &sregs);

    if (ioctl(v.vcpu_fd, KVM_SET_SREGS, &sregs) < 0)
    {
        perror("KVM_SET_SREGS");
        vm_destroy(&v);
        return NULL;
    }
    if (args->pg_size == 2)
    {
        if (load_guest_image(&v, args->guest, GUEST_START_ADDR_2MB) < 0)
        {
            printf("Failed to load guest image\n");
            vm_destroy(&v);
            return NULL;
        }
    }
    else
    {
        if (load_guest_image(&v, args->guest, GUEST_START_ADDR) < 0)
        {
            printf("Failed to load guest image\n");
            vm_destroy(&v);
            return NULL;
        }
    }

    memset(&regs, 0, sizeof(regs));
    regs.rflags = 0x2;

    // PC se preko pt[0] ulaza mapira na fizičku adresu GUEST_START_ADDR (0x8000).
    // a na GUEST_START_ADDR je učitan gost program.
    if (args->pg_size == 2)
    {
        /* code */
        regs.rip = 0;
    }
    else
    {
        regs.rip = 0;
    }
    regs.rsp = 2 << 20; // SP raste nadole

    if (ioctl(v.vcpu_fd, KVM_SET_REGS, &regs) < 0)
    {
        perror("KVM_SET_REGS");
        return NULL;
    }
    
    while (stop == 0)
    {
        ret = ioctl(v.vcpu_fd, KVM_RUN, 0);
        if (ret == -1)
        {
            printf("KVM_RUN failed\n");
            vm_destroy(&v);
            pthread_mutex_unlock(&mutex);
            return NULL;
        }
        
        switch (v.run->exit_reason)
        {
        case KVM_EXIT_IO:
            if (v.run->io.direction == KVM_EXIT_IO_OUT && v.run->io.port == 0xE9)
            {
                char *p = (char *)v.run;
                printf("%c", *(p + v.run->io.data_offset));
            }
            else if (v.run->io.direction == KVM_EXIT_IO_OUT && v.run->io.port == 0xEA)
            {
                pthread_mutex_lock(&mutex);
                void *msg;
                prevediPokazivac(&msg, &v);
                printf("%s\n", (char *)msg);
                pthread_mutex_unlock(&mutex);
            }
            else if (v.run->io.direction == KVM_EXIT_IO_OUT && v.run->io.port == 0x0278)
            {
                pthread_mutex_lock(&mutex);
                if (!init)
                {
                    void *pt;
                    prevediPokazivac(&pt, &v);
                    comm = (struct file_chan *)pt;
                    init = 1;
                    comm->init = 1;
                }

                if (comm->operation == 1) // fopen
                {
                    uint64_t ret = 1; // greska - fajl vec otvoren ili ne postoji (za sve fje)
                    char *path;
                    void *path_v;
                    prevediUint64ptr(&path_v, comm->fpath, &v);
                    path = (char *)path_v;
                    for (int i = 0; i < args->filecnt; i++)
                    {
                        if ((strcmp(path, args->files[i].path) == 0) && !args->files[i].fptr)
                        {
                            args->files[i].fptr = fopen(path, "r");
                            if (args->files[i].fptr)
                            {
                                comm->fId = i;
                                ret = 0;
                            }
                            else
                            {
                                args->files[i].fptr = fopen(path, "w+");
                                ret = 0;
                                if (!args->files[i].fptr) ret = 1;
                                else comm->fId = i;
                            }
                            break;
                        } // dozvoli
                    }
                    comm->h_ret = ret;
                }
                else if (comm->operation == 2) // fread
                {
                    if (comm->fId >= args->filecnt)
                    {
                        comm->h_ret = 1;
                        pthread_mutex_unlock(&mutex);
                        continue;
                    }
                    void *buf;
                    prevediUint64ptr(&buf, comm->content, &v);
                    fseek(args->files[comm->fId].fptr, 0, SEEK_SET);
                    size_t n = fread(buf, 1, comm->content_size, args->files[comm->fId].fptr);
                    if (n > 0)
                        comm->h_ret = 0;
                    else
                        comm->h_ret = 1;
                }
                else if (comm->operation == 3) // fwrite
                {
                    if (comm->fId >= args->filecnt)
                    {
                        comm->h_ret = 1;
                        pthread_mutex_unlock(&mutex);
                        continue;
                    }
                    if (args->files[comm->fId].shared)
                    {
                        fseek(args->files[comm->fId].fptr, 0, SEEK_END);
                        long fsz = ftell(args->files[comm->fId].fptr);
                        rewind(args->files[comm->fId].fptr);
                        char *buf = malloc(fsz);
                        fread(buf, 1, fsz, args->files[comm->fId].fptr);
                        fclose(args->files[comm->fId].fptr);

                        char new_path[F_PATH_LEN];
                        const char *old_path = args->files[comm->fId].path;
                        const char *fname = strrchr(old_path, '/');
                        if (fname)
                        {
                            int dir_len = (int)(fname + 1 - old_path); 
                            snprintf(new_path, F_PATH_LEN, "%.*svm%d_%s", dir_len, old_path, args->vm_id, fname + 1);
                        }
                        else
                        {
                            snprintf(new_path, F_PATH_LEN, "vm%d_%s", args->vm_id, old_path);
                        }

                        // char new_path[F_PATH_LEN];
                        // snprintf(new_path, F_PATH_LEN, "vm%d_%s", args->vm_id, args->files[comm->fId].path);

                        args->files[comm->fId].fptr = fopen(new_path, "w+");
                        fwrite(buf, 1, fsz, args->files[comm->fId].fptr);
                        free(buf);
                        args->files[comm->fId].shared = 0;
                        free(args->files[comm->fId].path);
                        args->files[comm->fId].path = strdup(new_path);
                        fseek(args->files[comm->fId].fptr, 0, SEEK_END);
                    }
                    void *buf;
                    prevediUint64ptr(&buf, comm->content, &v);
                    fseek(args->files[comm->fId].fptr, 0, SEEK_END);
                    size_t n = fwrite(buf, 1, comm->content_size, args->files[comm->fId].fptr);
                    fflush(args->files[comm->fId].fptr);
                    if (n > 0)
                        comm->h_ret = 0;
                    else
                        comm->h_ret = 1;
                }
                else if (comm->operation == 4) // fclose
                {
                    if (comm->fId >= args->filecnt)
                    {
                        comm->h_ret = 1;
                        pthread_mutex_unlock(&mutex);
                        continue;
                    }
                    if (args->files[comm->fId].fptr)
                    {
                        fclose(args->files[comm->fId].fptr);
                        args->files[comm->fId].fptr = NULL;
                        comm->h_ret = 0;
                    }
                    else
                    {
                        comm->h_ret = 1;
                    }
                }
                pthread_mutex_unlock(&mutex);
            }

            continue;
        case KVM_EXIT_HLT:
            printf("KVM_EXIT_HLT\n");
            stop = 1;
            break;
        case KVM_EXIT_SHUTDOWN:
            printf("Shutdown\n");
            stop = 1;
            break;
        default:
            printf("Default - exit reason: %d\n", v.run->exit_reason);
            break;
        }
        
    }
    
    vm_destroy(&v);
}

extern int optind;
extern char *optarg;
static unsigned int mem_in = 2;
static unsigned int pg_in = 4;
static char *guest_in[64];
static char *files_in[64];

int main(int argc, char *argv[])
{
    pthread_t threads[64];
    struct vm_thr_args args[64];
    static struct option cmd_argumenti[] = {
        {"memory", required_argument, 0, 'm'},
        {"page", required_argument, 0, 'p'},
        {"guest", required_argument, 0, 'g'},
        {"file", optional_argument, 0, 'f'},
        {0, 0, 0, 0}};
    int cmd_arg;
    int ind;
    int guest_id = 0;
    int guest_cnt = 0;
    int file_cnt = 0;
    int file_id = argc;
    while ((cmd_arg = getopt_long(argc, argv, "m:p:g:f:", cmd_argumenti, &ind)) != -1)
    {
        switch (cmd_arg)
        {
        case 'm':
            mem_in = atoi(optarg);
            break;

        case 'p':
            pg_in = atoi(optarg);
            break;

        case 'g':
            guest_in[guest_cnt++] = optarg;
            guest_id = optind;
            break;
        case 'f':
            files_in[file_cnt++] = optarg;
            file_id = optind;
            break;
        }
    }
    if (file_cnt > MINI_FD_MAX_CNT)
        file_cnt = MINI_FD_MAX_CNT;

    for (int i = 0; i < guest_cnt; i++)
    {

        args[i].guest = guest_in[i];
        args[i].mem_size = mem_in;
        args[i].pg_size = pg_in;
        args[i].filecnt = file_cnt;
        args[i].vm_id = i;
        for (size_t j = 0; j < file_cnt; j++)
        {
            args[i].files[j].path = strdup(files_in[j]);
            args[i].files[j].shared = 1;
            args[i].files[j].fptr = NULL;
        }

        pthread_create(
            &threads[i],
            NULL,
            vm_instance,
            (void *)&args[i]);
    }
    for (int i = 0; i < guest_cnt; i++)
    {
        pthread_join(threads[i], NULL);
    }
}
//sudo ./mini_hypervisor --memory 4 -p 2 -g guest1.img -g guest.img -f fajl1.txt -f ./flower.txt