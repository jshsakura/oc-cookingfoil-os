/*
 * Why the device went down by itself. A crash leaves its cause and the way it was reached in the memory that a restart
 * keeps, and the next start writes both to config/fell.log and has them for the screen: whoever holds the board need
 * not have a cable in it when it happens. The numbers are read with
 *   xtensa-esp32s3-elf-addr2line -pfiaC -e cookingfoil.elf <numbers>
 */
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "app.h"
#include "esp_attr.h"
#include "esp_cpu_utils.h"
#include "esp_debug_helpers.h"
#include "esp_heap_caps.h"
#include "esp_memory_utils.h"
#include "esp_private/panic_internal.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "port.h"
#include "xtensa_context.h"

#define LOG "/storage/config/fell.log"
#define LOG_MOST 8192
#define MAGIC 0xf0117e11u
#define STEPS 10

static RTC_NOINIT_ATTR struct {
    uint32_t magic, core, cause, address, count, step[STEPS];
    char task[16];
} last;

void __real_esp_panic_handler(panic_info_t *info);
void IRAM_ATTR __wrap_esp_panic_handler(panic_info_t *info)
{
    last.magic = 0;
    last.core = (uint32_t) info->core;
    last.count = last.cause = last.address = 0;
    last.task[0] = 0;
    const XtExcFrame *frame = info->frame;
    if (frame) {
        last.cause = (uint32_t) frame->exccause;
        last.address = (uint32_t) frame->excvaddr;
        esp_backtrace_frame_t at = {.pc = (uint32_t) frame->pc, .sp = (uint32_t) frame->a1, .next_pc = (uint32_t) frame->a0, .exc_frame = frame};
        for (bool more = true; more && last.count < STEPS;) {
            last.step[last.count++] = esp_cpu_process_stack_pc(at.pc);
            if (!at.next_pc || !(esp_stack_ptr_is_sane(at.sp) || esp_ptr_external_ram((const void *) at.sp))) break;
            more = esp_backtrace_get_next_frame(&at);
        }
    }
    const char *name = pcTaskGetName(NULL);
    for (int i = 0; name && i < 15; i++) {
        last.task[i] = name[i], last.task[i + 1] = 0;
        if (!name[i]) break;
    }
    last.magic = MAGIC;
    __real_esp_panic_handler(info);
}

bool port_fell(char *out, size_t size)
{
    static bool told;
    const esp_reset_reason_t why = esp_reset_reason();
    const bool known = last.magic == MAGIC && last.count <= STEPS;
    last.magic = 0;
    if (told) return false;
    told = true;
    const char *what = why == ESP_RST_PANIC ? "PANIC" : why == ESP_RST_BROWNOUT ? "BROWNOUT" : why == ESP_RST_INT_WDT ? "INT WDT"
                       : why == ESP_RST_TASK_WDT ? "TASK WDT" : why == ESP_RST_WDT ? "WDT" : why == ESP_RST_PWR_GLITCH ? "POWER GLITCH" : NULL;
    if (!what) return false;
    int n = snprintf(out, size, "%s", what);
    if (known) {
        last.task[15] = 0;
        n += snprintf(out + n, size - (size_t) n, " %u %s\n", (unsigned) last.cause, last.task);
        for (uint32_t i = 0; i < last.count && i < 6 && n + 10 < (int) size; i++)
            n += snprintf(out + n, size - (size_t) n, "%08x%s", (unsigned) last.step[i], i % 2 ? "\n" : " ");
    }
    struct stat st;
    FILE *f = fopen(LOG, stat(LOG, &st) == 0 && st.st_size > LOG_MOST ? "w" : "a");
    if (f) {
        fprintf(f, "%s %lld %s", FOIL_VERSION, (long long) time(NULL), what);
        if (known) {
            fprintf(f, " cause=%u address=%08x core=%u task=%s", (unsigned) last.cause, (unsigned) last.address, (unsigned) last.core, last.task);
            for (uint32_t i = 0; i < last.count; i++) fprintf(f, " %08x", (unsigned) last.step[i]);
        }
        fputc('\n', f);
        fclose(f);
    }
    return true;
}

void board_fell_log(void)
{
    char line[300];
    FILE *f = fopen(LOG, "r");
    while (f && fgets(line, sizeof line, f)) printf("FELL %s", line);
    if (f) fclose(f);
    puts("FELL end");
}
