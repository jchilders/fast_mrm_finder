/* mrm.c — find the most-recently-modified regular file in a tree.
 * One source, one binary; the walker is chosen at compile time:
 *
 *   macOS:  getattrlistbulk(2) — enumeration and mtime retrieval happen in
 *           the same syscall: each call returns (name, type, mtime) for a
 *           whole batch of entries, so there is no per-file stat at all and
 *           syscalls drop from O(files) to O(dirs).
 *   else:   serial walk — prune junk dirs, d_type to avoid stat-ing
 *           directories, lstat only regular files, raw-integer mtime max.
 *
 * Build with -DMRM_SERIAL to force the portable serial walker on macOS
 * (used to cross-check the two implementations agree). */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char *PRUNE[] = {".git","node_modules","vendor","target","dist","build",NULL};
static struct { time_t sec; long nsec; char path[4096]; } best = {0,0,""};

static int pruned(const char *n){ for(const char**p=PRUNE;*p;++p) if(!strcmp(n,*p)) return 1; return 0; }

static void record(const char *path, size_t len, time_t sec, long nsec){
    if(sec > best.sec || (sec == best.sec && nsec > best.nsec)){
        best.sec = sec; best.nsec = nsec;
        memcpy(best.path, path, len+1);
    }
}

#if defined(__APPLE__) && !defined(MRM_SERIAL)
#define MRM_BULK 1
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/attr.h>
#include <sys/vnode.h>

#define BULK_BUF (64*1024)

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
                    size_t ncap = scap ? scap : 4096;
                    while(ncap < slen + nl + 1) ncap *= 2;
                    char *ns = realloc(subs, ncap);
                    if(!ns) continue;
                    subs = ns; scap = ncap;
                }
                memcpy(subs + slen, name, nl + 1); slen += nl + 1;
            } else if(type == VREG){
                path[len] = '/'; memcpy(path+len+1, name, nl+1);
                record(path, len+1+nl, mt.tv_sec, mt.tv_nsec);
                path[len] = '\0';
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

#else /* serial walker (Linux, BSDs, or -DMRM_SERIAL) */
#include <dirent.h>
#include <sys/stat.h>
#ifdef __APPLE__
#define st_mtim st_mtimespec
#endif

static void walk(char *path, size_t len){
    DIR *d = opendir(path);
    if(!d) return;
    struct dirent *e;
    while((e = readdir(d))){
        const char *n = e->d_name;
        if(n[0]=='.' && (n[1]=='\0' || (n[1]=='.'&&n[2]=='\0'))) continue;
        size_t nl = strlen(n);
        if(len + 1 + nl + 1 > sizeof best.path) continue;
        path[len]='/'; memcpy(path+len+1, n, nl+1);
        size_t cl = len+1+nl;
        unsigned char t = e->d_type;
        if(t==DT_DIR){ if(!pruned(n)) walk(path, cl); }
        else if(t==DT_REG || t==DT_UNKNOWN){
            struct stat st;
            if(lstat(path,&st)==0){
                if(S_ISREG(st.st_mode))
                    record(path, cl, st.st_mtim.tv_sec, st.st_mtim.tv_nsec);
                else if(S_ISDIR(st.st_mode) && !pruned(n))
                    walk(path, cl);   /* dir on a fs that reports DT_UNKNOWN */
            }
        }
        path[len]='\0';
    }
    closedir(d);
}
#endif

int main(int argc, char **argv){
    char buf[4096];
    const char *root = argc>1 ? argv[1] : ".";
    size_t l = strlen(root);
    if(l >= sizeof buf) return 1;
    memcpy(buf, root, l+1);
    while(l>1 && buf[l-1]=='/') buf[--l]='\0';
#ifdef MRM_BULK
    int fd = open(buf, O_RDONLY|O_DIRECTORY|O_CLOEXEC);
    if(fd < 0){ perror(buf); return 1; }
    walk(fd, buf, l);
    close(fd);
#else
    walk(buf, l);
#endif
    if(best.path[0]) puts(best.path);
    return 0;
}
