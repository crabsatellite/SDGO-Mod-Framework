#include "../mods/quest_gifts_client/gift_display.h"
using namespace sdgo::quest_gifts;

int main() {
    constexpr uint32_t category=1120001, product=kTag+category, mail=359;
    static_assert(Category(product)==category);
    static_assert(!Category(category) && !Category(kTag) && !Category(0xffffffff));
    std::array<uint8_t,614> item{};
    std::memcpy(item.data(),&category,4);
    const char16_t name[]=u"奖励机体", icon[]=u"gift.spr";
    std::memcpy(item.data()+5,name,sizeof(name));
    std::memcpy(item.data()+114,icon,sizeof(icon));
    Product row{};
    if (!Build(row,product,item.data()) || Id(row.data()+5)!=product ||
        std::memcmp(row.data()+9,name,sizeof(name)) ||
        std::memcmp(row.data()+0x36f,icon,sizeof(icon))) return 1;
    if (Build(row,category,item.data()) || Build(row, product+1,item.data()) ||
        Build(row,product,nullptr)) return 2;
    std::memset(item.data()+114,0x27,100);
    if (Build(row,product,item.data())) return 3;
    std::array<uint8_t,kEntryBytes*6> entries{};
    auto* p=entries.data()+kEntryBytes;
    std::memcpy(p,&mail,4);
    std::memcpy(p+0x16e,&product,4);
    constexpr uint64_t gift=0x100000359ull;
    std::memcpy(p+0x166,&gift,8);
    if (MarkAcknowledged(entries.data(),p+kEntryBytes,mail) ||
        MarkAcknowledged(entries.data(),p+kEntryBytes,static_cast<uint32_t>(gift)) ||
        MarkAcknowledged(entries.data(),p+kEntryBytes,gift+1) ||
        MarkAcknowledged(entries.data(),p+1,gift) ||
        MarkAcknowledged(entries.data(),entries.data()+entries.size(),gift) ||
        p[0x156]) return 4;
    if (!MarkAcknowledged(entries.data(),p+kEntryBytes,gift) || !p[0x156]) return 5;
    p[0x156]=0;
    std::memcpy(p+0x16e,&category,4);
    if (MarkAcknowledged(entries.data(),p+kEntryBytes,gift) || p[0x156]) return 6;
    return 0;
}
