#pragma once
#include <chrono>
#include <charconv>
#include <cstdint>
#include <utility>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

namespace uno::discord {
enum class Scene : uint32_t { unknown, menu, lobby, match, solo_match, online_match };
constexpr std::string_view Label(Scene s) {
    switch (s) {
    case Scene::menu: return "At the Main Menu";
    case Scene::lobby: return "In a lobby";
    case Scene::match: return "Playing a match";
    case Scene::solo_match: return "Playing Solo";
    case Scene::online_match: return "Playing Online";
    default: return "Playing UNO";
    }
}

inline std::optional<uint64_t> ApplicationId(std::string_view id) {
    uint64_t value=0;
    if(id.empty() || id.size()>20 || id.front()=='0') return {};
    auto [end,error]=std::from_chars(id.data(),id.data()+id.size(),value);
    if(error!=std::errc{} || end!=id.data()+id.size() || value==0) return {};
    return value;
}

constexpr Scene MatchScene(std::optional<uint32_t> online) {
    return !online || *online>1 ? Scene::match : (*online ? Scene::online_match : Scene::solo_match);
}
constexpr bool IsMatch(Scene s) { return s==Scene::match || s==Scene::solo_match || s==Scene::online_match; }
// RoundNumber is the stock DiscardPile value, not an inferred counter.
// Only publish a positive integral number; omit unknown/uninitialized values.
inline uint32_t ValidRound(std::optional<float> value) {
    return value && std::isfinite(*value) && *value >= 1 && *value <= 999 &&
        std::floor(*value)==*value ? static_cast<uint32_t>(*value) : 0;
}
constexpr uint64_t PackActivity(Scene scene,uint32_t round=0) {
    return (uint64_t(static_cast<uint32_t>(scene))<<32) | (IsMatch(scene)&&round<=999?round:0u);
}
constexpr Scene ActivityScene(uint64_t value) { return static_cast<Scene>(value>>32); }
constexpr uint32_t ActivityRound(uint64_t value) { return static_cast<uint32_t>(value); }
inline std::string StateLabel(Scene scene,uint32_t round) {
    if(IsMatch(scene) && round>=1 && round<=999)return "Round "+std::to_string(round);
    switch(scene){
    case Scene::menu:return "Browsing Game Modes";
    case Scene::lobby:return "Waiting for the Match";
    case Scene::solo_match:return "Single Player Match";
    case Scene::online_match:return "Multiplayer Match";
    case Scene::match:return "In a Match";
    default:return {};
    }
}

using Clock=std::chrono::steady_clock;
struct Settings { bool presence=false; bool joinable_host=false; };
struct Host {
    bool signed_in=false;
    bool host=false;
    bool public_unranked=false;
    bool open=false;
    unsigned players=0;
    unsigned capacity=0;
};
struct Grant {
    // Server-issued, random public party reference and short-lived opaque
    // invitation. Neither may be a raw RexLiveless lobby ID, XUID, session
    // credential, endpoint, connection string or serialized lobby data.
    std::string party_ref;
    std::string invite;
    Clock::time_point expires;
    bool operator==(const Grant&) const = default;
};
inline bool Opaque(std::string_view s) {
    if (s.size()<32 || s.size()>96) return false;
    for(char c:s) if(!((c>='A'&&c<='Z') || (c>='a'&&c<='z') ||
                     (c>='0'&&c<='9') || c=='-' || c=='_')) return false;
    return true;
}
// Discord's two lines.
struct Lines { std::string details, state; };
struct PublicPresence {
    Scene scene=Scene::unknown;
    uint32_t round=0;
    std::optional<Grant> grant;
    unsigned players=0;
    unsigned capacity=0;
    std::string details, state;
    bool operator==(const PublicPresence&) const = default;
};
inline bool Eligible(Settings settings,Scene scene,Host host) {
    return settings.presence && settings.joinable_host && scene==Scene::lobby &&
        host.signed_in && host.host && host.public_unranked && host.open &&
        host.capacity>=2 && host.capacity<=4 && host.players>0 && host.players<host.capacity;
}
inline PublicPresence Compose(Settings settings,Scene scene,Host host,
                              const std::optional<Grant>& grant,Clock::time_point now,uint32_t round=0) {
    PublicPresence result{scene,IsMatch(scene)&&round<=999?round:0u};
    if (!Eligible(settings,scene,host) || !grant || !Opaque(grant->party_ref) ||
        !Opaque(grant->invite) || grant->party_ref==grant->invite ||
        grant->expires<=now || grant->expires>now+std::chrono::minutes(5)) return result;
    result.grant=grant;
    result.players=host.players;
    result.capacity=host.capacity;
    return result;
}

// Narrow seam: no raw lobby id or credentials enter the Discord transport.
// Implementing this requires an authenticated RexLiveless grant issuer,
// verifier/redeemer and native join callback; no such adapter is assumed.
struct JoinService {
    virtual ~JoinService()=default;
    virtual std::optional<Grant> CurrentHostGrant(Clock::time_point now)=0;
    virtual void RevokeHostGrant()=0;
    virtual void RequestConfirmationForOpaqueGrant(std::string_view invite)=0;
};
struct Transport {
    virtual ~Transport()=default;
    virtual void Pump()=0;
    virtual void Clear()=0;
    virtual void Publish(const PublicPresence& presence)=0;
    virtual bool DeliveryFailed()=0;
};

class PresenceController {
public:
    explicit PresenceController(Transport& wire,JoinService* joins=nullptr)
        : wire_(wire),joins_(joins) {}
    void Tick(Settings settings,Scene scene,Host host,Clock::time_point now,uint32_t round=0,Lines lines={}) {
        wire_.Pump();
        if(!settings.presence) {
            Withdraw();
            return;
        }
        const bool eligible=joins_ && Eligible(settings,scene,host);
        if(!eligible && eligible_) joins_->RevokeHostGrant();
        eligible_=eligible;
        auto current=Compose(settings,scene,host,eligible?joins_->CurrentHostGrant(now):std::nullopt,now,round);
        // The title's own lines when it has set its presence; our coarse ones until then.
        if(lines.details.empty() && scene!=Scene::unknown) lines={std::string(Label(scene)),StateLabel(scene,round)};
        current.details=std::move(lines.details); current.state=std::move(lines.state);
        dirty_=wire_.DeliveryFailed() || dirty_;
        if(sent_ && sent_->grant && (!current.grant || current.grant->invite!=sent_->grant->invite)) {
            // Withdraw stale host grant immediately, even during publish throttling.
            wire_.Clear();
            sent_.reset();
        }
        if (now<next_send_) return;
        if(!sent_ || *sent_!=current || dirty_ || now>=refresh_) {
            wire_.Publish(current);
            sent_=std::move(current);
            dirty_=false;
            next_send_=now+std::chrono::seconds(15);
            refresh_=now+std::chrono::minutes(1);
        }
    }
    bool Incoming(std::string_view invite,bool signed_in,bool may_join) {
        if(!joins_ || !signed_in || !may_join || !Opaque(invite)) return false;
        // Only stage confirmation, never invoke the title's join directly.
        joins_->RequestConfirmationForOpaqueGrant(invite);
        return true;
    }
    void Withdraw() {
        if(eligible_ && joins_) joins_->RevokeHostGrant();
        eligible_=false;
        dirty_=false;
        if(sent_) { wire_.Clear(); sent_.reset(); }
        next_send_={};
        refresh_={};
    }
private:
    Transport& wire_;
    JoinService* joins_;
    bool eligible_=false;
    bool dirty_=false;
    std::optional<PublicPresence> sent_;
    Clock::time_point next_send_{};
    Clock::time_point refresh_{};
};
}
