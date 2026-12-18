// Host stand-in for NativeEthernet's EthernetUDP (host tests only): datagrams put in by the test come out of
// parsePacket / read, datagrams the code sends are kept for the test to look at.
#pragma once
#include "Arduino.h"
#include <deque>
#include <vector>

class EthernetUDP
{
public:
    std::deque<std::vector<uint8_t>> incoming;
    std::vector<std::vector<uint8_t>> sent;
    IPAddress from = IPAddress(192, 168, 5, 10);
    uint16_t fromPort = 50000;

    uint8_t begin(uint16_t) { return 1; }

    int parsePacket()
    {
        if (incoming.empty()) return 0;
        current_ = incoming.front();
        incoming.pop_front();
        pos_ = 0;
        return (int)current_.size();
    }

    int read(uint8_t* buf, size_t len)
    {
        size_t n = current_.size() - pos_;
        if (n > len) n = len;
        memcpy(buf, current_.data() + pos_, n);
        pos_ += n;
        return (int)n;
    }

    int read(char* buf, size_t len) { return read((uint8_t*)buf, len); }
    IPAddress remoteIP() { return from; }
    uint16_t remotePort() { return fromPort; }

    int beginPacket(IPAddress, uint16_t)
    {
        building_.clear();
        return 1;
    }

    size_t write(const uint8_t* data, size_t len)
    {
        building_.insert(building_.end(), data, data + len);
        return len;
    }

    int endPacket()
    {
        sent.push_back(building_);
        return 1;
    }

private:
    std::vector<uint8_t> current_, building_;
    size_t pos_ = 0;
};
