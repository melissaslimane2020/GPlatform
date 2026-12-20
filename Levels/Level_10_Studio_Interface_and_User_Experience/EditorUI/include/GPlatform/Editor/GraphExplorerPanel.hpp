#pragma once
#include "GPlatform/DependencyGraph/GraphExplorer.hpp"
#include <Windows.h>
#include <commctrl.h>
#include <string>
#include <utility>
#include <vector>
namespace GPlatform::Editor {
class GraphExplorerPanel final {
 struct Item { bool node{}; std::string id; };
 HWND window_{},query_{},kind_{},source_{},edgeType_{},search_{},list_{},details_{},impact_{},compare_{},refresh_{},status_{},pathTarget_{},pathButton_{},conflictsButton_{},diagnosticsButton_{},previousPage_{},nextPage_{};
 HINSTANCE instance_{};
 GPlatform::DependencyGraph::SnapshotStore* store_{};
 GPlatform::DependencyGraph::GraphPrincipal principal_{GPlatform::DependencyGraph::GraphPrincipal::LocalSystem()};
 GPlatform::DependencyGraph::SourceTrustPolicy trustPolicy_{};
 GPlatform::DependencyGraph::SnapshotPtr current_,previous_;
 std::vector<Item> items_;
 std::size_t offset_{};
 std::optional<std::size_t> nextOffset_;
 std::optional<Item> selected_;
 static LRESULT CALLBACK WindowProc(HWND,UINT,WPARAM,LPARAM);
 LRESULT HandleMessage(UINT,WPARAM,LPARAM);
 void CreateControls();
 void Layout();
 void Refresh();
 void SelectCurrent();
 void ShowImpact();
 void ShowComparison();
 void ShowPaths();
 void ShowConflicts();
 void ShowDiagnostics();
 void SetDetails(const std::wstring&);
public:
 GraphExplorerPanel()=default;
 GraphExplorerPanel(const GraphExplorerPanel&)=delete;
 GraphExplorerPanel& operator=(const GraphExplorerPanel&)=delete;
 ~GraphExplorerPanel(){Shutdown();}
 [[nodiscard]] bool Create(HWND owner,HINSTANCE instance);
 void AttachStore(GPlatform::DependencyGraph::SnapshotStore& store);
 void AttachStore(GPlatform::DependencyGraph::SnapshotStore& store,const GPlatform::DependencyGraph::GraphPrincipal& principal,const GPlatform::DependencyGraph::SourceTrustPolicy& policy);
 void Show();
 void Hide();
 void Shutdown() noexcept;
 [[nodiscard]] bool IsCreated()const noexcept{return window_!=nullptr;}
};
}
