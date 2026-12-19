#include "GPlatform/Configuration/ConfigurationSchema.hpp"
#include "GPlatform/Configuration/ConfigurationValidator.hpp"
#include "GPlatform/Configuration/ConfigurationService.hpp"
#include <iostream>
#include <stdexcept>
using namespace GPlatform::Configuration;
static void R(bool x,const char*m){if(!x)throw std::runtime_error(m);}
int main(){try{
 auto p=[](const char*s){auto x=ConfigurationPath::Parse(s);if(!x)throw std::runtime_error("bad path");return x.Value();};
 ConfigurationSchema s;ConfigurationRule mode;mode.path=p("renderer.mode");mode.expected_type="string";mode.allowed_values={"safe","fast"};mode.default_value="safe";mode.owner="Rendering";R(static_cast<bool>(s.AddRule(mode)),"enum rule");
 ConfigurationRule endpoint;endpoint.path=p("service.endpoint");endpoint.expected_type="string";endpoint.minimum_length=8;endpoint.maximum_length=128;endpoint.string_pattern="https://.*";endpoint.owner="Networking";endpoint.platforms={"windows","android"};R(static_cast<bool>(s.AddRule(endpoint)),"string rule");
 ConfigurationRule backend;backend.path=p("renderer.backend");backend.expected_type="string";backend.allowed_values={"software","gpu"};backend.owner="Rendering";R(static_cast<bool>(s.AddRule(backend)),"backend");
 ConfigurationRule device;device.path=p("renderer.device");device.expected_type="string";device.owner="Rendering";R(static_cast<bool>(s.AddRule(device)),"device");
 ConfigurationRule bad;bad.path=p("bad.type");bad.expected_type="unknown";bad.owner="Tests";R(!s.AddRule(bad),"unknown type accepted");
 bad.path=p("bad.default");bad.expected_type="integer";bad.default_value="oops";R(!s.AddRule(bad),"invalid default accepted");
 bad.path=p("bad.range");bad.expected_type="integer";bad.default_value=9;bad.minimum=10;R(!s.AddRule(bad),"out-of-range default accepted");
 ConfigurationConstraint dep;dep.when_path=p("renderer.backend");dep.when_equals="gpu";dep.target_path=p("renderer.device");dep.kind=ConfigurationConstraintKind::Requires;R(static_cast<bool>(s.AddConstraint(dep)),"constraint");
 ConfigurationValidator v;ConfigurationValue::Object values{{"renderer.mode","safe"},{"service.endpoint","https://api.example"},{"renderer.backend","gpu"}};
 R(!v.Validate(values,s),"missing dependency accepted");values.emplace("renderer.device","adapter0");R(static_cast<bool>(v.Validate(values,s)),"valid config rejected");
 values["renderer.mode"]="unsafe";R(!v.Validate(values,s),"enum violation accepted");values["renderer.mode"]="safe";values["service.endpoint"]="http://bad";R(!v.Validate(values,s),"pattern violation accepted");
 values["service.endpoint"]="https://api.example";ConfigurationContext c;c.platform="windows";R(static_cast<bool>(v.Validate(values,s,c)),"valid context rejected");c.platform="other";R(static_cast<bool>(v.Validate(values,s,c)),"non-applicable platform rule rejected");
 R(static_cast<bool>(s.SetContractVersion(3,2)),"version rejected");R(static_cast<bool>(s.AddMigration({1,3,"upgrade-1-3","upgrade"})),"migration rejected");R(!s.SetContractVersion(2,3),"bad reader version accepted");
 const auto generated=s.ToJsonSchema();R(!generated.empty(),"JSON Schema generation failed");R(generated.find("\"renderer.mode\"")!=std::string::npos,"generated schema omitted rule path");R(generated.find("\"enum\"")!=std::string::npos,"generated schema omitted enum");
 ConfigurationSchema scoped;ConfigurationRule projectRule;projectRule.path=p("project.required");projectRule.expected_type="string";projectRule.required=true;projectRule.scope=ConfigurationScope::Project;R(static_cast<bool>(scoped.AddRule(projectRule)),"project scope rule rejected");ConfigurationValue::Object scopedValues;ConfigurationContext noProject;R(static_cast<bool>(v.Validate(scopedValues,scoped,noProject)),"project rule applied without project context");ConfigurationContext projectContext;projectContext.project="gplatform";R(!v.Validate(scopedValues,scoped,projectContext),"required project-scoped value was not enforced");
 ConfigurationService immutableService;ConfigurationRule immutable;immutable.path=p("policy.immutable");immutable.expected_type="string";immutable.mutability=ConfigurationMutability::Immutable;R(static_cast<bool>(immutableService.Define(immutable)),"immutable definition failed");R(static_cast<bool>(immutableService.Set(immutable.path,"first")),"initial immutable assignment failed");R(!immutableService.Set(immutable.path,"second"),"immutable value changed");R(!immutableService.Erase(immutable.path),"immutable value erased");
 ConfigurationService startupService;ConfigurationRule startup;startup.path=p("policy.startup");startup.expected_type="integer";startup.mutability=ConfigurationMutability::StartupOnly;R(static_cast<bool>(startupService.Define(startup)),"startup definition failed");R(static_cast<bool>(startupService.Set(startup.path,1)),"initial startup assignment failed");R(!startupService.Set(startup.path,2),"startup-only value changed");
 std::cout<<"Configuration schema contract tests passed.\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}