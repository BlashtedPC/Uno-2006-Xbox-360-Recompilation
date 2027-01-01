#include "uno_avatar_demand.h"
// Sockets and XNet for titles, in place of the rexglue runtime's.
//
// Sockets are native sockets in a table of our own. XNet addressing works the
// way a console's does as far as the title can tell: XNetXnAddrToInAddr hands
// out an opaque IN_ADDR per peer, and datagrams from that peer arrive from the
// same IN_ADDR. That needs the sender's XNADDR, so every datagram a title
// sends to a peer or broadcasts carries a small header with it.
//
// Several copies of a game on one PC each take a port offset slot, and
// broadcasts go to every slot, so System Link works between them too.

#include "net.h"
#include "uno_online_wire.h"
#include "uno_path_probe.h"
#include "uno_avatar_wire.h"
#include "../../../src/uno_avatar_preferences.h"
#include "../../../src/uno_recent_players.h"
#include <ctime>

#include <algorithm>
#include <span>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <SDL3/SDL.h>
#include <rex/settings_registry.h>
#include <rex/logging/log_category.h>
#include <rex/kernel/heap.h>
#include <rex/kernel/object/object_table.h>
#include <rex/kernel/object/object_pin.h>
#include "uno_voice_control015.h"
#include "uno_voice_dsp.h"

#include "guest.h"
#include "live.h"
#include "uno_relay_scope.h"
#include "live_sessions.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "iphlpapi.lib")
using native_t = SOCKET;
constexpr native_t kBadNative = INVALID_SOCKET;
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
using native_t = int;
constexpr native_t kBadNative = -1;
#endif

// For TCP sends. On Linux a send on a connection the far end has closed
// raises SIGPIPE, which ends the process without a word; with MSG_NOSIGNAL it
// fails with EPIPE instead, as Winsock's does.
#if defined(_WIN32)
constexpr int kSendFlags = 0;
#else
constexpr int kSendFlags = MSG_NOSIGNAL;
#endif

using namespace rexglue_guide::guest;

namespace rexglue_guide::net {
namespace {

// ------------------------------------------------------------- platform --

// Winsock error codes, which is what titles expect.
constexpr uint32_t kWsaEWouldBlock = 10035;
constexpr uint32_t kWsaEInProgress = 10036;
constexpr uint32_t kWsaENotSock = 10038;
constexpr uint32_t kWsaEMsgSize = 10040;
constexpr uint32_t kWsaEInval = 10022;
constexpr uint32_t kWsaEAddrInUse = 10048;
constexpr uint32_t kWsaENotConn = 10057;
constexpr uint32_t kWsaIoPending = 997;
constexpr uint32_t kWsaIoIncomplete = 996;

thread_local uint32_t t_last_error = 0;

void EnsureWinsock() {
#if defined(_WIN32)
  static const bool started = [] {
    WSADATA data{};
    return WSAStartup(MAKEWORD(2, 2), &data) == 0;
  }();
  (void)started;
#endif
}

uint32_t NativeError() {
#if defined(_WIN32)
  return uint32_t(WSAGetLastError());
#else
  switch (errno) {
    case EWOULDBLOCK: return kWsaEWouldBlock;
    case EINPROGRESS: return kWsaEInProgress;
    case EMSGSIZE: return kWsaEMsgSize;
    case EADDRINUSE: return kWsaEAddrInUse;
    case ENOTCONN: return kWsaENotConn;
    case ECONNREFUSED: return 10061;
    case ECONNRESET: return 10054;
    case EPIPE: return 10054;
    case ETIMEDOUT: return 10060;
    case EISCONN: return 10056;
    case EALREADY: return 10037;
    default: return 10004;
  }
#endif
}

void CloseNative(native_t s) {
#if defined(_WIN32)
  closesocket(s);
#else
  close(s);
#endif
}

void SetNonBlocking(native_t s, bool on) {
#if defined(_WIN32)
  u_long v = on ? 1 : 0;
  ioctlsocket(s, FIONBIO, &v);
#else
  const int flags = fcntl(s, F_GETFL, 0);
  fcntl(s, F_SETFL, on ? flags | O_NONBLOCK : flags & ~O_NONBLOCK);
#endif
}

bool Readable(native_t s, int timeout_ms) {
  fd_set set;
  FD_ZERO(&set);
  FD_SET(s, &set);
  timeval tv{timeout_ms / 1000, (timeout_ms % 1000) * 1000};
  return select(int(s) + 1, &set, nullptr, nullptr, &tv) > 0;
}

// ------------------------------------------------------------- identity --

// The address other machines on the LAN reach us at: the interface that
// routes to the internet (connecting a UDP socket sends nothing).
uint32_t LanAddress() {
  static uint32_t cached = [] {
    EnsureWinsock();
    uint32_t result = 0;
    native_t s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == kBadNative) return result;
    sockaddr_in probe{};
    probe.sin_family = AF_INET;
    probe.sin_port = htons(53);
    inet_pton(AF_INET, "8.8.8.8", &probe.sin_addr);
    if (connect(s, reinterpret_cast<sockaddr*>(&probe), sizeof(probe)) == 0) {
      sockaddr_in local{};
      socklen_t len = sizeof(local);
      if (getsockname(s, reinterpret_cast<sockaddr*>(&local), &len) == 0) result = local.sin_addr.s_addr;
    }
    CloseNative(s);
    return result;
  }();
  return cached;
}

struct Interfaces {
  std::vector<uint32_t> addresses;   // network order
  std::vector<uint32_t> broadcasts;  // directed broadcast per subnet
};

const Interfaces& LocalInterfaces() {
  static std::mutex mutex;
  static Interfaces cached;
  static auto at = std::chrono::steady_clock::time_point{};
  std::lock_guard lock(mutex);
  if (!cached.addresses.empty() && std::chrono::steady_clock::now() - at < std::chrono::seconds(10)) return cached;
  at = std::chrono::steady_clock::now();
  cached = {};
  auto add = [](uint32_t ip, uint32_t prefix) {
    cached.addresses.push_back(ip);
    if (prefix > 0 && prefix < 31) cached.broadcasts.push_back(htonl(ntohl(ip) | ~(0xFFFFFFFFu << (32 - prefix))));
  };
#if defined(_WIN32)
  ULONG size = 15000;
  std::vector<uint8_t> buffer(size);
  const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
  ULONG ret = GetAdaptersAddresses(AF_INET, flags, nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()), &size);
  if (ret == ERROR_BUFFER_OVERFLOW) {
    buffer.resize(size);
    ret = GetAdaptersAddresses(AF_INET, flags, nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()), &size);
  }
  if (ret == NO_ERROR) {
    for (auto* a = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()); a; a = a->Next) {
      if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
      for (auto* ua = a->FirstUnicastAddress; ua; ua = ua->Next) {
        auto* sa = reinterpret_cast<sockaddr_in*>(ua->Address.lpSockaddr);
        if (sa && sa->sin_family == AF_INET && sa->sin_addr.s_addr) add(sa->sin_addr.s_addr, ua->OnLinkPrefixLength);
      }
    }
  }
#else
  ifaddrs* addrs = nullptr;
  if (getifaddrs(&addrs) == 0) {
    for (ifaddrs* it = addrs; it; it = it->ifa_next) {
      if (!it->ifa_addr || it->ifa_addr->sa_family != AF_INET) continue;
      if (!(it->ifa_flags & IFF_UP) || (it->ifa_flags & IFF_LOOPBACK)) continue;
      uint32_t prefix = 0;
      if (it->ifa_netmask) {
        prefix = uint32_t(__builtin_popcount(ntohl(reinterpret_cast<sockaddr_in*>(it->ifa_netmask)->sin_addr.s_addr)));
      }
      add(reinterpret_cast<sockaddr_in*>(it->ifa_addr)->sin_addr.s_addr, prefix);
    }
    freeifaddrs(addrs);
  }
#endif
  std::sort(cached.broadcasts.begin(), cached.broadcasts.end());
  cached.broadcasts.erase(std::unique(cached.broadcasts.begin(), cached.broadcasts.end()), cached.broadcasts.end());
  return cached;
}

bool IsLocalAddress(uint32_t ip) {
  if ((ntohl(ip) >> 24) == 127 || ip == LanAddress()) return true;
  const auto& local = LocalInterfaces().addresses;
  return std::find(local.begin(), local.end(), ip) != local.end();
}

// Title ports are the System Link pair 1000/1001; the slot stride leaves room
// for titles that use a few ports around them.
constexpr uint16_t kBasePort = 1001;
constexpr uint16_t kSlotStride = 10;
constexpr uint16_t kSlotCount = 8;

std::mutex g_offset_mutex;
bool g_offset_resolved = false;
uint16_t g_offset = 0;
std::unordered_map<uint16_t, native_t> g_reservations;

native_t ReservePort(uint16_t port) {
  native_t s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (s == kBadNative) return s;
#if defined(_WIN32)
  const BOOL exclusive = TRUE;
  setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&exclusive), sizeof(exclusive));
#endif
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port);
  if (bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
    CloseNative(s);
    return kBadNative;
  }
  return s;
}

void ReleaseReservation(uint16_t port) {
  std::lock_guard lock(g_offset_mutex);
  auto it = g_reservations.find(port);
  if (it == g_reservations.end()) return;
  CloseNative(it->second);
  g_reservations.erase(it);
}

uint64_t MachineHash() {
  static const uint64_t hash = [] {
    char host[256] = {};
#if defined(_WIN32)
    DWORD len = sizeof(host);
    GetComputerNameA(host, &len);
#else
    gethostname(host, sizeof(host));
#endif
    return std::hash<std::string>{}(host) * 0x9E3779B97F4A7C15ULL;
  }();
  return hash;
}

// --------------------------------------------------------------- tokens --

// IN_ADDRs handed to titles for XNet peers: 0xAB0000nn, one per instance.
// A peer as the title addresses it: an instance and a session key (XNKID), as
// a console's secure association was. A title may hold several at once to one
// instance (Nuts & Bolts: its lobby's session and its match's), each with
// traffic of its own, so each pair gets its own IN_ADDR.
using Kid = std::array<uint8_t, 8>;

// Where one of a peer's title sockets is heard from: its title port, and the
// port its router gave that socket outside (which a NAT need not keep).
struct ObservedPort {
  uint16_t title_port = 0;
  uint16_t port = 0;
};

struct Peer {
  XnAddr addr;
  Kid kid{};
  uint32_t observed_ip = 0;  // where its datagrams actually come from
  std::array<ObservedPort, 4> observed_ports{};
  std::chrono::steady_clock::time_point voice_last_game_packet{};
};

// The outside port a peer's title socket was heard from, or 0.
uint16_t ObservedPortFor(const Peer& peer, uint16_t title_port) {
  for (const ObservedPort& o : peer.observed_ports) {
    if (o.title_port && o.title_port == title_port) return o.port;
  }
  return 0;
}

std::mutex g_peers_mutex;
std::unordered_map<uint32_t, Peer> g_peers;
uint32_t g_next_token = 0xAB000001;

Kid ReadKid(const uint8_t* p) {
  Kid kid{};
  if (p) std::memcpy(kid.data(), p, kid.size());
  return kid;
}

uint32_t TokenFor(const XnAddr& addr, const Kid& kid) {
  std::lock_guard lock(g_peers_mutex);
  uint32_t observed_ip = 0;
  std::array<ObservedPort, 4> observed_ports{};
  std::chrono::steady_clock::time_point voice_last_game_packet{};
  for (auto& [token, peer] : g_peers) {
    if (!peer.addr.SameMachine(addr)) continue;
    if (peer.kid == kid) {
      peer.addr = addr;
      return token;
    }
    if (peer.observed_ip) {
      observed_ip = peer.observed_ip;
      observed_ports = peer.observed_ports;
    }
  }
  // SendDatagram takes an address ending in 255 for a broadcast: never hand one
  // out, or that peer's packets would only go to the local network.
  if ((g_next_token & 0xFFu) == 0xFFu) ++g_next_token;
  const uint32_t token = g_next_token++;
  g_peers[token] = {addr, kid, observed_ip, observed_ports};
  return token;
}

// The IN_ADDR a datagram is delivered from. One sent without a session key (a
// broadcast, or a peer on the older header) comes from the instance's IN_ADDR
// as before: its keyless one, else the one the title got first. One with a key
// comes from the IN_ADDR for that pair, handed out now if new (a peer joining
// a session of ours).
uint32_t TokenForReceived(const XnAddr& addr, const Kid& kid) {
  if (kid == Kid{}) {
    std::lock_guard lock(g_peers_mutex);
    uint32_t found = 0;
    for (auto& [token, peer] : g_peers) {
      if (!peer.addr.SameMachine(addr)) continue;
      if (peer.kid == kid) {
        found = token;
        break;
      }
      if (!found || token < found) found = token;
    }
    if (found) {
      g_peers[found].addr = addr;
      return found;
    }
  }
  return TokenFor(addr, kid);
}

bool LookupToken(uint32_t token, Peer* out) {
  std::lock_guard lock(g_peers_mutex);
  auto it = g_peers.find(token);
  if (it == g_peers.end()) return false;
  *out = it->second;
  return true;
}

// Where an instance's datagrams come from holds for all its sessions. A router
// may give each title socket a port of its own outside, and only that port
// reaches the socket back, so it is kept per title port (when the sender's
// header names it).
void NoteObserved(uint32_t token, uint32_t ip, uint16_t title_port, uint16_t port) {
  std::lock_guard lock(g_peers_mutex);
  auto it = g_peers.find(token);
  if (it == g_peers.end()) return;
  const XnAddr addr = it->second.addr;
  for (auto& [t, peer] : g_peers) {
    if (!peer.addr.SameMachine(addr)) continue;
    peer.observed_ip = ip;
    if (!title_port) continue;
    ObservedPort* slot = nullptr;
    for (ObservedPort& o : peer.observed_ports) {
      if (o.title_port == title_port) {
        slot = &o;
        break;
      }
      if (!slot && !o.title_port) slot = &o;
    }
    if (!slot) slot = &peer.observed_ports[0];
    if (slot->title_port != title_port || slot->port != port) {
      const uint32_t host = ntohl(ip);
      REXSYS_INFO("RexLiveless: peer heard directly from {}.{}.{}.{}:{} (its title port {})", host >> 24, (host >> 16) & 255,
                  (host >> 8) & 255, host & 255, port, title_port);
    }
    *slot = {title_port, port};
  }
}

// TCP to the title server: XNetServerToInAddr hands out this IN_ADDR.
constexpr uint32_t kServerToken = 0xAC000001;

// ---------------------------------------------------------------- header --

// magic, sequence, the sender's XNADDR, the session key it sent for (zero for
// broadcasts), the title port it sent from: the receiver delivers it from its
// IN_ADDR for that pair and that port, whatever port a router rewrote it to.
// Older headers (RXS2, 52 bytes, no port; RXSL, 44 bytes, no key either) are
// still read.
constexpr uint8_t kMagic[4] = {'R', 'X', 'S', '3'};
constexpr size_t kHeaderSize = 54;
constexpr uint8_t kMagicV2[4] = {'R', 'X', 'S', '2'};
constexpr size_t kHeaderSizeV2 = 52;
constexpr uint8_t kMagicV1[4] = {'R', 'X', 'S', 'L'};
constexpr size_t kHeaderSizeV1 = 44;
std::atomic<uint32_t> g_sequence{std::random_device{}()};

void WriteHeader(uint8_t* out, uint32_t sequence, const Kid& kid, uint16_t title_port) {
  std::memcpy(out, kMagic, 4);
  out[4] = uint8_t(sequence >> 24);
  out[5] = uint8_t(sequence >> 16);
  out[6] = uint8_t(sequence >> 8);
  out[7] = uint8_t(sequence);
  LocalXnAddr().Write(out + 8);
  std::memcpy(out + 44, kid.data(), kid.size());
  out[52] = uint8_t(title_port >> 8);
  out[53] = uint8_t(title_port);
}

// The header's size, or 0 when the datagram has none. title_port is 0 when the
// header doesn't say.
size_t ParseHeader(const uint8_t* buf, size_t len, XnAddr* sender, Kid* kid, uint32_t* sequence, uint16_t* title_port) {
  size_t size;
  *title_port = 0;
  if (len >= kHeaderSize && std::memcmp(buf, kMagic, 4) == 0) {
    size = kHeaderSize;
    *kid = ReadKid(buf + 44);
    *title_port = uint16_t((buf[52] << 8) | buf[53]);
  } else if (len >= kHeaderSizeV2 && std::memcmp(buf, kMagicV2, 4) == 0) {
    size = kHeaderSizeV2;
    *kid = ReadKid(buf + 44);
  } else if (len >= kHeaderSizeV1 && std::memcmp(buf, kMagicV1, 4) == 0) {
    size = kHeaderSizeV1;
    *kid = Kid{};
  } else {
    return 0;
  }
  *sequence = (uint32_t(buf[4]) << 24) | (uint32_t(buf[5]) << 16) | (uint32_t(buf[6]) << 8) | buf[7];
  sender->Read(buf + 8);
  return size;
}

// Fanned-out broadcasts reach a peer several times; deliver each once.
bool IsDuplicate(uint32_t token, uint32_t sequence) {
  static std::mutex mutex;
  static std::unordered_map<uint32_t, std::deque<uint32_t>> recent;
  std::lock_guard lock(mutex);
  auto& seen = recent[token];
  if (std::find(seen.begin(), seen.end(), sequence) != seen.end()) return true;
  seen.push_back(sequence);
  if (seen.size() > 64) seen.pop_front();
  return false;
}

// --------------------------------------------------------------- sockets --

struct Overlapped {
  uint32_t guest = 0;  // XOVERLAPPED*
  bool send = false;
  std::vector<std::pair<uint32_t, uint32_t>> buffers;  // guest ptr, length
  std::vector<uint8_t> data;                           // pending send bytes
  bool done = false;
  uint32_t bytes = 0;
  uint32_t error = 0;
};

struct Sock {
  native_t fd = kBadNative;
  int type = 0;  // 1 stream, 2 datagram
  bool nonblocking = false;
  uint16_t title_port = 0;
  uint16_t host_port = 0;
  bool to_title_server = false;
  relay_scope::Owner peer_owner{}; // auxiliary UNO-only owner; normal title sockets unchanged
  std::mutex io_mutex;
  std::deque<std::shared_ptr<Overlapped>> pending;  // overlapped TCP I/O
};

std::mutex g_socks_mutex;
std::unordered_map<uint32_t, std::shared_ptr<Sock>> g_socks;
uint32_t g_next_handle = 0x0EA00004;

std::shared_ptr<Sock> FindSock(uint32_t handle) {
  std::lock_guard lock(g_socks_mutex);
  auto it = g_socks.find(handle);
  return it == g_socks.end() ? nullptr : it->second;
}

// Guest sockaddr_in: family(be16) port(be16) addr(4, network order).
struct GuestAddr {
  uint16_t port = 0;
  uint32_t addr = 0;  // as the title wrote it, read big-endian (so tokens read 0xAB......)
};

GuestAddr ReadAddr(uint32_t ptr) {
  GuestAddr a;
  if (const uint8_t* p = At(ptr)) {
    a.port = Load16(p + 2);
    a.addr = Load32(p + 4);
  }
  return a;
}

void WriteAddr(uint32_t ptr, uint32_t addr, uint16_t port) {
  uint8_t* p = At(ptr);
  if (!p) return;
  Store16(p, 2);
  Store16(p + 2, port);
  Store32(p + 4, addr);
  std::memset(p + 8, 0, 8);
}

sockaddr_in Native(uint32_t ip_net, uint16_t port) {
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = ip_net;
  a.sin_port = htons(port);
  return a;
}

int SendNative(native_t fd, const void* data, size_t size, const sockaddr_in& to) {
  return int(sendto(fd, static_cast<const char*>(data), int(size), 0, reinterpret_cast<const sockaddr*>(&to), sizeof(to)));
}

// ---------------------------------------------------------------- relay --

// Players on different networks often can't reach each other directly, so
// datagrams for a peer behind another public address also go through the
// RexLiveless relay until the peer is heard from directly. Every title UDP
// socket registers with the relay every few seconds, which also keeps its NAT
// mapping open. Copies arriving both ways are dropped as duplicates.
//   RXRG xuid key(16) port   registration (port: the title's, before offset)
//   RXRL xuid port from packet   a datagram for that account's socket for
//                                title port `port`, sent from title port `from`

constexpr size_t kRelayHeaderSize = 16;

struct Relay {
  bool ok = false;
  sockaddr_in addr{};
  uint8_t key[16] = {};
  uint64_t xuid = 0;
  uint32_t public_ip = 0;
  relay_scope::Owner owner{};
};

Relay CurrentRelay() {
  static std::mutex mutex;
  static Relay cached;
  static std::string host;
  static auto at = std::chrono::steady_clock::time_point{};
  std::lock_guard lock(mutex);
  const auto owner=relay_scope::Owner::Capture(live::Identity());
  const auto invalidate=[&] { cached={}; at={}; return cached; };
  if(!owner) return invalidate();
  const auto now=std::chrono::steady_clock::now();
  if(cached.owner==owner && now-at<std::chrono::seconds(1)) return cached;
  const auto live=live::Snapshot();
  if(!live.signed_in || live.me.xuid!=owner.xuid || !owner.Matches(rexglue_guide::live::Identity())) return invalidate();
  Relay r;
  r.owner=owner;
  r.xuid=owner.xuid;
  inet_pton(AF_INET,live.public_ip.c_str(),&r.public_ip);
  if(const auto key=relay_scope::DecodeKey(live.relay_key); key && live.relay_port && !live.server_host.empty()) {
    if(host!=live.server_host || !cached.ok) {
      addrinfo hints{},*found=nullptr;
      hints.ai_family=AF_INET;
      hints.ai_socktype=SOCK_DGRAM;
      if(getaddrinfo(live.server_host.c_str(),nullptr,&hints,&found)==0&&found) {
        r.addr=*reinterpret_cast<sockaddr_in*>(found->ai_addr);
        r.ok=true;
        freeaddrinfo(found);
      }
    } else {
      r.addr=cached.addr;
      r.ok=true;
    }
    host=live.server_host;
    r.addr.sin_port=htons(live.relay_port);
    std::copy(key->begin(),key->end(),r.key);
  }
  if(!owner.Matches(rexglue_guide::live::Identity())) return invalidate();
  at=std::chrono::steady_clock::now();
  cached=r;
  return cached;
}

// REXLIVELESS_FORCE_RELAY=1 sends peer traffic only through the relay (for
// testing it between copies on one PC).
bool ForceRelay() {
  static const bool force = [] {
    const char* env = std::getenv("REXLIVELESS_FORCE_RELAY");
    return env && env[0] == '1';
  }();
  return force;
}

// Hearing from a peer directly shows only that its datagrams reach us, not
// that ours reach it (its router may drop them), so a peer on another network
// keeps getting a relayed copy as well; the receiver drops whichever arrives
// second.
bool UseRelay(const Peer& peer, const Relay& relay) {
  if (!relay.ok || !peer.addr.Xuid()) return false;
  if (ForceRelay()) return true;
  // Another network: a public address that isn't ours, and not this PC.
  return peer.addr.ina_online && relay.public_ip && peer.addr.ina_online != relay.public_ip &&
         !IsLocalAddress(peer.addr.ina);
}

void PutXuid(uint8_t* out, uint64_t xuid) {
  for (int i = 0; i < 8; ++i) out[i] = uint8_t(xuid >> (56 - 8 * i));
}

void RegisterWithRelay(native_t fd, uint16_t title_port, const Relay& relay) {
  if(!relay.ok || !relay.owner.Matches(live::Identity())) return;
  uint8_t msg[30];
  std::memcpy(msg, "RXRG", 4);
  PutXuid(msg + 4, relay.xuid);
  std::memcpy(msg + 12, relay.key, 16);
  msg[28] = uint8_t(title_port >> 8);
  msg[29] = uint8_t(title_port);
  SendNative(fd, msg, sizeof(msg), relay.addr);
}

// Keeps every bound title UDP socket registered (and its NAT mapping open).
void RelayThread() {
  for (;;) {
    std::this_thread::sleep_for(std::chrono::seconds(5));
    const Relay relay = CurrentRelay();
    if (!relay.ok) continue;
    std::vector<std::shared_ptr<Sock>> socks;
    {
      std::lock_guard lock(g_socks_mutex);
      for (auto& [handle, s] : g_socks) {
        if (s->type != 1 && s->title_port) socks.push_back(s);
      }
    }
    for (auto& s : socks) RegisterWithRelay(s->fd, s->title_port, relay);
  }
}

void StartRelayRegistration(const Sock& s) {
  static std::once_flag started;
  std::call_once(started, [] { std::thread(RelayThread).detach(); });
  const Relay relay = CurrentRelay();
  if (relay.ok) RegisterWithRelay(s.fd, s.title_port, relay);
}

void SendViaRelay(native_t fd, const Relay& relay, uint64_t xuid, uint16_t title_port, uint16_t from_port,
                  const uint8_t* packet, size_t size) {
  if(!relay.ok || !relay.owner.Matches(live::Identity())) return;
  std::vector<uint8_t> msg(kRelayHeaderSize + size);
  std::memcpy(msg.data(), "RXRL", 4);
  PutXuid(msg.data() + 4, xuid);
  msg[12] = uint8_t(title_port >> 8);
  msg[13] = uint8_t(title_port);
  msg[14] = uint8_t(from_port >> 8);
  msg[15] = uint8_t(from_port);
  std::memcpy(msg.data() + kRelayHeaderSize, packet, size);
  SendNative(fd, msg.data(), msg.size(), relay.addr);
}

// The title server takes a connection only if it opens with "RXAU", the
// player's XUID and their relay key (the server's HMAC of that XUID), so nobody
// can collect someone else's crates. Connects within 5 s and sends that before
// any of the title's bytes.
bool ConnectTitleServer(Sock& s, const sockaddr_in& to) {
  const auto owner=relay_scope::Owner::Capture(live::Identity());
  const auto live = live::Snapshot();
  const auto key=relay_scope::DecodeKey(live.relay_key);
  if (!owner || !key || !live.signed_in || live.me.xuid!=owner.xuid || !owner.Matches(rexglue_guide::live::Identity())) {
    t_last_error = 10051;  // WSAENETUNREACH
    return false;
  }
  uint8_t hello[28];
  std::memcpy(hello, "RXAU", 4);
  PutXuid(hello + 4, live.me.xuid);
  std::copy(key->begin(),key->end(),hello+12);

  SetNonBlocking(s.fd, true);
  bool connected = connect(s.fd, reinterpret_cast<const sockaddr*>(&to), sizeof(to)) == 0;
  if (!connected) {
    const uint32_t e = NativeError();
    if (e == kWsaEWouldBlock || e == kWsaEInProgress) {
      fd_set write_set, error_set;
      FD_ZERO(&write_set);
      FD_ZERO(&error_set);
      FD_SET(s.fd, &write_set);
      FD_SET(s.fd, &error_set);
      timeval tv{5, 0};
      int value = 0;
      socklen_t size = sizeof(value);
      connected = select(int(s.fd) + 1, nullptr, &write_set, &error_set, &tv) > 0 && FD_ISSET(s.fd, &write_set) &&
                  getsockopt(s.fd, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&value), &size) == 0 && value == 0;
    }
  }
  connected = connected && owner.Matches(rexglue_guide::live::Identity()) &&
      send(s.fd, reinterpret_cast<const char*>(hello), int(sizeof(hello)), kSendFlags) == int(sizeof(hello));
  SetNonBlocking(s.fd, s.nonblocking);
  if (!connected) t_last_error = 10061;  // WSAECONNREFUSED
  return connected;
}

// ---------------------------------------------------------------- probes --

path_probe::Paths g_paths;

int64_t NowUs() {
  return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// One instance of the game, whichever session key it is using.
uint64_t MachineKey(const XnAddr& a) {
  uint64_t key = 0;
  for (uint8_t b : a.enet) key = (key << 8) | b;
  return (key << 16) | a.port_online;
}

// Only UNO builds with the current rules read probes; anything older would hand
// one to the game.
bool ReadsProbes(const XnAddr& a) {
  return REX_RUNTIME() && REX_RUNTIME()->GetTitleID() == 0x584107F3 && a.Xuid() &&
         uno_online_wire::HasCurrentRules(a.online);
}

void SendProbe(native_t fd, path_probe::Probe probe, const sockaddr_in& to) {
  uint8_t guest[path_probe::kAddressSize] = {};
  LocalXnAddr().Write(guest);
  std::memcpy(probe.sender.data(), guest, sizeof(guest));
  const auto bytes = path_probe::Write(probe);
  SendNative(fd, bytes.data(), bytes.size(), to);
}

// Takes a probe off a title socket: answers a ping, records a pong. Only ones
// from a player already known are heeded.
bool HandleProbe(Sock& s, const uint8_t* data, size_t size, const sockaddr_in& src) {
  auto probe = path_probe::Read(data, size);
  if (!probe) return false;
  XnAddr sender;
  sender.Read(probe->sender.data());
  uint32_t token = 0;
  {
    std::lock_guard lock(g_peers_mutex);
    for (const auto& [t, peer] : g_peers) {
      if (peer.addr.SameMachine(sender)) {
        token = t;
        break;
      }
    }
  }
  if (!token || !ReadsProbes(sender)) return true;
  if (!IsLocalAddress(src.sin_addr.s_addr)) {
    NoteObserved(token, src.sin_addr.s_addr, probe->title_port, ntohs(src.sin_port));
  }
  if (probe->type == path_probe::Type::kPing) {
    probe->type = path_probe::Type::kPong;
    probe->title_port = s.title_port;  // the port the ping reached
    SendProbe(s.fd, *probe, src);
  } else if (g_paths.Answered(MachineKey(sender), path_probe::Ports(s.title_port, probe->title_port), probe->nonce, probe->sent_us, NowUs())) {
    static std::atomic<int> logged{0};
    if (logged.fetch_add(1) < 4) {
      REXSYS_INFO("RexLiveless: direct path to a player confirmed, {} ms",
                  g_paths.PingMs(MachineKey(sender), NowUs()).value_or(0));
    }
  }
  return true;
}

// A datagram for a peer, a broadcast, or a plain address.
int SendDatagram(Sock& s, const uint8_t* data, uint32_t size, const GuestAddr& to) {
  if(s.peer_owner && !s.peer_owner.Matches(live::Identity())) {t_last_error=10057;return -1;}
  const bool broadcast = to.addr == 0xFFFFFFFFu || (to.addr & 0xFFu) == 0xFFu;
  Peer peer;
  const bool is_peer = !broadcast && LookupToken(to.addr, &peer);
  if(s.peer_owner && !is_peer) {t_last_error=10057;return -1;}
  if (!broadcast && !is_peer) {
    const int sent = SendNative(s.fd, data, size, Native(htonl(to.addr), to.port));
    if (sent < 0) t_last_error = NativeError();
    return sent;
  }

  std::vector<uint8_t> packet(kHeaderSize + size);
  WriteHeader(packet.data(), g_sequence.fetch_add(1), is_peer ? peer.kid : Kid{}, s.title_port);
  std::memcpy(packet.data() + kHeaderSize, data, size);

  if (is_peer) {
    const uint16_t offset = peer.addr.port_online >= kBasePort ? uint16_t(peer.addr.port_online - kBasePort) : 0;
    uint32_t ip = peer.observed_ip ? peer.observed_ip : (peer.addr.ina ? peer.addr.ina : peer.addr.ina_online);
    if (IsLocalAddress(ip) || IsLocalAddress(peer.addr.ina)) ip = htonl(INADDR_LOOPBACK);
    // Same public address means same NAT: use the LAN address instead.
    const Relay relay = CurrentRelay();
    if (!IsLocalAddress(ip) && peer.addr.ina && peer.addr.ina_online && !peer.observed_ip &&
        peer.addr.ina_online != peer.addr.ina) {
      const uint32_t mine=relay.public_ip;
      ip = peer.addr.ina_online == mine ? peer.addr.ina : peer.addr.ina_online;
    }
    // Back to the port its datagrams came from: a router that rewrote the
    // sender's port lets replies in only there.
    uint16_t port = uint16_t(to.port + offset);
    if (peer.observed_ip && ip == peer.observed_ip) {
      if (const uint16_t observed = ObservedPortFor(peer, to.port)) port = observed;
    }
    if(s.peer_owner && !s.peer_owner.Matches(live::Identity())) {t_last_error=10057;return -1;}
    bool relayed = UseRelay(peer, relay);
    // The game's own sockets only: probe the address these packets go to, and
    // once it has answered, send them there alone.
    if (!s.peer_owner && ReadsProbes(peer.addr) && !(relayed && ForceRelay())) {
      const uint64_t machine = MachineKey(peer.addr);
      const int64_t now = NowUs();
      uint32_t nonce = 0;
      if (g_paths.Due(machine, path_probe::Ports(s.title_port, to.port), now, &nonce)) {
        SendProbe(s.fd, {path_probe::Type::kPing, nonce, now, s.title_port, {}}, Native(ip, port));
      }
      if (relayed && g_paths.Direct(machine, path_probe::Ports(s.title_port, to.port), now)) relayed = false;
    }
    if (!(relayed && ForceRelay()) &&
        SendNative(s.fd, packet.data(), packet.size(), Native(ip, port)) < 0 && !relayed) {
      t_last_error = NativeError();
      return -1;
    }
    if (relayed) SendViaRelay(s.fd, relay, peer.addr.Xuid(), to.port, s.title_port, packet.data(), packet.size());
    return int(size);
  }

  // Broadcast: each subnet (the limited broadcast leaves through one adapter
  // only), plus loopback, on every slot's copy of the port.
  const int on = 1;
  setsockopt(s.fd, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&on), sizeof(on));
  std::vector<uint32_t> targets = LocalInterfaces().broadcasts;
  targets.push_back(htonl(INADDR_BROADCAST));
  targets.push_back(htonl(INADDR_LOOPBACK));
  for (uint16_t slot = 0; slot < kSlotCount; ++slot) {
    for (uint32_t ip : targets) SendNative(s.fd, packet.data(), packet.size(), Native(ip, uint16_t(to.port + slot * kSlotStride)));
  }
  return int(size);
}

// One datagram for the title: our header stripped and the sender reported by
// its token. Returns -1 with t_last_error set, like recvfrom.
int ReceiveDatagram(Sock& s, uint8_t* buf, uint32_t len, uint32_t from_ptr, uint32_t fromlen_ptr) {
  thread_local std::vector<uint8_t> scratch(65536);
  const XnAddr local = LocalXnAddr();
  for (;;) {
    sockaddr_in src{};
    socklen_t src_len = sizeof(src);
    const int n = int(recvfrom(s.fd, reinterpret_cast<char*>(scratch.data()), int(scratch.size()), 0,
                               reinterpret_cast<sockaddr*>(&src), &src_len));
    if (n < 0) {
      t_last_error = NativeError();
#if defined(_WIN32)
      // A port unreachable reply to an earlier send; not the title's business.
      if (t_last_error == 10054) continue;
#endif
      return -1;
    }
    XnAddr sender;
    Kid kid{};
    uint32_t sequence = 0;
    uint32_t from_addr = ntohl(src.sin_addr.s_addr);
    uint16_t from_port = ntohs(src.sin_port);
    const uint8_t* payload = scratch.data();
    uint32_t payload_size = uint32_t(n);
    bool relayed = false;
    if (n > int(kRelayHeaderSize) && std::memcmp(payload, "RXRL", 4) == 0) {
      relayed = true;
      from_port = uint16_t((payload[14] << 8) | payload[15]);  // the sender's title port
      payload += kRelayHeaderSize;
      payload_size -= uint32_t(kRelayHeaderSize);
    }
    if (!relayed && HandleProbe(s, payload, payload_size, src)) {
      if (Readable(s.fd, 0)) continue;
      t_last_error = kWsaEWouldBlock;
      return -1;
    }
    uint16_t sender_title_port = 0;
    const size_t header_size = ParseHeader(payload, payload_size, &sender, &kid, &sequence, &sender_title_port);
    const bool from_peer = header_size != 0;
    // A stock timeout event has different rules in older UNO builds.
    // Never admit their online-session packets into the revised game, even
    // if the old client reaches this host through an invite or old listing.
    const bool needs_uno_rules = from_peer && uno_online_wire::IsOnlineKid(kid[0]) &&
        REX_RUNTIME() && REX_RUNTIME()->GetTitleID() == 0x584107F3;
    bool deliver = (from_peer || !relayed) &&
        (!needs_uno_rules || (sender.Xuid() && uno_online_wire::HasCurrentRules(sender.online)));
    if (deliver && from_peer) {
      if (sender.SameMachine(local)) {
        deliver = false;  // our own broadcast
      } else {
        const uint32_t token = TokenForReceived(sender, kid);
        if (kid[0] && sender.Xuid()) {
          std::lock_guard lock(g_peers_mutex);
          const auto peer = g_peers.find(token);
          if (peer != g_peers.end() && peer->second.kid == kid) {
            peer->second.voice_last_game_packet = std::chrono::steady_clock::now();
          }
        }
        // Noted even for a copy the relay already delivered: it still shows
        // where the peer's socket is reached directly.
        if (!relayed && !IsLocalAddress(src.sin_addr.s_addr)) {
          NoteObserved(token, src.sin_addr.s_addr, sender_title_port, ntohs(src.sin_port));
        }
        if (IsDuplicate(token, sequence)) {
          deliver = false;
        } else {
          const uint16_t offset = sender.port_online >= kBasePort ? uint16_t(sender.port_online - kBasePort) : 0;
          from_addr = token;
          // The sender's title port, which a router may have rewritten on the way.
          if (!relayed) from_port = sender_title_port ? sender_title_port : (from_port >= offset ? uint16_t(from_port - offset) : from_port);
          payload += header_size;
          payload_size -= uint32_t(header_size);
        }
      }
    }
    if (deliver) {
      const uint32_t copy = std::min(payload_size, len);
      std::memcpy(buf, payload, copy);
      WriteAddr(from_ptr, from_addr, from_port);
      if (uint8_t* fl = At(fromlen_ptr)) Store32(fl, 16);
      return int(copy);
    }
    // Dropped one, and nothing else is waiting: the same answer as an empty
    // socket. A 0-byte datagram could be parsed from a stale buffer.
    if (!Readable(s.fd, 0)) {
      t_last_error = kWsaEWouldBlock;
      return -1;
    }
  }
}

// Auxiliary UDP packets stay off the title's sockets and can be ignored by old clients.
constexpr uint16_t kUnoPeerPort = 61001;
constexpr std::array<uint8_t, 4> kVoiceHello{'U', 'N', 'V', '1'};
constexpr std::array<uint8_t, 4> kWideVoiceHello{'U', 'N', 'V', '2'};
// Opus at 48 kHz. Older builds ignore it and keep getting one of the two formats above.
constexpr std::array<uint8_t, 4> kOpusVoiceHello{'U', 'N', 'V', '3'};
constexpr size_t kOpusHeader = kOpusVoiceHello.size() + 2;  // and a sequence number
constexpr std::array<uint8_t, 4> kCosmeticsTag{'U', 'N', 'P', '4'};
constexpr size_t kCosmeticsHeader = kCosmeticsTag.size() + 8;
constexpr size_t kMaxGamertagBytes = 15;
constexpr int kVoiceFrameHz = 50;  // One packet per 20 ms.
constexpr SDL_AudioSpec kLegacyVoiceFormat{SDL_AUDIO_S16LE, 1, 16000};
constexpr SDL_AudioSpec kWideVoiceFormat{SDL_AUDIO_S16LE, 1, 24000};
constexpr SDL_AudioSpec kFullVoiceFormat{SDL_AUDIO_S16LE, 1, uno::voice::kRate};
constexpr int kLegacyVoiceBytes = kLegacyVoiceFormat.freq * 2 / kVoiceFrameHz;
constexpr int kWideVoiceBytes = kWideVoiceFormat.freq * 2 / kVoiceFrameHz;
constexpr int kVoiceDatagramCapacity = 1200;
static_assert(kWideVoiceBytes + kWideVoiceHello.size() + kHeaderSize + kRelayHeaderSize <=
              kVoiceDatagramCapacity);
constexpr auto kVoicePeerTimeout = std::chrono::seconds(8);
constexpr auto kVoiceGameplayTimeout = std::chrono::seconds(30);

using VoiceTime = std::chrono::steady_clock::time_point;
using AudioStream = std::unique_ptr<SDL_AudioStream, decltype(&SDL_DestroyAudioStream)>;

struct PeerCosmetics {
  std::string gamertag;
  UnoCosmetics appearance;
  VoiceTime last_seen;
};
std::mutex g_local_cosmetics_mutex;
relay_scope::Owner g_local_cosmetics_owner;
uint64_t g_local_cosmetics = 1;
// Wire snapshots are valid only for the account/epoch whose local journal supplied them.
uint64_t LocalCosmeticsFor(relay_scope::Owner owner) {
  std::lock_guard lock(g_local_cosmetics_mutex);
  return owner && owner == g_local_cosmetics_owner ? g_local_cosmetics : 1;
}
std::mutex g_cosmetics_mutex;
std::unordered_map<uint64_t, PeerCosmetics> g_peer_cosmetics;
std::unordered_set<uint64_t> g_departed_cosmetic_peers;
static_assert(UnoAvatarFrame::kSide == avatar_wire::kSide);
static_assert(avatar_wire::Packet{}.size() + kHeaderSize + kRelayHeaderSize <= kVoiceDatagramCapacity);
struct AvatarPeer {
  avatar_wire::Assembly assembly;
  VoiceTime wants{}, last_seen{}, completed{};
  std::shared_ptr<const UnoAvatarFrame> frame;
};
std::unordered_map<uint64_t, AvatarPeer> g_avatar_peers;
AvatarDemandEpoch g_avatar_demand;
std::optional<avatar_wire::Pixels> g_avatar_outbound;
VoiceTime g_avatar_touched{};
constexpr auto kAvatarTimeout = std::chrono::milliseconds(1200);
constexpr auto kAvatarAcceptTimeout = std::chrono::seconds(3);

void ReceiveAvatar(uint64_t xuid, const avatar_wire::Data& packet, VoiceTime now) {
  using avatar_wire::Kind;
  if (!xuid || (packet.kind != Kind::kReceive && !uno::ShowOtherAvatarsEnabled())) return;
  std::lock_guard lock(g_cosmetics_mutex);
  if (g_departed_cosmetic_peers.contains(xuid)) return;
  auto at = g_avatar_peers.find(xuid);
  if (at == g_avatar_peers.end()) {
    if (g_avatar_peers.size() >= 4 || packet.kind == Kind::kClear) return;
    at = g_avatar_peers.try_emplace(xuid).first;
  }
  auto& peer = at->second;
  peer.last_seen = now;
  if (packet.kind == Kind::kReceive) peer.wants = now;
  if (packet.kind == Kind::kClear && peer.assembly.Clear(packet.frame)) {
    peer.frame.reset();
    peer.completed = {};
  }
  if (packet.kind == Kind::kPixels && peer.assembly.Add(packet) &&
      now - peer.completed >= std::chrono::milliseconds(75)) {
    peer.frame = std::make_shared<const UnoAvatarFrame>(
        UnoAvatarFrame{avatar_wire::Expand(peer.assembly.pixels)});
    peer.completed = now;
  }
}

void SendAvatar(Sock& socket, const std::vector<uint32_t>& tokens,
                VoiceTime now, VoiceTime& next_frame, uint32_t& serial, int& clears) {
  using avatar_wire::Kind;
  if (now < next_frame) return;
  next_frame = now + std::chrono::milliseconds(135);
  avatar_wire::Packet packet{};
  std::optional<avatar_wire::Pixels> frame;
  std::vector<std::pair<uint32_t,uint64_t>> peers;
  for (const uint32_t token : tokens) {
    Peer peer;
    if (LookupToken(token, &peer)) peers.emplace_back(token, peer.addr.Xuid());
  }
  std::unordered_map<uint64_t,unsigned> counts;
  for (const auto& pair : peers) ++counts[pair.second];
  std::erase_if(peers, [&](const auto& pair){ return !pair.second || counts[pair.second] != 1; });
  {
    std::lock_guard lock(g_cosmetics_mutex);
    std::erase_if(g_avatar_peers, [&](const auto& entry) {
      return now - entry.second.last_seen >= kVoicePeerTimeout;
    });
    std::erase_if(peers, [&](const auto& pair) {
      if (g_departed_cosmetic_peers.contains(pair.second)) return true;
      const auto found = g_avatar_peers.find(pair.second);
      return found == g_avatar_peers.end() || now - found->second.wants >= kAvatarAcceptTimeout;
    });
    // The same validated, unique and opted-in peer set used for SendDatagram
    // determines whether any new local portrait sampling is needed at all.
    g_avatar_demand.SetWanted(!peers.empty());
    if(peers.empty()) {g_avatar_outbound.reset();g_avatar_touched={};}
    else if(now-g_avatar_touched<kAvatarTimeout)frame=g_avatar_outbound;
  }
  if (!frame && !clears) return;
  if (frame) clears = 3;
  else --clears;
  if (++serial == 0) ++serial;
  for (size_t i=0; i<(frame ? avatar_wire::kChunks : 1); ++i) {
    const auto bytes = avatar_wire::Write(packet, frame ? Kind::kPixels : Kind::kClear,
                                           serial, i, frame ? &*frame : nullptr);
    for (const auto& [token, xuid] : peers) {
      (void)xuid;
      SendDatagram(socket, packet.data(), static_cast<uint32_t>(bytes), {kUnoPeerPort, token});
    }
  }
}
std::mutex g_voice_mutes_mutex;
std::unordered_set<uint64_t> g_voice_mutes;
std::mutex g_hidden_video_mutex;
std::unordered_set<uint64_t> g_hidden_video;

// When each player was last heard talking; 0 is this player.
std::mutex g_talking_mutex;
std::unordered_map<uint64_t, std::chrono::steady_clock::time_point> g_talking;
void MarkTalking(uint64_t xuid) {
  std::lock_guard lock(g_talking_mutex);
  g_talking[xuid] = std::chrono::steady_clock::now();
}

struct VoicePeer {
  VoiceTime last_hello{};
  VoiceTime last_wide_hello{};
  VoiceTime last_opus_hello{};
  uno::voice::Receiver receiver;
  // Brings an older build's 16 or 24 kHz voice up to 48 kHz.
  AudioStream upsample{nullptr, &SDL_DestroyAudioStream};
  bool upsample_wide = false;

  bool SupportsWide(VoiceTime now) const { return now - last_wide_hello < kVoicePeerTimeout; }
  bool SupportsOpus(VoiceTime now) const { return now - last_opus_hello < kVoicePeerTimeout; }
};

std::vector<uint32_t> RecentUnoPeers(const Kid& kid, VoiceTime now) {
  std::vector<uint32_t> tokens;
  std::lock_guard lock(g_peers_mutex);
  for (const auto& [token, peer] : g_peers) {
    if (peer.kid == kid && peer.addr.Xuid() &&
        now - peer.voice_last_game_packet < kVoiceGameplayTimeout) tokens.push_back(token);
  }
  return tokens;
}

AudioStream OpenVoiceAudio(SDL_AudioDeviceID device, const SDL_AudioSpec& format) {
  AudioStream stream{SDL_OpenAudioDeviceStream(device, &format, nullptr, nullptr),
                     &SDL_DestroyAudioStream};
  if (stream && !SDL_ResumeAudioStreamDevice(stream.get())) stream.reset();
  return stream;
}

bool HearPcm(VoicePeer& peer, const uint8_t* data, bool wide) {
  if (!peer.upsample || peer.upsample_wide != wide) {
    peer.upsample.reset(SDL_CreateAudioStream(wide ? &kWideVoiceFormat : &kLegacyVoiceFormat, &kFullVoiceFormat));
    peer.upsample_wide = wide;
  }
  if (!peer.upsample ||
      !SDL_PutAudioStreamData(peer.upsample.get(), data, wide ? kWideVoiceBytes : kLegacyVoiceBytes))
    return false;
  std::array<int16_t, uno::voice::kFrame * 2> pcm;
  const int bytes = SDL_GetAudioStreamData(peer.upsample.get(), pcm.data(), int(pcm.size() * 2));
  return bytes > 0 && peer.receiver.Samples({pcm.data(), size_t(bytes) / 2});
}

void ReceiveUnoPeerPackets(Sock& socket, const Kid& current, const std::vector<uint32_t>& tokens,
                           std::unordered_map<uint32_t, VoicePeer>& voice, VoiceTime now,
                           const std::vector<uint32_t>& voice_tokens, uint64_t account,
                           std::unordered_map<uint64_t, std::pair<std::string, VoiceTime>>& recorded_peers) {
  for (int frame = 0; frame < 24; ++frame) {
    std::array<uint8_t, kVoiceDatagramCapacity> buffer;
    sockaddr_in source{};
    socklen_t source_size = sizeof(source);
    const int bytes = int(recvfrom(socket.fd, reinterpret_cast<char*>(buffer.data()),
                                   static_cast<int>(buffer.size()), 0,
                                   reinterpret_cast<sockaddr*>(&source), &source_size));
    if (bytes <= 0 || !socket.peer_owner.Matches(live::Identity())) return;
    const auto* payload = buffer.data();
    size_t size = bytes;
    const bool relayed = size >= kRelayHeaderSize && std::memcmp(payload, "RXRL", 4) == 0;
    if (relayed) {
      const auto relay = CurrentRelay();
      if (!relay.ok || source.sin_addr.s_addr != relay.addr.sin_addr.s_addr ||
          source.sin_port != relay.addr.sin_port) continue;
      payload += kRelayHeaderSize;
      size -= kRelayHeaderSize;
    }
    XnAddr sender;
    Kid kid{};
    uint32_t sequence = 0;
    uint16_t port = 0;
    const auto header = ParseHeader(payload, size, &sender, &kid, &sequence, &port);
    if (!header || kid != current || port != kUnoPeerPort) continue;
    payload += header;
    size -= header;
    if (size < kVoiceHello.size()) continue;
    if (avatar_wire::IsAvatar({payload,size})) {
      avatar_wire::Data data{};
      if (!avatar_wire::Read({payload,size},data)) continue;
      for (uint32_t token : tokens) {
        Peer known;
        if (!LookupToken(token, &known) || known.kid != current ||
            !sender.SameMachine(known.addr) || sender.Xuid() != known.addr.Xuid()) continue;
        if (!relayed && (!known.observed_ip || source.sin_addr.s_addr != known.observed_ip)) continue;
        ReceiveAvatar(known.addr.Xuid(), data, now);
        break;
      }
      continue;
    }
    const bool cosmetics = std::equal(kCosmeticsTag.begin(), kCosmeticsTag.end(), payload);
    if (cosmetics) {
      if (size <= kCosmeticsHeader || size > kCosmeticsHeader + kMaxGamertagBytes ||
          !payload[4] || payload[4] > 100 || payload[7] > 11 || payload[8] > payload[7] ||
          payload[9] > 1 || payload[10] > 254 || payload[11] >= kUnoNameplateCount ||
          (payload[11] < kUnoNameplatePrestige.size() && kUnoNameplatePrestige[payload[11]] > payload[7]) ||
          (payload[7] == 11 && payload[4] != 100) ||
          (payload[6] >= 7 && payload[6] <= 17 && payload[7] < payload[6] - 6)) continue;
    } else if (voice_tokens.empty()) {
      continue;
    }
    const bool wide = std::equal(kWideVoiceHello.begin(), kWideVoiceHello.end(), payload);
    const bool coded = std::equal(kOpusVoiceHello.begin(), kOpusVoiceHello.end(), payload);
    if (!cosmetics && !wide && !coded && !std::equal(kVoiceHello.begin(), kVoiceHello.end(), payload)) continue;
    const auto frame_bytes = wide ? kWideVoiceBytes : kLegacyVoiceBytes;
    if (!cosmetics && size != kVoiceHello.size() &&
        (coded ? size <= kOpusHeader || size > kOpusHeader + uno::voice::kMaxOpus
               : size != kVoiceHello.size() + frame_bytes)) continue;

    for (uint32_t token : tokens) {
      Peer known;
      if (!LookupToken(token, &known) || !sender.SameMachine(known.addr) ||
          sender.Xuid() != known.addr.Xuid()) continue;
      if (!relayed && known.observed_ip && source.sin_addr.s_addr != known.observed_ip) continue;
      if (!cosmetics &&
          std::find(voice_tokens.begin(), voice_tokens.end(), token) == voice_tokens.end()) continue;
      if (IsDuplicate(token, sequence)) break;
      if (cosmetics) {
        std::string gamertag(reinterpret_cast<const char*>(payload + kCosmeticsHeader),
                             size - kCosmeticsHeader);
        if (std::none_of(gamertag.begin(), gamertag.end(), [](unsigned char c) { return c < ' '; })) {
          const auto xuid = known.addr.Xuid();
          {
            std::lock_guard lock(g_cosmetics_mutex);
            if (g_departed_cosmetic_peers.contains(xuid)) break;
            g_peer_cosmetics[xuid] = {
                gamertag, {payload[4], payload[5], payload[6], payload[7], payload[8], payload[10], payload[11]},
                now};
          }
          // Use only peers bound to this online session and its observed address/relay.
          // Ordinary heartbeats do not create repeat entries; returning peers do.
          if (known.kid == current && (relayed || known.observed_ip) &&
              uno::recent_players::IsOnlineXuid(account) && uno::recent_players::IsOnlineXuid(xuid) &&
              xuid != account && uno::recent_players::ValidTag(gamertag)) {
            if (!recorded_peers.contains(xuid) && recorded_peers.size() >= uno::recent_players::History::kLimit) {
              const auto oldest = std::min_element(recorded_peers.begin(), recorded_peers.end(),
                  [](const auto& a, const auto& b) { return a.second.second < b.second.second; });
              recorded_peers.erase(oldest);
            }
            if (uno::recent_players::ObservePresence(recorded_peers[xuid], gamertag, now))
              uno::recent_players::Store().Observe(account, xuid, gamertag, std::time(nullptr));
          }
        }
        break;
      }
      auto& peer = voice[token];
      if (size == kVoiceHello.size()) {
        peer.last_hello = now;
        if (wide) peer.last_wide_hello = now;
        if (coded) peer.last_opus_hello = now;
      } else if (!UnoVoiceMuted(known.addr.Xuid()) && now - peer.last_hello < kVoicePeerTimeout) {
        bool talking = false;
        if (coded) {
          if (peer.SupportsOpus(now))
            talking = peer.receiver.Opus(uint16_t(payload[4] | payload[5] << 8),
                                         {payload + kOpusHeader, size - kOpusHeader});
        } else if (!wide || peer.SupportsWide(now)) {
          talking = HearPcm(peer, payload + kVoiceHello.size(), wide);
        }
        if (talking) MarkTalking(known.addr.Xuid());
      }
      break;
    }
  }
}

void UnoPeerWorker(std::stop_token stop, Kid kid, relay_scope::Owner owner) {
  struct ClearAvatarDemandOnExit {
    ~ClearAvatarDemandOnExit(){std::lock_guard lock(g_cosmetics_mutex);g_peer_cosmetics.clear();g_departed_cosmetic_peers.clear();g_avatar_peers.clear();g_avatar_demand.Reset();g_avatar_outbound.reset();g_avatar_touched={};}
  } clear_avatar_demand;
  if(!owner.Matches(live::Identity())) return;
  EnsureWinsock();
  struct AudioSubsystem {
    bool ready;
    ~AudioSubsystem() { if (ready) SDL_QuitSubSystem(SDL_INIT_AUDIO); }
  } audio{false};
  Sock socket;
  socket.peer_owner=owner;
  socket.fd = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (socket.fd == kBadNative) return;
  const auto close_socket = std::unique_ptr<Sock, void(*)(Sock*)>{
      &socket, [](Sock* handle) { CloseNative(handle->fd); }};
  socket.title_port = kUnoPeerPort;
  socket.host_port = static_cast<uint16_t>(kUnoPeerPort + PortOffset());
  SetNonBlocking(socket.fd, true);
  const auto address = Native(htonl(INADDR_ANY), socket.host_port);
  if (bind(socket.fd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
    REXSYS_WARN("UNO could not bind its auxiliary match port ({})", NativeError());
    return;
  }

  std::unordered_map<uint32_t, VoicePeer> voice;
  AudioStream capture{nullptr, &SDL_DestroyAudioStream};
  AudioStream legacy{nullptr, &SDL_DestroyAudioStream};
  AudioStream wide{nullptr, &SDL_DestroyAudioStream};
  AudioStream speaker{nullptr, &SDL_DestroyAudioStream};
  std::unique_ptr<uno::voice::Sender> sender;
  std::vector<int16_t> heard_frame;
  std::array<uint8_t, kOpusHeader + uno::voice::kMaxOpus> opus_packet;
  std::copy(kOpusVoiceHello.begin(), kOpusVoiceHello.end(), opus_packet.begin());
  uint16_t opus_sequence = 0;
  VoiceTime talk_until{}, next_speaker_try{};
  VoiceTime next_hello{}, next_register{}, next_capture_try{}, next_avatar_frame{};
  uint64_t last_sent_appearance = 0;
  const uint64_t recent_account = owner.xuid;
  std::unordered_map<uint64_t, std::pair<std::string, VoiceTime>> recorded_recent_peers;
  uint32_t avatar_serial = 0;
  int avatar_clears = 0;
  std::array<uint8_t, kWideVoiceHello.size() + kWideVoiceBytes> wide_packet;
  std::array<uint8_t, kVoiceHello.size() + kLegacyVoiceBytes> legacy_packet;
  std::copy(kWideVoiceHello.begin(), kWideVoiceHello.end(), wide_packet.begin());
  std::copy(kVoiceHello.begin(), kVoiceHello.end(), legacy_packet.begin());
  while (!stop.stop_requested()) {
    const auto profile = live::Identity();
    if (!owner.Matches(profile)) break;
    const auto now = std::chrono::steady_clock::now();
    const auto tokens = RecentUnoPeers(kid, now);
    const bool voice_configured = voice015::settings.voice_chat.Get();
    if (voice_configured && !audio.ready && now >= next_capture_try) {
      audio.ready = SDL_InitSubSystem(SDL_INIT_AUDIO);
      if (audio.ready) {
        wide.reset(SDL_CreateAudioStream(&kFullVoiceFormat, &kWideVoiceFormat));
        legacy.reset(SDL_CreateAudioStream(&kFullVoiceFormat, &kLegacyVoiceFormat));
        sender = std::make_unique<uno::voice::Sender>();
      }
      next_capture_try = audio.ready ? VoiceTime{} : now + std::chrono::seconds(3);
    }
    const bool voice_enabled = audio.ready && voice_configured;
    auto voice_tokens = voice_enabled ? tokens : std::vector<uint32_t>{};
    if (voice015::settings.voice_friends_only.Get()) {
      std::erase_if(voice_tokens, [&](uint32_t token) {
        Peer peer;
        if (!LookupToken(token, &peer)) return true;
        return !live::HasFriend(profile,peer.addr.Xuid());
      });
    }
    const auto allowed_voice = [&](uint32_t token) {
      return std::find(voice_tokens.begin(), voice_tokens.end(), token) != voice_tokens.end();
    };
    std::erase_if(voice, [&](const auto& item) {
      return !allowed_voice(item.first) || now - item.second.last_hello >= kVoicePeerTimeout;
    });
    const int volume = voice_enabled ? std::clamp(voice015::settings.voice_chat_volume.Get(), 0, 100) : 0;
    if (now >= next_register) {
      const Relay relay = CurrentRelay();
      if (relay.ok && relay.owner==owner) RegisterWithRelay(socket.fd, socket.title_port, relay);
      next_register = now + std::chrono::seconds(4);
    }
    const bool heartbeat_due = now >= next_hello;
    const auto appearance = LocalCosmeticsFor(owner);
    const bool changed_appearance = appearance != last_sent_appearance;
    if (heartbeat_due || (changed_appearance && !tokens.empty())) {
      const auto display=live::Display();
      if(!owner.Matches(display.identity)) break;
      const auto gamertag = std::string_view(display.gamertag).substr(0, kMaxGamertagBytes);
      std::array<uint8_t, kCosmeticsHeader + kMaxGamertagBytes> packet{};
      std::copy(kCosmeticsTag.begin(), kCosmeticsTag.end(), packet.begin());
      packet[4] = uint8_t(appearance);
      packet[5] = uint8_t(appearance >> 8);
      packet[6] = uint8_t(appearance >> 16);
      packet[7] = uint8_t(appearance >> 24);
      packet[8] = uint8_t(appearance >> 32);
      packet[9] = 0;  // Reserved for wire compatibility with older peers.
      packet[10] = uint8_t(appearance >> 48);
      packet[11] = uint8_t(appearance >> 56);
      std::copy(gamertag.begin(), gamertag.end(), packet.begin() + kCosmeticsHeader);
      avatar_wire::Packet avatar_hello{};
      const size_t avatar_hello_len = avatar_wire::Write(avatar_hello, avatar_wire::Kind::kReceive);
      for (uint32_t token : tokens) {
        if (heartbeat_due && uno::ShowOtherAvatarsEnabled())
          SendDatagram(socket, avatar_hello.data(), static_cast<uint32_t>(avatar_hello_len), {kUnoPeerPort, token});
        if (!gamertag.empty()) {
          SendDatagram(socket, packet.data(), static_cast<uint32_t>(kCosmeticsHeader + gamertag.size()),
                       {kUnoPeerPort, token});
        }
        if (heartbeat_due && allowed_voice(token)) {
          SendDatagram(socket, kVoiceHello.data(), static_cast<uint32_t>(kVoiceHello.size()),
                       {kUnoPeerPort, token});
          SendDatagram(socket, kWideVoiceHello.data(), static_cast<uint32_t>(kWideVoiceHello.size()),
                       {kUnoPeerPort, token});
          SendDatagram(socket, kOpusVoiceHello.data(), static_cast<uint32_t>(kOpusVoiceHello.size()),
                       {kUnoPeerPort, token});
        }
      }
      if (!tokens.empty()) last_sent_appearance = appearance;
      if (heartbeat_due) {
        std::lock_guard lock(g_cosmetics_mutex);
        std::erase_if(g_peer_cosmetics, [&](const auto& item) {
          return now - item.second.last_seen >= kVoicePeerTimeout;
        });
        next_hello = now + std::chrono::seconds(1);
      }
    }
    if(!owner.Matches(live::Identity())) break;
    ReceiveUnoPeerPackets(socket, kid, tokens, voice, now, voice_tokens,
                          recent_account, recorded_recent_peers);
    SendAvatar(socket, tokens, now, next_avatar_frame, avatar_serial, avatar_clears);

    const bool ready = voice_enabled && std::any_of(voice.begin(), voice.end(), [&](const auto& entry) {
      return now - entry.second.last_hello < kVoicePeerTimeout;
    });
    const bool open_mic = true;
    const bool transmit = ready && sender && (open_mic || voice015::PttHeld());
    if (!transmit) {
      capture.reset();
      if (legacy) SDL_ClearAudioStream(legacy.get());
      if (wide) SDL_ClearAudioStream(wide.get());
      if (sender) sender->Reset();
    }
    if (transmit && !capture && now >= next_capture_try) {
      capture = OpenVoiceAudio(SDL_AUDIO_DEVICE_DEFAULT_RECORDING, kFullVoiceFormat);
      if (!capture) next_capture_try = now + std::chrono::seconds(3);
    }
    // Play everyone together, and show the echo canceller exactly what is played.
    if (ready && volume && sender) {
      if (!speaker && now >= next_speaker_try) {
        speaker = OpenVoiceAudio(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, kFullVoiceFormat);
        next_speaker_try = now + std::chrono::seconds(3);
      }
      while (speaker && SDL_GetAudioStreamQueued(speaker.get()) < uno::voice::kTick * 2 * 4) {
        std::array<int32_t, uno::voice::kTick> mix{};
        for (auto& [token, peer] : voice) {
          Peer address;
          if (LookupToken(token, &address) && !UnoVoiceMuted(address.addr.Xuid())) peer.receiver.Mix(mix.data());
        }
        std::array<int16_t, uno::voice::kTick> out;
        for (size_t i = 0; i < out.size(); ++i)
          out[i] = int16_t(std::clamp(mix[i] * volume / 100, -32768, 32767));
        sender->Heard(out.data());
        if (!SDL_PutAudioStreamData(speaker.get(), out.data(), int(out.size() * 2))) break;
      }
    } else {
      speaker.reset();
    }
    if (capture) {
      std::array<int16_t, uno::voice::kFrame * 2> raw;
      for (int bytes; (bytes = SDL_GetAudioStreamData(capture.get(), raw.data(), int(raw.size() * 2))) > 0;)
        sender->Captured({raw.data(), size_t(bytes) / 2});
    }
    while (capture && sender->Take(heard_frame)) {
      const bool speaking = uno::voice::Speaking(heard_frame);
      if (speaking) {
        talk_until = now + std::chrono::milliseconds(400);
        MarkTalking(0);
      }
      // An open microphone sends only while there is something to hear.
      if (open_mic && !voice015::PttHeld() && now >= talk_until) continue;
      const size_t coded = sender->Encode(heard_frame, std::span(opus_packet).subspan(kOpusHeader));
      ++opus_sequence;
      opus_packet[4] = uint8_t(opus_sequence);
      opus_packet[5] = uint8_t(opus_sequence >> 8);
      const int frame_bytes = int(heard_frame.size() * 2);
      const bool have_wide = wide && SDL_PutAudioStreamData(wide.get(), heard_frame.data(), frame_bytes) &&
          SDL_GetAudioStreamAvailable(wide.get()) >= kWideVoiceBytes &&
          SDL_GetAudioStreamData(wide.get(), wide_packet.data() + kWideVoiceHello.size(), kWideVoiceBytes) ==
              kWideVoiceBytes;
      const bool have_legacy = legacy && SDL_PutAudioStreamData(legacy.get(), heard_frame.data(), frame_bytes) &&
          SDL_GetAudioStreamAvailable(legacy.get()) >= kLegacyVoiceBytes &&
          SDL_GetAudioStreamData(legacy.get(), legacy_packet.data() + kVoiceHello.size(), kLegacyVoiceBytes) ==
              kLegacyVoiceBytes;
      for (const auto& [token, peer] : voice) {
        if (now - peer.last_hello >= kVoicePeerTimeout) continue;
        if (peer.SupportsOpus(now)) {
          if (coded)
            SendDatagram(socket, opus_packet.data(), static_cast<uint32_t>(kOpusHeader + coded),
                         {kUnoPeerPort, token});
        } else if (peer.SupportsWide(now)) {
          if (have_wide)
            SendDatagram(socket, wide_packet.data(), static_cast<uint32_t>(wide_packet.size()),
                         {kUnoPeerPort, token});
        } else if (have_legacy) {
          SendDatagram(socket, legacy_packet.data(), static_cast<uint32_t>(legacy_packet.size()),
                       {kUnoPeerPort, token});
        }
      }
    }
    // No current peers means no voice frames to service. Keep the active
    // match cadence, but avoid waking 100 times/s waiting for the first peer.
    std::this_thread::sleep_for(std::chrono::milliseconds(relay_scope::PeerPollMilliseconds(!tokens.empty())));
  }
}

std::mutex g_voice_mutex;
std::jthread g_voice_worker;
Kid g_voice_session{};
// ----------------------------------------------------- overlapped (TCP) --

// Completes overlapped requests: XOVERLAPPED is InternalLow (status),
// InternalHigh (bytes), InternalContext, hEvent, ...
void FinishOverlapped(const Overlapped& o) {
  uint8_t* ov = At(o.guest);
  if (!ov) return;
  Store32(ov + 0, o.error ? o.error : 0);
  Store32(ov + 4, o.bytes);
  const uint32_t event = Load32(ov + 0xC);
  if (event) {
    if (auto* rt=REX_RUNTIME()) { rex::kernel::Pinned<rex::kernel::IGuestEvent> ev(rt->GetObjectTable().Get(event)); if(ev)ev->Set(); }
  }
}

// Tries to make progress on a socket's oldest overlapped request.
bool PumpOverlapped(Sock& s) {
  std::lock_guard lock(s.io_mutex);
  if (s.pending.empty()) return false;
  Overlapped& o = *s.pending.front();
  if (o.send) {
    const int n = int(send(s.fd, reinterpret_cast<const char*>(o.data.data()), int(o.data.size()), kSendFlags));
    if (n < 0) {
      const uint32_t e = NativeError();
      if (e == kWsaEWouldBlock) return false;
      o.error = e;
    } else {
      o.bytes = uint32_t(n);
    }
  } else {
    uint32_t total = 0;
    for (auto& b : o.buffers) total += b.second;
    std::vector<uint8_t> tmp(total);
    const int n = int(recv(s.fd, reinterpret_cast<char*>(tmp.data()), int(total), 0));
    if (n < 0) {
      const uint32_t e = NativeError();
      if (e == kWsaEWouldBlock) return false;
      o.error = e;
    } else {
      uint32_t at = 0;
      for (auto& b : o.buffers) {
        const uint32_t c = std::min(b.second, uint32_t(n) - at);
        if (c) std::memcpy(At(b.first), tmp.data() + at, c);
        at += c;
      }
      o.bytes = uint32_t(n);
    }
  }
  o.done = true;
  FinishOverlapped(o);
  s.pending.pop_front();
  return true;
}

// Background completion of overlapped TCP I/O.
void OverlappedThread() {
  for (;;) {
    std::vector<std::shared_ptr<Sock>> busy;
    {
      std::lock_guard lock(g_socks_mutex);
      for (auto& [h, s] : g_socks) {
        std::lock_guard io(s->io_mutex);
        if (!s->pending.empty()) busy.push_back(s);
      }
    }
    if (busy.empty()) {
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
      continue;
    }
    fd_set rd, wr;
    FD_ZERO(&rd);
    FD_ZERO(&wr);
    native_t top = 0;
    for (auto& s : busy) {
      std::lock_guard io(s->io_mutex);
      if (s->pending.empty()) continue;
      FD_SET(s->fd, s->pending.front()->send ? &wr : &rd);
      top = std::max(top, s->fd);
    }
    timeval tv{0, 20000};
    select(int(top) + 1, &rd, &wr, nullptr, &tv);
    for (auto& s : busy) {
      while (PumpOverlapped(*s)) {
      }
    }
  }
}

void EnsureOverlappedThread() {
  static std::once_flag once;
  std::call_once(once, [] { std::thread(OverlappedThread).detach(); });
}

// ------------------------------------------------------------- select --

struct FdSet {
  std::vector<uint32_t> handles;
  void Load(uint32_t ptr) {
    handles.clear();
    const uint8_t* p = At(ptr);
    if (!p) return;
    const uint32_t count = std::min<uint32_t>(Load32(p), 64);
    for (uint32_t i = 0; i < count; ++i) handles.push_back(Load32(p + 4 + i * 4));
  }
  void Store(uint32_t ptr, const std::vector<uint32_t>& ready) const {
    uint8_t* p = At(ptr);
    if (!p) return;
    Store32(p, uint32_t(ready.size()));
    for (size_t i = 0; i < ready.size(); ++i) Store32(p + 4 + i * 4, ready[i]);
  }
};

}  // namespace

// --------------------------------------------------------------- public --

void XnAddr::Read(const uint8_t* g) {
  std::memcpy(&ina, g, 4);
  std::memcpy(&ina_online, g + 4, 4);
  port_online = uint16_t((g[8] << 8) | g[9]);
  std::memcpy(enet, g + 10, 6);
  std::memcpy(online, g + 16, 20);
}

void XnAddr::Write(uint8_t* g) const {
  std::memcpy(g, &ina, 4);
  std::memcpy(g + 4, &ina_online, 4);
  g[8] = uint8_t(port_online >> 8);
  g[9] = uint8_t(port_online);
  std::memcpy(g + 10, enet, 6);
  std::memcpy(g + 16, online, 20);
}

bool XnAddr::SameMachine(const XnAddr& o) const {
  return port_online == o.port_online && std::memcmp(enet, o.enet, 6) == 0;
}

uint64_t XnAddr::Xuid() const {
  if (std::memcmp(online, "RXLV", 4) != 0) return 0;
  uint64_t x = 0;
  for (int i = 0; i < 8; ++i) x = (x << 8) | online[4 + i];
  return x;
}

uint16_t PortOffset() {
  std::lock_guard lock(g_offset_mutex);
  if (g_offset_resolved) return g_offset;
  g_offset_resolved = true;
  EnsureWinsock();
  for (uint16_t slot = 0; slot < kSlotCount; ++slot) {
    const uint16_t offset = uint16_t(slot * kSlotStride);
    const native_t a = ReservePort(uint16_t(kBasePort - 1 + offset));
    const native_t b = a == kBadNative ? kBadNative : ReservePort(uint16_t(kBasePort + offset));
    // Another recomp running here may hold the side port of this slot (its own sit ten apart).
    const native_t side = ReservePort(uint16_t(kUnoPeerPort + offset));
    const bool side_free = side != kBadNative;
    if (side_free) CloseNative(side);
    if (a != kBadNative && b != kBadNative && side_free) {
      g_reservations[uint16_t(kBasePort - 1 + offset)] = a;
      g_reservations[uint16_t(kBasePort + offset)] = b;
      g_offset = offset;
      REXSYS_INFO("Rexglue Guide: System Link port offset {} (slot {})", offset, slot);
      return g_offset;
    }
    if (a != kBadNative) CloseNative(a);
    if (b != kBadNative) CloseNative(b);
  }
  REXSYS_WARN("Rexglue Guide: every System Link port slot is taken; using offset 0");
  return g_offset;
}

XnAddr LocalXnAddr() {
  XnAddr a;
  const uint32_t lan = LanAddress();
  a.ina = lan ? lan : htonl(INADDR_LOOPBACK);
  const auto live = live::Snapshot();
  if (!live.public_ip.empty()) inet_pton(AF_INET, live.public_ip.c_str(), &a.ina_online);
  a.port_online = uint16_t(kBasePort + PortOffset());
  // Locally administered MAC, unique per machine and port slot.
  const uint64_t mac = MachineHash() ^ (uint64_t(PortOffset()) * 0xD1B54A32D192ED03ULL);
  for (int i = 0; i < 6; ++i) a.enet[i] = uint8_t(mac >> (i * 8));
  a.enet[0] = uint8_t((a.enet[0] & 0xFC) | 0x02);
  // The RexLiveless account, so peers can tell who an address belongs to.
  if (live.signed_in) {
    std::memcpy(a.online, "RXLV", 4);
    for (int i = 0; i < 8; ++i) a.online[4 + i] = uint8_t(live.me.xuid >> (56 - 8 * i));
    if (REX_RUNTIME() && REX_RUNTIME()->GetTitleID() == 0x584107F3)
      uno_online_wire::MarkCurrentRules(a.online);
  }
  return a;
}

void SetUnoCosmetics(UnoCosmetics appearance, const AccountIdentity& identity) {
  std::lock_guard lock(g_local_cosmetics_mutex);
  g_local_cosmetics_owner = relay_scope::Owner::Capture(identity);
  g_local_cosmetics = uint64_t(appearance.level) | (uint64_t(appearance.badge) << 8) |
                              (uint64_t(appearance.frame) << 16) | (uint64_t(appearance.prestige) << 24) |
                              (uint64_t(appearance.prestige_badge) << 32) |
                              (uint64_t(appearance.country_flag) << 48) |
                              (uint64_t(appearance.nameplate) << 56);
}

uint64_t UnoAvatarDemandEpoch(){return g_avatar_demand.Current();}
bool PublishUnoAvatar(uint64_t demand_epoch,std::span<const uint8_t> rgba, unsigned width, unsigned height) {
  std::lock_guard lock(g_cosmetics_mutex);
  if(!g_avatar_demand.Accept(demand_epoch))return false;
  avatar_wire::Pixels pixels{};
  if (!avatar_wire::Pack(rgba, width, height, pixels)) {
    g_avatar_outbound.reset();
    return false;
  }
  g_avatar_outbound = std::move(pixels);
  g_avatar_touched = std::chrono::steady_clock::now();
  return true;
}

void ClearUnoAvatar() {
  std::lock_guard lock(g_cosmetics_mutex);
  g_avatar_outbound.reset();
  g_avatar_touched = {};
}

std::shared_ptr<const UnoAvatarFrame> FindUnoPeerAvatar(uint64_t xuid) {
  if (!xuid || !uno::ShowOtherAvatarsEnabled()) return {};
  std::lock_guard lock(g_cosmetics_mutex);
  const auto it = g_avatar_peers.find(xuid);
  if (it == g_avatar_peers.end() || std::chrono::steady_clock::now() -
      it->second.completed >= kAvatarTimeout) return {};
  return it->second.frame;
}

void SetUnoCosmeticMember(uint64_t xuid, bool present) {
  if (!xuid) return;
  std::lock_guard lock(g_cosmetics_mutex);
  if (present) {
    if (g_departed_cosmetic_peers.erase(xuid)) g_peer_cosmetics.erase(xuid);
  } else {
    g_peer_cosmetics.erase(xuid);
    g_departed_cosmetic_peers.insert(xuid);
    g_avatar_peers.erase(xuid);
  }
}

std::array<std::optional<UnoPeerPresentation>, 4> SnapshotUnoPeerPresentation(
    const std::array<std::string_view, 4>& seat_tags) {
  std::array<std::optional<UnoPeerPresentation>, 4> result{};
  std::array<bool, 4> ambiguous{};
  // Local/AI/duplicate seat labels never select a remote peer.
  for (size_t i = 0; i < seat_tags.size(); ++i) {
    ambiguous[i] = seat_tags[i].empty() ||
        std::count(seat_tags.begin(), seat_tags.end(), seat_tags[i]) != 1;
  }
  if (std::all_of(ambiguous.begin(), ambiguous.end(), [](bool v){ return v; })) return result;
  const bool show_avatars = uno::ShowOtherAvatarsEnabled();
  const auto now = std::chrono::steady_clock::now();
  std::lock_guard lock(g_cosmetics_mutex);
  for (const auto& [xuid, peer] : g_peer_cosmetics) {
    if (!xuid || now - peer.last_seen >= kVoicePeerTimeout) continue;
    for (size_t i = 0; i < seat_tags.size(); ++i) {
      if (ambiguous[i] || peer.gamertag != seat_tags[i]) continue;
      if (result[i]) {
        result[i].reset();
        ambiguous[i] = true;
        continue;
      }
      UnoPeerPresentation view{xuid, peer.appearance, {}};
      if (show_avatars) {
        const auto a = g_avatar_peers.find(xuid);
        if (a != g_avatar_peers.end() && now - a->second.completed < kAvatarTimeout)
          view.avatar = a->second.frame;
      }
      result[i] = std::move(view);
    }
  }
  return result;
}

std::optional<UnoCosmetics> FindUnoCosmetics(std::string_view gamertag) {
  std::optional<UnoCosmetics> appearance;
  const auto now = std::chrono::steady_clock::now();
  std::lock_guard lock(g_cosmetics_mutex);
  for (const auto& [xuid, peer] : g_peer_cosmetics) {
    if (peer.gamertag != gamertag || now - peer.last_seen >= kVoicePeerTimeout) continue;
    if (appearance) return std::nullopt;
    appearance = peer.appearance;
  }
  return appearance;
}

std::optional<UnoCosmetics> FindUnoCosmeticsForXuid(uint64_t xuid) {
   if (!xuid) return {};
   const auto now = std::chrono::steady_clock::now();
   std::lock_guard lock(g_cosmetics_mutex);
   const auto peer = g_peer_cosmetics.find(xuid);
   if (peer == g_peer_cosmetics.end() || now - peer->second.last_seen >= kVoicePeerTimeout) return {};
   return peer->second.appearance;
}

std::string UnoPeerGamertag(uint64_t xuid) {
  std::lock_guard lock(g_cosmetics_mutex);
  const auto peer = g_peer_cosmetics.find(xuid);
  if (peer == g_peer_cosmetics.end() ||
      std::chrono::steady_clock::now() - peer->second.last_seen >= kVoicePeerTimeout) return {};
  return peer->second.gamertag;
}

std::optional<uint64_t> UnoPeerXuid(std::string_view gamertag) {
  std::lock_guard lock(g_cosmetics_mutex);
  const auto now = std::chrono::steady_clock::now();
  std::optional<uint64_t> result;
  for (const auto& [xuid, peer] : g_peer_cosmetics) {
    if (!xuid || peer.gamertag != gamertag || now - peer.last_seen >= kVoicePeerTimeout) continue;
    if (result) return std::nullopt;
    result = xuid;
  }
  return result;
}

bool UnoTalking(uint64_t xuid) {
  std::lock_guard lock(g_talking_mutex);
  const auto found = g_talking.find(xuid);
  return found != g_talking.end() &&
         std::chrono::steady_clock::now() - found->second < std::chrono::milliseconds(350);
}
bool UnoVoiceMuted(uint64_t xuid) {
  std::lock_guard lock(g_voice_mutes_mutex);
  return g_voice_mutes.contains(xuid);
}

void SetUnoVoiceMuted(uint64_t xuid, bool muted) {
  if (!xuid) return;
  std::lock_guard lock(g_voice_mutes_mutex);
  if (muted) g_voice_mutes.insert(xuid);
  else g_voice_mutes.erase(xuid);
}

bool UnoVideoHidden(uint64_t xuid) {
  std::lock_guard lock(g_hidden_video_mutex);
  return g_hidden_video.contains(xuid);
}

void SetUnoVideoHidden(uint64_t xuid, bool hidden) {
  if (!xuid) return;
  std::lock_guard lock(g_hidden_video_mutex);
  if (hidden) g_hidden_video.insert(xuid);
  else g_hidden_video.erase(xuid);
}

void StartUnoPeerFeatures(const std::array<uint8_t, 8>& kid) {
  if ((kid[0] & 0xF0) != 0x80) return;
  const auto owner=relay_scope::Owner::Capture(live::Identity());
  if(!owner) return;
  std::lock_guard lock(g_voice_mutex);
  if (g_voice_worker.joinable() && g_voice_session == kid) return;
  g_voice_worker = std::jthread{};
  {
    std::lock_guard cosmetics_lock(g_cosmetics_mutex);
    g_peer_cosmetics.clear();
    g_departed_cosmetic_peers.clear();
    g_avatar_peers.clear();
    g_avatar_demand.Reset();
    g_avatar_outbound.reset();
    g_avatar_touched = {};
  }
  g_voice_session = kid;
  g_voice_worker = std::jthread(UnoPeerWorker, kid, owner);
}

void StopUnoPeerFeatures(const std::array<uint8_t, 8>& kid) {
  std::lock_guard lock(g_voice_mutex);
  if (g_voice_session != kid) return;
  g_voice_worker = std::jthread{};
  std::lock_guard cosmetics_lock(g_cosmetics_mutex);
  g_peer_cosmetics.clear();
  g_departed_cosmetic_peers.clear();
    g_avatar_peers.clear();
    g_avatar_demand.Reset();
    g_avatar_outbound.reset();
    g_avatar_touched = {};
  g_voice_session = {};
}

void ShutdownUnoPeerFeatures() {
  std::lock_guard lock(g_voice_mutex);
  g_voice_worker = std::jthread{};
  std::lock_guard cosmetics_lock(g_cosmetics_mutex);
  g_peer_cosmetics.clear();
  g_departed_cosmetic_peers.clear();
    g_avatar_peers.clear();
    g_avatar_demand.Reset();
    g_avatar_outbound.reset();
    g_avatar_touched = {};
  g_voice_session = {};
  std::lock_guard mute_lock(g_voice_mutes_mutex);
  g_voice_mutes.clear();
}
}  // namespace rexglue_guide::net

// ===================================================================== imports
// NetDll_* functions take the XNCALLER type first; the real arguments follow.

using namespace rexglue_guide::net;

namespace {

std::shared_ptr<Sock> SockArg(PPCContext& ctx, int n) {
  auto s = FindSock(Arg(ctx, n));
  if (!s) t_last_error = kWsaENotSock;
  return s;
}

constexpr uint32_t kSocketError = 0xFFFFFFFFu;

}  // namespace

// socket(af, type, protocol)
extern "C" REX_FUNC(__imp__NetDll_socket) {
  EnsureWinsock();
  const uint32_t type = Arg(ctx, 2);
  const uint32_t proto = Arg(ctx, 3);
  auto s = std::make_shared<Sock>();
  s->type = int(type);
  if (type == 1) {
    s->fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  } else {
    s->fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);  // VDP (254) is UDP underneath
  }
  (void)proto;
  if (s->fd == kBadNative) {
    t_last_error = NativeError();
    return Return(ctx, kSocketError);
  }
  std::lock_guard lock(g_socks_mutex);
  const uint32_t handle = g_next_handle;
  g_next_handle += 4;
  g_socks[handle] = s;
  Return(ctx, handle);
}

// closesocket(s)
extern "C" REX_FUNC(__imp__NetDll_closesocket) {
  std::shared_ptr<Sock> s;
  {
    std::lock_guard lock(g_socks_mutex);
    auto it = g_socks.find(Arg(ctx, 1));
    if (it == g_socks.end()) {
      t_last_error = kWsaENotSock;
      return Return(ctx, kSocketError);
    }
    s = it->second;
    g_socks.erase(it);
  }
  CloseNative(s->fd);
  Return(ctx, 0);
}

// shutdown(s, how)
extern "C" REX_FUNC(__imp__NetDll_shutdown) {
  auto s = SockArg(ctx, 1);
  if (!s) return Return(ctx, kSocketError);
  shutdown(s->fd, int(Arg(ctx, 2)));
  Return(ctx, 0);
}

// setsockopt(s, level, optname, optval, optlen)
extern "C" REX_FUNC(__imp__NetDll_setsockopt) {
  auto s = SockArg(ctx, 1);
  if (!s) return Return(ctx, kSocketError);
  const uint32_t level = Arg(ctx, 2), name = Arg(ctx, 3);
  const uint8_t* val = At(Arg(ctx, 4));
  const int v = val ? int(Load32(val)) : 0;
  if (level == 0xFFFF) {
    switch (name) {
      case 0x0020:  // SO_BROADCAST
        setsockopt(s->fd, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&v), sizeof(v));
        break;
      case 0x1001:  // SO_SNDBUF
        setsockopt(s->fd, SOL_SOCKET, SO_SNDBUF, reinterpret_cast<const char*>(&v), sizeof(v));
        break;
      case 0x1002:  // SO_RCVBUF
        setsockopt(s->fd, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&v), sizeof(v));
        break;
      default:
        // SO_REUSEADDR (4) is ignored on purpose: consoles never share ports,
        // and copies on one PC must not split each other's traffic. XNet's
        // own options (0x5801 and up) don't apply.
        break;
    }
  } else if (level == 6 && name == 1) {  // TCP_NODELAY
    setsockopt(s->fd, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&v), sizeof(v));
  }
  Return(ctx, 0);
}

// getsockopt(s, level, optname, optval, optlen*)
extern "C" REX_FUNC(__imp__NetDll_getsockopt) {
  auto s = SockArg(ctx, 1);
  if (!s) return Return(ctx, kSocketError);
  const uint32_t level = Arg(ctx, 2), name = Arg(ctx, 3);
  uint8_t* val = At(Arg(ctx, 4));
  uint8_t* len = At(Arg(ctx, 5));
  int value = 0;
  if (level == 0xFFFF && name == 0x1007) {  // SO_ERROR
    socklen_t size = sizeof(value);
    getsockopt(s->fd, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&value), &size);
  } else if (level == 0xFFFF && (name == 0x1001 || name == 0x1002)) {
    socklen_t size = sizeof(value);
    getsockopt(s->fd, SOL_SOCKET, name == 0x1001 ? SO_SNDBUF : SO_RCVBUF, reinterpret_cast<char*>(&value), &size);
  }
  if (val) Store32(val, uint32_t(value));
  if (len) Store32(len, 4);
  Return(ctx, 0);
}

// ioctlsocket(s, cmd, argp)
extern "C" REX_FUNC(__imp__NetDll_ioctlsocket) {
  auto s = SockArg(ctx, 1);
  if (!s) return Return(ctx, kSocketError);
  const uint32_t cmd = Arg(ctx, 2);
  uint8_t* arg = At(Arg(ctx, 3));
  if (cmd == 0x8004667E && arg) {  // FIONBIO
    s->nonblocking = Load32(arg) != 0;
    SetNonBlocking(s->fd, s->nonblocking);
  } else if (cmd == 0x4004667F && arg) {  // FIONREAD
#if defined(_WIN32)
    u_long n = 0;
    ioctlsocket(s->fd, FIONREAD, &n);
#else
    int n = 0;
    ioctl(s->fd, FIONREAD, &n);
#endif
    Store32(arg, uint32_t(n));
  }
  Return(ctx, 0);
}

// bind(s, name, namelen)
extern "C" REX_FUNC(__imp__NetDll_bind) {
  auto s = SockArg(ctx, 1);
  if (!s) return Return(ctx, kSocketError);
  const GuestAddr name = ReadAddr(Arg(ctx, 2));
  s->title_port = name.port;
  // Always ANY: a socket bound to one address doesn't get broadcasts on
  // Windows. Non-zero ports move by this copy's slot offset.
  uint16_t port = name.port;
  if (port) {
    port = uint16_t(port + PortOffset());
    if (s->type == 2) ReleaseReservation(port);
  }
  const sockaddr_in addr = Native(htonl(INADDR_ANY), port);
  if (bind(s->fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0) {
    t_last_error = NativeError();
    REXSYS_ERROR("Rexglue Guide: bind to port {} failed ({})", port, t_last_error);
    return Return(ctx, kSocketError);
  }
  sockaddr_in bound{};
  socklen_t len = sizeof(bound);
  getsockname(s->fd, reinterpret_cast<sockaddr*>(&bound), &len);
  s->host_port = ntohs(bound.sin_port);
  if (s->nonblocking) SetNonBlocking(s->fd, true);
  if (s->type != 1 && s->title_port) StartRelayRegistration(*s);
  Return(ctx, 0);
}

// connect(s, name, namelen)
extern "C" REX_FUNC(__imp__NetDll_connect) {
  auto s = SockArg(ctx, 1);
  if (!s) return Return(ctx, kSocketError);
  const GuestAddr name = ReadAddr(Arg(ctx, 2));
  sockaddr_in to = Native(htonl(name.addr), name.port);
  if (name.addr == kServerToken) {
    // The title server: the RexLiveless server's XTS port, whatever port the
    // title asked for (it learns them from our own topology answer).
    const auto live = rexglue_guide::live::Snapshot();
    addrinfo hints{}, *found = nullptr;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (!live.xts_port || live.server_host.empty() ||
        getaddrinfo(live.server_host.c_str(), nullptr, &hints, &found) != 0 || !found) {
      t_last_error = 10051;  // WSAENETUNREACH
      return Return(ctx, kSocketError);
    }
    to = *reinterpret_cast<sockaddr_in*>(found->ai_addr);
    to.sin_port = htons(live.xts_port);
    freeaddrinfo(found);
    s->to_title_server = true;
    return Return(ctx, ConnectTitleServer(*s, to) ? 0 : kSocketError);
  }
  if (connect(s->fd, reinterpret_cast<const sockaddr*>(&to), sizeof(to)) != 0) {
    t_last_error = NativeError();
    // In progress, nonblocking: Linux says EINPROGRESS where Winsock, and so
    // the title, says WSAEWOULDBLOCK.
    if (t_last_error == kWsaEInProgress) t_last_error = kWsaEWouldBlock;
    return Return(ctx, kSocketError);
  }
  Return(ctx, 0);
}

// select(nfds, readfds, writefds, exceptfds, timeout)
extern "C" REX_FUNC(__imp__NetDll_select) {
  const uint32_t ptrs[3] = {Arg(ctx, 2), Arg(ctx, 3), Arg(ctx, 4)};
  FdSet sets[3];
  fd_set native[3];
  native_t top = 0;
  for (int i = 0; i < 3; ++i) {
    FD_ZERO(&native[i]);
    if (!ptrs[i]) continue;
    sets[i].Load(ptrs[i]);
    for (uint32_t h : sets[i].handles) {
      if (auto s = FindSock(h)) {
        FD_SET(s->fd, &native[i]);
        top = std::max(top, s->fd);
      }
    }
  }
  timeval tv{}, *timeout = nullptr;
  if (const uint8_t* t = At(Arg(ctx, 5))) {
    tv.tv_sec = long(Load32(t));
    tv.tv_usec = long(Load32(t + 4));
    timeout = &tv;
  }
  const int n = select(int(top) + 1, ptrs[0] ? &native[0] : nullptr, ptrs[1] ? &native[1] : nullptr,
                       ptrs[2] ? &native[2] : nullptr, timeout);
  if (n < 0) {
    t_last_error = NativeError();
    return Return(ctx, kSocketError);
  }
  uint32_t ready_total = 0;
  for (int i = 0; i < 3; ++i) {
    if (!ptrs[i]) continue;
    std::vector<uint32_t> ready;
    for (uint32_t h : sets[i].handles) {
      auto s = FindSock(h);
      if (s && FD_ISSET(s->fd, &native[i])) ready.push_back(h);
    }
    sets[i].Store(ptrs[i], ready);
    ready_total += uint32_t(ready.size());
  }
  Return(ctx, ready_total);
}

// recvfrom(s, buf, len, flags, from, fromlen*)
extern "C" REX_FUNC(__imp__NetDll_recvfrom) {
  auto s = SockArg(ctx, 1);
  if (!s) return Return(ctx, kSocketError);
  uint8_t* buf = At(Arg(ctx, 2));
  const uint32_t len = Arg(ctx, 3);
  if (s->type == 1) {
    const int n = int(recv(s->fd, reinterpret_cast<char*>(buf), int(len), 0));
    if (n < 0) t_last_error = NativeError();
    return Return(ctx, uint32_t(n));
  }
  Return(ctx, uint32_t(ReceiveDatagram(*s, buf, len, Arg(ctx, 5), Arg(ctx, 6))));
}

// recv(s, buf, len, flags)
extern "C" REX_FUNC(__imp__NetDll_recv) {
  auto s = SockArg(ctx, 1);
  if (!s) return Return(ctx, kSocketError);
  uint8_t* buf = At(Arg(ctx, 2));
  const uint32_t len = Arg(ctx, 3);
  if (s->type == 2) return Return(ctx, uint32_t(ReceiveDatagram(*s, buf, len, 0, 0)));
  const int n = int(recv(s->fd, reinterpret_cast<char*>(buf), int(len), 0));
  if (n < 0) t_last_error = NativeError();
  Return(ctx, uint32_t(n));
}

// sendto(s, buf, len, flags, to, tolen)
extern "C" REX_FUNC(__imp__NetDll_sendto) {
  auto s = SockArg(ctx, 1);
  if (!s) return Return(ctx, kSocketError);
  const uint8_t* buf = At(Arg(ctx, 2));
  const uint32_t len = Arg(ctx, 3);
  if (s->type == 1 || !Arg(ctx, 5)) {
    const int n = int(send(s->fd, reinterpret_cast<const char*>(buf), int(len), kSendFlags));
    if (n < 0) t_last_error = NativeError();
    return Return(ctx, uint32_t(n));
  }
  Return(ctx, uint32_t(SendDatagram(*s, buf, len, ReadAddr(Arg(ctx, 5)))));
}

// send(s, buf, len, flags)
extern "C" REX_FUNC(__imp__NetDll_send) {
  auto s = SockArg(ctx, 1);
  if (!s) return Return(ctx, kSocketError);
  const int n = int(send(s->fd, reinterpret_cast<const char*>(At(Arg(ctx, 2))), int(Arg(ctx, 3)), kSendFlags));
  if (n < 0) t_last_error = NativeError();
  Return(ctx, uint32_t(n));
}

// WSARecv(s, WSABUF* bufs, count, DWORD* received, DWORD* flags, overlapped, routine)
extern "C" REX_FUNC(__imp__NetDll_WSARecv) {
  auto s = SockArg(ctx, 1);
  if (!s) return Return(ctx, kSocketError);
  auto o = std::make_shared<Overlapped>();
  const uint8_t* bufs = At(Arg(ctx, 2));
  for (uint32_t i = 0; bufs && i < Arg(ctx, 3); ++i) o->buffers.push_back({Load32(bufs + i * 8 + 4), Load32(bufs + i * 8)});
  o->guest = Arg(ctx, 6);
  if (uint8_t* flags = At(Arg(ctx, 5))) Store32(flags, 0);
  if (!o->guest) {
    // Blocking or nonblocking without overlapped: read now.
    uint32_t total = 0;
    for (auto& b : o->buffers) total += b.second;
    std::vector<uint8_t> tmp(total);
    const int n = int(recv(s->fd, reinterpret_cast<char*>(tmp.data()), int(total), 0));
    if (n < 0) {
      t_last_error = NativeError();
      return Return(ctx, kSocketError);
    }
    uint32_t at = 0;
    for (auto& b : o->buffers) {
      const uint32_t c = std::min(b.second, uint32_t(n) - at);
      if (c) std::memcpy(At(b.first), tmp.data() + at, c);
      at += c;
    }
    if (uint8_t* got = At(Arg(ctx, 4))) Store32(got, uint32_t(n));
    return Return(ctx, 0);
  }
  if (uint8_t* ov = At(o->guest)) Store32(ov, kWsaIoPending);
  {
    std::lock_guard lock(s->io_mutex);
    s->pending.push_back(o);
  }
  SetNonBlocking(s->fd, true);
  EnsureOverlappedThread();
  t_last_error = kWsaIoPending;
  Return(ctx, kSocketError);
}

// WSASend(s, WSABUF* bufs, count, DWORD* sent, flags, overlapped, routine)
extern "C" REX_FUNC(__imp__NetDll_WSASend) {
  auto s = SockArg(ctx, 1);
  if (!s) return Return(ctx, kSocketError);
  auto o = std::make_shared<Overlapped>();
  o->send = true;
  const uint8_t* bufs = At(Arg(ctx, 2));
  for (uint32_t i = 0; bufs && i < Arg(ctx, 3); ++i) {
    const uint32_t len = Load32(bufs + i * 8), ptr = Load32(bufs + i * 8 + 4);
    const uint8_t* data = At(ptr);
    if (data) o->data.insert(o->data.end(), data, data + len);
  }
  o->guest = Arg(ctx, 6);
  if (!o->guest) {
    const int n = int(send(s->fd, reinterpret_cast<const char*>(o->data.data()), int(o->data.size()), kSendFlags));
    if (n < 0) {
      t_last_error = NativeError();
      return Return(ctx, kSocketError);
    }
    if (uint8_t* sent = At(Arg(ctx, 4))) Store32(sent, uint32_t(n));
    return Return(ctx, 0);
  }
  if (uint8_t* ov = At(o->guest)) Store32(ov, kWsaIoPending);
  {
    std::lock_guard lock(s->io_mutex);
    s->pending.push_back(o);
  }
  SetNonBlocking(s->fd, true);
  EnsureOverlappedThread();
  t_last_error = kWsaIoPending;
  Return(ctx, kSocketError);
}

// WSASendTo(s, WSABUF* bufs, count, DWORD* sent, flags, to, tolen, overlapped, routine)
// Nuts & Bolts sends its peer traffic with this. A datagram goes at once, so
// an overlapped send completes at once too.
extern "C" REX_FUNC(__imp__NetDll_WSASendTo) {
  auto s = SockArg(ctx, 1);
  if (!s) return Return(ctx, kSocketError);
  std::vector<uint8_t> data;
  const uint8_t* bufs = At(Arg(ctx, 2));
  for (uint32_t i = 0; bufs && i < Arg(ctx, 3); ++i) {
    const uint32_t len = Load32(bufs + i * 8), ptr = Load32(bufs + i * 8 + 4);
    const uint8_t* p = At(ptr);
    if (p) data.insert(data.end(), p, p + len);
  }
  const uint32_t to = Arg(ctx, 6);
  int n;
  if (s->type == 1 || !to) {
    n = int(send(s->fd, reinterpret_cast<const char*>(data.data()), int(data.size()), kSendFlags));
    if (n < 0) t_last_error = NativeError();
  } else {
    n = SendDatagram(*s, data.data(), uint32_t(data.size()), ReadAddr(to));
  }
  if (n < 0) return Return(ctx, kSocketError);
  if (uint8_t* sent = At(Arg(ctx, 4))) Store32(sent, uint32_t(n));
  if (const uint32_t ov = Arg(ctx, 8)) {
    Overlapped o;
    o.guest = ov;
    o.bytes = uint32_t(n);
    FinishOverlapped(o);
  }
  Return(ctx, 0);
}

// WSARecvFrom(s, WSABUF* bufs, count, DWORD* received, DWORD* flags, from, int* fromlen,
//             overlapped, routine)
// Nuts & Bolts polls its peer sockets with this every frame. A datagram is
// read now: an overlapped call that finds one completes at once, and one that
// finds none fails as a nonblocking read does.
extern "C" REX_FUNC(__imp__NetDll_WSARecvFrom) {
  auto s = SockArg(ctx, 1);
  if (!s) return Return(ctx, kSocketError);
  std::vector<std::pair<uint32_t, uint32_t>> buffers;  // guest ptr, length
  uint32_t total = 0;
  const uint8_t* bufs = At(Arg(ctx, 2));
  for (uint32_t i = 0; bufs && i < Arg(ctx, 3); ++i) {
    buffers.push_back({Load32(bufs + i * 8 + 4), Load32(bufs + i * 8)});
    total += buffers.back().second;
  }
  std::vector<uint8_t> tmp(total);
  int n;
  if (s->type == 1) {
    n = int(recv(s->fd, reinterpret_cast<char*>(tmp.data()), int(total), 0));
    if (n < 0) t_last_error = NativeError();
  } else {
    n = ReceiveDatagram(*s, tmp.data(), total, Arg(ctx, 6), Arg(ctx, 7));
  }
  if (n < 0) return Return(ctx, kSocketError);
  uint32_t at = 0;
  for (auto& b : buffers) {
    const uint32_t c = std::min(b.second, uint32_t(n) - at);
    if (c) std::memcpy(At(b.first), tmp.data() + at, c);
    at += c;
  }
  if (uint8_t* got = At(Arg(ctx, 4))) Store32(got, uint32_t(n));
  if (uint8_t* flags = At(Arg(ctx, 5))) Store32(flags, 0);
  if (const uint32_t ov = Arg(ctx, 8)) {
    Overlapped o;
    o.guest = ov;
    o.bytes = uint32_t(n);
    FinishOverlapped(o);
  }
  Return(ctx, 0);
}

// WSAGetOverlappedResult(s, overlapped, DWORD* transferred, BOOL wait, DWORD* flags)
extern "C" REX_FUNC(__imp__NetDll_WSAGetOverlappedResult) {
  const uint8_t* ov = At(Arg(ctx, 2));
  if (!ov) {
    t_last_error = kWsaEInval;
    return Return(ctx, 0);
  }
  const bool wait = Arg(ctx, 4) != 0;
  auto s = FindSock(Arg(ctx, 1));
  for (int spins = 0; Load32(ov) == kWsaIoPending; ++spins) {
    if (!wait || !s) {
      t_last_error = kWsaIoIncomplete;
      return Return(ctx, 0);
    }
    PumpOverlapped(*s);
    if (Load32(ov) == kWsaIoPending) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  if (uint8_t* bytes = At(Arg(ctx, 3))) Store32(bytes, Load32(ov + 4));
  if (uint8_t* flags = At(Arg(ctx, 5))) Store32(flags, 0);
  const uint32_t status = Load32(ov);
  if (status != 0) {
    t_last_error = status;
    return Return(ctx, 0);
  }
  Return(ctx, 1);
}

// WSAGetLastError()
extern "C" REX_FUNC(__imp__NetDll_WSAGetLastError) {
  Return(ctx, t_last_error);
}

// ------------------------------------------------------------------- XNet --

// XNetGetTitleXnAddr(XNADDR*) -> XNET_GET_XNADDR_* flags
extern "C" REX_FUNC(__imp__NetDll_XNetGetTitleXnAddr) {
  const XnAddr local = LocalXnAddr();
  if (uint8_t* out = At(Arg(ctx, 1))) local.Write(out);
  uint32_t flags = 0x02 | 0x04;  // ETHERNET | STATIC
  if (local.ina_online && rexglue_guide::live::Identity().signed_in) flags |= 0x80;  // ONLINE
  Return(ctx, flags);
}

// XNetGetEthernetLinkStatus() -> ACTIVE | 100MBPS | FULL_DUPLEX
extern "C" REX_FUNC(__imp__NetDll_XNetGetEthernetLinkStatus) {
  Return(ctx, 0x01 | 0x02 | 0x08);
}

// XNetRandom(BYTE*, UINT) -> 0. Titles use it for session nonces and keys, so
// it comes from the OS entropy source rather than a seeded generator.
extern "C" REX_FUNC(__imp__NetDll_XNetRandom) {
  uint8_t* out = At(Arg(ctx, 1));
  const uint32_t length = Arg(ctx, 2);
  if (!out) return Return(ctx, length ? kWsaEInval : 0);
  thread_local std::random_device entropy;
  for (uint32_t i = 0; i < length; i += sizeof(uint32_t)) {
    const uint32_t word = entropy();
    std::memcpy(out + i, &word, std::min<uint32_t>(sizeof(word), length - i));
  }
  Return(ctx, 0);
}

// XNetXnAddrToInAddr(XNADDR*, XNKID*, IN_ADDR*)
extern "C" REX_FUNC(__imp__NetDll_XNetXnAddrToInAddr) {
  const uint8_t* in = At(Arg(ctx, 1));
  uint8_t* out = At(Arg(ctx, 3));
  if (!in || !out) return Return(ctx, kWsaEInval);
  XnAddr addr;
  addr.Read(in);
  Store32(out, TokenFor(addr, ReadKid(At(Arg(ctx, 2)))));
  Return(ctx, 0);
}

// XNetInAddrToXnAddr(IN_ADDR (by value), XNADDR*, XNKID*)
extern "C" REX_FUNC(__imp__NetDll_XNetInAddrToXnAddr) {
  Peer peer;
  uint8_t* out = At(Arg(ctx, 2));
  if (!out || !LookupToken(Arg(ctx, 1), &peer)) return Return(ctx, kWsaEInval);
  peer.addr.Write(out);
  if (uint8_t* kid = At(Arg(ctx, 3))) std::memcpy(kid, peer.kid.data(), peer.kid.size());
  Return(ctx, 0);
}

// XNetConnect(IN_ADDR). A peer's IN_ADDR needs no key exchange here: its
// datagrams go straight to it.
extern "C" REX_FUNC(__imp__NetDll_XNetConnect) {
  Peer peer;
  if (!LookupToken(Arg(ctx, 1), &peer)) return CallOriginal("__imp__NetDll_XNetConnect", ctx, base);
  Return(ctx, 0);
}

// XNetGetConnectStatus(IN_ADDR) -> XNET_CONNECT_STATUS_*. Titles wait for
// CONNECTED before they talk to a peer (Nuts & Bolts does); the runtime's is a
// stub that never says so.
extern "C" REX_FUNC(__imp__NetDll_XNetGetConnectStatus) {
  constexpr uint32_t kConnected = 2;
  Peer peer;
  if (!LookupToken(Arg(ctx, 1), &peer)) return CallOriginal("__imp__NetDll_XNetGetConnectStatus", ctx, base);
  Return(ctx, kConnected);
}

// XNetUnregisterInAddr(IN_ADDR)
extern "C" REX_FUNC(__imp__NetDll_XNetUnregisterInAddr) {
  Return(ctx, 0);
}

// XNetServerToInAddr(IN_ADDR server, DWORD service_id, IN_ADDR*)
extern "C" REX_FUNC(__imp__NetDll_XNetServerToInAddr) {
  REXSYS_INFO("Rexglue Guide: XNetServerToInAddr({:08X}, service {:08X})", Arg(ctx, 1), Arg(ctx, 2));
  if (uint8_t* out = At(Arg(ctx, 3))) Store32(out, kServerToken);
  Return(ctx, 0);
}

namespace {

// XNQOS: count, pending, then 32-byte XNQOSINFO entries (TiP's poller steps
// 0x20): flags, reserved, probes xmit/recv, data len, data ptr, rtt min/med,
// up/down bits per second, 8 reserved.
std::mutex g_qos_mutex;
std::unordered_set<uint32_t> g_live_qos;

}  // namespace

// XNetQosLookup(n consoles, XNADDR**, XNKID**, XNKEY**, n gateways, IN_ADDR*,
//               DWORD* service ids, probes, bps, flags, event, XNQOS**)
extern "C" REX_FUNC(__imp__NetDll_XNetQosLookup) {
  const uint32_t consoles = Arg(ctx, 1);
  const uint32_t gateways = Arg(ctx, 5);
  const uint32_t event = Arg(ctx, 11);
  uint8_t* out = At(Arg(ctx, 12));
  const uint32_t count = std::max<uint32_t>(1, consoles + gateways);
  // Each console's listen data (what its host published), stored after the
  // entries in the same block so XNetQosRelease frees it too.
  std::vector<std::vector<uint8_t>> data(count);
  const uint8_t* kids = At(Arg(ctx, 3));
  // Fetched together: the game waits for this call, however many lobbies it found.
  std::vector<std::thread> fetches;
  for (uint32_t i = 0; i < consoles && kids; ++i) {
    if (const uint8_t* kid = At(Load32(kids + 4 * i)))
      fetches.emplace_back([kid, out = &data[i]] { rexglue_guide::sessions::FetchQos(kid, out); });
  }
  for (auto& fetch : fetches) fetch.join();
  uint32_t size = 8 + 24 * count;  // XNQOS header, then one XNQOSINFO of 24 bytes each
  for (const auto& d : data) size += uint32_t((d.size() + 7) & ~size_t(7));
  const uint32_t qos = REX_RUNTIME()->GetGuestHeap().SystemHeapAlloc(size);
  uint8_t* q = At(qos);
  std::memset(q, 0, size);
  Store32(q, count);
  uint32_t data_at = qos + 8 + 24 * count;
  for (uint32_t i = 0; i < count; ++i) {
    uint8_t* info = q + 8 + 24 * i;
    info[0] = 0x01 | 0x02;  // COMPLETE | TARGET_CONTACTED
    Store16(info + 2, 4);
    Store16(info + 4, 4);
    if (!data[i].empty()) {
      info[0] |= 0x08;  // DATA_RECEIVED
      Store16(info + 6, uint16_t(data[i].size()));
      Store32(info + 8, data_at);
      std::memcpy(At(data_at), data[i].data(), data[i].size());
      data_at += uint32_t((data[i].size() + 7) & ~size_t(7));
    }
    // Measured for a player we're already exchanging packets with; a host not
    // yet connected to can't be timed, and gets the old figures.
    std::optional<int> ping;
    if (const uint8_t* guest = i < consoles && Arg(ctx, 2) ? At(Load32(At(Arg(ctx, 2)) + 4 * i)) : nullptr) {
      XnAddr host;
      host.Read(guest);
      ping = g_paths.PingMs(MachineKey(host), NowUs());
    }
    Store16(info + 12, uint16_t(ping.value_or(30)));  // rtt min
    Store16(info + 14, uint16_t(ping.value_or(50)));  // rtt median
    Store32(info + 16, 8 * 1024 * 1024);
    Store32(info + 20, 8 * 1024 * 1024);
  }
  {
    std::lock_guard lock(g_qos_mutex);
    g_live_qos.insert(qos);
  }
  if (out) Store32(out, qos);
  if (event) {
    if (auto* rt=REX_RUNTIME()) { rex::kernel::Pinned<rex::kernel::IGuestEvent> ev(rt->GetObjectTable().Get(event)); if(ev)ev->Set(); }
  }
  Return(ctx, 0);
}

// XNetQosRelease(XNQOS*). Titles may release one twice; only free live ones.
extern "C" REX_FUNC(__imp__NetDll_XNetQosRelease) {
  const uint32_t qos = Arg(ctx, 1);
  {
    std::lock_guard lock(g_qos_mutex);
    if (!g_live_qos.erase(qos)) return Return(ctx, 0);
  }
  REX_RUNTIME()->GetGuestHeap().SystemHeapFree(qos);
  Return(ctx, 0);
}

// XNetQosListen(XNKID*, data, size, bps, flags). Probes never reach us, so
// the data a host sets goes to RexLiveless with its session, and joiners'
// XNetQosLookup reads it back from there.
extern "C" REX_FUNC(__imp__NetDll_XNetQosListen) {
  constexpr uint32_t kSetData = 0x04;
  const uint8_t* kid = At(Arg(ctx, 1));
  const uint8_t* data = At(Arg(ctx, 2));
  const uint32_t size = std::min<uint32_t>(Arg(ctx, 3), 1024);
  if (kid && (Arg(ctx, 5) & kSetData)) {
    rexglue_guide::sessions::PublishQos(kid, data ? std::vector<uint8_t>(data, data + size) : std::vector<uint8_t>());
  }
  Return(ctx, 0);
}
