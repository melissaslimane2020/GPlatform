#include "GPlatform/Editor/GraphExplorerPanel.hpp"
#include "GPlatform/DependencyGraph/GraphAudit.hpp"
#include <algorithm>
#include <sstream>
namespace GPlatform::Editor {
namespace {
constexpr wchar_t WindowClassName[]=L"GPlatform.DependencyGraphExplorer";
constexpr int QueryId=1,KindId=2,SourceId=3,EdgeTypeId=4,SearchId=5,ListId=6,DetailsId=7,ImpactId=8,CompareId=9,RefreshId=10,StatusId=11,PathTargetId=12,PathId=13,ConflictsId=14,DiagnosticsId=15,PreviousPageId=16,NextPageId=17;
HWND Control(DWORD ex,const wchar_t* klass,const wchar_t* text,DWORD style,int x,int y,int w,int h,HWND parent,int id,HINSTANCE instance){
 return CreateWindowExW(ex,klass,text,style,x,y,w,h,parent,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),instance,nullptr);


}
std::wstring Wide(const std::string& value){
 if(value.empty())return {};const int size=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,value.data(),static_cast<int>(value.size()),nullptr,0);
 if(size<=0)return L"<invalid UTF-8>";std::wstring result(static_cast<std::size_t>(size),L'\0');MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,value.data(),static_cast<int>(value.size()),result.data(),size);return result;
}
std::string Utf8(HWND control){
 const int length=GetWindowTextLengthW(control);if(length<=0)return {};std::wstring value(static_cast<std::size_t>(length)+1,L'\0');GetWindowTextW(control,value.data(),length+1);
 const int size=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,value.data(),length,nullptr,0,nullptr,nullptr);if(size<=0)return {};
 std::string result(static_cast<std::size_t>(size),'\0');WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,value.data(),length,result.data(),size,nullptr,nullptr);return result;
}
const wchar_t* TrustName(GPlatform::DependencyGraph::SourceTrust trust){
 using GPlatform::DependencyGraph::SourceTrust;
 switch(trust){case SourceTrust::Unspecified:return L"Unspecified";case SourceTrust::Unverified:return L"Unverified";case SourceTrust::Verified:return L"Verified";case SourceTrust::Trusted:return L"Trusted";case SourceTrust::Revoked:return L"Revoked";}return L"Unknown";
}
}
bool GraphExplorerPanel::Create(HWND owner,HINSTANCE instance){
 instance_=instance;INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_STANDARD_CLASSES|ICC_LISTVIEW_CLASSES};if(!InitCommonControlsEx(&controls))return false;
 WNDCLASSEXW wc{};wc.cbSize=sizeof(wc);wc.lpfnWndProc=&GraphExplorerPanel::WindowProc;wc.hInstance=instance;wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hbrBackground=reinterpret_cast<HBRUSH>(COLOR_WINDOW+1);wc.lpszClassName=WindowClassName;
 if(!RegisterClassExW(&wc)&&GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)return false;
 window_=CreateWindowExW(WS_EX_TOOLWINDOW,WindowClassName,L"Dependency Graph Explorer",WS_OVERLAPPEDWINDOW,
  CW_USEDEFAULT,CW_USEDEFAULT,980,640,owner,nullptr,instance,this);
 if(!window_)return false;ShowWindow(window_,SW_HIDE);return true;
}
LRESULT CALLBACK GraphExplorerPanel::WindowProc(HWND hwnd,UINT message,WPARAM wParam,LPARAM lParam){
 auto* self=reinterpret_cast<GraphExplorerPanel*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
 if(message==WM_NCCREATE){auto* create=reinterpret_cast<CREATESTRUCTW*>(lParam);self=static_cast<GraphExplorerPanel*>(create->lpCreateParams);SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));self->window_=hwnd;}
 if(self){const auto result=self->HandleMessage(message,wParam,lParam);if(message==WM_NCDESTROY){SetWindowLongPtrW(hwnd,GWLP_USERDATA,0);self->window_=nullptr;}return result;}
 return DefWindowProcW(hwnd,message,wParam,lParam);
}
void GraphExplorerPanel::CreateControls(){
 query_=Control(WS_EX_CLIENTEDGE,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_AUTOHSCROLL,0,0,240,24,window_,QueryId,instance_);
 kind_=Control(WS_EX_CLIENTEDGE,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_AUTOHSCROLL,0,0,130,24,window_,KindId,instance_);
 source_=Control(WS_EX_CLIENTEDGE,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_AUTOHSCROLL,0,0,150,24,window_,SourceId,instance_);
 edgeType_=Control(0,WC_COMBOBOXW,L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|CBS_DROPDOWNLIST,0,0,160,180,window_,EdgeTypeId,instance_);
 const wchar_t* types[]{L"All relationship types",L"Requires",L"Uses",L"BuildsOn",L"LoadsAfter",L"InitializesAfter",L"References",L"Contains",L"ConflictsWith",L"Provides",L"OptionalRequires",L"Replaces"};
 for(const auto* type:types)SendMessageW(edgeType_,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(type));SendMessageW(edgeType_,CB_SETCURSEL,0,0);
 search_=Control(0,L"BUTTON",L"Search",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,0,0,82,26,window_,SearchId,instance_);
 refresh_=Control(0,L"BUTTON",L"Refresh",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,0,0,82,26,window_,RefreshId,instance_);
 list_=Control(WS_EX_CLIENTEDGE,L"LISTBOX",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|LBS_NOTIFY|LBS_HASSTRINGS|WS_VSCROLL,0,0,420,400,window_,ListId,instance_);
 details_=Control(WS_EX_CLIENTEDGE,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_MULTILINE|ES_AUTOVSCROLL|ES_READONLY|WS_VSCROLL,0,0,480,400,window_,DetailsId,instance_);
 impact_=Control(0,L"BUTTON",L"Impact analysis",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,0,0,130,28,window_,ImpactId,instance_);
 compare_=Control(0,L"BUTTON",L"Compare snapshots",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,0,0,150,28,window_,CompareId,instance_);
 pathTarget_=Control(WS_EX_CLIENTEDGE,L"EDIT",L"Target node ID",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_AUTOHSCROLL,0,0,160,24,window_,PathTargetId,instance_);
 pathButton_=Control(0,L"BUTTON",L"Find paths",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,0,0,90,28,window_,PathId,instance_);
 conflictsButton_=Control(0,L"BUTTON",L"Conflicts",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,0,0,90,28,window_,ConflictsId,instance_);
 diagnosticsButton_=Control(0,L"BUTTON",L"Diagnostics",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,0,0,100,28,window_,DiagnosticsId,instance_);
 previousPage_=Control(0,L"BUTTON",L"Previous",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,0,0,82,28,window_,PreviousPageId,instance_);
 nextPage_=Control(0,L"BUTTON",L"Next",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,0,0,82,28,window_,NextPageId,instance_);
 status_=Control(0,L"STATIC",L"No graph store connected.",WS_CHILD|WS_VISIBLE|SS_LEFT,0,0,800,22,window_,StatusId,instance_);
}
void GraphExplorerPanel::Layout(){
 if(!window_)return;RECT client{};GetClientRect(window_,&client);const int width=client.right,height=client.bottom,margin=12,top=12;
 MoveWindow(query_,margin,top,220,24,TRUE);MoveWindow(kind_,margin+228,top,120,24,TRUE);MoveWindow(source_,margin+356,top,145,24,TRUE);MoveWindow(edgeType_,margin+509,top,160,180,TRUE);MoveWindow(search_,margin+677,top,78,26,TRUE);MoveWindow(refresh_,margin+763,top,78,26,TRUE);
 const int bodyTop=top+36,bodyHeight=(std::max)(100,height-bodyTop-82),leftWidth=(width-3*margin)/2;
 MoveWindow(list_,margin,bodyTop,leftWidth,bodyHeight,TRUE);MoveWindow(details_,2*margin+leftWidth,bodyTop,width-3*margin-leftWidth,bodyHeight,TRUE);
 MoveWindow(impact_,margin,bodyTop+bodyHeight+8,130,28,TRUE);MoveWindow(compare_,margin+138,bodyTop+bodyHeight+8,150,28,TRUE);MoveWindow(pathTarget_,margin+296,bodyTop+bodyHeight+10,150,24,TRUE);MoveWindow(pathButton_,margin+454,bodyTop+bodyHeight+8,86,28,TRUE);MoveWindow(conflictsButton_,margin+548,bodyTop+bodyHeight+8,86,28,TRUE);MoveWindow(diagnosticsButton_,margin+642,bodyTop+bodyHeight+8,98,28,TRUE);MoveWindow(previousPage_,margin+748,bodyTop+bodyHeight+8,82,28,TRUE);MoveWindow(nextPage_,margin+836,bodyTop+bodyHeight+8,82,28,TRUE);MoveWindow(status_,margin,bodyTop+bodyHeight+42,width-margin*2,22,TRUE);
}
LRESULT GraphExplorerPanel::HandleMessage(UINT message,WPARAM wParam,LPARAM lParam){
 switch(message){
 case WM_CREATE:CreateControls();return 0;
 case WM_SIZE:Layout();return 0;
 case WM_COMMAND:
  switch(LOWORD(wParam)){
   case SearchId:offset_=0;Refresh();return 0;
   case RefreshId:Refresh();return 0;
   case PreviousPageId:offset_=offset_>1000?offset_-1000:0;Refresh();return 0;
   case NextPageId:if(nextOffset_){offset_=*nextOffset_;Refresh();}return 0;
   case ListId:if(HIWORD(wParam)==LBN_SELCHANGE)SelectCurrent();return 0;
   case ImpactId:ShowImpact();return 0;
   case CompareId:ShowComparison();return 0;
   case PathId:ShowPaths();return 0;
   case ConflictsId:ShowConflicts();return 0;
   case DiagnosticsId:ShowDiagnostics();return 0;
  }break;
 case WM_CLOSE:ShowWindow(window_,SW_HIDE);return 0;
 }
 return DefWindowProcW(window_,message,wParam,lParam);
}
void GraphExplorerPanel::AttachStore(GPlatform::DependencyGraph::SnapshotStore& store){AttachStore(store,GPlatform::DependencyGraph::GraphPrincipal::LocalSystem(),GPlatform::DependencyGraph::SourceTrustPolicy{});}
void GraphExplorerPanel::AttachStore(GPlatform::DependencyGraph::SnapshotStore& store,const GPlatform::DependencyGraph::GraphPrincipal& principal,const GPlatform::DependencyGraph::SourceTrustPolicy& policy){store_=&store;principal_=principal;trustPolicy_=policy;current_.reset();previous_.reset();offset_=0;nextOffset_.reset();Refresh();}
void GraphExplorerPanel::Show(){if(!window_)return;Refresh();ShowWindow(window_,SW_SHOW);SetForegroundWindow(window_);}
void GraphExplorerPanel::Hide(){if(window_)ShowWindow(window_,SW_HIDE);}
void GraphExplorerPanel::Shutdown()noexcept{if(window_)DestroyWindow(window_);store_=nullptr;current_.reset();previous_.reset();items_.clear();selected_.reset();}
void GraphExplorerPanel::SetDetails(const std::wstring& value){if(details_)SetWindowTextW(details_,value.c_str());}
void GraphExplorerPanel::Refresh(){
 if(!store_){nextOffset_.reset();if(previousPage_)EnableWindow(previousPage_,FALSE);if(nextPage_)EnableWindow(nextPage_,FALSE);if(status_)SetWindowTextW(status_,L"No graph store connected. Attach the live project DependencyGraph store.");SetDetails(L"Connect the project graph store to inspect nodes, relationships, source provenance, and audit history.");return;}
 auto readable=store_->Read(principal_,trustPolicy_);if(!readable){current_.reset();nextOffset_.reset();if(status_)SetWindowTextW(status_,Wide(readable.Failure().message).c_str());SetDetails(Wide(readable.Failure().message));EnableWindow(previousPage_,FALSE);EnableWindow(nextPage_,FALSE);return;}
 auto next=readable.Value();if(current_&&next&&current_->Id()!=next->Id()){previous_=current_;offset_=0;}current_=std::move(next);if(!current_)return;
 GPlatform::DependencyGraph::GraphExplorerFilter filter;filter.query=Utf8(query_);filter.kind=Utf8(kind_);filter.source_system=Utf8(source_);filter.page_size=1000;filter.offset=offset_;
 const auto type=SendMessageW(edgeType_,CB_GETCURSEL,0,0);if(type>0)filter.edge_type=static_cast<GPlatform::DependencyGraph::EdgeType>(type-1);
 auto page=GPlatform::DependencyGraph::GraphExplorerQuery::Search(*current_,filter);
 if(!page){nextOffset_.reset();EnableWindow(nextPage_,FALSE);const auto explanation=GPlatform::DependencyGraph::GraphExplorerQuery::Explain(page.Failure());std::wstringstream text;text<<L"Query failed: "<<Wide(explanation.decision)<<L"\n";for(const auto& step:explanation.chain)text<<L"Diagnostic "<<Wide(step.diagnostic_id)<<L": "<<Wide(step.statement)<<L"\n";SetDetails(text.str());return;}
 items_.clear();selected_.reset();nextOffset_=page.Value().next_offset;EnableWindow(previousPage_,offset_>0);EnableWindow(nextPage_,nextOffset_.has_value());SendMessageW(list_,LB_RESETCONTENT,0,0);
 for(const auto& id:page.Value().node_ids){const auto* node=current_->FindNode(id);std::wstring label=L"[Node] "+Wide(id);if(node)label+=L"  ("+Wide(node->kind)+L")";SendMessageW(list_,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));items_.push_back({true,id});}
 for(const auto& id:page.Value().edge_ids){const auto* edge=current_->FindEdge(id);std::wstring label=L"[Edge] "+Wide(id);if(edge)label+=L"  "+Wide(edge->from)+L" -> "+Wide(edge->to);SendMessageW(list_,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));items_.push_back({false,id});}
 std::wstringstream summary;summary<<L"Snapshot "<<current_->Revision()<<L" | page offset "<<offset_<<L" | "<<page.Value().total_nodes<<L" nodes | "<<page.Value().total_edges<<L" relationships";
 if(auto audit=store_->AuditTrail()){const auto entries=audit->Entries();if(!entries.empty())summary<<L" | Last audit actor: "<<Wide(entries.back().actor)<<L" ("<<Wide(entries.back().action)<<L")";}
 SetWindowTextW(status_,summary.str().c_str());SetDetails(L"Select a node or relationship to inspect its properties, provenance, constraints, and neighboring elements.");
}
void GraphExplorerPanel::SelectCurrent(){
 const auto index=SendMessageW(list_,LB_GETCURSEL,0,0);if(index==LB_ERR||static_cast<std::size_t>(index)>=items_.size())return;selected_=items_[static_cast<std::size_t>(index)];if(!current_)return;
 std::wstringstream out;
 if(selected_->node){
  GPlatform::DependencyGraph::AnalysisOptions options;options.timeout=std::chrono::milliseconds(1000);options.max_visited_nodes=10000;options.max_results=10000;auto details=GPlatform::DependencyGraph::GraphExplorerQuery::Details(*current_,selected_->id,options);if(!details){SetDetails(Wide(details.Failure().message));return;}
  const auto& node=details.Value().node;out<<L"NODE\nID: "<<Wide(node.id)<<L"\nKind: "<<Wide(node.kind)<<L"\nLabel: "<<Wide(node.label)<<L"\nVersion: "<<Wide(node.version)<<L"\nSource: "<<Wide(node.source.system)<<L" / "<<Wide(node.source.record_id)<<L"\nTrust: "<<TrustName(node.source.trust)<<L"\nIncoming: "<<details.Value().incoming_edge_ids.size()<<L"\nOutgoing: "<<details.Value().outgoing_edge_ids.size()<<L"\nConstraints: "<<node.constraints.size()<<L"\n\nPROPERTIES\n";
  for(const auto&[key,value]:node.properties)out<<Wide(key)<<L" = "<<Wide(value)<<L"\n";
  out<<L"\nINCOMING\n";for(const auto& id:details.Value().incoming_edge_ids)out<<Wide(id)<<L"\n";out<<L"\nOUTGOING\n";for(const auto& id:details.Value().outgoing_edge_ids)out<<Wide(id)<<L"\n";
 }else{
  const auto* edge=current_->FindEdge(selected_->id);if(!edge){SetDetails(L"Relationship no longer exists in this snapshot.");return;}
  out<<L"RELATIONSHIP\nID: "<<Wide(edge->id)<<L"\nFrom: "<<Wide(edge->from)<<L"\nTo: "<<Wide(edge->to)<<L"\nType: "<<static_cast<unsigned>(edge->type)<<L"\nReason: "<<Wide(edge->reason)<<L"\nSource: "<<Wide(edge->source.system)<<L" / "<<Wide(edge->source.record_id)<<L"\nTrust: "<<TrustName(edge->source.trust)<<L"\nConstraints: "<<edge->constraints.size()<<L"\n\nPROPERTIES\n";for(const auto&[key,value]:edge->properties)out<<Wide(key)<<L" = "<<Wide(value)<<L"\n";
 }
 SetDetails(out.str());
}
void GraphExplorerPanel::ShowImpact(){
 if(!selected_||!selected_->node||!current_){SetDetails(L"Select a node before requesting impact analysis.");return;}
 GPlatform::DependencyGraph::AnalysisOptions options;options.timeout=std::chrono::milliseconds(1500);options.max_visited_nodes=100000;options.max_results=256;auto impact=GPlatform::DependencyGraph::GraphExplorerQuery::Impact(*current_,selected_->id,{},options);if(!impact){SetDetails(Wide(impact.Failure().message));return;}
 std::wstringstream out;out<<L"IMPACT ANALYSIS\nSubject: "<<Wide(impact.Value().subject)<<L"\nDirectly related: "<<impact.Value().directly_related.size()<<L"\nTransitively affected: "<<impact.Value().transitively_affected.size()<<L"\n\nAFFECTED NODES\n";for(const auto& id:impact.Value().transitively_affected)out<<Wide(id)<<L"\n";SetDetails(out.str());
}
void GraphExplorerPanel::ShowComparison(){
 if(!previous_||!current_){SetDetails(L"No previous snapshot is available yet. Refresh after a graph change to compare revisions.");return;}
 GPlatform::DependencyGraph::AnalysisOptions options;options.timeout=std::chrono::milliseconds(1500);options.max_visited_nodes=100000;const auto result=GPlatform::DependencyGraph::GraphExplorerQuery::Compare(*previous_,*current_,options);if(!result){SetDetails(Wide(result.Failure().message));return;}const auto& diff=result.Value();std::wstringstream out;out<<L"SNAPSHOT COMPARISON\nFrom revision "<<previous_->Revision()<<L" to "<<current_->Revision()<<L"\nAdded nodes: "<<diff.added_nodes.size()<<L"\nRemoved nodes: "<<diff.removed_nodes.size()<<L"\nChanged nodes: "<<diff.changed_nodes.size()<<L"\nAdded relationships: "<<diff.added_edges.size()<<L"\nRemoved relationships: "<<diff.removed_edges.size()<<L"\nChanged relationships: "<<diff.changed_edges.size()<<L"\nContext changed: "<<(diff.context_changed?L"yes":L"no")<<L"\n";SetDetails(out.str());
}

void GraphExplorerPanel::ShowPaths(){
 if(!selected_||!selected_->node||!current_){SetDetails(L"Select a source node before finding paths.");return;}
 const auto target=Utf8(pathTarget_);if(target.empty()){SetDetails(L"Enter a target node ID.");return;}
 GPlatform::DependencyGraph::AnalysisOptions options;options.timeout=std::chrono::milliseconds(1500);options.max_visited_nodes=100000;options.max_results=256;
 auto paths=GPlatform::DependencyGraph::GraphExplorerQuery::Paths(*current_,selected_->id,target,options,64);
 if(!paths){SetDetails(Wide(paths.Failure().message));return;}
 std::wstringstream out;out<<L"DEPENDENCY PATHS: "<<Wide(selected_->id)<<L" -> "<<Wide(target)<<L"\nPaths found: "<<paths.Value().size()<<L"\n\n";
 for(std::size_t i=0;i<paths.Value().size();++i){out<<L"Path "<<(i+1)<<L": ";for(std::size_t j=0;j<paths.Value()[i].nodes.size();++j){if(j)out<<L" -> ";out<<Wide(paths.Value()[i].nodes[j]);}out<<L"\n";}
 SetDetails(out.str());
}
void GraphExplorerPanel::ShowConflicts(){
 if(!current_)return;GPlatform::DependencyGraph::AnalysisOptions options;options.timeout=std::chrono::milliseconds(1500);options.max_visited_nodes=100000;options.max_results=1000;
 const auto conflicts=GPlatform::DependencyGraph::GraphExplorerQuery::Conflicts(*current_,options);if(!conflicts){SetDetails(Wide(conflicts.Failure().message));return;}
 std::wstringstream out;out<<L"CONFLICTS\nFound: "<<conflicts.Value().size()<<L"\n\n";
 for(const auto& conflict:conflicts.Value())out<<Wide(conflict.left_id)<<L" conflicts with "<<Wide(conflict.right_id)<<L"\nRelation: "<<Wide(conflict.relation_id)<<L"\n"<<Wide(conflict.reason)<<L"\n\n";
 SetDetails(out.str());
}
void GraphExplorerPanel::ShowDiagnostics(){
 if(!current_)return;const auto auditResult=store_?store_->ReadAuditTrail(principal_):GPlatform::DependencyGraph::Result<std::shared_ptr<const GPlatform::DependencyGraph::GraphAuditTrail>>::Failure(GPlatform::DependencyGraph::detail::MakeError(GPlatform::DependencyGraph::ErrorCode::InvalidState,"Graph store is unavailable"));if(!auditResult){SetDetails(Wide(auditResult.Failure().message));return;}const auto audit=auditResult.Value();
 GPlatform::DependencyGraph::AnalysisOptions options;options.timeout=std::chrono::milliseconds(1500);options.max_visited_nodes=100000;options.max_results=1000;
 const auto diagnostics=GPlatform::DependencyGraph::GraphExplorerQuery::Diagnostics(*current_,audit.get(),options);if(!diagnostics){SetDetails(Wide(diagnostics.Failure().message));return;}
 std::wstringstream out;out<<L"GRAPH DIAGNOSTICS\nCount: "<<diagnostics.Value().size()<<L"\n\n";
 for(const auto& diagnostic:diagnostics.Value())out<<Wide(diagnostic.code)<<L" ["<<static_cast<unsigned>(diagnostic.severity)<<L"]\n"<<Wide(diagnostic.subject_id)<<L": "<<Wide(diagnostic.message)<<L"\n"<<Wide(diagnostic.recommended_action)<<L"\n\n";
 if(diagnostics.Value().empty())out<<L"No source-trust or audit-integrity diagnostics were found.";
 SetDetails(out.str());
}


}
