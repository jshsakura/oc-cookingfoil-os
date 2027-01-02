/* Link only in host tests, with the same libsmb2 headers as the tablet. */
#include <stdint.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <time.h>
#ifdef _WIN32
#include <winsock2.h>
#endif
#include "smb2.h"
#include "libsmb2.h"
struct smb2_context { int pos,sign,pass; };
struct smb2_context *smb2_init_context(void) { return calloc(1,sizeof(struct smb2_context)); }
void smb2_destroy_context(struct smb2_context *s) { free(s); }
void smb2_set_timeout(struct smb2_context *s,int t) { if(t<=0) abort(); }
void smb2_set_security_mode(struct smb2_context *s,uint16_t m) { if(m!=SMB2_NEGOTIATE_SIGNING_ENABLED) abort(); }
void smb2_set_sign(struct smb2_context *s,int v) { s->sign=v; }
void smb2_set_user(struct smb2_context *s,const char *u) { if(strcmp(u,"demo")) abort(); }
void smb2_set_password(struct smb2_context *s,const char *p) { s->pass=!strcmp(p,"example"); }
int smb2_connect_share(struct smb2_context *s,const char *host,const char *share,const char *u) {
    if(!s->sign || strcmp(host,"test") || strcmp(share,"Pictures") || strcmp(u,"demo")) abort();
    return s->pass?0:-EACCES;
}
struct smb2dir *smb2_opendir(struct smb2_context *s,const char *p) {
    return !strcmp(p,"photos")?(struct smb2dir *)s:NULL;
}
struct smb2dirent *smb2_readdir(struct smb2_context *s,struct smb2dir *d) {
    static struct smb2dirent items[]={
        {.name="book.cbz",.st.smb2_type=SMB2_TYPE_FILE},
        {.name="trips",.st.smb2_type=SMB2_TYPE_DIRECTORY},
        {.name="a.JPG",.st.smb2_type=SMB2_TYPE_FILE},
        {.name="../b.jpeg",.st.smb2_type=SMB2_TYPE_FILE}
    };
    return s->pos<4?&items[s->pos++]:NULL;
}
void smb2_closedir(struct smb2_context *s,struct smb2dir *d) {}
struct smb2fh *smb2_open(struct smb2_context *s,const char *p,int flags) {
    if(flags==O_RDONLY && !strcmp(p,"photos/book.cbz")) return (struct smb2fh *)fopen("book.cbz","rb");
    if(flags!=O_RDONLY || strcmp(p,"photos/a.JPG")) abort();
    return (struct smb2fh *)fopen(p,"rb");
}
int smb2_fstat(struct smb2_context *s,struct smb2fh *f,struct smb2_stat_64 *st) {
    if(fseek((FILE*)f,0,SEEK_END))return -1;
    st->smb2_size=ftell((FILE*)f);return 0;
}
int smb2_pread(struct smb2_context *s,struct smb2fh *f,uint8_t *buf,uint32_t n,uint64_t at) {
    if(fseek((FILE*)f,(long)at,SEEK_SET))return -1;
    return (int)fread(buf,1,n,(FILE*)f);
}
int smb2_read(struct smb2_context *s,struct smb2fh *f,uint8_t *buf,uint32_t n) {
    return (int)fread(buf,1,n,(FILE *)f);
}
int smb2_close(struct smb2_context *s,struct smb2fh *f) { return fclose((FILE *)f); }
