#include "wl_erase_block.h"

enum { WHOLE = 65536 };

/* Where it lies in the partition, or -1 when it is torn or begins elsewhere. */
static ptrdiff_t place_of(WL_Flash *w, size_t sector)
{
    const size_t each = w->cfg.flash_sector_size, first = w->calcAddr(sector * each);
    if ((w->cfg.wl_partition_start_addr + first) % WHOLE) return -1;
    for (size_t i = 1; i < WHOLE / each; i++) if (w->calcAddr((sector + i) * each) != first + i * each) return -1;
    return w->cfg.wl_partition_start_addr + first;
}

extern "C" bool wl_erase_block(wl_handle_t handle, size_t sector)
{
    _lock_acquire(&s_instances_lock);
    if (check_handle(handle, __func__) != ESP_OK) {
        _lock_release(&s_instances_lock);
        return false;
    }
    _lock_acquire(&s_instances[handle].lock);
    _lock_release(&s_instances_lock);
    WL_Flash *w = s_instances[handle].instance;
    bool good = w->initialized && (sector + WHOLE / w->cfg.flash_sector_size) * w->cfg.flash_sector_size <= w->get_flash_size() && place_of(w, sector) >= 0;
    /* It wears the flash as sixteen do. Counting them may move a sector, and that the block. */
    for (size_t i = 0; good && i < WHOLE / w->cfg.flash_sector_size; i++) good = w->updateWL() == ESP_OK;
    const ptrdiff_t at = good ? place_of(w, sector) : -1;
    good = at >= 0 && w->partition->erase_range(at, WHOLE) == ESP_OK;
    _lock_release(&s_instances[handle].lock);
    return good;
}
