/* Exact square assignment via bounded subset dynamic programming.
 * Define MULIB_IMPL_ASSIGNMENT in exactly one C translation unit.
 * See manual/mulib-assignment.md for scope and ownership.
 */
#ifndef MULIB_ASSIGNMENT_H
#define MULIB_ASSIGNMENT_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_assignment_solve(const uint32_t *cost,size_t n,uint64_t *dp,size_t cap,size_t *choice,size_t *assignment,uint64_t *total);

int mulib_assignment_hungarian(const uint32_t *cost,size_t n,int64_t *u,int64_t *v,int64_t *minv,size_t *p,size_t *way,uint8_t *used,size_t *assignment,uint64_t *total);

#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_ASSIGNMENT) && !defined(MULIB_ASSIGNMENT_IMPLEMENTED)
#define MULIB_ASSIGNMENT_IMPLEMENTED
int mulib_assignment_solve(const uint32_t *cost,size_t n,uint64_t *dp,size_t cap,size_t *choice,size_t *assignment,uint64_t *total){
    if(!cost||!dp||!choice||!assignment||!total||!n||n>20)return 0;
    size_t states=(size_t)1<<n;
    if(cap<states)return 0;
    dp[0]=0;
    for(size_t mask=1;mask<states;mask++){
        size_t row=0;
        for(size_t x=mask;x;x&=x-1)row++;
        dp[mask]=UINT64_MAX;
        for(size_t j=0;j<n;j++)if(mask&((size_t)1<<j)){
            size_t before=mask^((size_t)1<<j);
            uint64_t c=dp[before]+cost[(row-1)*n+j];
            if(c<dp[mask]){
                dp[mask]=c;
                choice[mask]=j;
            }
        }
    }
    size_t mask=states-1;
    *total=dp[mask];
    for(size_t i=n;i;i--){
        size_t j=choice[mask];
        assignment[i-1]=j;
        mask^=(size_t)1<<j;
    }
    return 1;
}

int mulib_assignment_hungarian(const uint32_t *cost,size_t n,int64_t *u,int64_t *v,int64_t *minv,size_t *p,size_t *way,uint8_t *used,size_t *assignment,uint64_t *total)
{
    if(!cost||!n||n>INT32_MAX||n>SIZE_MAX/n||!u||!v||!minv||!p||!way||!used||!assignment||!total)return 0;
    /* Bound O(n*max_cost) dual potentials in signed 64 bits. */
    for(size_t j=0;j<=n;j++){u[j]=v[j]=0;p[j]=0;}
    for(size_t i=1;i<=n;i++){
        p[0]=i;size_t j0=0;
        for(size_t j=0;j<=n;j++){minv[j]=INT64_MAX;used[j]=0;way[j]=0;}
        do{
            used[j0]=1;size_t i0=p[j0],j1=0;int64_t delta=INT64_MAX;
            for(size_t j=1;j<=n;j++)if(!used[j]){
                int64_t cur=(int64_t)cost[(i0-1)*n+j-1]-u[i0]-v[j];
                if(cur<minv[j]){minv[j]=cur;way[j]=j0;}
                if(minv[j]<delta){delta=minv[j];j1=j;}
            }
            if(!j1)return 0;
            for(size_t j=0;j<=n;j++)if(used[j]){u[p[j]]+=delta;v[j]-=delta;}else minv[j]-=delta;
            j0=j1;
        }while(p[j0]!=0);
        do{size_t j1=way[j0];p[j0]=p[j1];j0=j1;}while(j0);
    }
    uint64_t sum=0;
    for(size_t j=1;j<=n;j++){assignment[p[j]-1]=j-1;sum+=cost[(p[j]-1)*n+j-1];}
    *total=sum;return 1;
}

#endif
