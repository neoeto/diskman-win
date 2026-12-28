#include "core/FileAnalysis.h"
#include <iostream>

using namespace diskman;
int main() {
    int failures=0;
    auto expect=[&](bool ok,const char* what){if(!ok){++failures;std::cerr<<"FAIL: "<<what<<'\n';}};
    ScanSnapshot s; s.root=L"C:\\fixture"; s.nodes.emplace_back(); s.nodes[0].directory=true;
    auto append=[&](std::wstring_view name,NodeId parent,std::uint64_t bytes,std::uint64_t allocation,std::uint64_t modified,bool directory=false,bool unknown=false){
        ScanNode n; n.nameOffset=static_cast<std::uint32_t>(s.names.size()); n.nameLength=static_cast<std::uint32_t>(name.size());
        n.parent=parent;n.bytes=bytes;n.allocatedBytes=allocation;n.modifiedTicks=modified;n.directory=directory;n.unknownAllocation=unknown;
        s.names.append(name);s.nodes.push_back(n);return static_cast<NodeId>(s.nodes.size()-1);
    };
    const auto folder=append(L"Archive",0,0,0,1,true);
    const auto movie=append(L"Film.MP4",folder,1000,1024,100);
    const auto doc=append(L"Report.PDF",folder,500,512,200);
    const auto unknown=append(L"old.pdf",0,600,0,0,false,true);
    const auto image=append(L"photo.jpg",0,100,128,90);
    append(L".hidden",0,0,0,99);
    expect(classifyFile(L"FILE.MP4")==FileCategory::video,"case-insensitive extension");
    expect(classifyFile(L"bundle.tar.gz")==FileCategory::archive,"compound suffix");
    expect(classifyFile(L".hidden")==FileCategory::other,"leading dot is not an extension");
    auto result=queryFiles(s,{});
    expect(result.rows.size()==5&&result.rows[0]==movie&&result.matched.logicalBytes==2200,"whole snapshot files only");
    expect(result.matched.allocatedBytes==1664&&result.matched.unknownAllocation==1,"allocation metadata preserved");
    expect(result.categories[static_cast<int>(FileCategory::document)].count==2,"category counts");
    FileQuery q; q.text=L"ARCHIVE";q.searchPath=true;q.minimumBytes=500;q.modifiedBefore=150;
    result=queryFiles(s,q);expect(result.rows==std::vector<NodeId>{movie},"combined path size and age");
    q.searchPath=false;expect(queryFiles(s,q).rows.empty(),"name-only search");
    q={};q.category=static_cast<int>(FileCategory::document);q.sort=FileSort::modifiedOldest;
    result=queryFiles(s,q);expect(result.rows==std::vector<NodeId>{doc,unknown},"unknown dates sort last");
    expect(result.categories[static_cast<int>(FileCategory::video)].count==1&&result.matched.count==2,"category facet independent of selected category");
    q.modifiedBefore=201;expect(queryFiles(s,q).rows==std::vector<NodeId>{doc},"unknown age excluded");
    q={};q.allocated=true;q.minimumBytes=100;q.sort=FileSort::sizeAscending;
    result=queryFiles(s,q);expect(result.rows==std::vector<NodeId>{image,doc,movie},"allocation filter and ascending sort");
    expect(result.chartRows.size()==3&&result.rows[result.chartRows.front()]==movie,"chart size order independent of list sort");
    for (int i=0;i<40;++i) append(L"data.bin",0,static_cast<std::uint64_t>(i+1),1,1);
    q={};q.sort=FileSort::nameAscending;result=queryFiles(s,q);
    expect(result.rows.size()==45&&result.chartRows.size()==24&&result.rows[result.chartRows.front()]==movie,"bounded chart but complete results");
    std::stop_source stop;stop.request_stop();expect(queryFiles(s,q,stop.get_token()).cancelled,"query cancellation");
    return failures?1:0;
}
