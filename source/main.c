#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>

#include <wafel/utils.h>
#include <wafel/services/fsa.h>
#include <wafel/ios/thread.h>
#include <wafel/ios/svc.h>

#include "led.h"

#define LED_STACK_SIZE      0x4000
#define CROSS_PROCESS_HEAP_ID 0xcaff
#define SYSLOG_PTR_ADDR  0x05095ECCu
#define SYSLOG_OFFSET    0x10u
#define SYSLOG_SIZE      0x40000u
#define DUMP_CHUNK       0x5000u

static uint8_t led_stack[LED_STACK_SIZE] __attribute__((aligned(8)));

static void mount_sd(int fd, const char* path){
    int ret = FSA_Mount(fd, "/dev/sdcard01", path, 0, NULL, 0);
    while(ret < 0){
        ret = FSA_Mount(fd, "/dev/sdcard01", path, 0, NULL, 0);
        usleep(1000);
    }
    SetNotificationLED(NOTIF_LED_ORANGE_BLINKING);
}

static int write_mem_to_file(int fsaHandle, int fh, const void *ptr, uint32_t len){
    void *buf = iosAllocAligned(CROSS_PROCESS_HEAP_ID, DUMP_CHUNK, 0x40);
    if(!buf) return -1;
    uint32_t off = 0;
    while(off < len){
        uint32_t n = len - off;
        if(n > DUMP_CHUNK) n = DUMP_CHUNK;
        memcpy(buf, (const uint8_t*)ptr + off, n);
        FSA_WriteFile(fsaHandle, buf, n, 1, fh, 0);
        off += n;
    }
    iosFree(CROSS_PROCESS_HEAP_ID, buf);
    return 0;
}

static u32 led_thread(void* arg) {
    int fsaHandle = -1;
    int i = 1;
    while(fsaHandle < 0){
        usleep(1000);
        fsaHandle = FSA_Open();
        debug_printf("FSA open attempt %d %X", i++, fsaHandle);
    }

    mount_sd(fsaHandle, "/vol/sdcard/");

    while(1){
        int dumpHandle = 0;
        if(FSA_OpenFile(fsaHandle, "/vol/sdcard/syslog_dump.bin", "a", &dumpHandle) < 0){
            break;
        }

        volatile uint32_t *syslog_ptr = (volatile uint32_t*)(uintptr_t)SYSLOG_PTR_ADDR;
        uint32_t base = *syslog_ptr;
        if(base != 0 && base != 0xFFFFFFFFu){
            uint8_t *data = (uint8_t*)(uintptr_t)(base + SYSLOG_OFFSET);
            // full SYSLOG_SIZE bytes every iteration
            write_mem_to_file(fsaHandle, dumpHandle, data, SYSLOG_SIZE);
        }

        FSA_FlushFile(fsaHandle, dumpHandle);
        FSA_CloseFile(fsaHandle, dumpHandle);
        usleep(1000000); // 1 s
    }

    return 0;
}

void kern_main(void) {}

void mcp_main(void) {
    u32* stack_top = (u32*)(led_stack + LED_STACK_SIZE);
    int th = iosCreateThread(led_thread, NULL, stack_top, LED_STACK_SIZE, 0x64, 1);
    if (th >= 0) iosStartThread(th);
}
