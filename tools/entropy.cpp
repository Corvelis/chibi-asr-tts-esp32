#include <cstdint>
#include <vector>
#include <cstdio>
#include <algorithm>
#include <cassert>
using namespace std;
int main(){
 uint32_t n;
 while(fread(&n,4,1,stdin)){
    vector<uint8_t> raw(n), out;
    assert(fread(raw.data(),1,n,stdin)==n);
    uint32_t count[256]={},at[256];uint16_t freq[256]={};
    for(auto c:raw)++count[c];
    int sum=0;
    for(int i=0;i<256;i++)if(count[i]){
        freq[i]=max(1u,(count[i]*2048u+n/2)/n);sum+=freq[i];
    }
    while(sum!=2048){
        int best=-1;
        double priority=-1e20;
        for(int c=0;c<256;++c)if(count[c]&&(sum<2048||freq[c]>1)){
            double score=double(count[c])*2048/n-freq[c];
            if(sum>2048)score=-score;
            if(score>priority)priority=score,best=c;
        }
        assert(best>=0);int d=sum<2048?1:-1;freq[best]+=d;sum+=d;
    }
    sum=0;
    for(int i=0;i<256;i++)at[i]=sum,sum+=freq[i];
    uint32_t x=1<<23;
    for(auto it=raw.rbegin();it!=raw.rend();++it){
        uint8_t c=*it;
        uint32_t f=freq[c];
        while(x>=f*(1u<<20))out.push_back(x&255),x>>=8;
        x=((x/f)<<11)+x%f+at[c];
    }
    reverse(out.begin(),out.end());
    uint32_t size=520+out.size();
    fwrite(&size,4,1,stdout);fwrite(&n,4,1,stdout);fwrite(freq,2,256,stdout);
    fwrite(&x,4,1,stdout);fwrite(out.data(),1,out.size(),stdout);
 }
}
