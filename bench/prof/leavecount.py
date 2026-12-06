#!/usr/bin/env python3
"""leavecount.py X.c > Y.c : instrument emitted C so that each `return leave(...)` site is counted; at exit the top
sites are printed to stderr as fn:line count (line of the instrumented file)."""
import sys,re
s=open(sys.argv[1]).read()
old='__attribute__((unused,noinline,cold)) static V leave(const Ins*ip,V*r,Fr*fs,V*K){at(ip,r,fs,K);return GONE;}'
assert old in s
new=r'''#include <stdio.h>
#include <stdlib.h>
static struct{const char*f;int l,pc;long n;}lv_[4096];static int nlv_;
static int lvcmp_(const void*a,const void*b){long x=((const typeof(lv_[0])*)a)->n,y=((const typeof(lv_[0])*)b)->n;return x<y?1:x>y?-1:0;}
static void lvdump_(void){qsort(lv_,nlv_,sizeof lv_[0],lvcmp_);long t=0;for(int i=0;i<nlv_;i++)t+=lv_[i].n;fprintf(stderr,"leaves: %ld\n",t);for(int i=0;i<nlv_&&i<12;i++)fprintf(stderr,"  %s line %d pc %d: %ld\n",lv_[i].f,lv_[i].l,lv_[i].pc,lv_[i].n);}
__attribute__((unused,noinline,cold)) static V leave_(const Ins*ip,V*r,Fr*fs,V*K,const char*f,int l){at(ip,r,fs,K);int i=0;for(;i<nlv_;i++)if(lv_[i].l==l)break;if(i==nlv_&&nlv_<4096){if(!nlv_)atexit(lvdump_);lv_[nlv_++]=(typeof(lv_[0])){f,l,(int)(ip-((Pr*)K[-1])->code),0};}if(i<4096)lv_[i].n++;return GONE;}
#define leave(ip,r,fs,K) leave_(ip,r,fs,K,__func__,__LINE__)
'''
sys.stdout.write(s.replace(old,new))
