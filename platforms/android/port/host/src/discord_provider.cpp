#include "discord_provider_api.h"
#include "discord_presence.h"
#define DISCORDPP_IMPLEMENTATION
#include <discordpp.h>
#include <atomic>
#include <memory>
#include <cstdio>
#include <cstdlib>
namespace {
bool Trace(){ const char* p=std::getenv("UNO_DISCORD_TRACE");return p&&p[0]=='1'&&p[1]==0; }
struct Client {
    explicit Client(uint64_t id) { sdk.SetApplicationId(id); }
    discordpp::Client sdk;
    std::shared_ptr<std::atomic_bool> failed=std::make_shared<std::atomic_bool>(false);
};
void* Create(uint64_t id) { try { return id ? new Client(id) : nullptr; } catch (...) { return nullptr; } }
void Pump(void* p) { try { discordpp::RunCallbacks(); } catch (...) { static_cast<Client*>(p)->failed->store(true); } }
void Publish(void* p,uint32_t scene,uint32_t round) {
    auto& c=*static_cast<Client*>(p);
    try {
        auto s=static_cast<uno::discord::Scene>(scene);
        discordpp::Activity activity; activity.SetType(discordpp::ActivityTypes::Playing); activity.SetName("UNO (2006)");
        if (s!=uno::discord::Scene::unknown && scene<=static_cast<uint32_t>(uno::discord::Scene::online_match))
            activity.SetDetails(std::string(uno::discord::Label(s)));
        const auto state=uno::discord::StateLabel(s,round);
        if(!state.empty()) activity.SetState(state);
        if(Trace())std::fprintf(stderr,"UNO Discord scene=%u round=%u\n",scene,round);
        // No account, party, URL, secret, session ID, or join capability.
        c.sdk.UpdateRichPresence(std::move(activity),[weak=std::weak_ptr(c.failed)](discordpp::ClientResult result) {
            if(Trace())std::fprintf(stderr,"UNO Discord callback: %s\n",result.Successful()?"success":"failed");
            if (auto f=weak.lock(); f && !result.Successful()) f->store(true,std::memory_order_relaxed);
        });
    } catch (...) { c.failed->store(true); }
}
void Clear(void* p) { try { static_cast<Client*>(p)->sdk.ClearRichPresence(); } catch (...) {} }
bool Failed(void* p) { return static_cast<Client*>(p)->failed->exchange(false,std::memory_order_relaxed); }
void Destroy(void* p) { try { delete static_cast<Client*>(p); } catch (...) {} }
const UnoDiscordProviderV2 api{sizeof(UnoDiscordProviderV2),2,Create,Pump,Publish,Clear,Failed,Destroy};
}
#ifdef _WIN32
#define UNO_DISCORD_EXPORT extern "C" __declspec(dllexport)
#else
#define UNO_DISCORD_EXPORT extern "C" __attribute__((visibility("default")))
#endif
UNO_DISCORD_EXPORT const UnoDiscordProviderV2* UnoGetDiscordProviderV2() { return &api; }

