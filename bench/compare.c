#include "skippy.h"
bool debuglog = false;
static MainWin mw;
static ClientWin cw[64];
static dlist nodes[64];
static int result[2][130];
void baseline(MainWin *, dlist *, unsigned *, unsigned *);
static long long ns(void) {
 struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
 return ts.tv_sec * 1000000000LL + ts.tv_nsec;
}
static long long run(int v,int n,int seed) {
 unsigned w=0,h=0;
 mw.width = seed%3 ? 1920 : 2560; mw.height=seed%3 ? 1080:1440;
 mw.distance=seed%4 ? 50 : 35;
 srand(11+seed);
 for (int i=0;i<n;++i) {
  cw[i]=(ClientWin){0}; cw[i].mainwin=&mw;
  cw[i].src.width = seed==0?1229: 240 + rand()%1400;
  cw[i].src.height = seed==0?718: 180 + rand()%810;
  cw[i].x=seed==0?0: rand()%1200-120;
  cw[i].y=seed==0?0: rand()%620-80;
  nodes[i]=(dlist){.prev=i?nodes+i-1:NULL,.next=i+1<n?nodes+i+1:NULL,.data=cw+i};
 }
 long long start=ns();
 (v?layout_cosmos:baseline)(&mw,nodes,&w,&h);
 long long t=ns()-start;
 result[v][0]=w;result[v][1]=h;
 for(int i=0;i<n;++i){ result[v][2+i*2]=cw[i].x;result[v][3+i*2]=cw[i].y; }
 return t;
}
static int cmp(const void *a,const void *b) {
 long long x=*(const long long*)a,y=*(const long long*)b;return (x>y)-(x<y);
}
int main(void){
 int sizes[]={1,2,6,12,24,40};
 int failed=0;
 for(unsigned k=0;k<sizeof(sizes)/sizeof(*sizes);k++){
  int n=sizes[k]; long long t[2][15];int changed=0;
  for(int s=0;s<15;s++) {
    for(int j=0;j<2;j++){int v=(j+s)%2;t[v][s]=run(v,n,s);}
    if(memcmp(result[0],result[1],(2+2*n)*sizeof(int)))changed++;
  }
  for(int j=0;j<2;j++)qsort(t[j],15,sizeof(long long),cmp);
  printf("%d windows median us %.2f -> %.2f, mismatches %d/15\n",n,t[0][7]/1e3,t[1][7]/1e3,changed);
  fflush(stdout);failed+=changed;
 }
 return failed!=0;
}
