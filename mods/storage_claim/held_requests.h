#pragma once
#include <cstdint>
#include <deque>
#include <utility>
#include <vector>

namespace sdgo::storage {
// The World refuses a request of an account while another one is in progress.
// While a claim continues behind another page, what the player does there comes
// first: a request made during the claim's own round trip waits for that answer,
// and the claim then stays quiet for a moment.
class HeldRequests {
public:
    static constexpr size_t kCapacity=64;
    static constexpr int kMaxBytes=0x4000;
    static constexpr uint64_t kMaxHoldMs=2000,kYieldMs=600;
    struct Request {void* connection;int socket;std::vector<uint8_t> bytes;int flags;};

    // True when the request was kept; the caller reports it as sent.
    bool Hold(void* connection,int socket,const uint8_t* data,int size,int flags,uint64_t now) {
        if(!data || size<=0 || size>kMaxBytes || requests_.size()>=kCapacity)return false;
        if(requests_.empty())since_=now;
        requests_.push_back({connection,socket,{data,data+size},flags});
        return true;
    }
    void GiveWay(uint64_t now){quietUntil_=now+kYieldMs;}
    bool Quiet(uint64_t now)const{return requests_.empty() && now>=quietUntil_;}
    bool Empty()const{return requests_.empty();}
    bool Due(bool answered,uint64_t now)const{return !requests_.empty() && (answered || now-since_>=kMaxHoldMs);}
    std::deque<Request> Take(uint64_t now){GiveWay(now);return std::exchange(requests_,{});}
private:
    std::deque<Request> requests_;
    uint64_t since_=0,quietUntil_=0;
};
}
