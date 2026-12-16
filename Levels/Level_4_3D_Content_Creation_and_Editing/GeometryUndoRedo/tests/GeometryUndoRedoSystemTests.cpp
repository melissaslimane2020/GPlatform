#include "GPlatform/Modeling/Geometry/UndoRedoStack.hpp"
#include <cstdlib>
namespace {
void Require(bool value) { if (!value) std::abort(); }
bool Same(const GPlatform::Modeling::Mesh& a, const GPlatform::Modeling::Mesh& b) {
    if (a.name!=b.name || a.vertices.size()!=b.vertices.size() || a.edges.size()!=b.edges.size() ||
        a.faces.size()!=b.faces.size() || a.indices!=b.indices || a.selectedVertices!=b.selectedVertices ||
        a.selectedEdges!=b.selectedEdges || a.selectedFaces!=b.selectedFaces || a.selectionMode!=b.selectionMode) return false;
    for (std::size_t i=0;i<a.vertices.size();++i) {
        const auto& x=a.vertices[i]; const auto& y=b.vertices[i];
        if (x.position.x!=y.position.x || x.position.y!=y.position.y || x.position.z!=y.position.z ||
            x.normal.x!=y.normal.x || x.normal.y!=y.normal.y || x.normal.z!=y.normal.z) return false;
    }
    for (std::size_t i=0;i<a.faces.size();++i) if (a.faces[i].vertices!=b.faces[i].vertices) return false;
    for (std::size_t i=0;i<a.edges.size();++i) if (!(a.edges[i]==b.edges[i])) return false;
    return true;
}}
int main() {
    using namespace GPlatform::Modeling;
    Mesh before=PrimitiveFactory::Cube(1.0f); before.name="Before"; before.SelectVertex(0);
    Mesh after=before; after.name="After"; after.vertices[0].position.x=4.25f; after.RecalculateNormals();
    after.SelectFace(2); after.SetSelectionMode(SelectionMode::Face);
    UndoRedoStack history;
    Require(!history.Undo(after) && !history.Redo(after));
    history.Commit(before,after); Require(history.Size()==1 && history.CanUndo() && !history.CanRedo());
    Mesh current=after; Require(history.Undo(current) && Same(current,before));
    Require(history.Redo(current) && Same(current,after));
    Require(history.Undo(current));
    Mesh branch=current; branch.name="Branch"; branch.vertices[1].position.y=7.0f;
    history.Commit(current,branch); Require(history.Size()==1 && !history.CanRedo());
    Require(history.Undo(current) && Same(current,before));
    Require(history.Redo(current) && Same(current,branch));
    UndoRedoStack bounded(2);
    Mesh s0=PrimitiveFactory::Cube(), s1=s0, s2=s0, s3=s0;
    s1.name="1"; s2.name="2"; s3.name="3";
    bounded.Commit(s0,s1); bounded.Commit(s1,s2); bounded.Commit(s2,s3);
    Require(bounded.Size()==2); current=s3;
    Require(bounded.Undo(current) && Same(current,s2));
    Require(bounded.Undo(current) && Same(current,s1));
    Require(!bounded.CanUndo());
    UndoRedoStack disabled(0); disabled.Commit(s0,s1);
    Require(disabled.Size()==0 && !disabled.CanUndo() && !disabled.CanRedo());
    history.Clear(); Require(history.Size()==0 && !history.CanUndo() && !history.CanRedo());
    return 0;
}
