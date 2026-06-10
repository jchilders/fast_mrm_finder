/* mrm_bulk.c — macOS only: same prune-walk as mrm.c, but enumeration
 * and mtime retrieval happen in the same syscall via getattrlistbulk(2):
 * each call fills a buffer with (name, objtype, mtime) for a whole batch of
 * entries, so there is no per-file stat at all. This is the macOS analog of
 * the Linux io_uring batched-statx build — except it batches the directory
 * reads *and* the stats, cutting syscalls from O(files) to O(dirs). */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/attr.h>
#include <sys/vnode.h>

#define BULK_BUF (64*1024)

static const char *PRUNE[] = {".git","node_modules","vendor","target","dist","build",NULL};
static struct { long sec; long nsec; char path[4096]; } best = {0,0,""};

static int pruned(const char *n){ for(const char**p=PRUNE;*p;++p) if(!strcmp(n,*p)) return 1; return 0; }

static void walk(int dfd, char *path, size_t len){
    struct attrlist req = {
        .bitmapcount = ATTR_BIT_MAP_COUNT,
        .commonattr  = ATTR_CMN_RETURNED_ATTRS | ATTR_CMN_NAME
                     | ATTR_CMN_OBJTYPE | ATTR_CMN_MODTIME,
    };
    char *buf = malloc(BULK_BUF);
    /* subdir names are copied out and recursed into after enumeration, so
     * the 64K batch buffer is freed before recursing (flat stack usage) */
    char *subs = NULL; size_t slen = 0, scap = 0;
    if(!buf) return;
    int n;
    while((n = getattrlistbulk(dfd, &req, buf, BULK_BUF, 0)) > 0){
        char *ent = buf;
        for(int i=0; i<n; i++){
            uint32_t elen; memcpy(&elen, ent, sizeof elen);
            char *f = ent + sizeof elen;
            attribute_set_t ret; memcpy(&ret, f, sizeof ret); f += sizeof ret;
            const char *name = NULL;
            if(ret.commonattr & ATTR_CMN_NAME){
                attrreference_t ar; memcpy(&ar, f, sizeof ar);
                name = f + ar.attr_dataoffset;
                f += sizeof ar;
            }
            fsobj_type_t type = VNON;
            if(ret.commonattr & ATTR_CMN_OBJTYPE){ memcpy(&type, f, sizeof type); f += sizeof type; }
            struct timespec mt = {0,0};
            if(ret.commonattr & ATTR_CMN_MODTIME) memcpy(&mt, f, sizeof mt);
            ent += elen;
            if(!name) continue;
            size_t nl = strlen(name);
            if(len + 1 + nl + 1 > sizeof best.path) continue;
            if(type == VDIR){
                if(pruned(name)) continue;
                if(slen + nl + 1 > scap){
                    scap = scap ? scap : 4096;
                    while(scap < slen + nl + 1) scap *= 2;
                    char *ns = realloc(subs, scap);
                    if(!ns) continue;
                    subs = ns;
                }
                memcpy(subs + slen, name, nl + 1); slen += nl + 1;
            } else if(type == VREG){
                if(mt.tv_sec > best.sec || (mt.tv_sec == best.sec && mt.tv_nsec > best.nsec)){
                    best.sec = mt.tv_sec; best.nsec = mt.tv_nsec;
                    path[len] = '/'; memcpy(path+len+1, name, nl+1);
                    memcpy(best.path, path, len+1+nl+1);
                    path[len] = '\0';
                }
            }
        }
    }
    free(buf);
    for(size_t off = 0; off < slen; ){
        const char *name = subs + off;
        size_t nl = strlen(name);
        off += nl + 1;
        int sub = openat(dfd, name, O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
        if(sub < 0) continue;
        path[len] = '/'; memcpy(path+len+1, name, nl+1);
        walk(sub, path, len+1+nl);
        close(sub);
        path[len] = '\0';
    }
    free(subs);
}

int main(int argc, char **argv){
    char buf[4096];
    const char *root = argc>1 ? argv[1] : ".";
    size_t l = strlen(root);
    if(l >= sizeof buf) return 1;
    memcpy(buf, root, l+1);
    while(l>1 && buf[l-1]=='/') buf[--l] = '\0';
    int fd = open(buf, O_RDONLY|O_DIRECTORY|O_CLOEXEC);
    if(fd < 0){ perror(buf); return 1; }
    walk(fd, buf, l);
    close(fd);
    if(best.path[0]) puts(best.path);
    return 0;
}
