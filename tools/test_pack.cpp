#include "stream_weights.h"
#include <cstdio>
#include <vector>
#include <cassert>
int main(){
 using namespace streamed;
 for(;;){
   uint32_t n;
   if(fread(&n,4,1,stdin)!=1)break;
   std::vector<uint8_t> raw(n+4);
   memcpy(raw.data(),&n,4);
   assert(fread(raw.data()+4,1,n,stdin)==n);
   std::vector<uint8_t> out(length(raw.data()));
   assert(decode(raw.data(),out.data(),out.size())==raw.data()+n+4);
   fwrite(out.data(),1,out.size(),stdout);
 }
}
