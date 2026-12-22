#include "GPlatform/Project/SkeletonCooking/SkeletonCooker.hpp"
#include <cassert>
#include <cmath>
#include <limits>
#include <string>
using namespace GPlatform::Project::SkeletonCooking;
using namespace GPlatform::Project::AssetImport;

int main() {
    CIRDocument source;
    source.nodes={{"Root",-1,{}, {}, {1}},{"Hip",0,{}, {}, {2}},{"Knee",1,{}, {}, {}}};
    CIRMesh mesh; mesh.name="SkinnedMesh";
    CIRBone hip; hip.name="Hip";
    hip.inverseBind.matrix={1,0,0,0,0,1,0,0,0,0,1,0,1,2,3,1};
    CIRBone knee; knee.name="Knee";
    knee.inverseBind.matrix={1,0,0,0,0,1,0,0,0,0,1,0,4,5,6,1};
    mesh.bones={hip,knee};
    CIRVertex vertex; vertex.joints={0,1,0,0}; vertex.weights={0.25f,0.75f,0,0};
    mesh.vertices.push_back(vertex); source.meshes.push_back(mesh);

    std::string error;
    const auto cooked=SkeletonCooker::Cook(source,0,&error);
    assert(cooked && error.empty());
    assert(cooked->schemaVersion==1 && cooked->joints.size()==2);
    assert(cooked->joints[0].parentIndex==-1 && cooked->joints[1].parentIndex==0);
    assert(cooked->joints[0].inverseBindMatrix[12]==1.0f);
    assert(cooked->vertexInfluences.size()==1);
    assert(std::abs(cooked->vertexInfluences[0].weights[1]-0.75f)<1e-6f);

    const auto encoded=SkeletonCooker::Serialize(*cooked,&error);
    assert(encoded && error.empty());
    const auto decoded=SkeletonCooker::Deserialize(*encoded,&error);
    assert(decoded && decoded->joints[1].name=="Knee");
    assert(decoded->joints[1].parentIndex==0);
    assert(decoded->vertexInfluences[0].joints[1]==1);

    auto invalid=*cooked;
    invalid.joints[1].parentIndex=1;
    assert(!SkeletonCooker::Validate(invalid,&error));
    invalid=*cooked; invalid.joints[0].inverseBindMatrix[0]=std::numeric_limits<float>::quiet_NaN();
    assert(!SkeletonCooker::Validate(invalid,&error));
    invalid=*cooked; invalid.vertexInfluences[0].weights[0]=1.5f;
    assert(!SkeletonCooker::Validate(invalid,&error));
    invalid=*cooked; invalid.vertexInfluences[0].joints[0]=99;
    assert(!SkeletonCooker::Validate(invalid,&error));
    invalid=*cooked; invalid.schemaVersion=99;
    assert(!SkeletonCooker::Validate(invalid,&error));
    invalid=*cooked; invalid.vertexInfluences[0].weights[1]=0.5f;
    assert(!SkeletonCooker::Validate(invalid,&error));
    auto cyclicSource=source;
    cyclicSource.nodes[0].parent=2;
    assert(!SkeletonCooker::Cook(cyclicSource,0,&error));
    assert(!SkeletonCooker::Cook(source,7,&error));
    source.meshes[0].bones[0].name="MissingNode";
    assert(!SkeletonCooker::Cook(source,0,&error));
    assert(!SkeletonCooker::Deserialize("{bad json",&error));
    return 0;
}
