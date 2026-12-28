#include "core/NtfsMft.h"
#include <cstring>
#include <iostream>

using namespace diskman;
namespace {
template<class T>void put(std::vector<std::byte>& b,std::size_t at,T v){std::memcpy(b.data()+at,&v,sizeof(v));}
std::vector<std::byte> page(std::uint64_t next){std::vector<std::byte> b(8);put(b,0,next);return b;}
void record(std::vector<std::byte>& b,std::uint64_t ref,std::uint32_t attributes,std::uint16_t version=2){
    const auto offset=b.size();b.resize(offset+64);
    put(b,offset,std::uint32_t{64});put(b,offset+4,version);put(b,offset+6,std::uint16_t{0});put(b,offset+8,ref);
    put(b,offset+52,attributes);put(b,offset+56,std::uint16_t{2});put(b,offset+58,std::uint16_t{60});put(b,offset+60,std::uint16_t{'a'});
}
}
int main(){
    int failures=0;auto expect=[&](bool ok,const char* what){if(!ok){++failures;std::cerr<<"FAIL: "<<what<<'\n';}};
    constexpr std::uint64_t dirRef=0x0002000000000012ULL,second=0x0001000000000050ULL;
    MftIndex index;index.volumeSerial=42;
    auto a=page(100);record(a,dirRef,0x10);record(a,3,0x20);record(a,4,0x410);
    expect(appendMftPage(a,index)==MftStatus::indexing&&index.records==3&&index.directories.size()==1&&index.next==100,"directory refs only, reparse excluded");
    auto b=page(200);record(b,second,0x10);record(b,dirRef,0x10);
    expect(appendMftPage(b,index)==MftStatus::indexing&&index.records==5,"continuation page");
    auto repeated=page(200);expect(appendMftPage(repeated,index)==MftStatus::invalidData,"replayed cursor rejected");
    finishMftIndex(index);expect(index.status==MftStatus::ready&&index.directories.size()==2,"sort/unique refs");
    unsigned char id[16]{};std::memcpy(id,&dirRef,8);
    expect(index.order(42,id)==0x12,"full FRN match schedules by record ordinal");
    expect(index.order(43,id)==mftUnknownOrder,"different volume rejected");id[8]=1;
    expect(index.order(42,id)==mftUnknownOrder,"non-64-bit file ID rejected");id[8]=0;
    const auto reused=dirRef+(1ULL<<48);std::memcpy(id,&reused,8);expect(index.order(42,id)==mftUnknownOrder,"sequence mismatch rejected");
    MftIndex malformed;
    auto truncated=page(1);record(truncated,dirRef,0x10);truncated.pop_back();
    expect(appendMftPage(truncated,malformed)==MftStatus::invalidData,"truncated record");
    auto version=page(1);record(version,dirRef,0x10);record(version,second,0x10,3);
    expect(appendMftPage(version,malformed)==MftStatus::invalidData&&malformed.records==0&&malformed.directories.empty(),"unknown version rejected transactionally");
    auto zero=page(1);record(zero,dirRef,0x10);put(zero,8,std::uint32_t{0});expect(appendMftPage(zero,malformed)==MftStatus::invalidData,"zero-length record");
    auto name=page(1);record(name,dirRef,0x10);put(name,8+56,std::uint16_t{100});expect(appendMftPage(name,malformed)==MftStatus::invalidData,"invalid filename bounds");
    auto shortHeader=page(1);shortHeader.resize(7);expect(appendMftPage(shortHeader,malformed)==MftStatus::invalidData,"truncated cursor");
    MftIndex limited;limited.records=mftRecordLimit;auto capped=page(1);record(capped,dirRef,0x10);
    expect(appendMftPage(capped,limited)==MftStatus::limitReached,"record resource cap");
    ScanProgress progress;std::stop_source stop;stop.request_stop();
    const auto cancelled=readMftIndex(L"C:\\",stop.get_token(),progress);
    expect(cancelled.status==MftStatus::cancelled&&progress.mftStatus==MftStatus::cancelled,"cancel before volume access");
    const auto folder=readMftIndex(L"C:\\fixture",{},progress);
    expect(folder.status==MftStatus::unsupportedScope,"folder request does not open volume");
    return failures?1:0;
}
