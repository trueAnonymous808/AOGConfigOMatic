// Host tests of common/AogNetUpdate.h: the update protocol and its state machine, the steering lock (Busy), the
// outputs switched off before erasing / installing, and the checked copy over the program. The flash is a RAM array.
//   tests\run-tests.ps1   (needs a host g++, e.g. MSYS2 ucrt64)

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>
#include "Arduino.h"
#include "NativeEthernetUdp.h"

static std::vector<uint8_t> flash(0x800000, 0xFF);   // 8 MB from 0x60000000
static int erases64k = 0, sectorErases = 0, writes = 0;
static int corruptCopies = 0;      // the next copies over the program that get a bit wrong (a failing write)
static bool restarted = false;
static bool irqsMasked = false;
static std::vector<std::string> events;   // "stop", "erase", "install" in the order they happened

static size_t at(void* addr) { return (size_t)((uintptr_t)addr - 0x60000000u); }

extern "C" void eepromemu_flash_write(void* addr, const void* data, uint32_t len)
{
    size_t a = at(addr);
    const uint8_t* d = (const uint8_t*)data;
    for (uint32_t i = 0; i < len; i++) flash[a + i] &= d[i];   // NOR flash: a write only clears bits
    if (a == 0x100 && corruptCopies > 0) { flash[a] ^= 0x01; corruptCopies--; }
    writes++;
}
extern "C" void eepromemu_flash_erase_sector(void* addr)
{
    size_t a = at(addr) & ~(size_t)0xFFF;
    for (size_t i = 0; i < 4096; i++) flash[a + i] = 0xFF;
    sectorErases++;
    if (sectorErases == 1) events.push_back("install");
}
extern "C" void eepromemu_flash_erase_64K_block(void* addr)
{
    size_t a = at(addr) & ~(size_t)0xFFFF;
    for (size_t i = 0; i < 0x10000; i++) flash[a + i] = 0xFF;
    erases64k++;
    events.push_back("erase");
}

#define AOG_FLASH_PTR(addr) ((const uint8_t*)flash.data() + ((uint32_t)(addr) - 0x60000000u))
#define AOG_NETUPDATE_MASK_IRQS() (irqsMasked = true)
#define AOG_NETUPDATE_RESTART() (restarted = true)
#define private public
#include "../common/AogNetUpdate.h"
#undef private

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("  FAILED line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

static bool steering = false;
static int stops = 0;
static bool mayUpdate() { return !steering; }
static void stopOutputs() { stops++; events.push_back("stop"); }

static void reset()
{
    std::fill(flash.begin(), flash.end(), 0xFF);
    erases64k = sectorErases = writes = corruptCopies = stops = 0;
    restarted = irqsMasked = steering = false;
    events.clear();
}

static std::vector<uint8_t> msg(char cmd, const std::vector<uint8_t>& payload = {})
{
    std::vector<uint8_t> m = { 'A', 'O', 'G', 'F', 'W', (uint8_t)cmd };
    m.insert(m.end(), payload.begin(), payload.end());
    return m;
}

static void put32(std::vector<uint8_t>& v, uint32_t x) { for (int i = 0; i < 4; i++) v.push_back((uint8_t)(x >> (8 * i))); }

// one message in, its answer out: { letter, status, extra... } (empty: no answer)
static std::vector<uint8_t> ask(AogNetUpdate& u, const std::vector<uint8_t>& m)
{
    u.udp_.sent.clear();
    u.udp_.incoming.push_back(m);
    u.poll();
    if (u.udp_.sent.empty()) return {};
    const std::vector<uint8_t>& r = u.udp_.sent.back();
    // the PGN: 80 81 78 B1 len body crc
    if (r.size() < 6 || r[0] != 0x80 || r[1] != 0x81 || r[2] != 0x78 || r[3] != 0xB1 || r.size() != (size_t)r[4] + 6) return { 'X' };
    uint8_t crc = 0;
    for (size_t i = 2; i < r.size() - 1; i++) crc += r[i];
    if (crc != r.back()) return { 'X' };
    return std::vector<uint8_t>(r.begin() + 5, r.end() - 1);
}

static std::vector<uint8_t> image(uint32_t size)
{
    std::vector<uint8_t> img(size);
    for (uint32_t i = 0; i < size; i++) img[i] = (uint8_t)(i * 7 + 3);
    memcpy(img.data(), "FCFB", 4);
    img[0x1000] = 0xD1;
    return img;
}

static std::vector<uint8_t> beginMsg(const std::vector<uint8_t>& img)
{
    std::vector<uint8_t> p;
    put32(p, (uint32_t)img.size());
    put32(p, AogNetUpdate::crc32(img.data(), (uint32_t)img.size()));
    return msg('B', p);
}

static std::vector<uint8_t> pieceMsg(const std::vector<uint8_t>& img, uint32_t offset, uint16_t len)
{
    std::vector<uint8_t> p;
    put32(p, offset);
    p.push_back((uint8_t)len);
    p.push_back((uint8_t)(len >> 8));
    p.insert(p.end(), img.begin() + offset, img.begin() + offset + len);
    return msg('D', p);
}

static bool sendAll(AogNetUpdate& u, const std::vector<uint8_t>& img)
{
    for (uint32_t off = 0; off < img.size(); off += 1024)
    {
        uint16_t len = (uint16_t)std::min<size_t>(1024, img.size() - off);
        std::vector<uint8_t> a = ask(u, pieceMsg(img, off, len));
        if (a.size() < 6 || a[0] != 'd' || a[1] != 0) return false;
    }
    return true;
}

int main()
{
    {
        std::printf("crc32: the same check value as IntelHex.Crc32 in AgLibrary\n");
        const char* s = "123456789";
        CHECK(AogNetUpdate::crc32((const uint8_t*)s, 9) == 0xCBF43926u);
    }
    {
        std::printf("query: protocol version 1, the largest image and the name\n");
        reset();
        AogNetUpdate u;
        u.begin("AIO v4 (OTA & RawGNSS), Dec 18 2026 10:11:12", mayUpdate, stopOutputs);
        std::vector<uint8_t> a = ask(u, msg('Q'));
        CHECK(a.size() > 4 && a[0] == 'q' && a[1] == 0 && a[2] == 1 && a[3] == 0x40);
        CHECK(std::string(a.begin() + 4, a.end()) == "AIO v4 (OTA & RawGNSS), Dec 18 2026 10:11:12");
    }
    {
        std::printf("begin while steering or moving: Busy, nothing erased, the outputs left to the steering loop\n");
        reset();
        AogNetUpdate u;
        u.begin("x", mayUpdate, stopOutputs);
        steering = true;
        std::vector<uint8_t> a = ask(u, beginMsg(image(0x3000)));
        CHECK(a.size() == 2 && a[0] == 'b' && a[1] == AogNetUpdate::Busy);
        CHECK(erases64k == 0);
        CHECK(stops == 0);
        // and a piece after it is refused: nothing was started
        a = ask(u, pieceMsg(image(0x3000), 0, 1024));
        CHECK(a.size() == 6 && a[0] == 'd' && a[1] == AogNetUpdate::NotStarted);
    }
    {
        std::printf("begin standing: every output off first, then the erasing\n");
        reset();
        AogNetUpdate u;
        u.begin("x", mayUpdate, stopOutputs);
        std::vector<uint8_t> a = ask(u, beginMsg(image(0x21000)));
        CHECK(a.size() == 2 && a[0] == 'b' && a[1] == AogNetUpdate::Ok);
        CHECK(erases64k == 3);
        CHECK(!events.empty() && events.front() == "stop");
    }
    {
        std::printf("too big / too small / short begin refused\n");
        reset();
        AogNetUpdate u;
        u.begin("x", mayUpdate, stopOutputs);
        std::vector<uint8_t> p;
        put32(p, 0x500000);
        put32(p, 0);
        CHECK(ask(u, msg('B', p))[1] == AogNetUpdate::TooBig);
        p.clear();
        put32(p, 0x100);
        put32(p, 0);
        CHECK(ask(u, msg('B', p))[1] == AogNetUpdate::TooBig);
        CHECK(ask(u, msg('B', { 1, 2, 3 }))[1] == AogNetUpdate::BadMessage);
        CHECK(erases64k == 0);
    }
    {
        std::printf("pieces: a repeat is confirmed again, out of order refused, the image lands in the buffer\n");
        reset();
        AogNetUpdate u;
        u.begin("x", mayUpdate, stopOutputs);
        std::vector<uint8_t> img = image(0x2400);
        ask(u, beginMsg(img));
        std::vector<uint8_t> a = ask(u, pieceMsg(img, 0, 1024));
        CHECK(a.size() == 6 && a[1] == 0 && a[2] == 0);
        a = ask(u, pieceMsg(img, 0, 1024));   // a repeat (the answer was lost)
        CHECK(a.size() == 6 && a[1] == 0);
        a = ask(u, pieceMsg(img, 2048, 1024));   // one skipped
        CHECK(a.size() == 6 && a[1] == AogNetUpdate::OutOfOrder && a[2] == 0x00 && a[3] == 0x08);
        a = ask(u, pieceMsg(img, 1024, 1024));
        CHECK(a.size() == 6 && a[1] == 0);
        a = ask(u, pieceMsg(img, 2048, 1024));
        CHECK(a.size() == 6 && a[1] == 0);
        CHECK(memcmp(&flash[0x400000], img.data(), 3072) == 0);
        a = ask(u, pieceMsg(img, 3072, 1025));   // more than 1024 bytes in one piece
        CHECK(a.size() == 6 && a[1] == AogNetUpdate::OutOfOrder);
    }
    {
        std::printf("end before all pieces: not started\n");
        reset();
        AogNetUpdate u;
        u.begin("x", mayUpdate, stopOutputs);
        std::vector<uint8_t> img = image(0x2400);
        ask(u, beginMsg(img));
        ask(u, pieceMsg(img, 0, 1024));
        std::vector<uint8_t> a = ask(u, msg('E'));
        CHECK(a.size() == 2 && a[0] == 'e' && a[1] == AogNetUpdate::NotStarted);
        CHECK(!restarted);
    }
    {
        std::printf("end while steering: Busy, nothing installed; standing again: installed, checked, restarted\n");
        reset();
        AogNetUpdate u;
        u.begin("x", mayUpdate, stopOutputs);
        std::vector<uint8_t> img = image(0x5100);
        std::vector<uint8_t> old(0x5100, 0x5A);
        memcpy(&flash[0], old.data(), old.size());
        ask(u, beginMsg(img));
        CHECK(sendAll(u, img));
        steering = true;
        stops = 0;
        events.clear();
        std::vector<uint8_t> a = ask(u, msg('E'));
        CHECK(a.size() == 2 && a[0] == 'e' && a[1] == AogNetUpdate::Busy);
        CHECK(!restarted && sectorErases == 0 && stops == 0);
        CHECK(memcmp(&flash[0], old.data(), old.size()) == 0);   // the running program untouched
        steering = false;
        a = ask(u, msg('E'));
        CHECK(a.size() == 2 && a[0] == 'e' && a[1] == AogNetUpdate::Ok);
        CHECK(restarted && irqsMasked);
        CHECK(memcmp(&flash[0], img.data(), img.size()) == 0);
        CHECK(events.size() >= 2 && events[0] == "stop" && events.back() == "install");
        CHECK(stops >= 1);
    }
    {
        std::printf("end with a wrong CRC or no Teensy 4 image: refused, nothing installed\n");
        reset();
        AogNetUpdate u;
        u.begin("x", mayUpdate, stopOutputs);
        std::vector<uint8_t> img = image(0x2400);
        std::vector<uint8_t> p;
        put32(p, (uint32_t)img.size());
        put32(p, 0x12345678);
        ask(u, msg('B', p));
        CHECK(sendAll(u, img));
        std::vector<uint8_t> a = ask(u, msg('E'));
        CHECK(a.size() == 2 && a[1] == AogNetUpdate::BadCrc);
        img[0] = 'X';
        ask(u, beginMsg(img));
        CHECK(sendAll(u, img));
        a = ask(u, msg('E'));
        CHECK(a.size() == 2 && a[1] == AogNetUpdate::NotTeensy4);
        CHECK(!restarted && sectorErases == 0);
    }
    {
        std::printf("install: a copy that does not read back right is made again\n");
        reset();
        AogNetUpdate u;
        u.begin("x", mayUpdate, stopOutputs);
        std::vector<uint8_t> img = image(0x3000);
        memcpy(&flash[0x400000], img.data(), img.size());
        uint32_t crc = AogNetUpdate::crc32(img.data(), (uint32_t)img.size());
        corruptCopies = 1;
        CHECK(u.copyImage((uint32_t)img.size(), crc));
        CHECK(memcmp(&flash[0], img.data(), img.size()) == 0);
        CHECK(sectorErases == 6);   // 3 sectors, twice
        corruptCopies = 10;
        sectorErases = 0;
        CHECK(!u.copyImage((uint32_t)img.size(), crc));   // it keeps failing: three tries, then the restart anyway
        CHECK(sectorErases == 9);
    }
    {
        std::printf("no check given (old callers): the update works as before\n");
        reset();
        AogNetUpdate u;
        u.begin("x");
        std::vector<uint8_t> img = image(0x2400);
        CHECK(ask(u, beginMsg(img))[1] == AogNetUpdate::Ok);
        CHECK(sendAll(u, img));
        CHECK(ask(u, msg('E'))[1] == AogNetUpdate::Ok);
        CHECK(restarted);
    }
    {
        std::printf("not for us: no answer\n");
        reset();
        AogNetUpdate u;
        u.begin("x", mayUpdate, stopOutputs);
        CHECK(ask(u, { 'A', 'O', 'G', 'X', 'X', 'Q' }).empty());
        CHECK(ask(u, msg('Z')).empty());
    }

    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
