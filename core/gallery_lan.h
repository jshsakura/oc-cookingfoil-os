#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* One read-only directory listing (one name per line) or file download. */
typedef struct gallery_transfer gallery_transfer_t;
int gallery_lan_check(const char *base);
gallery_transfer_t *gallery_lan_open(const char *base,const char *login,const char *leaf);
gallery_transfer_t *gallery_lan_range(const char *base,const char *login,const char *leaf,int offset,unsigned length);
int gallery_lan_pull(gallery_transfer_t *job,uint8_t *data,size_t room);
void gallery_lan_drop(gallery_transfer_t *job);
