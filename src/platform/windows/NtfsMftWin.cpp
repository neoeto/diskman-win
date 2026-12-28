#include "core/NtfsMft.h"
#include <Windows.h>
#include <winioctl.h>
#include <chrono>
#include <new>

namespace diskman {
namespace {
struct VolumeHandle {HANDLE value=INVALID_HANDLE_VALUE;~VolumeHandle(){if(value!=INVALID_HANDLE_VALUE)CloseHandle(value);}};
// ABI of MFT_ENUM_DATA_V0 (some MinGW headers use its older name MFT_ENUM_DATA).
struct MftRequest {std::uint64_t start;std::int64_t lowUsn,highUsn;};
static_assert(sizeof(MftRequest)==24);
MftStatus ioStatus(DWORD e){return e==ERROR_ACCESS_DENIED||e==ERROR_PRIVILEGE_NOT_HELD?MftStatus::accessDenied:
    e==ERROR_INVALID_FUNCTION||e==ERROR_NOT_SUPPORTED?MftStatus::unsupportedVolume:MftStatus::ioError;}
}
MftIndex readMftIndex(const std::wstring& root,std::stop_token stop,ScanProgress& progress){
    MftIndex index;const auto started=std::chrono::steady_clock::now();
    auto finish=[&](MftStatus state,DWORD error=0){
        index.status=state;index.error=error;index.elapsedMs=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-started).count());
        progress.mftRecords=index.records;progress.mftDirectories=index.directories.size();progress.mftError=error;progress.mftElapsedMs=index.elapsedMs;progress.mftStatus=state;
        if(state!=MftStatus::ready)std::vector<std::uint64_t>().swap(index.directories);
        return std::move(index);
    };
    if(stop.stop_requested())return finish(MftStatus::cancelled);
    // A folder request never scans the entire volume's MFT incidentally.
    if(root.size()!=3||root[1]!=L':'||root[2]!=L'\\')return finish(MftStatus::unsupportedScope);
    wchar_t fsName[32]{};
    if(GetDriveTypeW(root.c_str())!=DRIVE_FIXED)return finish(MftStatus::unsupportedVolume);
    if(!GetVolumeInformationW(root.c_str(),nullptr,0,nullptr,nullptr,nullptr,fsName,32)){auto e=GetLastError();return finish(ioStatus(e),e);}
    if(CompareStringOrdinal(fsName,-1,L"NTFS",-1,TRUE)!=CSTR_EQUAL)return finish(MftStatus::unsupportedVolume);
    // No write access, no journal creation/deletion, no raw-sector reads.
    const auto device=L"\\\\.\\"+root.substr(0,2);
    VolumeHandle volume{CreateFileW(device.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr)};
    if(volume.value==INVALID_HANDLE_VALUE){auto e=GetLastError();return finish(ioStatus(e),e);}
    NTFS_VOLUME_DATA_BUFFER info{};DWORD returned=0;
    if(!DeviceIoControl(volume.value,FSCTL_GET_NTFS_VOLUME_DATA,nullptr,0,&info,sizeof(info),&returned,nullptr)){
        auto e=GetLastError();return finish(ioStatus(e),e);
    }
    if(returned<sizeof(info)||!info.BytesPerFileRecordSegment)return finish(MftStatus::invalidData);
    index.volumeSerial=static_cast<std::uint64_t>(info.VolumeSerialNumber.QuadPart);
    if(!index.volumeSerial)return finish(MftStatus::invalidData);
    progress.mftStatus=MftStatus::indexing;
    try {
        // Aligned 1 MiB reusable buffer: a single I/O enumerates many records.
        std::vector<std::uint64_t> buffer(1024*1024/8);
        MftRequest request{0,0,std::numeric_limits<std::int64_t>::max()};
        constexpr unsigned pageLimit=200000;
        for(unsigned page=0;page<pageLimit;++page){
            if(stop.stop_requested())return finish(MftStatus::cancelled);
            returned=0;
            if(!DeviceIoControl(volume.value,FSCTL_ENUM_USN_DATA,&request,sizeof(request),buffer.data(),static_cast<DWORD>(buffer.size()*8),&returned,nullptr)){
                auto e=GetLastError();
                if(e==ERROR_HANDLE_EOF||e==ERROR_NO_MORE_FILES){finishMftIndex(index);return finish(index.status);}
                return finish(ioStatus(e),e);
            }
            if(returned>buffer.size()*8)return finish(MftStatus::invalidData);
            auto parsed=appendMftPage(std::span(reinterpret_cast<const std::byte*>(buffer.data()),returned),index);
            if(parsed!=MftStatus::indexing)return finish(parsed);
            progress.mftRecords=index.records;progress.mftDirectories=index.directories.size();
            request.start=index.next;
        }
        return finish(MftStatus::limitReached);
    }catch(const std::bad_alloc&){return finish(MftStatus::limitReached);}
}
}
