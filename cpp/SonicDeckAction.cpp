#include "SonicDeckAction.h"

#include "StreamDockCPPSDK/StreamDockSDK/HSDLogger.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <gdiplus.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <dpapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <objbase.h>
#include <atomic>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <vector>

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "gdiplus.lib")

namespace {
constexpr char redirectUri[] = "http://127.0.0.1:43821/callback";
constexpr char spotifyClientId[] = "6522f30ace80424c826eb949b9a6cdbe";
constexpr wchar_t tokenPath[] = L"\\SonicDeck\\spotify-token.bin";
const std::string scopes = "user-modify-playback-state user-read-playback-state";
std::mutex tokenFileMutex;
std::atomic<bool> spotifySignInInProgress{false};
std::atomic<unsigned long long> authGeneration{0};
std::mutex sharedAuthStatusMutex;
std::string sharedAuthStatusMessage="Spotify is disconnected.";
std::mutex accessTokenMutex;
std::string cachedClientId;
std::string cachedAccessToken;
std::chrono::steady_clock::time_point cachedAccessTokenExpiry{};

void SetSharedAuthStatus(const std::string& message) {
    std::lock_guard lock(sharedAuthStatusMutex);
    sharedAuthStatusMessage=message;
}
std::string GetSharedAuthStatus() {
    std::lock_guard lock(sharedAuthStatusMutex);
    return sharedAuthStatusMessage;
}

std::wstring Wide(const std::string& value) {
    if (value.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, value.data(), (int)value.size(), nullptr, 0);
    std::wstring out(n, L'\0'); MultiByteToWideChar(CP_UTF8, 0, value.data(), (int)value.size(), out.data(), n); return out;
}
std::string TrackTextImage(const std::string& title,const std::string& artist) {
    using namespace Gdiplus;
    static std::once_flag startupOnce;
    static ULONG_PTR gdiplusToken=0;
    static Status startupStatus=GenericError;
    std::call_once(startupOnce,[&]() {
        GdiplusStartupInput input;
        startupStatus=GdiplusStartup(&gdiplusToken,&input,nullptr);
    });
    if(startupStatus!=Ok) throw std::runtime_error("Could not initialize track text rendering.");

    Bitmap bitmap(144,144,PixelFormat32bppARGB);
    Graphics graphics(&bitmap);
    graphics.SetSmoothingMode(SmoothingModeAntiAlias);
    graphics.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    graphics.Clear(Color(255,20,24,31));
    FontFamily family(L"Segoe UI");
    SolidBrush brush(Color(255,244,246,250));
    auto drawLine=[&](const std::string& text,int top,int height,int initialSize,INT style) {
        if(text.empty()) return;
        const auto wideText=Wide(text);
        RectF target(8.0f,static_cast<REAL>(top),128.0f,static_cast<REAL>(height));
        StringFormat format;
        format.SetFormatFlags(StringFormatFlagsNoWrap);
        format.SetTrimming(StringTrimmingEllipsisCharacter);
        format.SetAlignment(StringAlignmentCenter);
        format.SetLineAlignment(StringAlignmentCenter);
        int chosenSize=9;
        for(int size=initialSize;size>=9;--size) {
            Font candidate(&family,static_cast<REAL>(size),style,UnitPixel);
            RectF measured{};
            graphics.MeasureString(wideText.c_str(),static_cast<INT>(wideText.size()),&candidate,RectF(0,0,1024,static_cast<REAL>(height)),&format,&measured);
            if(measured.Width<=target.Width) { chosenSize=size; break; }
        }
        Font chosen(&family,static_cast<REAL>(chosenSize),style,UnitPixel);
        graphics.DrawString(wideText.c_str(),static_cast<INT>(wideText.size()),&chosen,target,&format,&brush);
    };
    drawLine(title,24,42,23,FontStyleBold);
    drawLine(artist,76,38,17,FontStyleRegular);

    IStream* stream=nullptr;
    if(FAILED(CreateStreamOnHGlobal(nullptr,TRUE,&stream))) throw std::runtime_error("Could not encode track text image.");
    const CLSID pngEncoder{0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
    if(bitmap.Save(stream,&pngEncoder,nullptr)!=Ok) { stream->Release(); throw std::runtime_error("Could not encode track text image."); }
    STATSTG size{};
    if(FAILED(stream->Stat(&size,STATFLAG_NONAME))||size.cbSize.HighPart!=0) { stream->Release(); throw std::runtime_error("Could not read track text image."); }
    LARGE_INTEGER start{};
    if(FAILED(stream->Seek(start,STREAM_SEEK_SET,nullptr))) { stream->Release(); throw std::runtime_error("Could not read track text image."); }
    std::vector<unsigned char> png(static_cast<size_t>(size.cbSize.LowPart));
    ULONG bytesRead=0;
    const HRESULT readResult=stream->Read(png.data(),static_cast<ULONG>(png.size()),&bytesRead);
    stream->Release();
    if(FAILED(readResult)||bytesRead!=png.size()) throw std::runtime_error("Could not read track text image.");
    DWORD encodedSize=0;
    if(!CryptBinaryToStringA(png.data(),static_cast<DWORD>(png.size()),CRYPT_STRING_BASE64|CRYPT_STRING_NOCRLF,nullptr,&encodedSize)) throw std::runtime_error("Could not encode track text image.");
    std::string encoded(encodedSize,'\0');
    if(!CryptBinaryToStringA(png.data(),static_cast<DWORD>(png.size()),CRYPT_STRING_BASE64|CRYPT_STRING_NOCRLF,encoded.data(),&encodedSize)) throw std::runtime_error("Could not encode track text image.");
    while(!encoded.empty()&&encoded.back()=='\0') encoded.pop_back();
    return "data:image/png;base64,"+encoded;
}
std::string Random(size_t size) {
    std::string out(size, '\0');
    if (BCryptGenRandom(nullptr, (PUCHAR)out.data(), (ULONG)size, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) throw std::runtime_error("Secure random generation failed");
    const char chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~";
    for (char& c : out) c = chars[(unsigned char)c % (sizeof(chars)-1)];
    return out;
}
std::string Base64Url(const unsigned char* bytes, size_t length) {
    DWORD needed=0; CryptBinaryToStringA(bytes,(DWORD)length,CRYPT_STRING_BASE64|CRYPT_STRING_NOCRLF,nullptr,&needed);
    std::string out(needed,'\0'); CryptBinaryToStringA(bytes,(DWORD)length,CRYPT_STRING_BASE64|CRYPT_STRING_NOCRLF,out.data(),&needed); out.resize(needed);
    while(!out.empty() && out.back()=='\0') out.pop_back();
    out.erase(std::remove(out.begin(),out.end(),'='),out.end()); std::replace(out.begin(),out.end(),'+','-'); std::replace(out.begin(),out.end(),'/','_'); return out;
}
std::string Challenge(const std::string& verifier) {
    BCRYPT_ALG_HANDLE alg=nullptr; BCRYPT_HASH_HANDLE hash=nullptr; DWORD objSize=0, cb=0; std::vector<unsigned char> obj, digest(32);
    if(BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0) || BCryptGetProperty(alg,BCRYPT_OBJECT_LENGTH,(PUCHAR)&objSize,sizeof(objSize),&cb,0)) throw std::runtime_error("SHA-256 unavailable");
    obj.resize(objSize);
    if(BCryptCreateHash(alg,&hash,obj.data(),objSize,nullptr,0,0) || BCryptHashData(hash,(PUCHAR)verifier.data(),(ULONG)verifier.size(),0) || BCryptFinishHash(hash,digest.data(),(ULONG)digest.size(),0)) throw std::runtime_error("PKCE challenge generation failed");
    BCryptDestroyHash(hash); BCryptCloseAlgorithmProvider(alg,0); return Base64Url(digest.data(),digest.size());
}
std::string UrlEncode(const std::string& s) { std::ostringstream o; o<<std::uppercase<<std::hex; for(unsigned char c:s){ if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.'||c=='~') o<<c; else o<<'%'<<std::setw(2)<<std::setfill('0')<<(int)c; } return o.str(); }
int HexDigit(char c) {
    if(c>='0'&&c<='9') return c-'0';
    if(c>='a'&&c<='f') return c-'a'+10;
    if(c>='A'&&c<='F') return c-'A'+10;
    return -1;
}
std::string UrlDecode(const std::string& value) {
    std::string decoded;
    for(size_t i=0;i<value.size();++i) {
        if(value[i]=='%'&&i+2<value.size()) {
            const int hi=HexDigit(value[i+1]),lo=HexDigit(value[i+2]);
            if(hi>=0&&lo>=0) { decoded.push_back(static_cast<char>((hi<<4)|lo)); i+=2; continue; }
        }
        decoded.push_back(value[i]=='+'?' ':value[i]);
    }
    return decoded;
}
std::string QueryValue(const std::string& url,const std::string& key) { auto p=url.find('?'); if(p==std::string::npos)return{}; std::istringstream ss(url.substr(p+1)); std::string pair; while(std::getline(ss,pair,'&')) { auto e=pair.find('='); if(e!=std::string::npos&&pair.substr(0,e)==key)return UrlDecode(pair.substr(e+1)); } return{}; }
std::string HtmlEscape(const std::string& value) { std::string out; for(char c:value) { switch(c) { case '&':out+="&amp;";break;case '<':out+="&lt;";break;case '>':out+="&gt;";break;case '"':out+="&quot;";break;case '\'':out+="&#39;";break;default:out+=c; } } return out; }
void ReplyToBrowser(SOCKET peer,const std::string& message) {
    std::string body="<!doctype html><meta charset=\"utf-8\"><title>Sonic Deck</title><p>"+HtmlEscape(message)+"</p><p>You can close this tab and return to Stream Dock.</p>";
    std::string response="HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nConnection: close\r\nContent-Length: "+std::to_string(body.size())+"\r\n\r\n"+body;
    size_t sent=0; while(sent<response.size()) { int n=send(peer,response.data()+sent,(int)(response.size()-sent),0); if(n<=0)break; sent+=(size_t)n; }
}
std::wstring TokenFile() { wchar_t* app=nullptr; if(SHGetKnownFolderPath(FOLDERID_RoamingAppData,0,nullptr,&app)!=S_OK) return {}; std::wstring path=std::wstring(app)+tokenPath; CoTaskMemFree(app); CreateDirectoryW((std::wstring(path).substr(0,path.find_last_of(L'\\'))).c_str(),nullptr); return path; }
void SaveTokenUnlocked(const std::string& value) { DATA_BLOB in{(DWORD)value.size(),(BYTE*)value.data()}, out{}; if(!CryptProtectData(&in,L"SonicDeck Spotify refresh token",nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&out)) throw std::runtime_error("Could not protect Spotify token"); std::ofstream f(TokenFile(),std::ios::binary|std::ios::trunc); if(!f){LocalFree(out.pbData);throw std::runtime_error("Could not save Spotify sign-in token.");} f.write((char*)out.pbData,out.cbData); bool saved=f.good(); LocalFree(out.pbData); if(!saved)throw std::runtime_error("Could not save Spotify sign-in token."); }
std::string LoadTokenUnlocked() { std::ifstream f(TokenFile(),std::ios::binary); if(!f)return{}; std::vector<char>b((std::istreambuf_iterator<char>(f)),{}); DATA_BLOB in{(DWORD)b.size(),(BYTE*)b.data()},out{}; if(!CryptUnprotectData(&in,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&out))return{}; std::string s((char*)out.pbData,out.cbData); LocalFree(out.pbData); return s; }
void SaveToken(const std::string& value) {
    std::lock_guard accessLock(accessTokenMutex);
    { std::lock_guard tokenLock(tokenFileMutex); SaveTokenUnlocked(value); }
    cachedClientId.clear();cachedAccessToken.clear();cachedAccessTokenExpiry={};
}
std::string LoadToken() { std::lock_guard lock(tokenFileMutex); return LoadTokenUnlocked(); }
void DeleteToken() {
    std::lock_guard accessLock(accessTokenMutex);
    cachedClientId.clear();
    cachedAccessToken.clear();
    cachedAccessTokenExpiry={};
    {
        std::lock_guard tokenLock(tokenFileMutex);
        const auto path=TokenFile();
        if(path.empty()) throw std::runtime_error("Could not locate Spotify token storage.");
        if(!DeleteFileW(path.c_str())&&GetLastError()!=ERROR_FILE_NOT_FOUND)
            throw std::runtime_error("Could not remove Spotify sign-in token.");
    }
}

struct HttpResponse { DWORD status=0; std::string body; };
struct PlaybackCache {
    std::mutex mutex;
    std::string clientId;
    HttpResponse response;
    std::chrono::steady_clock::time_point updated{};
    bool valid=false;
};
PlaybackCache& SharedPlaybackCache() { static PlaybackCache cache; return cache; }
HttpResponse Request(const wchar_t* host,const wchar_t* path,const wchar_t* method,const std::string& token,const std::string& body,const wchar_t* extraHeaders=nullptr,DWORD timeoutMs=15000) {
    HINTERNET session=WinHttpOpen(L"SonicDeck/0.2",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0);
    if(!session) throw std::runtime_error("Could not initialize HTTPS");
    WinHttpSetTimeouts(session,(int)timeoutMs,(int)timeoutMs,(int)timeoutMs,(int)timeoutMs);
    HINTERNET connect=WinHttpConnect(session,host,INTERNET_DEFAULT_HTTPS_PORT,0);
    HINTERNET req=connect?WinHttpOpenRequest(connect,method,path,nullptr,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE):nullptr;
    if(!req){if(connect)WinHttpCloseHandle(connect);WinHttpCloseHandle(session);throw std::runtime_error("Could not create HTTPS request");}
    std::wstring headers=L"Accept: application/json\r\n"; if(!token.empty())headers+=L"Authorization: Bearer "+Wide(token)+L"\r\n"; if(extraHeaders)headers+=extraHeaders;
    BOOL ok=WinHttpSendRequest(req,headers.c_str(),(DWORD)headers.size(),body.empty()?WINHTTP_NO_REQUEST_DATA:(LPVOID)body.data(),(DWORD)body.size(),(DWORD)body.size(),0)&&WinHttpReceiveResponse(req,nullptr);
    HttpResponse result; if(ok){DWORD size=sizeof(result.status);WinHttpQueryHeaders(req,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,WINHTTP_HEADER_NAME_BY_INDEX,&result.status,&size,WINHTTP_NO_HEADER_INDEX); DWORD avail=0;while(WinHttpQueryDataAvailable(req,&avail)&&avail){std::string chunk(avail,'\0');DWORD read=0;if(!WinHttpReadData(req,chunk.data(),avail,&read))break;chunk.resize(read);result.body+=chunk;}}
    WinHttpCloseHandle(req);WinHttpCloseHandle(connect);WinHttpCloseHandle(session); if(!ok)throw std::runtime_error("Spotify HTTPS request failed"); return result;
}
std::string Exchange(const std::string& client,const std::string& code,const std::string& verifier) {
    std::string body="client_id="+UrlEncode(client)+"&grant_type=authorization_code&code="+UrlEncode(code)+"&redirect_uri="+UrlEncode(redirectUri)+"&code_verifier="+UrlEncode(verifier);
    auto response=Request(L"accounts.spotify.com",L"/api/token",L"POST",{},body,L"Content-Type: application/x-www-form-urlencoded\r\n");
    if(response.status!=200)throw std::runtime_error("Spotify token exchange was rejected (HTTP "+std::to_string(response.status)+")");
    auto json=nlohmann::json::parse(response.body); return json.value("refresh_token",std::string{});
}
std::string AccessToken(const std::string& client,DWORD timeoutMs=15000) {
    std::lock_guard accessLock(accessTokenMutex);
    const auto now=std::chrono::steady_clock::now();
    if(cachedClientId==client&&!cachedAccessToken.empty()&&now+std::chrono::seconds(60)<cachedAccessTokenExpiry)return cachedAccessToken;
    std::string refresh=LoadToken(); if(refresh.empty())throw std::runtime_error("Connect Spotify in the key inspector first");
    std::string body="client_id="+UrlEncode(client)+"&grant_type=refresh_token&refresh_token="+UrlEncode(refresh);
    auto response=Request(L"accounts.spotify.com",L"/api/token",L"POST",{},body,L"Content-Type: application/x-www-form-urlencoded\r\n",timeoutMs);
    if(response.status!=200)throw std::runtime_error("Spotify sign-in expired. Connect again in the key inspector.");
    auto json=nlohmann::json::parse(response.body);
    if(json.contains("refresh_token")){std::lock_guard tokenLock(tokenFileMutex);SaveTokenUnlocked(json["refresh_token"].get<std::string>());}
    cachedClientId=client;cachedAccessToken=json.at("access_token").get<std::string>();cachedAccessTokenExpiry=now+std::chrono::seconds(json.value("expires_in",3600));return cachedAccessToken;
}
HttpResponse CurrentPlayback(const std::string& client) {
    auto& cache=SharedPlaybackCache();
    std::lock_guard lock(cache.mutex);
    if(cache.valid&&cache.clientId==client&&std::chrono::steady_clock::now()-cache.updated<std::chrono::milliseconds(1900)) return cache.response;
    const auto token=AccessToken(client,3000);
    auto response=Request(L"api.spotify.com",L"/v1/me/player",L"GET",token,{},nullptr,3000);
    cache.clientId=client;
    cache.response=response;
    cache.updated=std::chrono::steady_clock::now();
    cache.valid=true;
    return response;
}
void InvalidatePlaybackCache() {
    auto& cache=SharedPlaybackCache();
    std::lock_guard lock(cache.mutex);
    cache.valid=false;
}
}

SonicDeckAction::SonicDeckAction(HSDConnectionManager* connection, const std::string& action, const std::string& context, bool showTrack)
    : HSDAction(connection, action, context), trackDisplay(showTrack) {}

SonicDeckAction::~SonicDeckAction() { StopPolling(); }

std::string SonicDeckAction::GetClientId() {
    return spotifyClientId;
}

void SonicDeckAction::WillAppear(const nlohmann::json&) {
    displayedState=-1;
    StartPolling();
}

void SonicDeckAction::DidReceiveSettings(const nlohmann::json&) {}
void SonicDeckAction::SendToPlugin(const nlohmann::json& payload) {
    const auto event=payload.value("event",std::string{});
    if(event=="status") {
        const bool connecting=spotifySignInInProgress.load();
        const bool connected=!LoadToken().empty();
        const std::string status=connecting?"Spotify sign-in is in progress…":connected?"Spotify is connected.":GetAuthStatus();
        SendToPropertyInspector({{"status",status},{"connected",connected},{"connecting",connecting}});
        return;
    }
    if(event=="disconnect") {
        ++authGeneration;
        try {
            DeleteToken();
            InvalidatePlaybackCache();
            SetAuthStatus("Spotify disconnected.");
            SendToPropertyInspector({{"status",GetAuthStatus()},{"connected",false},{"connecting",spotifySignInInProgress.load()}});
        } catch(const std::exception&) {
            InvalidatePlaybackCache();
            SetAuthStatus("Could not disconnect Spotify. Please try again.");
            SendToPropertyInspector({{"status",GetAuthStatus()},{"connected",!LoadToken().empty()},{"connecting",spotifySignInInProgress.load()}});
        }
        return;
    }
    if(event=="connect") ConnectSpotify();
}
void SonicDeckAction::SetAuthStatus(const std::string& message) {
    SetSharedAuthStatus(message);
}
std::string SonicDeckAction::GetAuthStatus() {
    return GetSharedAuthStatus();
}
void SonicDeckAction::StopPolling() {
    stopPolling=true;
    if(pollThread.joinable())pollThread.join();
}
void SonicDeckAction::StartPolling() {
    StopPolling();
    stopPolling=false;
    if(trackDisplay) SetTrackTextDisplay("Connect Spotify",{});
    else {
    SetState(0);
    displayedState=0;
    SetTitle("Play / Pause");
    }
    pollThread=std::thread([this]() {
        while(!stopPolling) {
            if(!busy.load()) {
                std::unique_lock requestLock(playbackMutex,std::try_to_lock);
                const auto client=GetClientId();
                if(requestLock.owns_lock()&&!LoadToken().empty()&&!busy.load()) {
                    try {
                        auto state=CurrentPlayback(client);
                        if(!stopPolling&&!busy.load()) {
                            if(state.status==204) {
                                if(trackDisplay) SetTrackTextDisplay("No track playing",{});
                                else SetNoPlaybackDisplay();
                            } else if(state.status==200) {
                                const auto playback=nlohmann::json::parse(state.body);
                                const bool playing=playback.value("is_playing",false);
                                const bool hasContext=!playback.value("item",nlohmann::json()).is_null()||!playback.value("context",nlohmann::json()).is_null();
                                if(trackDisplay) SetTrackDisplay(playback);
                                else if(!playing&&!hasContext)SetNoPlaybackDisplay();
                                else SetPlaybackDisplay(playing,false);
                            }
                            else if(trackDisplay) {
                                SetTrackTextDisplay(state.status==401?"Sign in again":state.status==403?"Check Spotify access":"Spotify unavailable",{});
                            }
                        }
                    } catch(const std::exception&) {
                        if(trackDisplay&&!stopPolling&&!busy.load()) SetTrackTextDisplay("Spotify unavailable",{});
                    }
                } else if(requestLock.owns_lock()&&LoadToken().empty()&&!busy.load()) {
                    if(trackDisplay) SetTrackTextDisplay("Connect Spotify",{});
                    else SetTitle("Connect Spotify");
                }
            }
            for(int i=0;i<20&&!stopPolling;++i)std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    });
}
void SonicDeckAction::WillDisAppear(const nlohmann::json&) { StopPolling(); }
void SonicDeckAction::ConnectSpotify() {
    auto client=GetClientId();
    if(spotifySignInInProgress.exchange(true)) return;
    const auto generation=authGeneration.load();
    SetAuthStatus("Opening Spotify sign-in in your browser…");
    std::thread([client,generation]() {
        auto report=[](const std::string& message) { SetSharedAuthStatus(message); };
        try {
            WSADATA data{}; if(WSAStartup(MAKEWORD(2,2),&data)!=0)throw std::runtime_error("Could not start local sign-in callback.");
            SOCKET server=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP); if(server==INVALID_SOCKET)throw std::runtime_error("Could not open local sign-in callback.");
            BOOL reuse=TRUE; setsockopt(server,SOL_SOCKET,SO_REUSEADDR,(const char*)&reuse,sizeof(reuse));
            sockaddr_in addr{};addr.sin_family=AF_INET;addr.sin_port=htons(43821);inet_pton(AF_INET,"127.0.0.1",&addr.sin_addr);
            if(bind(server,(sockaddr*)&addr,sizeof(addr))==SOCKET_ERROR||listen(server,1)==SOCKET_ERROR){closesocket(server);WSACleanup();throw std::runtime_error("Port 43821 is busy; close the other app and try again.");}
            auto verifier=Random(64),state=Random(32),challenge=Challenge(verifier);
            std::string url="https://accounts.spotify.com/authorize?client_id="+UrlEncode(client)+"&response_type=code&redirect_uri="+UrlEncode(redirectUri)+"&scope="+UrlEncode(scopes)+"&state="+state+"&code_challenge_method=S256&code_challenge="+challenge;
            ShellExecuteW(nullptr,L"open",Wide(url).c_str(),nullptr,nullptr,SW_SHOWNORMAL);
            const auto deadline=std::chrono::steady_clock::now()+std::chrono::minutes(3);
            SOCKET peer=INVALID_SOCKET;
            std::string code,returnedState,error;
            while(true) {
                if(authGeneration.load()!=generation) { closesocket(server); WSACleanup(); throw std::runtime_error("Spotify sign-in was cancelled."); }
                const auto remaining=std::chrono::duration_cast<std::chrono::milliseconds>(deadline-std::chrono::steady_clock::now());
                if(remaining.count()<=0){closesocket(server);WSACleanup();throw std::runtime_error("Spotify sign-in timed out.");}
                fd_set readfds;FD_ZERO(&readfds);FD_SET(server,&readfds);
                const auto wait=std::min<long long>(remaining.count(),250);
                timeval timeout{static_cast<long>(wait/1000),static_cast<long>((wait%1000)*1000)};
                const int ready=select(0,&readfds,nullptr,nullptr,&timeout);
                if(ready==0) continue;
                if(ready<0){closesocket(server);WSACleanup();throw std::runtime_error("Spotify sign-in callback failed.");}
                peer=accept(server,nullptr,nullptr);
                if(peer==INVALID_SOCKET){closesocket(server);WSACleanup();throw std::runtime_error("Spotify sign-in callback failed.");}
                char buffer[8192]{};
                const int got=recv(peer,buffer,sizeof(buffer)-1,0);
                if(got<=0){closesocket(peer);peer=INVALID_SOCKET;continue;}
                const std::string request(buffer,got);
                const auto firstSpace=request.find(' ');
                const auto secondSpace=request.find(' ',firstSpace==std::string::npos?firstSpace:firstSpace+1);
                if(firstSpace==std::string::npos||secondSpace==std::string::npos) {
                    ReplyToBrowser(peer,"Invalid Spotify sign-in callback. You can close this tab.");
                    closesocket(peer);peer=INVALID_SOCKET;continue;
                }
                const auto target=request.substr(firstSpace+1,secondSpace-firstSpace-1);
                code=QueryValue(target,"code");
                returnedState=QueryValue(target,"state");
                error=QueryValue(target,"error");
                if(returnedState!=state) {
                    ReplyToBrowser(peer,"This callback does not match the current sign-in. Please finish the newest Spotify sign-in tab.");
                    closesocket(peer);peer=INVALID_SOCKET;continue;
                }
                break;
            }
            closesocket(server);
            try {
                if(returnedState!=state)throw std::runtime_error("Spotify sign-in state check failed.");
                if(!error.empty())throw std::runtime_error("Spotify sign-in was cancelled.");
                if(code.empty())throw std::runtime_error("Spotify did not return an authorization code.");
                auto refresh=Exchange(client,code,verifier);
                if(refresh.empty())throw std::runtime_error("Spotify did not return a refresh token.");
                if(authGeneration.load()!=generation) throw std::runtime_error("Spotify sign-in was cancelled.");
                SaveToken(refresh);
                InvalidatePlaybackCache();
                ReplyToBrowser(peer,"Spotify connected successfully.");
                report("Spotify connected successfully.");
            } catch(const std::exception&) {
                const bool canceled=authGeneration.load()!=generation;
                ReplyToBrowser(peer,canceled?"Spotify sign-in canceled.":"Spotify sign-in failed. Return to Stream Dock and try again.");
                report(canceled?"Spotify sign-in canceled.":"Spotify sign-in failed. Return to Stream Dock and try again.");
            }
            closesocket(peer);WSACleanup();
        } catch(const std::exception&) {
            report(authGeneration.load()!=generation?"Spotify sign-in canceled.":"Spotify sign-in failed. Return to Stream Dock and try again.");
        }
        spotifySignInInProgress=false;
    }).detach();
    SendToPropertyInspector({{"status","Opening Spotify sign-in in your browser…"},{"connected",!LoadToken().empty()},{"connecting",true}});
}
void SonicDeckAction::KeyUp(const nlohmann::json&) {
    if(spotifySignInInProgress.load()) return;
    if(LoadToken().empty()) { SetTitle("Connect Spotify"); ShowAlert(); return; }
    if(trackDisplay) return;
    TogglePlayback();
}
void SonicDeckAction::SetPlaybackDisplay(bool playing, bool updateTitle) {
    // State 0 shows the play glyph (paused); state 1 shows pause bars (playing).
    const int nextState=playing?1:0;
    const int previousState=displayedState.exchange(nextState);
    if(previousState!=nextState)SetState(nextState);
    if(updateTitle||previousState!=nextState)SetTitle(playing?"Playing":"Paused");
}
void SonicDeckAction::SetNoPlaybackDisplay() {
    const int previousState=displayedState.exchange(0);
    if(previousState!=0)SetState(0);
    SetTitle("Start in Spotify");
}
void SonicDeckAction::SetTrackDisplay(const nlohmann::json& playback) {
    const auto item=playback.value("item",nlohmann::json());
    if(item.is_null() || !item.is_object()) { SetTrackTextDisplay("No track playing",{}); return; }
    const auto title=item.value("name",std::string{});
    std::string artists;
    const auto artistList=item.value("artists",nlohmann::json::array());
    if(artistList.is_array()) for(const auto& artist:artistList) {
        if(!artist.is_object()) continue;
        const auto name=artist.value("name",std::string{});
        if(name.empty()) continue;
        if(!artists.empty()) artists += ", ";
        artists += name;
    }
    if(title.empty()) { SetTrackTextDisplay("No track playing",{}); return; }
    SetTrackTextDisplay(title,artists);
}
void SonicDeckAction::SetTrackTextDisplay(const std::string& title,const std::string& artist) {
    if(displayedTrackTitle==title&&displayedTrackArtist==artist) return;
    displayedTrackTitle=title;
    displayedTrackArtist=artist;
    try {
        SetImage(TrackTextImage(title,artist));
        SetTitle("");
    } catch(const std::exception&) {
        SetTitle(title+(artist.empty()?std::string{}:"\n"+artist));
        HSDLogger::LogMessage("Could not render Spotify track information.");
    }
}
void SonicDeckAction::TogglePlayback() {
    if(trackDisplay) return;
    const auto client=GetClientId();
    if (client.empty()) { SetTitle("Set Client ID"); ShowAlert(); return; }
    if (busy.exchange(true)) return;
    std::lock_guard requestLock(playbackMutex);
    SetTitle("Working…");

    bool targetPlaying = false;
    std::string accessToken;
    auto resumeWithoutSnapshot = [this, &accessToken]() {
        // If Spotify has a remembered playback context, this resumes it even
        // when GET /me/player currently has no snapshot. With no device/context
        // Spotify can return 404; that is an idle state, not a button failure.
        auto result=Request(L"api.spotify.com",L"/v1/me/player/play",L"PUT",accessToken,{});
        InvalidatePlaybackCache();
        if(result.status==204)SetPlaybackDisplay(true);
        else if(result.status==404)SetNoPlaybackDisplay();
        else throw std::runtime_error("Spotify could not start playback (HTTP "+std::to_string(result.status)+")");
    };
    try {
        accessToken = AccessToken(client);
        auto state = Request(L"api.spotify.com", L"/v1/me/player", L"GET", accessToken, {});
        if (state.status == 204) {
            resumeWithoutSnapshot();
            busy = false;
            return;
        }
        if (state.status != 200) {
            throw std::runtime_error("Could not read Spotify playback (HTTP " + std::to_string(state.status) + ")");
        }

        const auto playback=nlohmann::json::parse(state.body);
        const bool currentlyPlaying=playback.value("is_playing",false);
        const bool hasContext=!playback.value("item",nlohmann::json()).is_null()||!playback.value("context",nlohmann::json()).is_null();
        if(!currentlyPlaying&&!hasContext) {
            resumeWithoutSnapshot();
            busy=false;
            return;
        }
        targetPlaying = !currentlyPlaying;

        try {
            auto result = Request(L"api.spotify.com",
                targetPlaying ? L"/v1/me/player/play" : L"/v1/me/player/pause",
                L"PUT", accessToken, {});
            InvalidatePlaybackCache();
            if (result.status != 204) {
                throw std::runtime_error("Spotify playback command returned HTTP " + std::to_string(result.status));
            }
            SetPlaybackDisplay(targetPlaying);
        } catch (const std::exception& commandError) {
            InvalidatePlaybackCache();
            // A timeout can happen after Spotify has already applied the command.
            // Read state once before showing an error so a lost response does not
            // leave a false warning on a key whose playback actually changed.
            bool matches = false;
            for (int attempt = 0; attempt < 3 && !matches; ++attempt) {
                if (attempt > 0) std::this_thread::sleep_for(std::chrono::milliseconds(250));
                try {
                    auto confirmed = Request(L"api.spotify.com", L"/v1/me/player", L"GET", accessToken, {});
                    matches = confirmed.status == 200
                        ? nlohmann::json::parse(confirmed.body).value("is_playing", false) == targetPlaying
                        : confirmed.status == 204 && !targetPlaying;
                } catch (const std::exception&) {
                    // Preserve the original command error if confirmation also fails.
                }
            }
            if (matches) SetPlaybackDisplay(targetPlaying);
            else throw std::runtime_error(commandError.what());
        }
    } catch (const std::exception& e) {
        std::string message = e.what();
        std::string title = "Check Spotify";
        if (message.find("HTTP 404") != std::string::npos) title = "Open Spotify";
        else if (message.find("HTTP 401") != std::string::npos || message.find("expired") != std::string::npos) title = "Sign in again";
        else if (message.find("HTTP 403") != std::string::npos) title = "Check account";
        else if (message.find("HTTP 429") != std::string::npos) title = "Try again";
        else if (message.find("Connect Spotify") != std::string::npos) title = "Connect Spotify";
        SetTitle(title);
        ShowAlert();
        // Never send exception text to the host logger; keep diagnostics credential-free.
        HSDLogger::LogMessage("Spotify playback request failed.");
    }
    busy = false;
}
