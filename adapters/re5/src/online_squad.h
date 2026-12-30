#pragma once
#include "build_stacks.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <sstream>
#include <string>
#include <utility>

namespace rmre5::squad {
// A member writes only its own row. Never accept a seat number supplied by
// another client as the sender. A round change invalidates every serial.
inline std::string Label(std::string text) {
    for (char& ch : text) if (ch < 32 || ch > 126 || ch == '|') ch = ' ';
    if (text.size() > 56) text.resize(56);
    return text;
}
struct Gift {
    int serial = 0, to = 0, item = 0, debited = 0;
    bool Valid(int from, int players) const {
        if (!serial) return !to && !item && !debited;
        return serial > 0 && serial <= 100000 && to >= 0 && to < players && to != from &&
               buildstacks::IsAmmo(item) && (debited == 0 || debited == 1);
    }
};
struct Row {
    int seq = 0, call = 0, help = 0;
    Gift gift;
    // Serial of the reservation, successful handoff or refusal for each source.
    std::array<int,4> ready{}, done{}, refused{};
    std::string skill, guns, curses, moves;
    std::array<std::string,4> rewards{};
    std::array<int,24> taken{};
    std::string Encode(std::uint64_t epoch, int seat) const {
        std::ostringstream s;
        s << epoch << ' ' << seq << ' ' << call << ' ' << help << ' ' << gift.serial << ' ' << gift.to
          << ' ' << gift.item << ' ' << gift.debited;
        for (int i = 0; i < 4; ++i) s << ' ' << ready[i] << ' ' << done[i] << ' ' << refused[i];
        if (!seat) for (int v : taken) s << ' ' << v;
        for (const auto* text : {&skill, &guns, &curses, &moves}) s << '|' << Label(*text);
        if (!seat) for (const auto& reward : rewards) s << '|' << Label(reward);
        return s.str() + '|';
    }
    bool Read(const std::string& data, std::uint64_t epoch, int from, int players) {
        if (from < 0 || from >= players || players < 3 || players > 4 || data.empty() || data.size() > 900) return false;
        Row row;
        std::istringstream s(data);
        std::uint64_t id;
        auto& offer = row.gift;
        if (!(s >> id >> row.seq >> row.call >> row.help >> offer.serial >> offer.to >> offer.item >> offer.debited) ||
            !epoch || id != epoch || row.seq <= seq || row.call < 0 || row.call < call ||
            (row.help != 0 && row.help != 1) || !offer.Valid(from, players)) return false;
        for (int i = 0; i < 4; ++i)
            for (int* v : {&row.ready[i], &row.done[i], &row.refused[i]})
                if (!(s >> *v) || *v < 0 || *v > 100000) return false;
        if (!from) for (int& v : row.taken) if (!(s >> v) || v < 0 || v > players) return false;
        if (s.get() != '|') return false;
        const auto read = [&](std::string& v) { return std::getline(s,v,'|') && !s.eof() && v == Label(v); };
        for (auto* text : {&row.skill, &row.guns, &row.curses, &row.moves}) if (!read(*text)) return false;
        if (!from) for (auto& reward : row.rewards) if (!read(reward)) return false;
        if (s.peek() != EOF) return false;
        *this = std::move(row);
        return true;
    }
};
// One round at a time. Never write into a grid while its native menu is
// editing it. Reserve first. A committed transfer stays live until the
// destination confirms it or explicitly refuses it. No speculative refund.
struct Hands {
    int serial = 0;
    std::array<int,4> item{};
    bool Offer(Row& self, int from, int to, int ammo, int players) {
        Gift offer{serial+1,to,ammo,0};
        if (self.gift.serial || !offer.Valid(from,players)) return false;
        self.gift = offer;
        ++serial;
        return true;
    }
    template<class Fits,class Give>
    void Receive(Row& self, int seat, int from, Gift offer, int players, Fits fits, Give give) {
        if (!offer.Valid(from,players) || offer.to != seat || offer.serial <= std::max(self.done[from],self.refused[from])) return;
        if (!offer.debited) {
            if (offer.serial > self.ready[from]) {
                if (!fits(offer.item)) { self.refused[from] = offer.serial; return; }
                self.ready[from] = offer.serial;
                item[from] = offer.item;
            }
        } else if (self.ready[from] == offer.serial && item[from] == offer.item) {
            if (fits(offer.item) && give(offer.item)) self.done[from] = offer.serial;
            else self.refused[from] = offer.serial;
        }
    }
    template<class Take,class Give>
    std::string Send(Row& self, int seat, const Row& peer, Take take, Give give) {
        auto& offer = self.gift;
        if (!offer.serial) return {};
        if (peer.done[seat] == offer.serial && offer.debited) { offer = {}; return "AMMO DELIVERED"; }
        if (peer.refused[seat] == offer.serial) {
            if (offer.debited && !give(offer.item)) return "FREE A SLOT FOR RETURNED AMMO";
            offer = {};
            return "NO ROOM  /  AMMO KEPT";
        }
        if (!offer.debited && peer.ready[seat] == offer.serial) {
            if (take(offer.item)) offer.debited = 1;
            else { offer = {}; return "AMMO NO LONGER AVAILABLE"; }
        }
        return {};
    }
};
struct Calls {
    struct Call { int seat; bool help; double until; };
    std::array<Call,4> pending{};
    Call active{};
    void Push(int seat, bool help, double now) {
        if (seat < 0 || seat >= 4) return;
        if (!help && pending[seat].help && pending[seat].until > now) return;
        pending[seat] = {seat,help,now+8};
        if (help && !active.help && active.until > now) {
            if (active.seat != seat && pending[active.seat].until <= now)
                pending[active.seat] = {active.seat,false,now+6};
            active.until = now;
        }
    }
    void Tick(double now) {
        if (active.until > now) return;
        Call* next = nullptr;
        for (auto& c : pending)
            if (c.until > now && (!next || c.help > next->help || (c.help == next->help && c.until < next->until))) next = &c;
        if (next) { active = {next->seat,next->help,now+2}; *next = {}; }
    }
};
}
