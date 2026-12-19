#pragma once
#include "sdgo/experience.h"
#include "original_ui.h"

struct IDirect3DDevice9;
namespace sdgo::oc_custom::client::experience {
using Update = void (*)(const xp::Stock&, xp::Action);
void Page(std::uint64_t uid, friend_unit_gift::ClientExtensionSendFn send,
          friend_unit_gift::ClientExtensionStateFn state, Update update);
void BindInput(void* handle);
bool Attach(void* page,const ui::Bindings& bindings,void* const* nativeModalManager);
void Detach();
void Draw(IDirect3DDevice9* device,void* page,void* argument);
void Close();
bool Open();
} // namespace sdgo::oc_custom::client::experience
