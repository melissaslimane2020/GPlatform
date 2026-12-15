#ifdef _WIN32
#include <windows.h>
#include <wincrypt.h>
#include <string>
namespace GPlatform::Configuration::Platform {
bool ProtectSecret(const std::string& input,std::string& output){
 DATA_BLOB in{static_cast<DWORD>(input.size()),reinterpret_cast<BYTE*>(const_cast<char*>(input.data()))},out{};
 if(!CryptProtectData(&in,L"GPlatform Configuration",nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&out))return false;
 output.assign(reinterpret_cast<char*>(out.pbData),out.cbData);SecureZeroMemory(out.pbData,out.cbData);LocalFree(out.pbData);return true;
}
bool UnprotectSecret(const std::string& input,std::string& output){
 DATA_BLOB in{static_cast<DWORD>(input.size()),reinterpret_cast<BYTE*>(const_cast<char*>(input.data()))},out{};
 if(!CryptUnprotectData(&in,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&out))return false;
 output.assign(reinterpret_cast<char*>(out.pbData),out.cbData);SecureZeroMemory(out.pbData,out.cbData);LocalFree(out.pbData);return true;
}
}
#endif
