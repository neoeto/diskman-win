#include "core/NtfsMft.h"
#include <algorithm>
#include <cstring>

namespace diskman {
namespace {
template<class T>T read(std::span<const std::byte> bytes,std::size_t offset){T v{};std::memcpy(&v,bytes.data()+offset,sizeof(v));return v;}
constexpr std::size_t headerSize=60; // USN_RECORD_V2 fixed fields before filename
constexpr std::uint32_t directoryAttribute=0x10, reparseAttribute=0x400;
}
const char* mftStatusName(MftStatus s) noexcept {
    switch(s){
    case MftStatus::notRequested:return "not-requested";case MftStatus::indexing:return "indexing";case MftStatus::ready:return "ready";
    case MftStatus::unsupportedScope:return "unsupported-scope";case MftStatus::unsupportedVolume:return "unsupported-volume";
    case MftStatus::accessDenied:return "access-denied";case MftStatus::ioError:return "io-error";case MftStatus::invalidData:return "invalid-data";
    case MftStatus::limitReached:return "limit-reached";case MftStatus::cancelled:return "cancelled";
    }return "unknown";
}
MftStatus appendMftPage(std::span<const std::byte> data,MftIndex& index){
    if(data.size()<sizeof(std::uint64_t))return MftStatus::invalidData;
    const auto next=read<std::uint64_t>(data,0);
    if(next<=index.next)return MftStatus::invalidData; // zero-progress/replayed page
    std::vector<std::uint64_t> dirs;std::uint64_t records=0;
    for(std::size_t offset=8;offset<data.size();){
        const auto left=data.subspan(offset);
        if(left.size()<headerSize)return MftStatus::invalidData;
        const auto length=read<std::uint32_t>(left,0);
        const auto version=read<std::uint16_t>(left,4),minor=read<std::uint16_t>(left,6);
        if(length<headerSize||length>left.size()||length%8||version!=2||minor!=0)return MftStatus::invalidData;
        const auto ref=read<std::uint64_t>(left,8);
        const auto attributes=read<std::uint32_t>(left,52);
        const auto nameLength=read<std::uint16_t>(left,56),nameOffset=read<std::uint16_t>(left,58);
        if(!ref||nameOffset<headerSize||nameOffset%2||nameLength%2||nameOffset>length||nameLength>length-nameOffset)return MftStatus::invalidData;
        ++records;
        if(index.records+records>mftRecordLimit)return MftStatus::limitReached;
        if((attributes&directoryAttribute)&&!(attributes&reparseAttribute)){
            if(index.directories.size()+dirs.size()>=mftDirectoryLimit)return MftStatus::limitReached;
            dirs.push_back(ref);
        }
        offset+=length;
    }
    index.records+=records;index.next=next;index.directories.insert(index.directories.end(),dirs.begin(),dirs.end());
    return MftStatus::indexing;
}
void finishMftIndex(MftIndex& idx){
    std::sort(idx.directories.begin(),idx.directories.end());idx.directories.erase(std::unique(idx.directories.begin(),idx.directories.end()),idx.directories.end());
    idx.status=idx.records&&!idx.directories.empty()?MftStatus::ready:MftStatus::invalidData;
}
std::uint64_t MftIndex::order(std::uint64_t serial,const unsigned char* id) const noexcept {
    if(status!=MftStatus::ready||serial!=volumeSerial||!id)return mftUnknownOrder;
    std::uint64_t ref=0,high=0;std::memcpy(&ref,id,8);std::memcpy(&high,id+8,8);
    if(high||!std::binary_search(directories.begin(),directories.end(),ref))return mftUnknownOrder;
    // Low 48 bits are the NTFS record ordinal; upper bits encode sequence.
    return ref&0x0000ffffffffffffULL;
}
}
