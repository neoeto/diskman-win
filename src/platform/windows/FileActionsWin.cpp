#include "core/FileActions.h"
#include <Windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <algorithm>
#include <cstring>
#include <utility>

namespace diskman {
namespace {
struct Handle {
    HANDLE h=INVALID_HANDLE_VALUE;
    explicit Handle(HANDLE v=INVALID_HANDLE_VALUE):h(v){}
    Handle(const Handle&)=delete;
    Handle(Handle&& o) noexcept:h(std::exchange(o.h,INVALID_HANDLE_VALUE)){}
    ~Handle(){if(h!=INVALID_HANDLE_VALUE)CloseHandle(h);}
    explicit operator bool() const{return h!=INVALID_HANDLE_VALUE;}
};
template<class T> struct ComPtr { T* p=nullptr; ~ComPtr(){if(p)p->Release();} T** out(){return &p;} T* operator->()const{return p;} };
struct Apartment { HRESULT hr=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED); ~Apartment(){if(SUCCEEDED(hr))CoUninitialize();} };
constexpr DWORD unsafeAttributes=FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_SYSTEM|FILE_ATTRIBUTE_HIDDEN|
    FILE_ATTRIBUTE_READONLY|FILE_ATTRIBUTE_OFFLINE|FILE_ATTRIBUTE_ENCRYPTED;
bool same(std::wstring_view a,std::wstring_view b){return a.size()==b.size()&&CompareStringOrdinal(a.data(),static_cast<int>(a.size()),b.data(),static_cast<int>(b.size()),TRUE)==CSTR_EQUAL;}
bool within(std::wstring_view path,std::wstring_view root){
    return !root.empty()&&path.size()>root.size()&&same(path.substr(0,root.size()),root)&& (root.back()==L'\\'||path[root.size()]==L'\\');
}
std::wstring native(const std::wstring& p){return L"\\\\?\\"+p;}
bool split(const std::wstring& path,std::vector<std::wstring>& parts){
    if(path.size()<4||path[1]!=L':'||path[2]!=L'\\'||path.size()>=32767)return false;
    std::wstring_view rest(path);rest.remove_prefix(3);
    while(!rest.empty()){
        auto end=rest.find(L'\\');auto name=rest.substr(0,end);
        if(name.empty()||name==L"."||name==L".."||name.back()==L' '||name.back()==L'.'||name.find_first_of(L"/:*?\"<>|")!=std::wstring_view::npos||name.find(L'\0')!=std::wstring_view::npos)return false;
        parts.emplace_back(name);
        if(end==std::wstring_view::npos)return true;
        rest.remove_prefix(end+1);
    }
    return false;
}
std::wstring finalPath(HANDLE h){
    auto n=GetFinalPathNameByHandleW(h,nullptr,0,FILE_NAME_NORMALIZED|VOLUME_NAME_DOS);if(!n)return {};
    std::wstring p(n,L'\0');auto got=GetFinalPathNameByHandleW(h,p.data(),n,FILE_NAME_NORMALIZED|VOLUME_NAME_DOS);
    if(!got||got>=n)return {};p.resize(got);return p;
}
bool identity(HANDLE h,FileIdentity& id){
    FILE_ID_INFO info{};if(!GetFileInformationByHandleEx(h,FileIdInfo,&info,sizeof(info)))return false;
    id.volume=info.VolumeSerialNumber;std::memcpy(id.file.data(),info.FileId.Identifier,id.file.size());
    return std::any_of(id.file.begin(),id.file.end(),[](auto v){return v!=0;});
}
bool protectedPath(const std::wstring& path,const std::vector<std::wstring>& parts){
    if(parts.size()<2)return true; // system drive root files and volume roots are never eligible.
    for(auto name:{L"Windows",L"Windows.old",L"Program Files",L"Program Files (x86)",L"ProgramData",L"System Volume Information",L"$Recycle.Bin",L"Recovery",L"Boot",L"EFI",L"Config.Msi",L"$WinREAgent"})
        if(same(parts.front(),name))return true;
    wchar_t win[32768]{};auto n=GetSystemWindowsDirectoryW(win,32768);
    if(!n||n>=32768)return true;
    if(within(path,std::wstring_view(win,n)))return true;
    // Resolve relocated protected directories as well as the standard names above.
    for(const auto* folder:{&FOLDERID_ProgramFiles,&FOLDERID_ProgramFilesX86,&FOLDERID_ProgramData}){
        PWSTR value=nullptr;auto hr=SHGetKnownFolderPath(*folder,KF_FLAG_DONT_VERIFY,nullptr,&value);
        const bool match=SUCCEEDED(hr)&&value&&within(path,value);if(value)CoTaskMemFree(value);
        if(match)return true;
    }
    return false;
}
struct Guard {std::vector<Handle> parents;};
RecyclePreview inspect(const std::wstring& root,const std::wstring& path,Guard& guard){
    RecyclePreview r;r.root=root;r.path=path;
    std::vector<std::wstring> parts;
    if(root.size()<3||!within(path,root)||!split(path,parts))return r;
    if(protectedPath(path,parts)){r.error=RecycleError::protectedPath;return r;}
    auto volume=path.substr(0,3);wchar_t fs[32]{};
    if(GetDriveTypeW(volume.c_str())!=DRIVE_FIXED||!GetVolumeInformationW(volume.c_str(),nullptr,0,nullptr,nullptr,nullptr,fs,32)||!same(fs,L"NTFS")){
        r.error=RecycleError::unsupportedVolume;return r;
    }
    r.error=RecycleError::unavailable;
    auto parent=volume;
    auto openParent=[&](bool rootDir){
        Handle h(CreateFileW(native(parent).c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
        FILE_ATTRIBUTE_TAG_INFO tag{};
        if(!h||!GetFileInformationByHandleEx(h.h,FileAttributeTagInfo,&tag,sizeof(tag))||!(tag.FileAttributes&FILE_ATTRIBUTE_DIRECTORY)||
           (tag.FileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||(!rootDir&&(tag.FileAttributes&(FILE_ATTRIBUTE_SYSTEM|FILE_ATTRIBUTE_HIDDEN)))||
           !same(finalPath(h.h),native(parent)))return false;
        guard.parents.push_back(std::move(h));return true;
    };
    if(!openParent(true))return r;
    for(std::size_t i=0;i+1<parts.size();++i){if(parent.back()!=L'\\')parent+=L'\\';parent+=parts[i];if(!openParent(false))return r;}
    if(!identity(guard.parents.back().h,r.parentIdentity))return r;
    Handle file(CreateFileW(native(path).c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
        nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
    FILE_BASIC_INFO basic{};FILE_STANDARD_INFO standard{};
    if(!file||!GetFileInformationByHandleEx(file.h,FileBasicInfo,&basic,sizeof(basic))||!GetFileInformationByHandleEx(file.h,FileStandardInfo,&standard,sizeof(standard))||!identity(file.h,r.identity))return r;
    if((basic.FileAttributes&(unsafeAttributes|FILE_ATTRIBUTE_DIRECTORY))||standard.Directory||standard.DeletePending||standard.NumberOfLinks!=1||
       standard.EndOfFile.QuadPart<0||standard.AllocationSize.QuadPart<0||basic.LastWriteTime.QuadPart<=0||!same(finalPath(file.h),native(path))){r.error=RecycleError::unsafeFile;return r;}
    r.bytes=static_cast<std::uint64_t>(standard.EndOfFile.QuadPart);r.allocation=static_cast<std::uint64_t>(standard.AllocationSize.QuadPart);
    r.modifiedTicks=static_cast<std::uint64_t>(basic.LastWriteTime.QuadPart);r.created=basic.CreationTime.QuadPart;r.changed=basic.ChangeTime.QuadPart;r.error=RecycleError::none;
    return r;
}
bool matches(const RecyclePreview& a,const RecyclePreview& b){return a.ready()&&b.ready()&&a.identity==b.identity&&a.parentIdentity==b.parentIdentity&&
    a.bytes==b.bytes&&a.allocation==b.allocation&&a.modifiedTicks==b.modifiedTicks&&a.created==b.created&&a.changed==b.changed;}

// The Shell owns the recycle operation. Revalidate immediately before its delete
// step; require the recycle flag and a confirmed recycle-bin item afterwards.
class RecycleSink final:public IFileOperationProgressSink {
    ULONG refs_=1; const RecyclePreview& preview_;
public:
    bool postRecycled=false, preAllowed=false;
    explicit RecycleSink(const RecyclePreview& p):preview_(p){}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void** pp) override {if(!pp)return E_POINTER;*pp=nullptr;if(iid==IID_IUnknown||iid==IID_IFileOperationProgressSink){*pp=static_cast<IFileOperationProgressSink*>(this);AddRef();return S_OK;}return E_NOINTERFACE;}
    ULONG STDMETHODCALLTYPE AddRef() override{return ++refs_;}
    ULONG STDMETHODCALLTYPE Release() override{auto n=--refs_;if(!n)delete this;return n;}
    HRESULT STDMETHODCALLTYPE StartOperations() override{return S_OK;}
    HRESULT STDMETHODCALLTYPE FinishOperations(HRESULT) override{return S_OK;}
    HRESULT STDMETHODCALLTYPE PreRenameItem(DWORD,IShellItem*,LPCWSTR) override{return E_ABORT;}
    HRESULT STDMETHODCALLTYPE PostRenameItem(DWORD,IShellItem*,LPCWSTR,HRESULT,IShellItem*) override{return S_OK;}
    HRESULT STDMETHODCALLTYPE PreMoveItem(DWORD,IShellItem*,IShellItem*,LPCWSTR) override{return E_ABORT;}
    HRESULT STDMETHODCALLTYPE PostMoveItem(DWORD,IShellItem*,IShellItem*,LPCWSTR,HRESULT,IShellItem*) override{return S_OK;}
    HRESULT STDMETHODCALLTYPE PreCopyItem(DWORD,IShellItem*,IShellItem*,LPCWSTR) override{return E_ABORT;}
    HRESULT STDMETHODCALLTYPE PostCopyItem(DWORD,IShellItem*,IShellItem*,LPCWSTR,HRESULT,IShellItem*) override{return S_OK;}
    HRESULT STDMETHODCALLTYPE PreDeleteItem(DWORD flags,IShellItem* item) override{
        if(!(flags&TSF_DELETE_RECYCLE_IF_POSSIBLE)||!item)return E_ABORT;
        PWSTR value=nullptr;const auto hr=item->GetDisplayName(SIGDN_FILESYSPATH,&value);
        const bool pathOk=SUCCEEDED(hr)&&value&&same(value,preview_.path);if(value)CoTaskMemFree(value);
        try {if(!pathOk||validateRecycle(preview_)!=RecycleError::none)return E_ABORT;}catch(...){return E_ABORT;}
        preAllowed=true;return S_OK;
    }
    HRESULT STDMETHODCALLTYPE PostDeleteItem(DWORD,IShellItem*,HRESULT hr,IShellItem* created) override{postRecycled=SUCCEEDED(hr)&&created!=nullptr;return S_OK;}
    HRESULT STDMETHODCALLTYPE PreNewItem(DWORD,IShellItem*,LPCWSTR) override{return E_ABORT;}
    HRESULT STDMETHODCALLTYPE PostNewItem(DWORD,IShellItem*,LPCWSTR,LPCWSTR,DWORD,HRESULT,IShellItem*) override{return S_OK;}
    HRESULT STDMETHODCALLTYPE UpdateProgress(UINT,UINT) override{return S_OK;}
    HRESULT STDMETHODCALLTYPE ResetTimer() override{return S_OK;}
    HRESULT STDMETHODCALLTYPE PauseTimer() override{return S_OK;}
    HRESULT STDMETHODCALLTYPE ResumeTimer() override{return S_OK;}
};
}
RecyclePreview prepareRecycle(const std::wstring& root,const std::wstring& path,std::uint64_t scannedBytes,std::uint64_t scannedModified){
    Guard guard;auto r=inspect(root,path,guard);
    if(r.ready()&&(!scannedModified||r.bytes!=scannedBytes||r.modifiedTicks!=scannedModified))r.error=RecycleError::changed;
    return r;
}
RecycleError validateRecycle(const RecyclePreview& p){if(!p.ready())return p.error;Guard guard;auto actual=inspect(p.root,p.path,guard);return !actual.ready()?actual.error:matches(p,actual)?RecycleError::none:RecycleError::changed;}
RecycleResult recycleFile(const RecyclePreview& p,std::uintptr_t ownerWindow){
    if(!p.ready())return {p.error,false,false};
    Apartment apartment;if(FAILED(apartment.hr))return {};
    Guard guard;auto actual=inspect(p.root,p.path,guard);if(!actual.ready())return {actual.error,false,false};if(!matches(p,actual))return {RecycleError::changed,false,false};
    SHQUERYRBINFO rb{};rb.cbSize=sizeof(rb);if(FAILED(SHQueryRecycleBinW(p.path.substr(0,3).c_str(),&rb)))return {};
    ComPtr<IShellItem> item;ComPtr<IFileOperation> operation;
    if(FAILED(SHCreateItemFromParsingName(p.path.c_str(),nullptr,IID_IShellItem,reinterpret_cast<void**>(item.out())))||
       FAILED(CoCreateInstance(CLSID_FileOperation,nullptr,CLSCTX_INPROC_SERVER,IID_IFileOperation,reinterpret_cast<void**>(operation.out()))))return {};
    if(FAILED(operation->SetOperationFlags(FOFX_RECYCLEONDELETE|FOF_ALLOWUNDO)))return {};
    if(ownerWindow&&FAILED(operation->SetOwnerWindow(reinterpret_cast<HWND>(ownerWindow))))return {};
    ComPtr<RecycleSink> sink;sink.p=new RecycleSink(p);
    if(FAILED(operation->DeleteItem(item.p,sink.p)))return {};
    auto hr=operation->PerformOperations();BOOL aborted=TRUE;auto queried=operation->GetAnyOperationsAborted(&aborted);
    if(SUCCEEDED(hr)&&SUCCEEDED(queried)&&!aborted&&sink->preAllowed&&sink->postRecycled)return {RecycleError::none,true,true};
    return {sink->preAllowed?RecycleError::unconfirmed:RecycleError::shellRefused,false,sink->preAllowed};
}
bool revealFile(const std::wstring& path){
    Apartment apartment;if(FAILED(apartment.hr))return false;
    PIDLIST_ABSOLUTE pidl=nullptr;auto hr=SHParseDisplayName(path.c_str(),nullptr,&pidl,0,nullptr);
    if(SUCCEEDED(hr)&&pidl)hr=SHOpenFolderAndSelectItems(pidl,0,nullptr,0);
    if(pidl)CoTaskMemFree(pidl);return SUCCEEDED(hr);
}
}
