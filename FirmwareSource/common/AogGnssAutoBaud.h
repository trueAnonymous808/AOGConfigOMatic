// AogGnssAutoBaud - added to the AgOpenGPS Teensy firmwares (not part of the original AgOpenGPS Boards code).
//
// Finds a GNSS receiver on its serial port at whatever speed it is set to, and sets it to the firmware's own speed:
//  - while valid data comes (NMEA / Unicore lines with a good checksum, UBX or RTCM 3 frames with a good checksum)
//    nothing is touched;
//  - after LostMs without valid data it listens at each usual speed in turn, asking the receiver who it is at each
//    (u-blox UBX-MON-VER poll and Unicore VERSIONA, both harmless to the other kind);
//  - found at another speed: the receiver is told to use the firmware's speed (u-blox CFG-VALSET to RAM, BBR and
//    flash; Unicore CONFIG COM1 + SAVECONFIG), the port follows, and it is checked there. If the receiver does not
//    follow, the port stays at the receiver's own speed: it works either way;
//  - for the position receiver (setUpOutput): a receiver found at another speed, or one that sends valid data but
//    no GGA, also gets what AgOpenGPS needs: GGA and VTG on this port at 10 Hz, RTCM 3 corrections taken in;
//  - optionally (setPorts) the receiver is searched on other serial ports too, for boards wired another way: each
//    port at each speed, the firmware's own port first. Only on the first port does it ask; on the others it only
//    listens (they may be wired to something else) until a receiver is heard there. A receiver that was there
//    (or the port the firmware saved) is looked for only on its own port for HomeOnlyMs: a short silence (settings
//    saved, receiver restarted, unplugged for a moment) never takes the search to the other ports.
//
// Header only, no Arduino dependencies: the firmware gives it functions to restart the port at a speed, to write
// to the receiver, to log and (with setPorts) to switch to another port. Feed it every byte received on the current
// port and poll it from the loop.
//
// GPL-3.0, as the firmware it is part of.

#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

class AogGnssAutoBaud
{
public:
    typedef void (*BeginFn)(uint32_t baud);
    typedef void (*WriteFn)(const uint8_t* data, size_t len);
    typedef void (*LogFn)(const char* text, uint32_t value);
    // makes port index the current one (begin / write / feed are about it from now on); 0 is the firmware's own;
    // false: that port cannot be used now (another receiver is on it), the search goes on to the next
    typedef bool (*PortFn)(uint8_t port);

    enum Kind { KindUnknown = 0, KindUblox = 1, KindUnicore = 2 };

    static const uint32_t StartMs = 10000;    // after power on: a UM982 takes several seconds to start
    static const uint32_t LostMs = 3000;      // no valid data this long: search
    static const uint32_t RestMs = 15000;     // after a search that found nothing (nothing connected)
    static const uint32_t DwellMs = 1500;     // listening at each speed (a fresh F9P sends once a second)
    static const uint32_t SettleMs = 300;     // the settings go out at the old speed before the port changes
    static const uint32_t VerifyMs = 2500;    // at the new speed: valid data must come by then
    static const uint32_t NoGgaMs = 5000;     // valid data but no GGA this long: set the output up
    static const uint32_t HomeOnlyMs = 60000; // a receiver that was on a port: only that port searched this long
    static const uint8_t MaxSpeeds = 8;

    void begin(uint32_t targetBaud, bool setUpOutput, BeginFn beginFn, WriteFn writeFn, LogFn logFn, uint32_t nowMs)
    {
        target_ = targetBaud;
        setUpOutput_ = setUpOutput;
        begin_ = beginFn;
        write_ = writeFn;
        log_ = logFn;

        const uint32_t usual[] = { 115200, 38400, 9600, 230400, 921600, 57600, 19200 };
        speeds_[0] = target_;
        speedCount_ = 1;
        for (size_t i = 0; i < sizeof(usual) / sizeof(usual[0]) && speedCount_ < MaxSpeeds; i++)
            if (usual[i] != target_) speeds_[speedCount_++] = usual[i];

        baud_ = target_;     // the firmware opened the port at its own speed already
        portIndex_ = 0;
        lock(nowMs, StartMs);
    }

    // search on more ports than the firmware's own (index 0): count ports in all, switched by portFn
    void setPorts(uint8_t count, PortFn portFn)
    {
        portCount_ = count < 1 ? 1 : count;
        portFn_ = portFn;
    }

    // after setPorts: start on the port the receiver was found on last time (the firmware keeps it), at the
    // firmware's speed. A search starts from the port the receiver was on, so the usual one comes first.
    void startOn(uint8_t index, uint32_t nowMs)
    {
        if (index >= portCount_ || index == portIndex_ || !switchPort(index)) return;
        port(target_);
        lock(nowMs, StartMs);
        homeKnown_ = true;   // the receiver was here last time
    }

    // every byte the receiver sends
    void feed(uint8_t b)
    {
        switch (scan_)
        {
        case ScanIdle: idle(b); break;
        case ScanText: text(b); break;
        case ScanUbx: ubx(b); break;
        case ScanRtcm: rtcm(b); break;
        }
    }

    // from the loop
    void poll(uint32_t nowMs)
    {
        switch (state_)
        {
        case Locked: pollLocked(nowMs); break;
        case Probing: pollProbing(nowMs); break;
        case Settling: pollSettling(nowMs); break;
        case Verifying: pollVerifying(nowMs); break;
        }
    }

    bool searching() const { return state_ != Locked; }
    uint32_t baud() const { return baud_; }
    uint8_t port() const { return portIndex_; }
    Kind kind() const { return kind_; }
    uint32_t validItems() const { return valid_; }
    uint32_t ggaItems() const { return gga_; }

    // ---- for the tests and the firmware's own use ----

    // UBX frame: sync, class, id, length, payload, Fletcher checksum
    static size_t ubxFrame(uint8_t* out, uint8_t cls, uint8_t id, const uint8_t* payload, size_t len)
    {
        out[0] = 0xB5;
        out[1] = 0x62;
        out[2] = cls;
        out[3] = id;
        out[4] = (uint8_t)(len & 0xFF);
        out[5] = (uint8_t)(len >> 8);
        if (len) memcpy(out + 6, payload, len);
        uint8_t a = 0, c = 0;
        for (size_t i = 2; i < 6 + len; i++) { a += out[i]; c += a; }
        out[6 + len] = a;
        out[7 + len] = c;
        return 8 + len;
    }

    // CFG-VALSET to RAM, BBR and flash: the port speed, and for the position receiver what AgOpenGPS needs
    static size_t ubxSettings(uint8_t* out, uint32_t baud, bool output)
    {
        uint8_t p[64];
        size_t n = 0;
        p[n++] = 0x00;   // version
        p[n++] = 0x07;   // layers: RAM, BBR, flash
        p[n++] = 0x00;
        p[n++] = 0x00;
        n = item(p, n, 0x40520001, baud, 4);            // CFG-UART1-BAUDRATE
        if (output)
        {
            n = item(p, n, 0x10740002, 1, 1);           // CFG-UART1OUTPROT-NMEA
            n = item(p, n, 0x10730004, 1, 1);           // CFG-UART1INPROT-RTCM3X (the corrections)
            n = item(p, n, 0x209100BB, 1, 1);           // CFG-MSGOUT-NMEA_ID_GGA_UART1
            n = item(p, n, 0x209100B1, 1, 1);           // CFG-MSGOUT-NMEA_ID_VTG_UART1
            n = item(p, n, 0x30210001, 100, 2);         // CFG-RATE-MEAS: 100 ms, 10 Hz
        }
        return ubxFrame(out, 0x06, 0x8A, p, n);
    }

private:
    enum State { Locked, Probing, Settling, Verifying };
    enum Scan { ScanIdle, ScanText, ScanUbx, ScanRtcm };

    BeginFn begin_ = nullptr;
    WriteFn write_ = nullptr;
    LogFn log_ = nullptr;
    uint32_t target_ = 460800;
    bool setUpOutput_ = false;
    uint32_t speeds_[MaxSpeeds];
    uint8_t speedCount_ = 0;
    PortFn portFn_ = nullptr;
    uint8_t portCount_ = 1;

    State state_ = Locked;
    uint32_t baud_ = 0;
    uint8_t portIndex_ = 0;
    uint8_t firstPort_ = 0;       // where the search began: the port the receiver was on
    uint16_t step_ = 0;           // the search goes through port x speed, from firstPort_ on
    uint32_t since_ = 0;          // when the current state began
    uint32_t lostAfter_ = LostMs;
    uint32_t lastValidMs_ = 0;
    uint32_t lastGgaMs_ = 0;
    uint32_t seenValid_ = 0, seenGga_ = 0;
    uint32_t foundBaud_ = 0;
    uint8_t failedSwitches_ = 0;
    bool homeKnown_ = false;      // the receiver was on the current port (or it is the saved one)
    bool missing_ = false;        // no receiver since missingSince_
    uint32_t missingSince_ = 0;
    uint8_t sweepPorts_ = 1;      // ports this search goes through: 1 = only the one it began on
    bool outputDone_ = false;
    Kind kind_ = KindUnknown;

    // what the scanner counted
    uint32_t valid_ = 0, gga_ = 0, answers_ = 0, own_ = 0;
    uint32_t seenOwn_ = 0;

    Scan scan_ = ScanIdle;
    // text line
    char head_[9];
    uint16_t lineLen_ = 0;
    uint8_t xor_ = 0;
    bool afterStar_ = false, semicolon_ = false;
    uint8_t starDigits_ = 0;
    char star_[9];
    // binary frame
    size_t got_ = 0, want_ = 0;
    uint8_t ck0_ = 0, ck1_ = 0, cls_ = 0, id_ = 0;
    uint8_t lenLo_ = 0;
    uint32_t crc_ = 0;

    static size_t item(uint8_t* p, size_t n, uint32_t key, uint32_t value, int size)
    {
        for (int i = 0; i < 4; i++) p[n++] = (uint8_t)(key >> (8 * i));
        for (int i = 0; i < size; i++) p[n++] = (uint8_t)(value >> (8 * i));
        return n;
    }

    void say(const char* text, uint32_t value)
    {
        if (log_) log_(text, value);
    }

    void send(const uint8_t* d, size_t n)
    {
        if (write_) write_(d, n);
    }

    void sendText(const char* s)
    {
        send((const uint8_t*)s, strlen(s));
    }

    void port(uint32_t baud)
    {
        baud_ = baud;
        if (begin_) begin_(baud);
    }

    // false: the firmware cannot give that port now (another receiver is on it); nothing changed then
    bool switchPort(uint8_t index)
    {
        if (index == portIndex_) return true;
        if (portFn_ && !portFn_(index)) return false;
        portIndex_ = index;
        scan_ = ScanIdle;   // a part line / frame of the other port means nothing here
        return true;
    }

    uint8_t portAt(uint16_t step) const { return (uint8_t)((firstPort_ + step / speedCount_) % portCount_); }

    // nothing anywhere: back to the port it was on, at the firmware's speed; look again later
    void giveUp(uint32_t now)
    {
        say("GNSS: no receiver found, trying again later at", target_);
        if (!switchPort(firstPort_)) switchPort(0);
        port(target_);
        lock(now, sweepPorts_ < portCount_ ? LostMs : RestMs);   // its own port only: again soon
    }

    // ---- states ----

    void lock(uint32_t now, uint32_t lostAfter)
    {
        state_ = Locked;
        since_ = now;
        lostAfter_ = lostAfter;
        lastValidMs_ = now;
        lastGgaMs_ = now;
        seenValid_ = valid_;
        seenGga_ = gga_;
    }

    void pollLocked(uint32_t now)
    {
        if (valid_ != seenValid_)
        {
            seenValid_ = valid_;
            lastValidMs_ = now;
            lostAfter_ = LostMs;   // something is connected after all
            homeKnown_ = true;
            missing_ = false;
        }
        if (gga_ != seenGga_)
        {
            seenGga_ = gga_;
            lastGgaMs_ = now;
        }

        if (now - lastValidMs_ > lostAfter_)
        {
            say("GNSS: no valid data, searching the receiver's speed", baud_);
            kind_ = KindUnknown;
            failedSwitches_ = 0;
            firstPort_ = portIndex_;
            if (!missing_) { missing_ = true; missingSince_ = lastValidMs_; }
            sweepPorts_ = homeKnown_ && now - missingSince_ < HomeOnlyMs ? 1 : portCount_;
            probe(now, 0);
            return;
        }

        // data comes, but no position: the receiver is not set up for AgOpenGPS (once per start)
        if (setUpOutput_ && !outputDone_ && now - lastValidMs_ < 1000 && now - lastGgaMs_ > NoGgaMs)
        {
            say("GNSS: valid data but no GGA, setting the receiver's output up at", baud_);
            sendSettings(baud_, true);
            if (kind_ != KindUblox) sendText("SAVECONFIG\r\n");
            outputDone_ = true;
            lastGgaMs_ = now;
        }
    }

    void probe(uint32_t now, uint16_t step)
    {
        const uint16_t total = (uint16_t)speedCount_ * sweepPorts_;
        while (!switchPort(portAt(step)))
        {
            step = (uint16_t)((step / speedCount_ + 1) * speedCount_);   // that port is busy: the next one
            if (step >= total) { giveUp(now); return; }
        }
        state_ = Probing;
        step_ = step;
        since_ = now;
        port(speeds_[step % speedCount_]);
        seenValid_ = valid_;
        seenOwn_ = own_;
        answers_ = 0;
        // other ports may be wired to something else: there it only listens
        if (portIndex_ != 0) return;
        // who is there: a u-blox answers MON-VER, a Unicore VERSIONA; each ignores the other's
        uint8_t f[8];
        send(f, ubxFrame(f, 0x0A, 0x04, nullptr, 0));
        sendText("\r\nVERSIONA\r\n");
    }

    void pollProbing(uint32_t now)
    {
        // on another port RTCM alone is not enough: a correction radio may be wired there
        bool found = portIndex_ == 0 ? (valid_ - seenValid_ >= 2 || answers_ > 0) : own_ - seenOwn_ >= 2;
        if (found)
        {
            foundBaud_ = baud_;
            if (portIndex_ != 0) say("GNSS: receiver found on another serial port, number", portIndex_);
            say("GNSS: receiver found at", baud_);
            if (baud_ == target_)
            {
                lock(now, LostMs);
                return;
            }
            // tell it to use the firmware's speed (and set the output up), then follow it
            sendSettings(target_, setUpOutput_);
            state_ = Settling;
            since_ = now;
            return;
        }
        if (now - since_ < DwellMs) return;

        if (step_ + 1 < (uint16_t)speedCount_ * sweepPorts_)
        {
            probe(now, step_ + 1);
            return;
        }
        giveUp(now);
    }

    void pollSettling(uint32_t now)
    {
        if (now - since_ < SettleMs) return;
        port(target_);
        state_ = Verifying;
        since_ = now;
        seenValid_ = valid_;
    }

    void pollVerifying(uint32_t now)
    {
        if (valid_ - seenValid_ >= 2)
        {
            say("GNSS: receiver set to", target_);
            if (kind_ != KindUblox) sendText("SAVECONFIG\r\n");   // Unicore keeps it only when saved
            if (setUpOutput_) outputDone_ = true;
            lock(now, LostMs);
            return;
        }
        if (now - since_ < VerifyMs) return;

        failedSwitches_++;
        if (failedSwitches_ >= 2)
        {
            // it does not take the setting: work at its own speed
            say("GNSS: the receiver keeps its speed, using", foundBaud_);
            port(foundBaud_);
            lock(now, LostMs);
            return;
        }
        say("GNSS: the receiver did not follow, searching again", target_);
        probe(now, 0);
    }

    // the settings for the kind found (both when not known: each kind ignores the other's)
    void sendSettings(uint32_t baud, bool output)
    {
        if (kind_ != KindUnicore)
        {
            uint8_t f[80];
            send(f, ubxSettings(f, baud, output));
        }
        if (kind_ != KindUblox)
        {
            if (output)
            {
                sendText("GPGGA COM1 0.1\r\n");
                sendText("GPVTG COM1 0.1\r\n");
            }
            if (baud != baud_)
            {
                char line[32];
                strcpy(line, "CONFIG COM1 ");
                char digits[12];
                int n = 0;
                uint32_t v = baud;
                do { digits[n++] = (char)('0' + v % 10); v /= 10; } while (v && n < 11);
                size_t at = strlen(line);
                while (n > 0) line[at++] = digits[--n];
                line[at++] = '\r';
                line[at++] = '\n';
                line[at] = 0;
                sendText(line);
            }
        }
    }

    // ---- the scanner: counts what is valid ----

    void good()
    {
        valid_++;
        own_++;      // what only a receiver sends (NMEA, Unicore, UBX)
    }

    void idle(uint8_t b)
    {
        if (b == '$' || b == '#')
        {
            scan_ = ScanText;
            lineLen_ = 0;
            xor_ = 0;
            afterStar_ = false;
            semicolon_ = false;
            starDigits_ = 0;
            head_[lineLen_++] = (char)b;
        }
        else if (b == 0xB5)
        {
            scan_ = ScanUbx;
            got_ = 1;
            ck0_ = ck1_ = 0;
        }
        else if (b == 0xD3)
        {
            scan_ = ScanRtcm;
            got_ = 1;
            crc_ = crcByte(0, b);
        }
    }

    void text(uint8_t b)
    {
        if (b == '\r' || b == '\n')
        {
            endLine();
            scan_ = ScanIdle;
            return;
        }
        if (b < 0x20 || b > 0x7E || lineLen_ > 400)
        {
            scan_ = ScanIdle;
            idle(b);   // a frame may start here
            return;
        }
        if (lineLen_ < sizeof(head_) - 1) head_[lineLen_] = (char)b;
        lineLen_++;
        if (afterStar_)
        {
            if (starDigits_ < sizeof(star_) - 1) star_[starDigits_] = (char)b;
            starDigits_++;
        }
        else if (b == '*') afterStar_ = true;
        else
        {
            xor_ ^= b;
            if (b == ';') semicolon_ = true;
        }
    }

    static int hex(char c)
    {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        return -1;
    }

    void endLine()
    {
        size_t h = lineLen_ < sizeof(head_) - 1 ? lineLen_ : sizeof(head_) - 1;
        head_[h] = 0;
        if (!afterStar_ || lineLen_ < 8) return;

        if (head_[0] == '$')
        {
            // NMEA: two hex digits of the XOR of everything between '$' and '*'
            if (starDigits_ != 2) return;
            int hi = hex(star_[0]), lo = hex(star_[1]);
            if (hi < 0 || lo < 0 || ((hi << 4) | lo) != xor_) return;
            good();
            if (head_[3] == 'G' && head_[4] == 'G' && head_[5] == 'A') gga_++;
            if (strncmp(head_, "$command", 8) == 0)
            {
                kind_ = KindUnicore;
                answers_++;
            }
        }
        else
        {
            // Unicore log "#NAME,...;...*crc32": the header and the eight hex digits of its CRC
            if (!semicolon_ || starDigits_ != 8) return;
            for (int i = 0; i < 8; i++)
                if (hex(star_[i]) < 0) return;
            good();
            kind_ = KindUnicore;
            answers_++;
        }
    }

    void ubx(uint8_t b)
    {
        got_++;
        if (got_ == 2)
        {
            if (b != 0x62) { scan_ = ScanIdle; idle(b); }
            return;
        }
        if (got_ <= 6)
        {
            ck0_ += b;
            ck1_ += ck0_;
            if (got_ == 3) cls_ = b;
            else if (got_ == 4) id_ = b;
            else if (got_ == 5) lenLo_ = b;
            else
            {
                size_t len = (size_t)lenLo_ | ((size_t)b << 8);
                if (len > 4096) { scan_ = ScanIdle; return; }
                want_ = 6 + len + 2;
            }
            return;
        }
        if (got_ <= want_ - 2)
        {
            ck0_ += b;
            ck1_ += ck0_;
            return;
        }
        if (got_ == want_ - 1)
        {
            if (b != ck0_) scan_ = ScanIdle;
            return;
        }
        // the last byte
        scan_ = ScanIdle;
        if (b != ck1_) return;
        good();
        kind_ = KindUblox;
        if ((cls_ == 0x0A && id_ == 0x04) || cls_ == 0x05) answers_++;   // MON-VER, ACK/NAK
    }

    static uint32_t crcByte(uint32_t crc, uint8_t b)
    {
        crc ^= (uint32_t)b << 16;
        for (int k = 0; k < 8; k++)
        {
            crc <<= 1;
            if (crc & 0x1000000) crc ^= 0x1864CFB;
        }
        return crc & 0xFFFFFF;
    }

    void rtcm(uint8_t b)
    {
        got_++;
        if (got_ == 2)
        {
            if (b & 0xFC) { scan_ = ScanIdle; idle(b); return; }   // reserved bits must be 0
            lenLo_ = b;
            crc_ = crcByte(crc_, b);
            return;
        }
        if (got_ == 3)
        {
            want_ = 3 + (((size_t)(lenLo_ & 0x03) << 8) | b) + 3;
            crc_ = crcByte(crc_, b);
            return;
        }
        if (got_ <= want_ - 3)
        {
            crc_ = crcByte(crc_, b);
            return;
        }
        // the three CRC bytes, compared one by one
        int k = (int)(want_ - got_);   // 2, 1, 0
        uint8_t expect = (uint8_t)(crc_ >> (8 * k));
        if (b != expect) { scan_ = ScanIdle; return; }
        if (k == 0)
        {
            scan_ = ScanIdle;
            valid_++;   // RTCM: valid, but a correction radio sends it too, so not taken as a receiver on another port
        }
    }
};
