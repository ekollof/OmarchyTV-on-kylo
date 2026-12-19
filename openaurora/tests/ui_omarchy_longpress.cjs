/* Long-press tile menu for mod_ui_omarchy over the socket control path,
 * with the real settings module + a copy of the dumped settingsDB:
 * short OK launches on release, a held OK (600 ms default, 300 ms here)
 * opens Move/Hide/Cancel, Hide unhides through the Apps screen pseudo-
 * tiles, Move pins/saves the order (survives reload) and Back cancels
 * back to the snapshot. EXIT 77 when the dumped DB is unavailable. */
const assert = require('assert/strict');
const { spawn } = require('child_process');
const fs = require('fs');
const net = require('net');
const os = require('os');
const path = require('path');

function bounded(promise, ms) {
    return new Promise((resolve, reject) => {
        const timer = setTimeout(() => reject(Error('test timeout')), ms);
        promise.then(v => { clearTimeout(timer); resolve(v); },
                     e => { clearTimeout(timer); reject(e); });
    });
}

async function main() {
    const build = path.resolve(process.argv[2] || 'openaurora/build');
    const root = path.resolve(build, '..', '..');
    const dbSrc = process.argv[3] ||
        path.join(root, 'artifacts', 'dumps', 'apdat_files', 'sqlite_db',
                  'settingsDB.db');
    if (!fs.existsSync(dbSrc)) {
        console.error(`skipping: ${dbSrc} unavailable`);
        process.exitCode = 77;
        return;
    }
    const files = {
        core: path.join(build, 'openaurora'),
        engine: path.join(build, 'modules', 'mod_ui_engine.so'),
        omarchy: path.join(build, 'modules', 'mod_ui_omarchy.so'),
        saver: path.join(build, 'modules', 'mod_saver.so'),
        settings: path.join(build, 'modules', 'mod_settings.so'),
        lua: path.join(build, 'modules', 'mod_lua.so'),
        display: path.join(build, 'tests', 'ui_nav_display.so'),
    };
    const uiSrc = path.join(root, 'openaurora', 'ui');
    for (const [name, file] of Object.entries(files))
        assert.ok(fs.existsSync(file), `missing ${name}: ${file}`);
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'oa-omarchy-longpress-'));
    const modules = path.join(dir, 'modules');
    const config = path.join(dir, 'config');
    const socket = path.join(dir, 'control');
    const db = path.join(dir, 'settingsDB.db');
    fs.mkdirSync(modules);
    fs.copyFileSync(files.engine, path.join(modules, 'mod_ui_engine.so'));
    fs.copyFileSync(files.omarchy, path.join(modules, 'mod_ui_omarchy.so'));
    fs.copyFileSync(files.saver, path.join(modules, 'mod_saver.so'));
    fs.copyFileSync(files.settings, path.join(modules, 'mod_settings.so'));
    fs.copyFileSync(files.display, path.join(modules, 'mod_nav_display.so'));
    fs.copyFileSync(files.lua, path.join(modules, 'mod_lua.so'));
    fs.copyFileSync(dbSrc, db);
    /* Same UI assets the TV acceptance bundle ships: mono font pack and
     * the follow-theme wallpaper, so the menu paint exercises the real
     * background + scaled text path. */
    for (const f of ['mono_font_index.txt', 'mono_font.bin', 'wp0.rgba'])
        fs.copyFileSync(path.join(uiSrc, f), path.join(dir, f));
    const script = path.join(dir, 'omarchy.lua');
    fs.writeFileSync(script,
        "function oa_paint(skin)\n" +
        "  if skin ~= 'omarchy' then return end\n" +
        "  oa.pane{ id='system', title='system', lines={\n" +
        "    { label='load', value='0.1 0.2 0.3' } } }\n" +
        "end\n");
    fs.writeFileSync(config,
        'autoload=\n' +
        'ui.skin=omarchy\n' +
        'ui.ok_file=\n' +
        'ui.fps=0\n' +
        `ui.dir=${dir}\n` +
        'ui.paint=1\n' +
        'ui.omarchy.long_press_ms=300\n' +
        'ui.omarchy.font_index=' + path.join(dir, 'mono_font_index.txt') + '\n' +
        'ui.omarchy.font_pack=' + path.join(dir, 'mono_font.bin') + '\n' +
        'ui.omarchy.font=1\n' +
        'ui.omarchy.title_font=2\n' +
        'ui.omarchy.small_font=0\n' +
        `ui.lua.script=${script}\n` +
        `ui.lua.data=${dir}\n` +
        `settings.db=${db}\n` +
        'settings.readonly=1\n');

    const child = spawn(files.core,
        ['--modules', modules, '--config', config, '--sock', socket,
         '--log', '3'], { stdio: ['pipe', 'pipe', 'pipe'] });
    let stdout = '', stderr = '';
    child.stdout.on('data', d => { stdout = (stdout + d).slice(-262144); });
    child.stderr.on('data', d => { stderr = (stderr + d).slice(-262144); });
    const closed = new Promise((resolve, reject) => {
        child.on('error', reject);
        child.on('close', (code, signal) => resolve({ code, signal }));
    });
    const cleanup = () => {
        if (child.exitCode === null && !child.signalCode) child.kill('SIGTERM');
        fs.rmSync(dir, { recursive: true, force: true });
    };

    async function command(text) {
        return bounded(new Promise((resolve, reject) => {
            const s = net.createConnection(socket);
            let data = '', done = false;
            const finish = (error, value) => {
                if (done) return;
                done = true; s.destroy();
                error ? reject(error) : resolve(value);
            };
            s.on('connect', () => s.write(text + '\n'));
            s.on('error', e => finish(e));
            s.on('end', () => finish(Error('EOF before reply')));
            s.on('data', d => {
                data += d;
                if (data.includes('\n')) finish(null, data.slice(0, data.indexOf('\n')));
            });
            s.setTimeout(3000, () => finish(Error('socket timeout')));
        }), 4000);
    }

    async function command_all(text) {
        return bounded(new Promise((resolve, reject) => {
            const s = net.createConnection(socket);
            let data = '', done = false, idle = null;
            const finish = (error, value) => {
                if (done) return;
                done = true; s.destroy();
                if (idle) clearTimeout(idle);
                error ? reject(error) : resolve(value);
            };
            s.on('connect', () => s.write(text + '\n'));
            s.on('error', e => finish(e));
            s.on('end', () => finish(null, data));
            s.on('data', d => {
                data += d;
                if (idle) clearTimeout(idle);
                idle = setTimeout(() => finish(null, data), 150);
            });
            s.setTimeout(3000, () => finish(Error('socket timeout')));
        }), 4000);
    }

    async function wait_for(text, pattern, ms = 8000) {
        const started = Date.now();
        let reply = '';
        while (Date.now() - started < ms) {
            try {
                reply = await command(text);
            } catch (e) {
                reply = e.message;
            }
            if (pattern.test(reply)) return reply;
            await new Promise(resolve => setTimeout(resolve, 30));
        }
        throw Error(`${text} did not match ${pattern}: ${reply}`);
    }

    /* Search stderr from a saved offset so earlier log lines cannot
     * satisfy a later step. */
    let mark = 0;
    async function wait_log(pattern, ms = 8000, what = '') {
        const started = Date.now();
        while (Date.now() - started < ms) {
            const m = stderr.slice(mark).match(pattern);
            if (m) return m;
            if (child.exitCode !== null)
                throw Error(`core exited ${child.exitCode} waiting ${what}: ${pattern}`);
            await new Promise(resolve => setTimeout(resolve, 25));
        }
        throw Error(`stderr did not match ${pattern} ${what}:\n${stderr.slice(mark)}`);
    }
    const rearm = () => { mark = stderr.length; };
    const key = async id => assert.equal(await command(`emit-key ${id}`), 'ok');
    const key_rel = async id =>
        assert.equal(await command(`emit-key ${id} release`), 'ok');
    const short_ok = async () => { await key(53); await key_rel(53); };

    const RIGHT = 22, DOWN = 19, OK = 53, BACK = 10;
    try {
        await bounded(new Promise((resolve, reject) => {
            const started = Date.now();
            const timer = setInterval(() => {
                if (fs.existsSync(socket)) { clearInterval(timer); resolve(); }
                else if (Date.now() - started > 4000) {
                    clearInterval(timer); reject(Error('socket timeout'));
                }
            }, 20);
        }), 5000);
        for (const cmd of [
            'load settings', 'start settings',
            'load nav_display', 'start nav_display',
            'load lua', 'start lua',
            'load ui_engine', 'start ui_engine',
            'load saver', 'start saver', 'load ui_omarchy', 'start ui_omarchy',
        ]) {
            const reply = await command(cmd);
            assert.ok(/^ok\b|^ok /.test(reply), `${cmd}: ${reply}`);
        }
        await wait_for('skin', /active omarchy/);

        /* Boot screen plays at enter; the first key skips it (consumed,
         * then a 400 ms fade). Settle before driving the scenario. */
        await new Promise(r => setTimeout(r, 400)); /* let boot start */
        await key(OK);
        await new Promise(r => setTimeout(r, 700));

        /* DB order probes (first two visible parent-0 apps). */
        const items = await command_all('launcher-items 0');
        const names = [...items.matchAll(/name=([^\s]+)/g)].map(m => m[1]);
        assert.ok(names.length >= 2, `launcher rows: ${items.slice(0, 200)}`);
        const [first, second] = names;
        /* Vendor portal apps are seeded hidden by default (nothing is
         * deleted); every later hide/show count is relative to this. */
        const seededHidden = Number((await command('omarchy-state'))
            .match(/hidden (\d+)/)[1]);
        assert.ok(seededHidden >= 2, `seeded hidden: ${seededHidden}`);
        assert.equal(await command('emit-key 53 bogus'), 'failed errno 22');

        /* Unhide the first two vendor apps through the Apps pseudo-tile
         * (the only tile while everything vendor is hidden); the move
         * scenario below needs a second visible anchor app. */
        await key(3);                  /* workspace 3 = Apps */
        rearm();
        await key(OK);                 /* Show hidden -> hidden list, focus 0 */
        await key(OK);                 /* unhide focused hidden app (first) */
        await wait_log(/app shown:/, 8000, 'unhide first vendor app');
        rearm();
        await key(OK);                 /* unhide next hidden app (second) */
        await wait_log(/app shown:/, 8000, 'unhide second vendor app');
        assert.match(await command('omarchy-state'),
                     new RegExp(`hidden ${seededHidden - 2}`));
        await key(BACK);               /* leave hidden list (mode persists) */

        /* Short press on the first app tile launches on release. */
        await key(1);                  /* workspace 1 = Home */
        await key(RIGHT);              /* focus TV -> first app */
        rearm();
        await short_ok();
        await wait_log(/action kind=0 index=\d+ name=/, 8000,
                       'short press SELECT');
        assert.match(stderr.slice(mark), new RegExp(`name=${first}\\b`));

        /* Held OK opens the tile menu; Down+OK hides the app. */
        rearm();
        await key(OK);
        await wait_log(/tile menu:/, 8000, 'menu open');
        await key_rel(OK);             /* release of opening press: no launch */
        await key(DOWN);               /* Move -> Hide */
        rearm();
        await key(OK);
        await wait_log(/app hidden:/, 8000, 'hide');
        assert.match(await command('omarchy-state'),
                     new RegExp(`hidden ${seededHidden - 1}`));

        /* Apps pseudo-tile (tile 1: second app still visible): show again. */
        await key(3);                  /* workspace 3 = Apps */
        await key(RIGHT);              /* -> Show hidden pseudo-tile */
        rearm();
        await key(OK);                 /* show_hidden mode, focus 0 */
        await key(OK);                 /* unhide focused hidden app */
        await wait_log(/app shown:/, 8000, 'show');
        assert.match(await command('omarchy-state'),
                     new RegExp(`hidden ${seededHidden - 2}`));
        await key(BACK);               /* leave hidden list */

        /* Move the first app one place right and save. */
        await key(1);                  /* workspace 1 = Home */
        /* focus survived: dock focus is on the first visible app. */
        rearm();
        await key(OK);
        await wait_log(/tile menu:/, 8000, 'menu for move');
        await key_rel(OK);
        rearm();
        await key(OK);                 /* Move (sel 0) */
        await wait_log(/arrange start:/, 8000, 'arrange start');
        await key(RIGHT);
        rearm();
        await key(OK);                 /* finishMove(true) */
        await wait_log(/arrange save:/, 8000, 'arrange save');
        const moved = await command('omarchy-state');
        assert.match(moved,
                     new RegExp(`order [1-9]\\d* hidden ${seededHidden - 2}`));

        /* Reload: the saved order must put the second DB app first. */
        assert.equal(await command('reload ui_omarchy'), 'ok');
        await wait_for('skin', /active omarchy/);
        /* Warm reload skips boot. Since state v9 the reload also
         * restores transient nav, whose numeric focus may not land
         * on the moved tile after the dock is rebuilt — navigate
         * deterministically instead: clamp to the first tile with
         * repeated Left, then step right onto the first app. */
        await new Promise(r => setTimeout(r, 700));
        for (let i = 0; i < 10; i++) await key(21);   /* Left x10 (clamp) */
        await key(RIGHT);              /* TV -> first visible app */
        rearm();
        await short_ok();
        await wait_log(/action kind=0/, 8000, 'reordered SELECT');
        assert.match(stderr.slice(mark), new RegExp(`name=${second}\\b`),
                     'saved order must survive reload');

        /* Move it back left and cancel with Back: snapshot restored. */
        rearm();
        await key(OK);
        await wait_log(/tile menu:/, 8000, 'menu for cancel');
        await key_rel(OK);
        rearm();
        await key(OK);
        await wait_log(/arrange start:/, 8000, 'arrange start 2');
        await key(21);                 /* Left */
        rearm();
        await key(BACK);
        await wait_log(/arrange cancel:/, 8000, 'arrange cancel');

        assert.equal(await command('reload ui_omarchy'), 'ok');
        await wait_for('skin', /active omarchy/);
        await new Promise(r => setTimeout(r, 700));
        /* v9 reload restores transient nav focus, as above: clamp
         * left to the first tile, then step right to the first app. */
        for (let i = 0; i < 10; i++) await key(21);   /* Left x10 (clamp) */
        await key(RIGHT);
        rearm();
        await short_ok();
        await wait_log(/action kind=0/, 8000, 'cancel-restored SELECT');
        assert.match(stderr.slice(mark), new RegExp(`name=${second}\\b`),
                     'cancel must restore the pre-move order');

        /* Settings rows (snapshot sys_all): Hidden apps opens the show
         * list; Reset order drops the saved order. */
        rearm();
        await key(OK);
        await wait_log(/tile menu:/, 8000, 'menu for settings hide');
        await key_rel(OK);
        await key(DOWN);               /* Move -> Hide */
        rearm();
        await key(OK);
        await wait_log(/app hidden:/, 8000, 'hide for settings row');
        assert.match(await command('omarchy-state'),
                     new RegExp(`hidden ${seededHidden - 1}`));
        await key(4);                  /* workspace 4 = Settings */
        for (let i = 0; i < 5; i++) await key(DOWN);   /* -> Hidden apps (after Troubleshooting) */
        await key(OK);                 /* open show-hidden list */
        rearm();
        await key(OK);                 /* show the focused hidden app */
        await wait_log(/app shown:/, 8000, 'show via settings row');
        assert.match(await command('omarchy-state'),
                     new RegExp(`hidden ${seededHidden - 2}`));
        await key(4);                  /* Settings again, focus retained */
        await key(DOWN);               /* -> Reset order */
        rearm();
        await key(OK);
        await wait_log(/app order reset/, 8000, 'reset order');
        assert.match(await command('omarchy-state'),
                     new RegExp(`order 0 hidden ${seededHidden - 2}`));

        /* Text size row (snapshot sys_text_size / TEXT_SCALES): OK cycles
         * forward, Left steps back; choice persists across reload. */
        await key(4);                  /* Settings, focus retained at 6 */
        await key(DOWN);               /* -> Text size */
        rearm();
        await key(OK);                 /* Normal -> Large */
        await wait_log(/text scale 115%/, 8000, 'text scale large');
        await wait_for('omarchy-state', /textscale 1150/);
        assert.equal(await command('reload ui_omarchy'), 'ok');
        await wait_for('skin', /active omarchy/);
        await new Promise(r => setTimeout(r, 700));
        assert.match(await command('omarchy-state'), /textscale 1150/,
                     'text scale must survive reload');
        await key(4);                  /* Settings */
        /* v9 reload restored settings focus to the Text size row
         * itself, so step Left directly (no navigation needed;
         * Up at row 0 would escape to the bar). */
        await key(21);                 /* Left: Large -> Normal */
        await wait_for('omarchy-state', /textscale 1000/);
        await key(OK);                 /* -> Large */
        await key(OK);                 /* -> Extra large */
        await wait_for('omarchy-state', /textscale 1300/);
        await key(OK);                 /* wraps -> Small */
        await wait_for('omarchy-state', /textscale 900 /);

        /* Wallpaper picker (Settings row + dimming cycle + asset pick),
         * then bar-logo Omarchy menu -> Themes picker. Fresh reload so
         * settings focus starts at row 0. */
        assert.equal(await command('reload ui_omarchy'), 'ok');
        await wait_for('skin', /active omarchy/);
        await new Promise(r => setTimeout(r, 700));
        assert.match(await command('omarchy-state'), /wp -2 dim 0/);
        await key(4);                  /* Settings */
        /* Focus restored to the Text size row (7) by v9 reload:
         * exactly 7 Ups reach row 0 without escaping to the bar. */
        for (let i = 0; i < 7; i++) await key(20);   /* Up x7 -> row 0 */
        for (let i = 0; i < 8; i++) await key(DOWN);   /* -> Wallpaper */
        rearm();
        await key(OK);                 /* open wallpaper picker */
        await wait_log(/list modal kind 2/, 8000, 'wallpaper picker');
        await key(20);                 /* first -> last (dimming), independent of asset count */
        rearm();
        await key(OK);                 /* dim 0 -> 25 */
        await wait_log(/wallpaper dim 25%/, 8000, 'dim 25');
        await wait_for('omarchy-state', /dim 25/);
        await key(OK);                 /* -> 50 */
        await wait_for('omarchy-state', /dim 50/);
        await key(OK);                 /* wraps -> 0 */
        await wait_for('omarchy-state', /dim 0/);
        await key(DOWN);               /* dimming -> Follow theme */
        await key(DOWN); await key(DOWN); /* -> asset 0 */
        rearm();
        await key(OK);                 /* pick asset 0 */
        await wait_log(/wallpaper pick 0/, 8000, 'wp pick');
        await wait_for('omarchy-state', /wp 0 dim/);
        /* Bar logo -> Omarchy menu -> Themes. */
        await key(1);                  /* Home */
        await key(20);                 /* Up -> bar (focus 1) */
        await key(21);                 /* Left -> logo (focus 0) */
        rearm();
        await key(OK);                 /* Omarchy menu */
        await wait_log(/list modal kind 0/, 8000, 'omarchy menu');
        await key(DOWN);               /* -> Themes */
        rearm();
        await key(OK);                 /* themes picker */
        await wait_log(/list modal kind 1/, 8000, 'themes picker');
        await key(DOWN);               /* -> tokyo-night */
        rearm();
        await key(OK);                 /* apply theme */
        await wait_log(/theme -> tokyo-night/, 8000, 'theme apply');

        /* Widgets (Lua) entry: without the lua module the list shows the
         * explicit placeholder (not fake entries); Back closes it. */
        rearm();
        await key(OK);                 /* logo -> Omarchy menu */
        await wait_log(/list modal kind 0/, 8000, 'menu for widgets');
        await key(DOWN); await key(DOWN); await key(DOWN); /* -> Widgets */
        rearm();
        await key(OK);
        await wait_log(/list modal kind 3/, 8000, 'lua widget list');
        await key(BACK);               /* close list */

        /* Screensaver: settings idle cycle, menu start, key dismiss. */
        await key(4);                  /* Settings (focus retained at 8) */
        await key(DOWN);               /* -> Screensaver after */
        rearm();
        await key(OK);                 /* 2.5 min -> 5 min */
        await wait_log(/saver idle 5 min/, 8000, 'saver idle cycle');
        await wait_for('omarchy-state', /saver 300/);
        await key(1);                  /* Home */
        await key(20);                 /* Up -> bar */
        await key(21);                 /* Left -> logo */
        rearm();
        await key(OK);                 /* Omarchy menu */
        await wait_log(/list modal kind 0/, 8000, 'menu for saver');
        for (let i = 0; i < 4; i++) await key(DOWN);   /* -> Screensaver */
        rearm();
        await key(OK);                 /* start saver */
        await wait_log(/saver on \(menu\)/, 8000, 'saver start');
        await key(22);                 /* any key dismisses */
        await wait_log(/saver off/, 8000, 'saver dismiss');

        assert.equal(await command('quit'), 'bye');
        const exit = await bounded(closed, 8000);
        assert.equal(exit.code, 0, stderr);
        console.log('ok ui_omarchy long-press: vendor apps seeded hidden, ' +
                    'launch on release, hold opens menu, hide/show, move save ' +
                    'survives reload, cancel restores, settings hidden/' +
                    'reset-order rows, logo menu/theme picker, wallpaper ' +
                    'picker/dimming');
    } finally {
        cleanup();
    }
}

main().catch(e => { console.error(e); process.exitCode = 1; });
