#include "http.h"
#include "media_redirect.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <limits>
#include <optional>
#include <string_view>
#include <cstdlib>
#include <cstring>
#include <type_traits>

#if defined(__ANDROID__)
#include <jni.h>
#include <SDL3/SDL.h>
#endif

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <winhttp.h>
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "winhttp.lib")
using socket_t = SOCKET;
constexpr socket_t kBadSocket = INVALID_SOCKET;
constexpr int kSendFlags = 0;
static void CloseSocket(socket_t s) {
  closesocket(s);
}
#else
#include <dlfcn.h>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
using socket_t = int;
constexpr socket_t kBadSocket = -1;
// A send to a server that has closed raises SIGPIPE on Linux, which ends the
// process; with this it fails instead.
constexpr int kSendFlags = MSG_NOSIGNAL;
static void CloseSocket(socket_t s) {
  close(s);
}
#endif

namespace rexglue_guide::http {
namespace {

void EnsureSockets() {
#if defined(_WIN32)
  static const bool started = [] {
    WSADATA data{};
    return WSAStartup(MAKEWORD(2, 2), &data) == 0;
  }();
  (void)started;
#endif
}

void SetTimeouts(socket_t s, int timeout_ms) {
#if defined(_WIN32)
  DWORD t = DWORD(timeout_ms);
#else
  timeval t{timeout_ms / 1000, (timeout_ms % 1000) * 1000};
#endif
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&t), sizeof(t));
  setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&t), sizeof(t));
}

std::string Lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
  return s;
}


#if defined(__ANDROID__)
constexpr size_t kMaxResponseBytes=16*1024*1024;
#else
constexpr size_t kMaxResponseBytes=32*1024*1024;
#endif
constexpr size_t kMaxHeaderBytes=64*1024;
constexpr size_t kMaxWireBytes=kMaxResponseBytes+2*1024*1024;
constexpr size_t kMaxPendingJobs=64;
constexpr size_t kMaxQueuedBodies=kMaxResponseBytes;
constexpr size_t kMaxCompletedBodies=kMaxResponseBytes;
constexpr const char* kQueueFull="The RexLiveless request queue is full. Try again.";
constexpr const char* kResponseBudget="RexLiveless response backlog is full. Try again.";
constexpr const char* kTooLarge="The RexLiveless response exceeded the size limit.";
constexpr const char* kInvalidResponse="Invalid or incomplete RexLiveless response.";

bool SafeHeader(std::string_view v,size_t limit){
  if(v.size()>limit)return false;
  return std::all_of(v.begin(),v.end(),[](unsigned char c){return c>=32&&c<127;});
}
bool SafeHost(std::string_view host){
  return !host.empty()&&host.size()<=253&&std::all_of(host.begin(),host.end(),[](unsigned char c){
    return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='.'||c=='-'||c=='_';
  });
}
bool SafeRequest(const Endpoint& endpoint,std::string_view method,std::string_view path,
                 std::string_view body,std::string_view token,std::string_view content_type){
  const bool known=method=="GET"||method=="HEAD"||method=="POST"||method=="PUT"||
                   method=="DELETE"||method=="PATCH"||method=="OPTIONS";
  return known && SafeHost(endpoint.host)&&endpoint.port &&
         !path.empty()&&path.front()=='/'&&path.size()<=8192 &&
         std::all_of(path.begin(),path.end(),[](unsigned char c){return c>32&&c<127&&c!='#';}) &&
         body.size()<=kMaxResponseBytes&&SafeHeader(token,8192)&&SafeHeader(content_type,256) &&
         !((method=="GET"||method=="HEAD")&&!body.empty());
}
std::string_view Trim(std::string_view v){
  while(!v.empty()&&(v.front()==' '||v.front()=='\t'))v.remove_prefix(1);
  while(!v.empty()&&(v.back()==' '||v.back()=='\t'))v.remove_suffix(1);
  return v;
}
std::optional<uint64_t> ParseUnsigned(std::string_view text,int base=10){
  if(text.empty())return {};
  uint64_t n=0;const auto result=std::from_chars(text.data(),text.data()+text.size(),n,base);
  if(result.ec!=std::errc{}||result.ptr!=text.data()+text.size())return {};
  return n;
}
std::optional<std::string> DecodeChunked(std::string_view raw) {
  std::string out;size_t pos=0;
  while(pos<raw.size()){
    const auto line_end=raw.find("\r\n",pos);
    if(line_end==std::string_view::npos||line_end-pos>kMaxHeaderBytes)return {};
    auto line=raw.substr(pos,line_end-pos);
    const auto n=ParseUnsigned(line.substr(0,line.find(';')),16);
    if(!n||*n>kMaxResponseBytes-out.size())return {};
    pos=line_end+2;
    if(!*n){
      // Terminal zero chunk must be followed by a complete trailer section.
      while(pos<raw.size()){
        const auto e=raw.find("\r\n",pos);
        if(e==std::string_view::npos||e-pos>kMaxHeaderBytes)return {};
        if(e==pos)return e+2==raw.size()?std::optional<std::string>(std::move(out)):std::nullopt;
        if(raw.substr(pos,e-pos).find(':')==std::string_view::npos)return {};
        pos=e+2;
      }
      return {};
    }
    if(*n>raw.size()-pos||raw.size()-pos-size_t(*n)<2)return {};
    const size_t end=pos+size_t(*n);
    if(raw.substr(end,2)!="\r\n")return {};
    out.append(raw.substr(pos,size_t(*n)));
    pos=end+2;
  }
  return {};
}

Response ParsePlainResponse(std::string_view raw,std::string_view method,bool eof,std::string* location){
  auto fail=[](const char* why){return Response{.error=why};};
  if(location)location->clear();
  const size_t header_end=raw.find("\r\n\r\n");
  const size_t first_end=raw.find("\r\n");
  if(header_end==std::string_view::npos||header_end>kMaxHeaderBytes||first_end==std::string_view::npos||
     first_end>header_end||first_end<12)return fail(kInvalidResponse);
  const auto first=raw.substr(0,first_end);
  if(!(first.starts_with("HTTP/1.0 ")||first.starts_with("HTTP/1.1 ")))return fail(kInvalidResponse);
  const auto code=ParseUnsigned(first.substr(9,3));
  if(!code||*code<200||*code>599||(first.size()>12&&first[12]!=' '))return fail(kInvalidResponse);
  std::optional<uint64_t> length;bool chunked=false;std::string next;
  for(size_t pos=first_end+2;pos<header_end;){
    const auto end=raw.find("\r\n",pos);
    if(end==std::string_view::npos||end>header_end)return fail(kInvalidResponse);
    const auto line=raw.substr(pos,end-pos);const auto colon=line.find(':');
    if(colon==std::string_view::npos||!colon)return fail(kInvalidResponse);
    const auto key=Lower(std::string(Trim(line.substr(0,colon))));
    const auto value=Trim(line.substr(colon+1));
    if(key=="content-length"){
      const auto parsed=ParseUnsigned(value);
      if(!parsed||(length&&*length!=*parsed))return fail(kInvalidResponse);
      length=parsed;
    }else if(key=="transfer-encoding"){
      if(chunked||Lower(std::string(value))!="chunked")return fail(kInvalidResponse);
      chunked=true;
    }else if(key=="location"){
      if(!next.empty()||!SafeHeader(value,8192))return fail(kInvalidResponse);
      next=std::string(value);
    }
    pos=end+2;
  }
  if(chunked&&length)return fail(kInvalidResponse);
  const auto body=raw.substr(header_end+4);
  Response result;
  if(method=="HEAD"||*code==204||*code==304){
    if(!body.empty())return fail(kInvalidResponse);
  }else if(chunked){
    auto decoded=DecodeChunked(body);
    if(!decoded)return fail(kInvalidResponse);
    result.body=std::move(*decoded);
  }else if(length){
    if(*length>kMaxResponseBytes)return fail(kTooLarge);
    if(*length!=body.size())return fail(kInvalidResponse);
    result.body=std::string(body);
  }else{
    if(!eof)return fail(kInvalidResponse);
    if(body.size()>kMaxResponseBytes)return fail(kTooLarge);
    result.body=std::string(body);
  }
  result.status=int(*code);if(location)*location=std::move(next);
  return result;
}

#if defined(_WIN32)
std::wstring Wide(const std::string& s) {
  return std::wstring(s.begin(), s.end());  // hosts, methods, paths and headers are ASCII
}

// One request over HTTPS. WinHTTP checks the certificate against the system
// store and fails the request if it doesn't match the host.
Response RequestTls(const Endpoint& endpoint, const std::string& method, const std::string& path,
                    const std::string& body, const std::string& token, const std::string& content_type,
                    int timeout_ms, std::string* location = nullptr) {
  static const HINTERNET session = WinHttpOpen(L"RexglueGuide/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                               WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  Response response;
  if (!session) {
    response.error = "Can't open a network connection.";
    return response;
  }
  HINTERNET connection = WinHttpConnect(session, Wide(endpoint.host).c_str(), endpoint.port, 0);
  HINTERNET request = connection ? WinHttpOpenRequest(connection, Wide(method).c_str(), Wide(path).c_str(), nullptr,
                                                      WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                      WINHTTP_FLAG_SECURE)
                                 : nullptr;
  const auto finish = [&](const char* error) {
    if (error) response.error = error;
    if (request) WinHttpCloseHandle(request);
    if (connection) WinHttpCloseHandle(connection);
    return response;
  };
  if (!request) return finish("Can't find the RexLiveless server.");
  WinHttpSetTimeouts(request, timeout_ms, timeout_ms, timeout_ms, timeout_ms);
  if(location||!token.empty()||!body.empty()||(method!="GET"&&method!="HEAD")){
    DWORD policy=WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    if(!WinHttpSetOption(request,WINHTTP_OPTION_REDIRECT_POLICY,&policy,sizeof(policy)))
      return finish("Could not configure secure redirect policy.");
  }

  std::string headers;
  if (!token.empty()) headers += "Authorization: Bearer " + token + "\r\n";
  if (!body.empty() || method == "POST" || method == "PUT") headers += "Content-Type: " + content_type + "\r\n";
  const std::wstring wide_headers = Wide(headers);
  if (!WinHttpSendRequest(request, wide_headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : wide_headers.c_str(),
                          DWORD(wide_headers.size()), const_cast<char*>(body.data()), DWORD(body.size()),
                          DWORD(body.size()), 0) ||
      !WinHttpReceiveResponse(request, nullptr)) {
    return finish(GetLastError() == ERROR_WINHTTP_SECURE_FAILURE
                      ? "The RexLiveless server's certificate isn't valid."
                      : "Can't connect to the RexLiveless server.");
  }
  DWORD status = 0, size = sizeof(status);
  if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                           WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX)) {
    return finish("Invalid RexLiveless response.");
  }
  if(location&&media::IsRedirect(int(status))){
    wchar_t value[8193];DWORD len=sizeof(value);
    if(WinHttpQueryHeaders(request,WINHTTP_QUERY_LOCATION,WINHTTP_HEADER_NAME_BY_INDEX,value,&len,WINHTTP_NO_HEADER_INDEX)){
      std::wstring_view w(value,len/sizeof(wchar_t));
      if(!w.empty()&&w.back()==wchar_t(0))w.remove_suffix(1);
      if(std::all_of(w.begin(),w.end(),[](wchar_t c){return c>=33&&c<127;})){location->reserve(w.size());for(wchar_t c:w)location->push_back(static_cast<char>(c));}
    }
    response.status=int(status);return finish(nullptr);
  }
  char buffer[16384];
  for (;;) {
    DWORD bytes_read = 0;
    if (!WinHttpReadData(request, buffer, sizeof(buffer), &bytes_read)) {
      response.body.clear();
      return finish("The RexLiveless response was interrupted.");
    }
    if (!bytes_read) break;
    if (bytes_read > kMaxResponseBytes - response.body.size()) {
      response.body.clear();
      return finish("The RexLiveless response exceeded the size limit.");
    }
    response.body.append(buffer, bytes_read);
  }
  response.status = int(status);
  return finish(nullptr);
}
#elif defined(__ANDROID__)
// HTTPS through the app's Java HttpsURLConnection (NocturneRecompActivity.httpsRequest):
// Android ships no libcurl, and the platform already knows its trusted certificates.
Response RequestTls(const Endpoint& endpoint, const std::string& method, const std::string& path,
                    const std::string& body, const std::string& token, const std::string& content_type,
                    int timeout_ms) {
  Response response;
  auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
  auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
  if (!env || !activity) {
    response.error = "Can't open a network connection.";
    return response;
  }
  jclass cls = env->GetObjectClass(activity);
  jmethodID mid = env->GetStaticMethodID(cls, "httpsRequest",
                                         "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;"
                                         "Ljava/lang/String;[BI)[B");
  jbyteArray result = nullptr;
  if (mid) {
    const std::string url = "https://" + endpoint.host + ":" + std::to_string(endpoint.port) + path;
    jstring jmethod = env->NewStringUTF(method.c_str());
    jstring jurl = env->NewStringUTF(url.c_str());
    jstring jtoken = env->NewStringUTF(token.c_str());
    jstring jtype = env->NewStringUTF(content_type.c_str());
    jbyteArray jbody = env->NewByteArray(jsize(body.size()));
    env->SetByteArrayRegion(jbody, 0, jsize(body.size()), reinterpret_cast<const jbyte*>(body.data()));
    result = static_cast<jbyteArray>(
        env->CallStaticObjectMethod(cls, mid, jmethod, jurl, jtoken, jtype, jbody, jint(timeout_ms)));
    for (jobject ref : {jobject(jmethod), jobject(jurl), jobject(jtoken), jobject(jtype), jobject(jbody)})
      env->DeleteLocalRef(ref);
  }
  if (env->ExceptionCheck()) {
    env->ExceptionClear();
    result = nullptr;
  }
  env->DeleteLocalRef(cls);
  env->DeleteLocalRef(activity);
  const jsize size = result ? env->GetArrayLength(result) : 0;
  if (size < 4) {
    response.error = "Can't connect to the RexLiveless server.";
  } else if(size_t(size)-4>kMaxResponseBytes){
    response.error=kTooLarge;
  } else {
    std::string raw(size_t(size), ' ');
    env->GetByteArrayRegion(result, 0, size, reinterpret_cast<jbyte*>(raw.data()));
    const int status = int((uint32_t(uint8_t(raw[0])) << 24) | (uint32_t(uint8_t(raw[1])) << 16) |
                           (uint32_t(uint8_t(raw[2])) << 8) | uint32_t(uint8_t(raw[3])));
    if (status >= 0) {
      response.status = status;
      response.body = raw.substr(4);
    } else {
      response.error = status == -2   ? "Can't find the RexLiveless server."
                       : status == -3 ? "The RexLiveless server's certificate isn't valid."
                                      : "Can't connect to the RexLiveless server.";
    }
  }
  if (result) env->DeleteLocalRef(result);
  return response;
}
#else
// HTTPS through the system's libcurl, loaded at runtime so the build needs no
// curl headers or library. The option and error numbers are libcurl's stable
// ABI (curl.h).
namespace curl {

using Handle = void;
struct Slist;

constexpr int kOptWriteData = 10001;
constexpr int kOptUrl = 10002;
constexpr int kOptPostFields = 10015;
constexpr int kOptUserAgent = 10018;
constexpr int kOptHttpHeader = 10023;
constexpr int kOptCustomRequest = 10036;
constexpr int kOptPost = 47;
constexpr int kOptFollowLocation = 52;
constexpr int kOptMaxRedirs = 68;
constexpr int kOptPostFieldSize = 60;
constexpr int kOptNoSignal = 99;
constexpr int kOptTimeoutMs = 155;
constexpr int kOptConnectTimeoutMs = 156;
constexpr int kOptWriteFunction = 20011;
constexpr int kInfoResponseCode = 0x200002;
constexpr int kInfoRedirectUrl = 0x10001f;
constexpr long kGlobalDefault = 3;
constexpr int kErrorCouldntResolveHost = 6;
constexpr int kErrorSslConnect = 35;
constexpr int kErrorPeerFailedVerification = 60;
constexpr int kErrorSslCaCert = 77;

struct Api {
  int (*global_init)(long flags);
  Handle* (*easy_init)();
  int (*easy_setopt)(Handle* easy, int option, ...);
  int (*easy_perform)(Handle* easy);
  int (*easy_getinfo)(Handle* easy, int info, ...);
  void (*easy_cleanup)(Handle* easy);
  Slist* (*slist_append)(Slist* list, const char* text);
  void (*slist_free_all)(Slist* list);
};

// The first libcurl there is (Debian and Ubuntu desktops often have only the
// GnuTLS build), or nullptr.
const Api* Load() {
  static const Api* const api = []() -> const Api* {
    static Api loaded;
    for (const char* name : {"libcurl.so.4", "libcurl-gnutls.so.4", "libcurl.so"}) {
      void* lib = dlopen(name, RTLD_NOW | RTLD_LOCAL);
      if (!lib) continue;
      const auto get = [lib](auto& fn, const char* symbol) {
        fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(dlsym(lib, symbol));
        return fn != nullptr;
      };
      if (get(loaded.global_init, "curl_global_init") && get(loaded.easy_init, "curl_easy_init") &&
          get(loaded.easy_setopt, "curl_easy_setopt") && get(loaded.easy_perform, "curl_easy_perform") &&
          get(loaded.easy_getinfo, "curl_easy_getinfo") && get(loaded.easy_cleanup, "curl_easy_cleanup") &&
          get(loaded.slist_append, "curl_slist_append") && get(loaded.slist_free_all, "curl_slist_free_all") &&
          loaded.global_init(kGlobalDefault) == 0) {
        return &loaded;
      }
      dlclose(lib);
    }
    return nullptr;
  }();
  return api;
}

struct BoundedReply {std::string* body;bool exceeded=false;};
size_t Append(char* data,size_t size,size_t count,void* out) {
  auto& reply=*static_cast<BoundedReply*>(out);
  if(!size||!count)return 0;
  if(count>kMaxResponseBytes/size||size*count>kMaxResponseBytes-reply.body->size()){
    reply.exceeded=true;return 0;
  }
  try{reply.body->append(data,size*count);}
  catch(...){reply.exceeded=true;return 0;}
  return size*count;
}

}  // namespace curl

// One request over HTTPS. libcurl checks the certificate against the system's
// trusted certificates and fails the request if it doesn't match the host.
Response RequestTls(const Endpoint& endpoint, const std::string& method, const std::string& path,
                    const std::string& body, const std::string& token, const std::string& content_type,
                    int timeout_ms, std::string* location = nullptr) {
  Response response;
  const curl::Api* api = curl::Load();
  if (!api) {
    response.error = "HTTPS needs libcurl: install your distribution's libcurl package.";
    return response;
  }
  curl::Handle* easy = api->easy_init();
  if (!easy) {
    response.error = "Can't open a network connection.";
    return response;
  }
  const std::string url = "https://" + endpoint.host + ":" + std::to_string(endpoint.port) + path;
  const bool has_body = !body.empty() || method == "POST" || method == "PUT";
  curl::Slist* headers = nullptr;
  if (!token.empty()) headers = api->slist_append(headers, ("Authorization: Bearer " + token).c_str());
  if (has_body) headers = api->slist_append(headers, ("Content-Type: " + content_type).c_str());
  headers = api->slist_append(headers, "Expect:");  // no 100-continue round trip
  api->easy_setopt(easy, curl::kOptUrl, url.c_str());
  api->easy_setopt(easy, curl::kOptUserAgent, "RexglueGuide/1.0");
  api->easy_setopt(easy, curl::kOptHttpHeader, headers);
  api->easy_setopt(easy, curl::kOptNoSignal, 1L);  // runs on the worker thread
  api->easy_setopt(easy, curl::kOptConnectTimeoutMs, long(timeout_ms));
  api->easy_setopt(easy, curl::kOptTimeoutMs, long(timeout_ms));
  // Public media GET/HEAD may redirect, authenticated or mutating calls may not.
  api->easy_setopt(easy,curl::kOptFollowLocation,(!location&&token.empty()&&body.empty()&&(method=="GET"||method=="HEAD"))?1L:0L);
  api->easy_setopt(easy, curl::kOptMaxRedirs, 3L);
  curl::BoundedReply reply{&response.body};
  api->easy_setopt(easy, curl::kOptWriteFunction, &curl::Append);
  api->easy_setopt(easy, curl::kOptWriteData, &reply);
  if (method == "POST") {
    api->easy_setopt(easy, curl::kOptPost, 1L);
  } else if (method != "GET") {
    api->easy_setopt(easy, curl::kOptCustomRequest, method.c_str());
  }
  if (has_body) {
    api->easy_setopt(easy, curl::kOptPostFields, body.data());
    api->easy_setopt(easy, curl::kOptPostFieldSize, long(body.size()));
  }
  const int code = api->easy_perform(easy);
  if (code == 0) {
    long status = 0;
    api->easy_getinfo(easy, curl::kInfoResponseCode, &status);
    response.status = int(status);
    if(location&&media::IsRedirect(response.status)){
      char* url=nullptr;
      if(api->easy_getinfo(easy,curl::kInfoRedirectUrl,&url)==0&&url&&std::strlen(url)<=8192)*location=url;
      response.body.clear();
    }
  } else {
    response.body.clear();
    response.error = reply.exceeded ? kTooLarge : code == curl::kErrorCouldntResolveHost ? "Can't find the RexLiveless server."
                     : code == curl::kErrorSslConnect || code == curl::kErrorPeerFailedVerification ||
                             code == curl::kErrorSslCaCert
                         ? "The RexLiveless server's certificate isn't valid."
                         : "Can't connect to the RexLiveless server.";
  }
  api->slist_free_all(headers);
  api->easy_cleanup(easy);
  return response;
}
#endif

}  // namespace

bool ParseUrl(const std::string& url,Endpoint* out){
  if(!out)return false;
  const bool tls=url.starts_with("https://");
  if(!tls&&!url.starts_with("http://"))return false;
  std::string_view rest(url);rest.remove_prefix(tls?8:7);
  rest=rest.substr(0,rest.find('/'));
  const auto colon=rest.rfind(':');const auto host=rest.substr(0,colon);
  if(!SafeHost(host))return false;
  uint64_t port=tls?443:80;
  if(colon!=std::string_view::npos){
    const auto parsed=ParseUnsigned(rest.substr(colon+1));
    if(!parsed||!*parsed||*parsed>65535)return false;
    port=*parsed;
  }
  *out={std::string(host),uint16_t(port),tls};
  return true;
}

namespace {

// One request over plain HTTP; *location: where a redirect sends it.
Response RequestPlain(const Endpoint& endpoint, const std::string& method, const std::string& path,
                      const std::string& body, const std::string& token, const std::string& content_type,
                      int timeout_ms, std::string* location) {
  EnsureSockets();
  Response response;
  addrinfo hints{};
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_STREAM;
  addrinfo* found = nullptr;
  if (getaddrinfo(endpoint.host.c_str(), std::to_string(endpoint.port).c_str(), &hints, &found) != 0 || !found) {
    response.error = "Can't find the RexLiveless server.";
    return response;
  }
  socket_t s = socket(found->ai_family, found->ai_socktype, found->ai_protocol);
  if (s == kBadSocket) {
    freeaddrinfo(found);
    response.error = "Can't open a network connection.";
    return response;
  }
  SetTimeouts(s, timeout_ms);
  const bool connected = connect(s, found->ai_addr, int(found->ai_addrlen)) == 0;
  freeaddrinfo(found);
  if (!connected) {
    CloseSocket(s);
    response.error = "Can't connect to the RexLiveless server.";
    return response;
  }

  std::string request = method + " " + path + " HTTP/1.1\r\nHost: " + endpoint.host + "\r\n" +
                        "Connection: close\r\nUser-Agent: RexglueGuide/1.0\r\n";
  if (!token.empty()) request += "Authorization: Bearer " + token + "\r\n";
  if (!body.empty() || method == "POST" || method == "PUT") {
    request += "Content-Type: " + content_type + "\r\nContent-Length: " + std::to_string(body.size()) + "\r\n";
  }
  request += "\r\n";
  request += body;
  size_t sent = 0;
  while (sent < request.size()) {
    const int n = send(s, request.data() + sent, int(request.size() - sent), kSendFlags);
    if (n <= 0) {
      CloseSocket(s);
      response.error = "The connection to the RexLiveless server dropped.";
      return response;
    }
    sent += size_t(n);
  }

  std::string raw;char buffer[16384];bool eof=false,header_checked=false;
  const auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(timeout_ms);
  for(;;){
    const int n=recv(s,buffer,int(sizeof(buffer)),0);
    if(n==0){eof=true;break;}
    if(n<0)break;
    if(size_t(n)>kMaxWireBytes-raw.size()){
      CloseSocket(s);return Response{.error=kTooLarge};
    }
    raw.append(buffer,size_t(n));
    if(!header_checked){
      const auto end=raw.find("\r\n\r\n");
      if((end==std::string::npos&&raw.size()>kMaxHeaderBytes)||(end!=std::string::npos&&end>kMaxHeaderBytes)){
        CloseSocket(s);return Response{.error=kInvalidResponse};
      }
      if(end!=std::string::npos){
        header_checked=true;
        const auto probe=ParsePlainResponse(raw,method,false,nullptr);
        if(probe.error==kTooLarge){CloseSocket(s);return probe;}
      }
    }
    if(std::chrono::steady_clock::now()>=deadline)break;
  }
  CloseSocket(s);
  return ParsePlainResponse(raw,method,eof,location);
}

}  // namespace

// Follows redirects (a game gamerpic's goes to the archive's CDN): HTTPS does
// itself, plain HTTP here. The sign-in token only goes to the host it's for.
Response Request(const Endpoint& endpoint, const std::string& method, const std::string& path,
                 const std::string& body, const std::string& token, const std::string& content_type,
                 int timeout_ms) {
  timeout_ms=std::clamp(timeout_ms,100,60000);
  if(!SafeRequest(endpoint,method,path,body,token,content_type))
    return Response{.error="Invalid RexLiveless request."};
#if !defined(__ANDROID__)
  if(endpoint.tls&&media::IsGamerpic(method,path,body)){
    media::Target current{endpoint.host,endpoint.port,path};std::string auth=token;
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(timeout_ms);
    for(int hop=0;hop<=3;++hop){
      const auto remaining=std::chrono::duration_cast<std::chrono::milliseconds>(deadline-std::chrono::steady_clock::now()).count();
      if(remaining<1)return Response{.error="RexLiveless media request timed out."};
      Endpoint at{current.host,current.port,true};
      if(!SafeRequest(at,method,current.path,body,auth,content_type))return Response{.error="Invalid RexLiveless media redirect."};
      std::string location;
      auto result=RequestTls(at,method,current.path,body,auth,content_type,int(remaining),&location);
      if(!media::IsRedirect(result.status)||hop==3)return result;
      auto next=media::Next(current,location);if(!next)return result;
      if(!media::Same(current,*next))auth.clear();
      current=std::move(*next);
    }
  }
#endif
  if (endpoint.tls) return RequestTls(endpoint, method, path, body, token, content_type, timeout_ms);
  Endpoint at = endpoint;
  std::string m = method, p = path, b = body, t = token;
  for (int hop = 0;; ++hop) {
    if(!SafeRequest(at,m,p,b,t,content_type))return Response{.error="Invalid RexLiveless redirect."};
    std::string location;
    Response r = at.tls ? RequestTls(at, m, p, b, t, content_type, timeout_ms)
                        : RequestPlain(at, m, p, b, t, content_type, timeout_ms, &location);
    const bool redirect = r.status == 301 || r.status == 302 || r.status == 303 || r.status == 307 || r.status == 308;
    if (!redirect || location.empty() || hop == 3) return r;
    // Do not forward credentials or a request body in any automatic redirect.
    if(!t.empty()||!b.empty()||(m!="GET"&&m!="HEAD"))return r;
    if (location[0] == '/') {
      p = location;
    } else {
      Endpoint next;
      if (!ParseUrl(location, &next)) return r;
      const size_t slash = location.find('/', location.find("://") + 3);
      p = slash == std::string::npos ? "/" : location.substr(slash);
      if (next.host != at.host || next.port != at.port) t.clear();
      at = next;
    }
    if (r.status == 303 || ((r.status == 301 || r.status == 302) && m == "POST")) {
      m = "GET";
      b.clear();
    }
  }
}

Worker::Worker() : thread_([this] { Run(); }) {}

Worker::~Worker() {
  {
    std::lock_guard lock(mutex_);
    stop_ = true;
  }
  cv_.notify_all();
  thread_.join();
}

void Worker::Post(Endpoint endpoint, std::string method, std::string path, std::string body,
                  std::string token, Done done, std::string content_type) {
  {
    std::lock_guard lock(mutex_);
    if(stop_)return;
    // Do not let a suspended renderer or slow server retain unlimited uploads
    // or requests. Rejections complete asynchronously through the usual pump.
    if(in_flight_>=kMaxPendingJobs||body.size()>kMaxQueuedBodies-queued_body_bytes_){
      if(done)done_.emplace_back(std::move(done),Response{.error=kQueueFull});
      return;
    }
    const size_t bytes=body.size();
    jobs_.push_back({std::move(endpoint), std::move(method), std::move(path), std::move(body), std::move(token),
                     std::move(content_type), std::move(done)});
    queued_body_bytes_+=bytes;++in_flight_;
  }
  cv_.notify_one();
}

void Worker::Pump() {
  std::deque<std::pair<Done, Response>> done;
  {
    std::lock_guard lock(mutex_);
    done.swap(done_);
    completed_body_bytes_=0;
  }
  for (auto& [callback, response] : done) {
    if (callback) callback(response);
  }
}

size_t Worker::pending() const {
  std::lock_guard lock(mutex_);
  return in_flight_;
}

void Worker::Run() {
  for (;;) {
    Job job;
    {
      std::unique_lock lock(mutex_);
      cv_.wait(lock, [this] { return stop_ || !jobs_.empty(); });
      if (stop_) return;
      queued_body_bytes_-=jobs_.front().body.size();
      job = std::move(jobs_.front());
      jobs_.pop_front();
    }
    Response response = Request(job.endpoint, job.method, job.path, job.body, job.token, job.content_type);
    std::lock_guard lock(mutex_);
    if(job.done){
      // While Android or a desktop UI is backgrounded, keep completed download
      // bodies below one transport response budget per worker. Preserve every
      // accepted callback; overflow gets a retryable error, not stale data.
      if(response.body.size()>kMaxCompletedBodies-completed_body_bytes_){
        std::string{}.swap(response.body);response.status=0;response.error=kResponseBudget;
      }
      completed_body_bytes_+=response.body.size();
      done_.emplace_back(std::move(job.done),std::move(response));
    }
    // A fire-and-forget operation does not need to retain a response.
    --in_flight_;
  }
}

}  // namespace rexglue_guide::http
