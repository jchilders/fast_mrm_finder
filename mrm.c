/* mrm.c — find the most-recently-modified regular file in a tree.
 * Hand-rolled walk: prunes junk dirs, uses d_type to avoid stat-ing
 * directories, stats only regular files, keeps mtime as a raw integer
 * (no text formatting/parsing), tracks the running max. Single process. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#ifdef __APPLE__
#define st_mtim st_mtimespec
#endif

static const char *PRUNE[] = {".git","node_modules","vendor","target","dist","build",NULL};
static struct { long sec; long nsec; char path[4096]; } best = {0,0,""};

static int pruned(const char *n){ for(const char**p=PRUNE;*p;++p) if(!strcmp(n,*p)) return 1; return 0; }

static void walk(char *path, size_t len){
    DIR *d = opendir(path);
    if(!d) return;
    struct dirent *e;
    while((e = readdir(d))){
        const char *n = e->d_name;
        if(n[0]=='.' && (n[1]=='\0' || (n[1]=='.'&&n[2]=='\0'))) continue;
        size_t nl = strlen(n);
        if(len + 1 + nl + 1 > 4096) continue;
        path[len]='/'; memcpy(path+len+1, n, nl+1);
        size_t cl = len+1+nl;
        unsigned char t = e->d_type;
        if(t==DT_DIR){ if(!pruned(n)) walk(path, cl); }
        else if(t==DT_REG || t==DT_UNKNOWN){
            struct stat st;
            if(lstat(path,&st)==0 && S_ISREG(st.st_mode)){
                long s=st.st_mtim.tv_sec, ns=st.st_mtim.tv_nsec;
                if(s>best.sec || (s==best.sec && ns>best.nsec)){
                    best.sec=s; best.nsec=ns; memcpy(best.path,path,cl+1);
                }
            }
        }
        path[len]='\0';
    }
    closedir(d);
}

int main(int argc, char **argv){
    char buf[4096];
    const char *root = argc>1 ? argv[1] : ".";
    size_t l = strlen(root);
    if(l>=4096) return 1;
    memcpy(buf, root, l+1);
    while(l>1 && buf[l-1]=='/') buf[--l]='\0';
    walk(buf, l);
    if(best.path[0]) puts(best.path);
    return 0;
}
