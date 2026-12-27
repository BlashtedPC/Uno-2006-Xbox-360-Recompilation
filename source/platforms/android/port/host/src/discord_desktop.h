#pragma once
#include "discord_presence.h"
#if defined(UNO_HAS_DISCORD_SOCIAL_SDK)
#include "discord_provider_api.h"
#include <filesystem>
#include <memory>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif
namespace uno::discord {
class DesktopWire final: public Transport {
public:
    static std::unique_ptr<DesktopWire> Load(const std::filesystem::path& dir,uint64_t id) {
        if(!id) return {};
#if !defined(__ANDROID__)
        if(!dir.is_absolute() || dir==dir.root_path()) return {};
#endif
        auto result=std::unique_ptr<DesktopWire>(new DesktopWire);
#ifdef _WIN32
        auto file=dir/L"uno_discord_provider.dll";
        result->module_=LoadLibraryExW(file.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if(!result->module_) return {};
        auto entry=reinterpret_cast<UnoDiscordProviderEntry>(GetProcAddress(result->module_,"UnoGetDiscordProviderV2"));
#else
        #if defined(__ANDROID__)
        // Resolve only the provider packaged in the signed app's linker namespace.
        result->module_=dlopen("libuno_discord_provider.so",RTLD_NOW|RTLD_LOCAL|RTLD_NODELETE);
#else
        auto file=dir/"libuno_discord_provider.so";
        result->module_=dlopen(file.c_str(),RTLD_NOW|RTLD_LOCAL|RTLD_NODELETE);
#endif
        if(!result->module_) return {};
        auto entry=reinterpret_cast<UnoDiscordProviderEntry>(dlsym(result->module_,"UnoGetDiscordProviderV2"));
#endif
        if(!entry) return {};
        auto api=entry();
        if(!api || api->version!=2 || api->size!=sizeof(UnoDiscordProviderV2) || !api->create || !api->pump || !api->publish || !api->clear || !api->failed || !api->destroy) return {};
#ifdef _WIN32
        // The SDK may finish its callback asynchronously. Keep the validated
        // provider text mapped for the process lifetime even after opt-out.
        HMODULE pinned=nullptr;
        if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN|GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                              reinterpret_cast<LPCWSTR>(entry),&pinned)) return {};
#endif
        result->api_=api; result->client_=api->create(id);
        if(!result->client_) return {};
        return result;
    }
    ~DesktopWire() override {
        if(api_ && client_) api_->destroy(client_);
#ifdef _WIN32
        if(module_) FreeLibrary(module_);
#else
        if(module_) dlclose(module_);
#endif
    }
    void Pump() override { api_->pump(client_); }
    void Clear() override { api_->clear(client_); }
    void Publish(const PublicPresence& p) override { api_->publish(client_,static_cast<uint32_t>(p.scene),p.round); }
    bool DeliveryFailed() override { return api_->failed(client_); }
private:
    DesktopWire()=default;
#ifdef _WIN32
    HMODULE module_=nullptr;
#else
    void* module_=nullptr;
#endif
    const UnoDiscordProviderV2* api_=nullptr;
    void* client_=nullptr;
};
class DesktopPresence {
public:
    void Tick(bool enabled,Scene scene,const std::filesystem::path& dir,Clock::time_point now=Clock::now(),uint32_t round=0) {
        if (!enabled) { Stop(); return; }
        if (!controller_) {
            const auto id=ApplicationId(UNO_DISCORD_APPLICATION_ID);
            if (!id || now<retry_) return;
            retry_=now+std::chrono::minutes(1);
            wire_=DesktopWire::Load(dir,*id);
            if(!wire_) return;
            controller_=std::make_unique<PresenceController>(*wire_);
        }
        controller_->Tick({true,false},scene,{},now,round);
    }
    void Stop() {
        if(controller_) controller_->Withdraw();
        if(wire_) wire_->Pump();
        controller_.reset(); wire_.reset(); retry_={};
    }
    ~DesktopPresence() { Stop(); }
private:
    std::unique_ptr<DesktopWire> wire_;
    std::unique_ptr<PresenceController> controller_;
    Clock::time_point retry_{};
};
}
#endif
