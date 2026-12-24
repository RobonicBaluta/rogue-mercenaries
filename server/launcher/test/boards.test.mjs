// node --test server/launcher/test   (the leaderboards' web page: the game's questions, the rows drawn, one read for everyone)
import test from 'node:test';
import assert from 'node:assert/strict';
import { TABS, LENGTHS, PERIODS, COLUMNS, pick, viewBody, render, who, clock, points, character, makeBoards } from '../boards.mjs';

const P = (s) => new URLSearchParams(s);

test("the page's tabs are the game's, in its order (the Online leaderboards workshop, 2026-12-24)", () => {
    assert.deepEqual(TABS.map((t) => t.title),
        ['DAILY', 'ONLINE', 'DAILY FOR TWO', 'SHORT', 'LONG', 'MARATHON', 'ENDLESS', 'SPLIT SCREEN', 'STYLE']);
    assert.deepEqual(LENGTHS.map((l) => l.title), ['ALL LENGTHS', 'SHORT', 'LONG', 'MARATHON', 'ENDLESS']);
    assert.deepEqual(PERIODS.map((p) => p.id), ['today', 'week', 'all']);
});

test('each board asks board_view5 what the game asks (ViewBody)', () => {
    const day = '2026-12-25';
    const online = viewBody(pick(P('tab=online&period=week')), day);
    assert.deepEqual(online, { p_board: 'runs', p_period: 'week', p_limit: 50, p_day: day, p_players: 2, p_online: true });
    const shortOnline = viewBody(pick(P('tab=online&period=all&length=short')), day);
    assert.equal(shortOnline.p_length, 'short');
    assert.equal(shortOnline.p_endless, false);
    const endlessSplit = viewBody(pick(P('tab=split&length=endless')), day);
    assert.equal(endlessSplit.p_online, false);
    assert.equal(endlessSplit.p_endless, true);
    assert.ok(!('p_length' in endlessSplit));
    const two = viewBody(pick(P('tab=daily2')), day);
    assert.equal(two.p_coop_day, day);
    assert.equal(two.p_period, 'today');  // a day board opens on TODAY
    assert.equal(two.p_online, true);
    const solo = viewBody(pick(P('tab=long&length=short')), day);  // no chips on a solo board
    assert.equal(solo.p_length, 'long');
    assert.equal(solo.p_players, 1);
    assert.ok(!('p_online' in solo));
    assert.deepEqual(viewBody(pick(P('tab=daily')), day), { p_board: 'daily', p_period: 'today', p_limit: 50, p_day: day });
    assert.equal(viewBody(pick(P('tab=style')), day).p_board, 'style');
    // Anything else: ONLINE on ALL TIME.
    const q = pick(P('tab=<script>&period=nope&length=x'));
    assert.equal(q.tab.id, 'online');
    assert.equal(q.period.id, 'all');
    assert.equal(q.length.id, 'all');
    // Only the columns the page shows (a row's arenas and perks are most of its bytes).
    assert.ok(!COLUMNS.includes('arenas,') && !COLUMNS.includes('perks'));
});

test("a row: an online pair's two, a lone record's partner to come, both seats once, names escaped", () => {
    assert.deepEqual(who({ name: 'Oso', partner: 'p2', partner_name: 'Doro', character: 'jill', partner_character: 'krauser', pair_state: 'pair' }),
        { name: 'Oso &amp; Doro', note: '', chars: 'Jill Valentine &amp; Jack Krauser' });
    assert.deepEqual(who({ name: 'Doro', partner: 'p3', partner_name: 'Spider', character: 'claire', pair_state: 'lone' }),
        { name: 'Doro', note: "Spider's record to come", chars: 'Claire Redfield' });
    assert.equal(who({ name: 'Doro', partner: 'p3', character: 'claire', pair_state: 'lone' }).note, "partner's record to come");
    assert.deepEqual(who({ name: 'Oso', character: 'hunk', pair_state: 'both' }), { name: 'Oso', note: 'BOTH SEATS', chars: 'HUNK' });
    assert.equal(who({ name: '<b>x</b>', character: 'sheva' }).name, '&lt;b&gt;x&lt;/b&gt;');
    assert.equal(character('wesker_midnight'), 'Wesker Midnight');
    assert.equal(clock(245), '4m 05s');
    assert.equal(clock(3723), '1h 02m 03s');
    assert.equal(points(156908), '156,908');
});

test('the page draws the board, its chips and an empty or unread board', () => {
    const q = pick(P('tab=online&period=all&length=short'));
    const rows = [
        { place: 1, entries: 3, name: 'Oso', partner: 'p2', partner_name: 'Doro', character: 'jill', partner_character: 'krauser', ranked: 156908,
          arenas_cleared: 6, arena_count: 12, seconds: 1095, kills: 324, version: '0.3.9l', em: false, pair_state: 'pair' },
        { place: 2, entries: 3, name: 'Doro', partner: 'p3', partner_name: 'Spider<i>', character: 'claire', ranked: 42081,
          arenas_cleared: 4, arena_count: 4, seconds: 416, kills: 94, version: '0.3.9o', em: true, pair_state: 'lone' },
        { place: 3, entries: 3, name: 'Solo', character: 'hunk', ranked: 1000, arenas_cleared: 1, arena_count: 4, seconds: 60, kills: 5,
          version: '0.4.0a', pair_state: 'both', ascension: 2 },
    ];
    const html = render(q, rows, { day: '2026-12-25' });
    assert.match(html, /<a href="\/boards\?tab=online&amp;period=all&amp;length=short" class="on">SHORT</);
    assert.match(html, /class="on">ONLINE</);
    assert.match(html, /class="on">ALL TIME</);
    assert.match(html, /Oso &amp; Doro/);
    assert.match(html, /156,908/);
    assert.match(html, /Spider&lt;i&gt;'s record to come/);
    assert.ok(!html.includes('<i>'));
    assert.match(html, /BOTH SEATS/);
    assert.match(html, />EM</);
    assert.match(html, />A2</);
    assert.match(html, /3 pairs on this board\. A pair's best run counts once/);
    assert.ok(!/<script/i.test(html));
    // The tab links keep the period (and the length on the other two-player board), and open a day board on TODAY.
    assert.match(html, /href="\/boards\?tab=split&amp;period=all&amp;length=short"/);
    assert.match(html, /href="\/boards\?tab=short&amp;period=all"/);
    assert.match(html, /href="\/boards\?tab=daily2&amp;period=today"/);
    // No chips on a solo board.
    assert.ok(!render(pick(P('tab=short')), rows, { day: '2026-12-25' }).includes('ALL LENGTHS'));
    assert.match(render(pick(P('tab=daily2')), [], { day: '2026-12-25' }), /No pair has posted today's DAILY FOR TWO yet/);
    assert.match(render(q, null, { day: '2026-12-25' }), /could not be read just now/);
});

test('one read of a board for everyone who looks for a few minutes, and the last good answer when a read fails', async () => {
    let t = Date.parse('2026-12-25T10:00:00Z'), calls = 0, fail = false;
    const seen = [];
    const fetchFn = async (url, init) => {
        calls++;
        seen.push({ url, init });
        if (fail) throw new Error('down');
        return { ok: true, json: async () => [{ place: 1, entries: 1, name: 'Oso', character: 'jill', ranked: 5, arenas_cleared: 1, arena_count: 4, seconds: 9, kills: 1 }] };
    };
    const b = makeBoards({ fetchFn, ttl: 300000, now: () => t });
    const first = await b.page(P('tab=online'));
    assert.match(first, /Oso/);
    assert.equal(calls, 1);
    assert.ok(seen[0].url.endsWith('/rest/v1/rpc/board_view5?select=' + COLUMNS));
    assert.equal(seen[0].init.headers.apikey, 'sb_publishable_Tp2ztiU1plAOgEWhaDN7zw_gYAch2Rf');
    assert.deepEqual(JSON.parse(seen[0].init.body), { p_board: 'runs', p_period: 'all', p_limit: 50, p_day: '2026-12-25', p_players: 2, p_online: true });
    await b.page(P('tab=online'));
    assert.equal(calls, 1);  // kept
    await b.page(P('tab=split'));
    assert.equal(calls, 2);  // another board
    t += 301000;
    fail = true;
    assert.match(await b.page(P('tab=online')), /Oso/);  // read again, failed: the last answer
    assert.equal(calls, 3);
    assert.match(await b.page(P('tab=online')), /Oso/);  // a failed read is not tried again for a minute
    assert.equal(calls, 3);
    assert.match(await b.page(P('tab=long')), /could not be read just now/);
    assert.match(await b.page(P('tab=long')), /could not be read just now/);
    assert.equal(calls, 4);
    t += 61000;
    fail = false;
    assert.match(await b.page(P('tab=online')), /Oso/);
    assert.equal(calls, 5);
    // Visitors asking for one board at once: one read.
    const both = await Promise.all([b.page(P('tab=marathon')), b.page(P('tab=marathon')), b.page(P('tab=marathon'))]);
    assert.ok(both.every((h) => /Oso/.test(h)));
    assert.equal(calls, 6);
});
