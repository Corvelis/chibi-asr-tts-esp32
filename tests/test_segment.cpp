#include <cstdlib>
#include <cassert>
#include <iostream>
#include <vector>
#include "../core/segment.hpp"
int main(int argc,char**argv){
    using namespace segment;
    std::vector<int16_t> buf(60*rate);
    if(argc==1){
        std::fill(buf.begin(),buf.end(),-32768);
        assert(cut(buf.data())==440*frame);
        std::fill(buf.begin()+2*rate,buf.begin()+3*rate,0);
        assert(cut(buf.data())==250*frame);
        for(int n: {window-1,window,window+1,80800,160000,960000}){
            int at=0;
            while(n-at>window){
                int k=cut(buf.data()+at);
                assert(k>=135*frame && k<=440*frame);
                at+=k;
            }
            assert(n-at>=4000 && n-at<=window);
        }
        std::cout<<"segment tests passed\n";
        return 0;
    }
    std::cin.read((char*)buf.data(),buf.size()*2);
    int n=int(std::cin.gcount()/2);
    for(int at=0;at<n;){
        int len=n-at>window?cut(buf.data()+at):n-at;
        std::cout<<at<<' '<<len<<'\n';at+=len;
    }
}
