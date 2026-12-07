(() => {
    'use strict';

    const STATUS_API      = '/app/api/status';
    const CALIBRATE_API   = '/app/api/calibrate';
    const VENUS_CONFIG_API = '/app/api/venus/config';
    const LEVEL_CONFIG_API = '/app/api/level/config';
    const REFRESH_MS      = 5_000;
    const REFRESH_FAST_MS = 1_000;   // while the Venus OS tab (live level readout) is open

    let activeTab = 'dashboard';

    let refreshTimer = null;

    // ── Tab switching ─────────────────────────────────────────────────────────

    const tabs   = document.querySelectorAll('.emb-nav-link[data-tab]');
    const panels = document.querySelectorAll('.app-tab-panel');

    tabs.forEach(tab => {
        tab.addEventListener('click', () => {
            tabs.forEach(t => t.classList.remove('active'));
            panels.forEach(p => p.classList.add('hidden'));
            tab.classList.add('active');
            document.getElementById('tab-' + tab.dataset.tab).classList.remove('hidden');
            activeTab = tab.dataset.tab;
            if (tab.dataset.tab === 'venus') {
                loadVenusConfig();
                loadLevelConfig();
                fetchStatus();
            }
        });
    });

    // ── Status polling ────────────────────────────────────────────────────────

    async function fetchStatus() {
        clearTimeout(refreshTimer);
        try {
            const res = await fetch(STATUS_API);
            if (!res.ok) throw new Error(`HTTP ${res.status}`);
            const data = await res.json();
            renderDashboard(data);
            renderCalibrate(data);
            renderLevel(data);
            const ts = 'Updated ' + new Date().toLocaleTimeString();
            setStatusLine('dash-status', ts);
        } catch (e) {
            setStatusLine('dash-status', 'Could not reach device');
        } finally {
            refreshTimer = setTimeout(fetchStatus,
                activeTab === 'venus' ? REFRESH_FAST_MS : REFRESH_MS);
        }
    }

    // ── Dashboard rendering ───────────────────────────────────────────────────

    function renderDashboard(d) {
        const w = d.water   || {};
        const b = d.battery || {};

        const pct = typeof w.pct === 'number' ? w.pct : null;
        setText('water-pct',    pct !== null ? pct.toFixed(0) : '—');
        setText('water-litres', typeof w.litres === 'number' ? w.litres.toFixed(0) + ' L' : '— L');
        document.getElementById('water-gauge').style.width =
            pct !== null ? Math.max(0, Math.min(100, pct)) + '%' : '0%';

        setText('bat-soc',         fmt(b.soc,           1, ' %'));
        setText('bat-voltage',     fmt(b.voltage,        1, ' V'));
        setText('bat-current',     fmt(b.current,        1, ' A'));
        setText('bat-solar',       fmt(b.solarW,         0, ' W'));
        setText('bat-solar-yield', fmtKwh(b.solarYieldKwh));
    }

    // ── Calibrate rendering ───────────────────────────────────────────────────

    function renderCalibrate(d) {
        const w = d.water || {};
        setText('cal-raw-volts', typeof w.rawVolts  === 'number' ? w.rawVolts.toFixed(3)  : '—');
        setText('cal-v-empty',   typeof w.calVEmpty  === 'number' ? w.calVEmpty.toFixed(3) : '—');
        setText('cal-v-full',    typeof w.calVFull   === 'number' ? w.calVFull.toFixed(3)  : '—');

        // Pre-fill capacity input only when it has no user-entered value
        const capInput = document.getElementById('cal-capacity-input');
        if (!capInput.value && typeof w.tankLitres === 'number' && w.tankLitres > 0) {
            capInput.value = w.tankLitres;
        }
    }

    // ── Level rendering ───────────────────────────────────────────────────────

    function renderLevel(d) {
        const l = d.level || {};
        if (!l.imuReady) {
            setText('level-pitch', '—');
            setText('level-roll',  'No tilt sensor reading');
            return;
        }
        if (!l.vehicleValid) {
            setText('level-pitch', '—');
            setText('level-roll',  'Choose the dot direction above');
            return;
        }
        const pitch = l.pitch, roll = l.roll;
        setText('level-pitch', signed(pitch) + (pitch > 0.05 ? ' nose up' : pitch < -0.05 ? ' nose down' : ''));
        setText('level-roll',  signed(roll)  + (roll  > 0.05 ? ' right side low' : roll < -0.05 ? ' left side low' : ''));
        if (l.calibrating) setStatusLine('level-status', 'Tilt calibration in progress — not publishing');
    }

    function signed(v) {
        return (v > 0 ? '+' : v < 0 ? '−' : '') + Math.abs(v).toFixed(1) + '°';
    }

    // ── Calibrate actions ─────────────────────────────────────────────────────

    async function postCalibrate(body) {
        setStatusLine('cal-status', 'Saving…');
        setCalButtonsDisabled(true);
        try {
            const res = await fetch(CALIBRATE_API, {
                method:  'POST',
                headers: { 'Content-Type': 'application/json' },
                body:    JSON.stringify(body),
            });
            const data = await res.json();
            if (!res.ok || data.error) {
                setStatusLine('cal-status', 'Error: ' + (data.error || res.status));
            } else {
                setStatusLine('cal-status', 'Saved ✓');
                // Refresh immediately so cal points update
                clearTimeout(refreshTimer);
                fetchStatus();
            }
        } catch (e) {
            setStatusLine('cal-status', 'Could not reach device');
        } finally {
            setCalButtonsDisabled(false);
        }
    }

    function setCalButtonsDisabled(disabled) {
        document.getElementById('btn-mark-empty').disabled = disabled;
        document.getElementById('btn-mark-full').disabled  = disabled;
    }

    document.getElementById('venus-save-btn').addEventListener('click', saveVenusConfig);

    // ── Venus OS config load / save ───────────────────────────────────────────

    async function loadVenusConfig() {
        setStatusLine('venus-status', '');
        try {
            const res  = await fetch(VENUS_CONFIG_API);
            if (!res.ok) throw new Error(`HTTP ${res.status}`);
            const data = await res.json();
            document.getElementById('venus-broker-ip').value    = data.broker_ip    || 'venus.local';
            document.getElementById('venus-portal-id').value    = data.portal_id    || '';
            document.getElementById('venus-solar-inst1').value  = data.solar_inst1  ?? 258;
            document.getElementById('venus-solar-inst2').value  = data.solar_inst2  ?? 0;
            document.getElementById('venus-tank-pub').checked   = data.tank_pub     ?? true;
        } catch (e) {
            setStatusLine('venus-status', 'Could not load config');
        }
    }

    async function saveVenusConfig() {
        const brokerIp   = document.getElementById('venus-broker-ip').value.trim();
        const portalId   = document.getElementById('venus-portal-id').value.trim();
        const solarInst1 = parseInt(document.getElementById('venus-solar-inst1').value, 10) || 258;
        const solarInst2 = parseInt(document.getElementById('venus-solar-inst2').value, 10) || 0;
        const tankPub    = document.getElementById('venus-tank-pub').checked;

        if (!brokerIp) {
            setStatusLine('venus-status', 'Broker IP / hostname is required');
            return;
        }

        const btn = document.getElementById('venus-save-btn');
        btn.disabled = true;
        setStatusLine('venus-status', 'Saving…');
        try {
            const res  = await fetch(VENUS_CONFIG_API, {
                method:  'POST',
                headers: { 'Content-Type': 'application/json' },
                body:    JSON.stringify({
                    broker_ip:   brokerIp,
                    portal_id:   portalId,
                    solar_inst1: solarInst1,
                    solar_inst2: solarInst2,
                    tank_pub:    tankPub,
                }),
            });
            const data = await res.json();
            if (!res.ok || data.error) {
                setStatusLine('venus-status', 'Error: ' + (data.error || res.status));
            } else {
                setStatusLine('venus-status', 'Saved ✓');
            }
        } catch (e) {
            setStatusLine('venus-status', 'Could not reach device');
        } finally {
            btn.disabled = false;
        }
    }

    // ── Level config load / save ──────────────────────────────────────────────

    async function loadLevelConfig() {
        setStatusLine('level-status', '');
        try {
            const res  = await fetch(LEVEL_CONFIG_API);
            if (!res.ok) throw new Error(`HTTP ${res.status}`);
            const data = await res.json();
            document.getElementById('level-front').value = String(data.front ?? 0);
            document.getElementById('level-pub').checked = data.level_pub ?? true;
        } catch (e) {
            setStatusLine('level-status', 'Could not load level settings');
        }
    }

    async function saveLevelConfig() {
        const front    = parseInt(document.getElementById('level-front').value, 10) || 0;
        const levelPub = document.getElementById('level-pub').checked;

        const btn = document.getElementById('level-save-btn');
        btn.disabled = true;
        setStatusLine('level-status', 'Saving…');
        try {
            const res  = await fetch(LEVEL_CONFIG_API, {
                method:  'POST',
                headers: { 'Content-Type': 'application/json' },
                body:    JSON.stringify({ front, level_pub: levelPub }),
            });
            const data = await res.json();
            if (!res.ok || data.error) {
                setStatusLine('level-status', 'Error: ' + (data.error || res.status));
            } else {
                setStatusLine('level-status', 'Saved ✓');
                fetchStatus();
            }
        } catch (e) {
            setStatusLine('level-status', 'Could not reach device');
        } finally {
            btn.disabled = false;
        }
    }

    document.getElementById('level-save-btn').addEventListener('click', saveLevelConfig);

    // ── Settings dropdown ─────────────────────────────────────────────────────

    const navBtn      = document.getElementById('nav-settings-btn');
    const navDropdown = document.getElementById('nav-settings-dropdown');
    if (navBtn && navDropdown) {
        navBtn.addEventListener('click', e => {
            e.stopPropagation();
            const open = !navDropdown.classList.contains('hidden');
            navDropdown.classList.toggle('hidden', open);
            navBtn.setAttribute('aria-expanded', String(!open));
        });
        document.addEventListener('click', () => {
            navDropdown.classList.add('hidden');
            navBtn.setAttribute('aria-expanded', 'false');
        });
    }

    // ── Helpers ───────────────────────────────────────────────────────────────

    function setText(id, text) {
        const el = document.getElementById(id);
        if (el) el.textContent = text;
    }

    function setStatusLine(id, text) {
        const el = document.getElementById(id);
        if (el) el.textContent = text;
    }

    /** Format a numeric value with fixed decimals and a unit suffix, or '—'. */
    function fmt(val, decimals, unit) {
        return typeof val === 'number' ? val.toFixed(decimals) + unit : '—';
    }

    function fmtKwh(val) {
        if (typeof val !== 'number') return '—';
        const dp = val < 10 ? 2 : val < 100 ? 1 : 0;
        return val.toFixed(dp) + ' kWh';
    }

    // ── Public API (used by inline onclick handlers) ───────────────────────────

    window.app = {
        markEmpty: () => postCalibrate({ action: 'setEmpty' }),
        markFull:  () => postCalibrate({ action: 'setFull' }),
        saveCapacity: () => {
            const v = parseInt(document.getElementById('cal-capacity-input').value, 10);
            if (!v || v < 10 || v > 10000) {
                setStatusLine('cal-status', 'Enter a capacity between 10 and 10 000 L');
                return;
            }
            postCalibrate({ action: 'setCapacity', litres: v });
        },
    };

    // ── Boot ──────────────────────────────────────────────────────────────────

    fetchStatus();
})();
