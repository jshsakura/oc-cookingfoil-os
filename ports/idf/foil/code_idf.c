/* A program in the large memory (core/core_file.h). What the heap gives cannot run, so the same memory is shown a
 * second time at another address, where it can. All is done there from then on; the first is not touched again. */
#include "core_file.h"

#include <stdlib.h>

#include "sdkconfig.h"

const char *port_core_dir(void) { return "/storage/cores"; }

#ifdef CONFIG_IDF_TARGET_ESP32P4
#include "esp_cache.h"
#include "esp_log.h"
#include "esp_mmu_map.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

/* While the addresses are changed the large memory stands still, and the thread that plays has its stack there. So a
 * short task does it, with one in the chip's own memory. */
typedef struct {
    void *at, *run;
    size_t size;
    esp_err_t bad;
    SemaphoreHandle_t done;
} job_t;

static void place_task(void *arg)
{
    job_t *j = arg;
    esp_paddr_t place;
    mmu_target_t target;
    j->bad = esp_mmu_vaddr_to_paddr(j->at, &place, &target);
    /* The driver takes no word for "runs and is written", though nothing guards these addresses either way: a console
       keeps its own data beside its code. So what is let in here has to be trusted. */
    if (!j->bad) j->bad = esp_mmu_map(place, j->size, target, MMU_MEM_CAP_EXEC | MMU_MEM_CAP_READ | MMU_MEM_CAP_32BIT, ESP_MMU_MMAP_FLAG_PADDR_SHARED, &j->run);
    xSemaphoreGive(j->done);
    vTaskDelete(NULL);
}

static void drop_task(void *arg)
{
    job_t *j = arg;
    j->bad = esp_mmu_unmap(j->run);
    xSemaphoreGive(j->done);
    vTaskDelete(NULL);
}

static bool on_own_stack(TaskFunction_t what, job_t *j)
{
    StaticSemaphore_t room; /* what is waited on may lie anywhere: it is only touched before and after */
    j->done = xSemaphoreCreateBinaryStatic(&room);
    if (xTaskCreate(what, "code", 3072, j, uxTaskPriorityGet(NULL), NULL) != pdPASS) return false;
    xSemaphoreTake(j->done, portMAX_DELAY);
    return !j->bad;
}

void *port_code_place(void *at, size_t size)
{
    job_t j = {.at = at, .size = size};
    if (esp_cache_msync(at, size, ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_INVALIDATE) == ESP_OK && on_own_stack(place_task, &j)) return j.run;
    ESP_LOGE("code", "no place for a program: %x", j.bad);
    return NULL;
}

void port_code_ready(void *run, size_t size)
{
    esp_cache_msync(run, size, ESP_CACHE_MSYNC_FLAG_DIR_C2M);
    esp_cache_msync(run, size, ESP_CACHE_MSYNC_FLAG_DIR_M2C | ESP_CACHE_MSYNC_FLAG_TYPE_INST);
}

void port_code_drop(void *run, size_t size)
{
    /* Nothing of it may be written back once the memory is somebody else's. */
    esp_cache_msync(run, size, ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_INVALIDATE);
    job_t j = {.run = run, .size = size};
    if (!on_own_stack(drop_task, &j)) abort(); /* to go on would give away memory that still runs */
}
#elif defined(CONFIG_IDF_TARGET_ESP32S3)
#include "esp_cache.h"

/* This chip shows all of the large memory twice: to read and write, and RUNS_AT further to run. The file was made for
 * that (tools/core_file.py), so a program stays where it is. */
#define RUNS_AT 0x06000000

void *port_code_place(void *at, size_t size) { return (void) size, at; }

void port_code_ready(void *run, size_t size)
{
    esp_cache_msync(run, size, ESP_CACHE_MSYNC_FLAG_DIR_C2M);
    esp_cache_msync((uint8_t *) run + RUNS_AT, size, ESP_CACHE_MSYNC_FLAG_DIR_M2C | ESP_CACHE_MSYNC_FLAG_TYPE_INST);
}

void port_code_drop(void *run, size_t size) { (void) run, (void) size; }
#else
void *port_code_place(void *at, size_t size) { return (void) at, (void) size, NULL; }
void port_code_ready(void *run, size_t size) { (void) run, (void) size; }
void port_code_drop(void *run, size_t size) { (void) run, (void) size; }
#endif
