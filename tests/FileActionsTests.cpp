#include "core/FileActions.h"
#include <Windows.h>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace fs=std::filesystem;
int main(){
    const auto dir=fs::current_path()/(L"DiskManActionTest-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    if(!fs::create_directory(dir))return 1;
    struct Fixture{fs::path path;~Fixture(){std::error_code e;fs::remove_all(path,e);}} fixture{dir};
    auto file=dir/L"test.txt";
    {std::ofstream f(file);f<<"fixture";}
    diskman::ScanProgress progress;auto s=diskman::scanDirectory(dir.wstring(),{},progress);
    int fails=0;auto expect=[&](bool ok,const char* text){if(!ok){++fails;std::cerr<<"FAIL: "<<text<<'\n';}};
    if(s.nodes.size()!=2)return 2;
    auto& n=s.nodes[1];
    auto p=diskman::prepareRecycle(s.root,file.wstring(),n.bytes,n.modifiedTicks);
    expect(p.ready(),"regular file preview");
    expect(diskman::validateRecycle(p)==diskman::RecycleError::none,"unchanged file validation");
    expect(!diskman::prepareRecycle(s.root,file.wstring(),n.bytes+1,n.modifiedTicks).ready(),"stale scan rejected");
    expect(!diskman::prepareRecycle((dir/L"different").wstring(),file.wstring(),n.bytes,n.modifiedTicks).ready(),"outside root rejected");
    expect(!diskman::prepareRecycle(s.root,(dir/L".."/L"test.txt").wstring(),n.bytes,n.modifiedTicks).ready(),"traversal rejected");
    expect(!diskman::prepareRecycle(s.root,dir.wstring(),0,n.modifiedTicks).ready(),"root directory rejected");
    expect(!diskman::prepareRecycle(L"C:\\",L"C:\\Windows\\fixture.txt",1,1).ready(),"system location rejected");
    SetFileAttributesW(file.c_str(),FILE_ATTRIBUTE_HIDDEN);
    expect(!diskman::prepareRecycle(s.root,file.wstring(),n.bytes,n.modifiedTicks).ready(),"hidden file rejected");
    SetFileAttributesW(file.c_str(),FILE_ATTRIBUTE_NORMAL);
    std::error_code err;auto link=dir/L"link.txt";fs::create_hard_link(file,link,err);
    if(!err){expect(!diskman::prepareRecycle(s.root,file.wstring(),n.bytes,n.modifiedTicks).ready(),"hard-linked file rejected");fs::remove(link);}
    else std::cout<<"SKIP: hard links unavailable\n";
    auto fresh=diskman::scanDirectory(dir.wstring(),{},progress);
    auto old=diskman::prepareRecycle(fresh.root,file.wstring(),fresh.nodes[1].bytes,fresh.nodes[1].modifiedTicks);
    expect(old.ready(),"fresh preview after metadata changes");
    {std::ofstream f(file,std::ios::app);f<<" changed";}
    expect(diskman::validateRecycle(old)!=diskman::RecycleError::none,"modified file fails confirmation check");
    auto ref=dir/L"replacement.txt";{std::ofstream f(ref);f<<"replacement";}
    fs::remove(file);fs::rename(ref,file);
    expect(diskman::validateRecycle(old)!=diskman::RecycleError::none,"replaced file fails confirmation check");
    // A stale preview must fail before invoking Shell; never recycle any real fixture.
    expect(!diskman::recycleFile(old).recycled&&fs::exists(file),"stale execution rejected without deleting");
    return fails?1:0;
}
