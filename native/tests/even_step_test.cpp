#include "../runtime/even_step.hpp"
#include <cstdio>
#include <random>
#include <vector>
static int bad=0; static void Check(bool ok,const char* what){ if(!ok){++bad;printf("FAIL %s\n",what);} }
int main(){
    {   EvenStep s; bool even=true; for(uint32_t p:{1,0,2,0,2,1,0,2,2,0,1,1})even&=s.Give(p,1)==1; Check(even,"one field: 0 2 0 2 becomes 1 1 1 1"); }
    {   EvenStep s; bool even=true; for(uint32_t p:{4,3,5,3,5,4,5,3,2,6})even&=s.Give(p,4)==4; Check(even,"four fields: 3 5 3 5 becomes 4 4 4 4"); }
    {   EvenStep s; s.Give(2,1); bool two=true; for(int i=0;i<50;++i)two&=s.Give(2,1)==2; Check(two,"steady half rate steps two fields each"); }
    {   EvenStep s; s.Give(4,4); uint32_t g=0; for(int i=0;i<50;++i)g=s.Give(6,4); Check(g==6,"slower than the target follows real time"); }
    {   EvenStep s; Check(s.Give(30,1)==29 && s.carry==1,"a long stop is given at once"); Check(s.Give(0,1)==1&&s.Give(0,1)==1&&s.Give(0,1)==0,"never more than a picture ahead"); }
    std::mt19937 r(7);
    for(uint32_t n:{1u,4u})for(int run=0;run<2000;++run){ EvenStep s; int64_t in=0,out=0; bool ok=true;
        for(int i=0;i<300;++i){ const uint32_t p=r()%(r()%20?3*n:40*n); in+=p; out+=s.Give(p,n); ok&=in-out==s.carry && std::abs(s.carry)<=int(n); }
        if(!ok){Check(false,"game time stays within one picture of real time");break;} }
    printf(bad?"%d failed\n":"even steps: all pass\n",bad); return bad!=0;
}
