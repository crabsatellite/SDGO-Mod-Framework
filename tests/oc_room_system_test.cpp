// Room-system choice from a room title (OC Mods in "room" mode): !oc, !g1, !g2
// and the default, through the core room-command service and the older-core
// fallback alike.
#include "ai_test_support.h"
#include "sdgo/oc_room_system.h"

#include <cstring>
#include "../mods/oc_custom_client/room_snapshot.h"

namespace oc = sdgo::oc_custom;

namespace {
int Service(const char* text, uint32_t length, const char* name, uint32_t flags, SdgoRoomCommand* out) {
    return sdgo::room_commands::Parse(text, length, name, flags, out);
}

void Expect(const char* title, oc::RoomSystem expected) {
    SdgoApi api{};
    api.size = sizeof(api);
    api.FindRoomCommand = &Service;
    const auto length = static_cast<uint32_t>(std::strlen(title));
    CHECK(oc::RoomSystemOfTitle(&api, title, length) == expected);
    api.size = static_cast<uint32_t>(offsetof(SdgoApi, FindRoomCommand));
    CHECK(oc::RoomSystemOfTitle(&api, title, length) == expected);
}
} // namespace

int main() {
    SCENARIO("room title snapshots never dereference retired room storage");
    auto* room = static_cast<std::uint8_t*>(VirtualAlloc(nullptr,4096,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
    CHECK(room);
    char text[21]{};
    std::uint32_t length = 0;
    room[0x79] = 20;
    std::memcpy(room + 0x7a, "1234567890123456 !oc", 20);
    CHECK(oc::SnapshotTitle(room, text, length));
    CHECK(length == 20 && text[20] == 0);
    Expect(text, oc::RoomSystem::oc);
    room[0x79] = 21;
    CHECK(!oc::SnapshotTitle(room, text, length) && !length && !text[0]);
    DWORD prior = 0;
    CHECK(VirtualProtect(room,4096,PAGE_NOACCESS,&prior));
    SetLastError(1234);
    CHECK(!oc::SnapshotTitle(room, text, length));
    CHECK(!length && !text[0] && GetLastError() == 1234);
    CHECK(VirtualFree(room,0,MEM_RELEASE));
    CHECK(!oc::SnapshotTitle(nullptr, text, length));
    SCENARIO("each command selects its system and no command keeps G改 2.0");
    Expect("gt1a2b !ai e2 a1 !oc", oc::RoomSystem::oc);
    Expect("gt1a2b !ai e2 a1 !g1", oc::RoomSystem::g1);
    Expect("gt1a2b !ai e2 a1 !g2", oc::RoomSystem::parts);
    Expect("gt1a2b !ai e2 a1", oc::RoomSystem::parts);
    Expect("!OC practice", oc::RoomSystem::oc);
    Expect("!G1", oc::RoomSystem::g1);

    SCENARIO("!oc wins over !g1 in either order");
    Expect("room !g1 !oc", oc::RoomSystem::oc);
    Expect("room !oc !g1", oc::RoomSystem::oc);

    SCENARIO("malformed or unknown commands keep the default");
    for (const char* title : {"room!oc", "!oc3", "!ocx", "!g", "!g3", "!g0", "!g1x", "x!g1", "", "!"})
        Expect(title, oc::RoomSystem::parts);

    SCENARIO("names for logs and labels");
    CHECK(std::strcmp(oc::RoomSystemName(oc::RoomSystem::oc), "oc") == 0);
    CHECK(std::strcmp(oc::RoomSystemName(oc::RoomSystem::g1), "g1") == 0);
    CHECK(std::strcmp(oc::RoomSystemName(oc::RoomSystem::parts), "g2") == 0);
    CHECK(std::wcscmp(oc::RoomSystemLabel(oc::RoomSystem::g1), L"G改 1.0") == 0);
    return ai_test::Finish();
}
