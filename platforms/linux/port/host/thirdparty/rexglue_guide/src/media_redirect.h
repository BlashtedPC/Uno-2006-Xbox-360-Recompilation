#pragma once
#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
namespace rexglue_guide::http::media {
struct Target {std::string host; uint16_t port=443; std::string path;};
inline std::string Lower(std::string_view v) {
 std::string out(v);for(char& c:out)if(c>='A'&&c<='Z')c+=('a'-'A');return out;
}
inline bool IsGamerpic(std::string_view method,std::string_view path,std::string_view body) {
 constexpr std::string_view pre="/api/gamerpics/";
 if(method!="GET"||!body.empty()||!path.starts_with(pre))return false;
 path.remove_prefix(pre.size());return !path.empty()&&std::all_of(path.begin(),path.end(),[](char c){return c>='0'&&c<='9';});
}
inline bool IsRedirect(int code){return code==301||code==302||code==303||code==307||code==308;}
inline bool ApprovedHost(std::string_view host){
 return host=="assets.xboxgamer.pics"||host=="rexliveless.xyz"||
  (host.size()>15&&host.ends_with(".rexliveless.xyz"));
}
// Strict URL subset: absolute HTTPS or absolute same-origin path, no fragments,
// userinfo, ambiguous backslash, control bytes, or protocol-relative URLs.
inline std::optional<Target> Next(const Target& prev,std::string_view location) {
 if(location.empty()||location.size()>8192||!std::all_of(location.begin(),location.end(),[](unsigned char c){return c>32&&c<127&&c!='#'&&c!='\\';}))return {};
 if(location.starts_with("/")&&!location.starts_with("//"))return Target{prev.host,prev.port,std::string(location)};
 constexpr std::string_view https="https://";
 if(!location.starts_with(https))return {};
 location.remove_prefix(https.size());
 auto slash=location.find('/');
 if(slash==std::string_view::npos)return {};
 auto authority=location.substr(0,slash);auto path=location.substr(slash);
 if(authority.ends_with(":443"))authority.remove_suffix(4);
 if(authority.empty()||authority.size()>253||!std::all_of(authority.begin(),authority.end(),[](char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='.';}))return {};
 auto host=Lower(authority);if(host.front()=='.'||host.back()=='.'||host.find("..")!=std::string::npos)return {};
 if(!(Lower(prev.host)==host&&prev.port==443)&&!ApprovedHost(host))return {};
 return Target{host,443,std::string(path)};
}
inline bool Same(const Target& a,const Target& b){return Lower(a.host)==Lower(b.host)&&a.port==b.port;}
}
