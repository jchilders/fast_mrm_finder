/* mrm_uring.c — like mrm.c, but the per-file stats are issued through
 * io_uring (IORING_OP_STATX, mask=MTIME) at queue depth QD so their latency
 * overlaps instead of running one-at-a-time. Directory enumeration stays
 * synchronous (io_uring has no getdents op). */
#define _GNU_SOURCE
#include <liburing.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>

static const char *PRUNE[] = {".git","node_modules","vendor","target","dist","build",NULL};
static int pruned(const char*n){for(const char**p=PRUNE;*p;++p)if(!strcmp(n,*p))return 1;return 0;}

static char **files=NULL; static size_t nfiles=0, cap=0;
static void add(const char*p){ if(nfiles==cap){cap=cap?cap*2:1024; files=realloc(files,cap*sizeof*files);} files[nfiles++]=strdup(p); }

static void walk(char*path,size_t len){
  DIR*d=opendir(path); if(!d)return; struct dirent*e;
  while((e=readdir(d))){
    const char*n=e->d_name;
    if(n[0]=='.'&&(n[1]=='\0'||(n[1]=='.'&&n[2]=='\0')))continue;
    size_t nl=strlen(n); if(len+1+nl+1>4096)continue;
    path[len]='/'; memcpy(path+len+1,n,nl+1); size_t cl=len+1+nl;
    unsigned char t=e->d_type;
    if(t==DT_DIR){ if(!pruned(n)) walk(path,cl); }
    else if(t==DT_REG||t==DT_UNKNOWN){ add(path); }
    path[len]='\0';
  }
  closedir(d);
}

#define QD 256
int main(int argc,char**argv){
  char buf[4096]; const char*root=argc>1?argv[1]:"."; size_t l=strlen(root);
  if(l>=4096) return 1;
  memcpy(buf,root,l+1);
  while(l>1 && buf[l-1]=='/') buf[--l]=0;
  walk(buf,l);

  struct io_uring ring;
  if(io_uring_queue_init(QD,&ring,0)<0){perror("queue_init");return 1;}
  struct statx *stx=calloc(QD,sizeof*stx);
  size_t *slot_file=calloc(QD,sizeof*slot_file);
  int free_slots[QD], nfree=QD; for(int i=0;i<QD;i++)free_slots[i]=i;

  long bsec=-1,bnsec=-1; size_t bidx=(size_t)-1, next=0, inflight=0;
  while(next<nfiles || inflight>0){
    int submitted=0;
    while(inflight<QD && next<nfiles){
      struct io_uring_sqe*sqe=io_uring_get_sqe(&ring); if(!sqe)break;
      int slot=free_slots[--nfree]; slot_file[slot]=next;
      io_uring_prep_statx(sqe,AT_FDCWD,files[next],AT_SYMLINK_NOFOLLOW,STATX_MTIME,&stx[slot]);
      io_uring_sqe_set_data64(sqe,slot);
      next++; inflight++; submitted++;
    }
    if(submitted) io_uring_submit(&ring);
    struct io_uring_cqe*cqe;
    if(io_uring_wait_cqe(&ring,&cqe)<0) break;
    do{
      int slot=(int)io_uring_cqe_get_data64(cqe);
      if(cqe->res==0){
        long s=stx[slot].stx_mtime.tv_sec, ns=stx[slot].stx_mtime.tv_nsec;
        if(s>bsec||(s==bsec&&ns>bnsec)){bsec=s;bnsec=ns;bidx=slot_file[slot];}
      }
      free_slots[nfree++]=slot; inflight--;
      io_uring_cqe_seen(&ring,cqe);
    }while(io_uring_peek_cqe(&ring,&cqe)==0);
  }
  if(bidx!=(size_t)-1) puts(files[bidx]);
  io_uring_queue_exit(&ring);
  return 0;
}
