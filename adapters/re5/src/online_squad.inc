// Companion details for the existing Run, inventory and result views.
// Only the game thread touches Steam, the inventory and the combat model.
struct SquadPanel {
    std::uint64_t epoch = 0;
    std::array<squad::Row,4> rows{};
    std::array<double,4> heard{};
    std::array<int,4> reserves{};
    std::array<double,4> verifying{};
    squad::Hands hands;
    squad::Calls calls;
    double sample = 0, send = 0, offerAt = 0, showUntil = 0, resultAt = 0;
    int tab = 0, focus = 0, history = 0, ammo = 0, target = 0, result = 0;
    unsigned last = 0;
    bool down = false, emote = false;
    std::string lastData;
    std::vector<std::string> lines;
} g_squad;

std::string SquadSkill(int seat, double now) {
    if (seat < 0 || seat >= 4 || !g_onlineStageStartup || g_onlineStageStartup->epoch != g_squad.epoch ||
        !g_squad.rows[seat].seq || now - g_squad.heard[seat] > 8) return {};
    return g_squad.rows[seat].skill.substr(0,6);
}
void SampleSquadKit(squad::Row& row, double now) {
    WithSpecialsRun([&] {
        auto& run = SpecialsRun();
        row.guns.clear(); row.curses.clear(); row.moves.clear(); row.skill.clear();
        for (const auto& w : run.state().weapons) {
            const auto* base = g->content->FindWeapon(w.base_id);
            row.guns += (base ? base->name : w.base_id) + " Lv" + std::to_string(w.level) + "  ";
        }
        for (const auto& held : run.HeldCurses()) row.curses += held.name + "  ";
        if (row.curses.empty()) row.curses = "NONE";
        for (int i = 0; i < 4; ++i) {
            if (!run.state().character.build.Special(i).Any()) continue;
            const auto st = run.Special(now,i);
            const auto seconds = static_cast<int>(std::ceil(st.cooldown_left));
            std::string state = st.active ? "ON" : seconds > 0 ? std::to_string(seconds)+"s" :
                st.ready ? "RDY" : st.charges_max ? std::to_string(st.charges)+"/"+std::to_string(st.charges_max) : "...";
            row.moves += st.kind + " " + state + "  ";
            if (i == run.SkillSlot()) row.skill = state;
        }
    });
}
void SquadExchange(const online_roster::Group& group, double now, bool fighting) {
    auto& p = g_squad;
    const int own = group.localRunSeat;
    auto& self = p.rows[own];
    if (fighting) SampleSquadKit(self, now);
    if (!own && g_onlineStageResults)
        for (int i=0; i<group.players; ++i) {
            const auto text = g_onlineStageResults->RewardReceipt(i);
            if (!text.empty()) self.rewards[i] = text;
        }
    if (!own && g_onlineStageIntermission) self.taken = g_onlineStageIntermission->previousTaker;
    std::string outgoing;
    if (now >= p.send || self.Encode(p.epoch,own) != p.lastData) {
        ++self.seq;
        p.lastData = outgoing = self.Encode(p.epoch,own);
        p.send = now + 3;
    }
    const auto data = online_sessions::SquadRows(group.seats, group.players, own, outgoing);
    p.heard[own] = now;
    for (int i=0; i<group.players; ++i) {
        if (i==own) continue;
        auto& peer = p.rows[i];
        const int before = peer.call;
        if (peer.Read(data[i],p.epoch,i,group.players)) {
            p.heard[i] = now;
            if (peer.call > before) p.calls.Push(i,peer.help!=0,now);
        }
    }
    if (!g->match.inMatch || !engine::Caps().inventory || !engine::LocalPlayer()) return;
    const bool clear = g->onlineWave.displayPhase == 2;
    if (!fighting && !clear) return;
    const bool canOpen = fighting && g->onlineWave.displayRemaining > 5 && !p.down && !DroneViewOn() && !OnlineAmmoKeptOut();
    const bool busy = ItemScreenOpen() || GamePaused();
    const auto actors = OnlineGroupUnits(group,engine::LocalPlayer());
    const auto stock = [](std::uintptr_t unit,int item) {
        int count = 0;
        for (const auto& [id,qty] : ReadInventoryOf(unit)) if (id==static_cast<unsigned>(item) && qty>0 && qty<100000) count+=qty;
        return count;
    };
    const auto fits = [](int item) {
        for (const auto& c : ReadGrid()) if (!c.record || (c.id == static_cast<unsigned>(item) && c.count < ItemStackMax(item))) return true;
        return false;
    };
    const auto give = [](int item) { return GiveItem("team ammo",item,1) == 1; };
    for (int i=0; i<group.players; ++i) {
        if (i==own || now-p.heard[i] > 8) continue;
        const int done = self.done[i];
        const auto gift = p.rows[i].gift;
        if (gift.to != own || !gift.serial || gift.serial <= std::max(self.done[i],self.refused[i])) continue;
        if (!gift.debited && gift.serial > self.ready[i]) {
            if (busy && canOpen) continue;
            p.verifying[i] = 0;
            p.reserves[i] = actors[i] ? stock(actors[i],gift.item) : 0;
            if (!canOpen || !p.reserves[i]) { self.refused[i] = gift.serial; continue; }
        }
        // The sender's Steam flag alone can never create an item. Require a
        // change to the inventory replicated by RE5, on the same actor.
        if (gift.debited && self.ready[i]==gift.serial) {
            if (!p.verifying[i]) p.verifying[i] = now;
            if (busy || p.down || !actors[i] || stock(actors[i],gift.item) >= p.reserves[i]) {
                if (clear || now-p.verifying[i]>3) self.refused[i] = gift.serial;
                continue;
            }
        }
        p.hands.Receive(self,own,i,gift,group.players,fits,give);
        if (done != self.done[i]) g->toasts.Push("P" + std::to_string(i+1) + " gave you " + GridItemName(p.rows[i].gift.item));
    }
    if (self.gift.serial && !busy) {
        if (!self.gift.debited && (!canOpen || now - p.offerAt > 12)) {
            self.gift = {};
            g->toasts.Push("No reply. You kept the ammo.");
        } else {
            const auto answer = p.hands.Send(self,own,p.rows[self.gift.to],[&](int id){
                const auto before=stock(engine::LocalPlayer(),id);
                return before>0 && TakeAmmo(id,1)==1 && stock(engine::LocalPlayer(),id)==before-1;
            },give);
            if (!answer.empty() && (!self.gift.serial || now>=p.offerAt+2)) {
                p.offerAt = now;
                g->toasts.Push(answer);
            }
        }
    }
    // Publish a debit, acceptance or refusal in this same sample, including
    // during the pose. Keep settling already committed trades through clear.
    if (self.Encode(p.epoch,own)!=p.lastData) {
        ++self.seq;
        p.lastData=self.Encode(p.epoch,own);
        online_sessions::SquadRows(group.seats,group.players,own,p.lastData);
    }
}
void TickSquad(double now) {
    auto& p = g_squad;
    p.lines.clear();
    if (!g_onlineStageStartup || !g_onlineStageStartup->epoch || g_onlineStageStartup->groupPlayers < 3) return;
    const auto& startup = *g_onlineStageStartup;
    const auto group = netprobe::CurrentGroup();
    const int own = group.localRunSeat, n = group.players;
    if (own < 0 || own >= n || n > 4 || n != startup.groupPlayers || own != startup.ownRunSeat) return;
    if (startup.epoch != p.epoch) {
        p = {};
        p.epoch = startup.epoch;
        p.focus = own;
        if (startup.continuedArena>0 && startup.firstEpoch)
            g_squadHistory.Read(startup.firstEpoch,n,own,startup.continuedArena,startup.wonStart);
        p.target = (own+1)%n;
    }
    auto& self = p.rows[own];
    const auto player = engine::LocalPlayer();
    const bool live = player && g->match.inMatch && g->onlineWave.displayPhase == 1 && OnlineArenaOwnsMatch() && !startup.wonStart;
    const bool pause = matchui::Showing(nativemenu::ScreenId::RunCard);
    const bool grid = live && ItemScreenOpen();
    const bool control = !overlay::IsFocused() && !mapeditor::Open() && !matchui::IsOpen() && !GamePaused();
    const auto pad = RawXInputButtons();
    const bool hold = RawKeyDown(0x0F) || (pad & 0x0080);
    const unsigned keys = (hold ? 1u : 0u) | (RawKeyDown(0xCB) || (pad&4) ? 2u : 0u) |
        (RawKeyDown(0xCD) || (pad&8) ? 4u : 0u) | (RawKeyDown(0xC8) || (pad&1) ? 8u : 0u) |
        (RawKeyDown(0xD0) || (pad&2) ? 16u : 0u);
    const unsigned edge = keys & ~p.last;
    p.last = keys;
    const auto seat = [](int i){ return "P" + std::to_string(i+1); };
    const auto call = [&](bool help) {
        ++self.call; self.help = help;
        p.calls.Push(own,help,now);
        p.sample = now;
    };
    if (live) {
        const auto hp = engine::ReadHp(player);
        const bool down = !hp || hp->hp <= re5::off::kPlayerDownAtHp;
        if (hp && down && !p.down) call(true);
        p.down = down;
        const bool emote = engine::CurrentActionName(player) == "cPlAction_pl_act_provoke";
        if (emote && !p.emote && !down) call(false);
        p.emote = emote;
    }
    if (now >= p.sample) {
        p.sample = now + 0.4;
        SquadExchange(group,now,live);
    }
    p.calls.Tick(now);
    if (live && control && hold && !DroneViewOn() && !p.down) {
        if (grid) {
            std::vector<int> ammo;
            for (const auto& c : ReadGrid())
                if (c.record && c.count > 0 && buildstacks::IsAmmo(c.id) && std::find(ammo.begin(),ammo.end(),c.id)==ammo.end())
                    ammo.push_back(c.id);
            if (edge&6) do { p.target = (p.target + ((edge&4)?1:n-1)) % n; } while (p.target == own);
            if (edge&8) ++p.ammo;
            const int item = ammo.empty() ? 0 : ammo[p.ammo % ammo.size()];
            if (g->onlineWave.displayRemaining<=5 || OnlineAmmoKeptOut()) {
                p.lines.push_back("AMMO SHARING CLOSED THIS ROUND");
                return;
            }
            if ((edge&16) && item && !OnlineAmmoKeptOut() && p.rows[p.target].seq && now-p.heard[p.target] <= 8 &&
                p.hands.Offer(self,own,p.target,item,n)) p.offerAt = now;
            std::string targets;
            for (int i=0;i<n;++i) if (i!=own) targets += (p.target==i ? "  ["+seat(i)+"]" : "   "+seat(i));
            p.lines.push_back((item ? GridItemName(item) : "NO AMMO") + targets);
            p.lines.push_back(self.gift.serial ? "CLOSE INVENTORY TO FINISH   /   WAITING FOR "+seat(self.gift.to) :
                !p.rows[p.target].seq || now-p.heard[p.target]>8 ? "NO REPLY   /   LEFT OR RIGHT TO CHANGE PLAYER" :
                "LEFT / RIGHT   PLAYER     UP   AMMO     DOWN   GIVE ONE     RELEASE FOR ITEM ACTIONS");
        } else {
            if (edge&8) {
                engine::CameraView v;
                if (engine::ReadCameraView(v)) {
                    g_drone.eye = {v.eye[0],v.eye[1],v.eye[2]};
                    g_drone.target = {v.target[0],v.target[1],v.target[2]};
                    DronePing(p.epoch,own==0,now);
                }
            }
            if (edge&16) call(true);
            p.lines.push_back("UP   MARK TARGET      DOWN   ASK FOR HELP      INVENTORY   SHARE AMMO");
            if (n == 3 && g->settings.TestBuild())
                p.lines.push_back(own==0 ? "CHECK   BOTH FRIENDS CAN SEE YOUR MARK" : "CHECK   YOUR MARK REACHES THE OTHER GUEST");
        }
        return;
    }
    const auto& history = g_squadHistory;
    const bool final = history.run == startup.firstEpoch && !history.stages.empty() &&
                       history.stages.back().arena == g->onlineWave.arenaNumber;
    if (g->settings.TestBuild() && g_sendLogs.started) {
        auto& seen = g_sendLogs.met;
        if (startup.continuedArena > 0 && live) seen.GroupView(own,1);
        if (live) seen.GroupView(own,6);
        if (live && (seen.met() & testguide::Bit(testguide::Moment::Arena))) seen.GroupView(own,7);
        if (live && (seen.met() & testguide::Bit(testguide::Moment::Boss))) seen.GroupView(own,8);
        if (pause) seen.GroupView(own,13);
        if (matchui::Showing(nativemenu::ScreenId::MatchRoute)) seen.GroupView(own,14);
        if (final && !history.stages.back().wipe) seen.GroupView(own,15);
    }
    if (final && !p.result) {
        p.result = history.stages.back().arena;
        p.history = static_cast<int>(history.stages.size())-1;
        p.focus = own;
        p.resultAt = now;
    }
    if (pause || final) {
        if (edge&1) { p.focus = (p.focus+1)%n; p.showUntil=now+6; }
        if (hold && (edge&6)) { p.tab = (p.tab+((edge&4)?1:5))%6; p.showUntil=now+6; }
        if (hold && final && (edge&24)) {
            const int count = static_cast<int>(history.stages.size());
            p.history = (p.history+((edge&8)?1:count-1))%count;
            p.showUntil=now+6;
        }
        if (!pause && !hold && p.showUntil <= now && now-p.resultAt > 5) {
            if (matchui::Showing(nativemenu::ScreenId::MatchRoute) && history.stages.back().totals.harder)
                p.lines.push_back("MISSION MISSED   /   HARDER NEXT ARENA");
            else if (!p.rows[0].rewards[own].compare(0,7,"PENDING")) p.lines.push_back(seat(own)+"   "+p.rows[0].rewards[own]);
            return;
        }
        const int i = p.focus;
        const auto& row = p.rows[i];
        if (pause && !final) {
            const auto& h = g_hudLayout.partnerHealth;
            const std::string local = "VOLUME " + std::to_string(g->settings.sound.master) + (XInputConnected(PrimaryPadUser())?"   PAD":"   KEYBOARD") +
                "   PARTNER HUD " + std::to_string(static_cast<int>(100*h.scale))+"%";
            const std::string pages[] = {"THIS ARENA   "+std::to_string(g->onlineWave.arenaNumber)+"    SKILL   "+row.skill,
                "GUNS   "+row.guns, "CURSES   "+row.curses, "MOVES   "+row.moves, "LOCAL   "+local,
                "LOCKED   "+std::to_string(n)+" PLAYERS   /   HOST RULES   /   ONE HIT BREAKS FLAWLESS"};
            p.lines.push_back((p.tab<4 ? seat(i)+"   " : "")+pages[p.tab]);
            if (g->settings.TestBuild() && n==4)
                p.lines.push_back(own==0 ? "CHECK   FOUR HEALTH ROWS   /   THREE GUEST REPLIES   /   TEAM PAYOUT" :
                    "CHECK   YOUR SKILL   /   MARK A TARGET   /   VERIFY YOUR REWARD AND WALLET");
            p.lines.push_back("TAB / RS   PLAYER     HOLD + LEFT OR RIGHT   TAB");
        } else if (final && p.history >= 0 && p.history < static_cast<int>(history.stages.size())) {
            const auto& stage = history.stages[p.history];
            const auto& t = stage.totals.people[i];
            std::string shares, route;
            for (int j=0;j<n;++j) shares += seat(j)+" +"+std::to_string(stage.totals.people[j].naira)+"   ";
            for (int j=std::max(0,p.history-4);j<=p.history;++j)
                route += std::to_string(history.stages[j].arena)+(history.stages[j].stop?" > STOP > ":" > ");
            p.lines.push_back(route+(stage.wipe?"TEAM DOWN   /   AGAIN STARTS FRESH":stage.totals.harder?"MISSED   /   HARDER NEXT":"CLEAR")+
                              "   "+seat(i)+"  +"+std::to_string(t.naira)+" NAIRA   (BONUS "+std::to_string(t.bonus)+")");
            p.lines.push_back(seat(i)+"   "+std::to_string(t.kills)+" KILLS    "+std::to_string(t.assists)+" ASSISTS    "+
                std::to_string(t.damage)+" DAMAGE    "+std::to_string(t.downs)+" DOWNS    "+std::to_string(t.rescues)+" SAVES RECEIVED    "+
                std::to_string(t.missions)+" MISSIONS");
            std::string taken;
            for (int j=0;j<24;++j) if (p.rows[0].taken[j]==i+1) taken += " "+std::to_string(j+1);
            if (p.history+1 == static_cast<int>(history.stages.size()) && !p.rows[0].rewards[i].empty())
                p.lines.push_back(seat(i)+"   "+p.rows[0].rewards[i]+(taken.empty()?"":"   BOX SLOTS"+taken));
            if (hold || p.showUntil>now) p.lines.push_back(shares);
            p.lines.push_back("TAB / RS   PLAYER + SPLIT     HOLD + UP OR DOWN   HISTORY");
        }
    } else if (live && control && !grid && p.calls.active.until>now) {
        p.lines.push_back(seat(p.calls.active.seat)+(p.calls.active.help?"   HELP!":"   TAUNT"));
    }
}
void DrawSquad() {
    const auto& lines = g_squad.lines;
    if (lines.empty()) return;
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    if (size.x <= 0 || size.y <= 0) return;
    auto* draw = ImGui::GetForegroundDrawList();
    auto* font = ImGui::GetFont();
    float fs = std::clamp(size.y/55.f,13.f,30.f), w = 0;
    for (const auto& line : lines) w = std::max(w,font->CalcTextSizeA(fs,FLT_MAX,0,line.c_str()).x);
    if (w > size.x*.92f) { fs *= size.x*.92f/w; w = size.x*.92f; }
    float y = size.y*.085f;
    draw->AddRectFilled({(size.x-w)*.5f-fs,y-fs*.35f},{(size.x+w)*.5f+fs,y+fs*(1.22f*lines.size()+.2f)},IM_COL32(13,15,14,226),5);
    for (const auto& line : lines) {
        const float width = font->CalcTextSizeA(fs,FLT_MAX,0,line.c_str()).x;
        draw->AddText(font,fs,{(size.x-width)*.5f,y},&line==&lines.front()?IM_COL32(250,214,129,255):IM_COL32(242,240,229,255),line.c_str());
        y += fs*1.22f;
    }
}
