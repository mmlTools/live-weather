/**
 * OBS Weather (HUD Theme)
 *
 * Goals:
 * - Keep the UI in sync with changes to config.json AND theme-settings.json
 * - Apply theme variables live (colors, opacity, radius, font sizes)
 * - Provide an optional live clock (local or IANA timezone)
 */

let weatherTimer = null;
let lastInterval = null;
let lastCfgSig = '';
let lastThemeSig = '';
let clockTimer = null;

// ---------- DOM helpers ----------

function qsAll(sel) {
  return Array.from(document.querySelectorAll(sel));
}

function setParam(key, value) {
  const els = qsAll(`[data-obs-param="${key}"]`);
  for (const el of els) {
    el.textContent = (value ?? '').toString();
  }
}

function setHidden(key, hidden) {
  const els = qsAll(`[data-obs-param="${key}"]`);
  for (const el of els) {
    el.hidden = !!hidden;
  }
}

function setCssVar(name, value) {
  document.documentElement.style.setProperty(name, value);
}

// ---------- Fetch helpers ----------

async function fetchJson(path) {
  try {
    const cacheBuster = `?t=${Date.now()}`;
    const res = await fetch(path + cacheBuster, {
      cache: 'no-store',
      headers: { 'Pragma': 'no-cache', 'Cache-Control': 'no-cache' }
    });
    if (!res.ok) return null;
    return await res.json();
  } catch {
    return null;
  }
}

async function readConfig() {
  return await fetchJson('config.json');
}

async function readThemeSettings() {
  // Optional file. If it doesn't exist, return null.
  return await fetchJson('theme-settings.json');
}

function stableSig(obj) {
  try {
    // Order-independent signature: JSON stringify after stable key sort.
    const sorter = (v) => {
      if (Array.isArray(v)) return v.map(sorter);
      if (v && typeof v === 'object') {
        const out = {};
        for (const k of Object.keys(v).sort()) out[k] = sorter(v[k]);
        return out;
      }
      return v;
    };
    return JSON.stringify(sorter(obj));
  } catch {
    return '';
  }
}

// ---------- Theme value resolution ----------

function isEmpty(v) {
  return v === null || v === undefined || v === '';
}

function normalizeThemeVal(v) {
  // Accept either primitives (string/number/bool) or field objects {default,value,...}
  if (v && typeof v === 'object' && (Object.prototype.hasOwnProperty.call(v, 'value') || Object.prototype.hasOwnProperty.call(v, 'default'))) {
    const val = Object.prototype.hasOwnProperty.call(v, 'value') ? v.value : undefined;
    const def = Object.prototype.hasOwnProperty.call(v, 'default') ? v.default : undefined;
    return isEmpty(val) ? def : val;
  }
  return v;
}

function resolveThemeField(field) {
  // field shape: { default, value, type, ... }
  if (!field || typeof field !== 'object') return undefined;
  return isEmpty(field.value) ? field.default : field.value;
}

function buildThemeEffective(themeSettingsJson, themeFromConfig) {
  // Priority:
  // 1) cfg.theme overrides (if present)
  // 2) theme-settings.json resolved values
  //
  // Note: cfg.theme may contain either:
  // - effective primitives (string/number/bool)
  // - or full field objects {type,label,default,value,...}
  // We normalize both.

  const eff = {};
  if (themeFromConfig && typeof themeFromConfig === 'object') {
    for (const [k, v] of Object.entries(themeFromConfig)) {
      const nv = normalizeThemeVal(v);
      if (nv !== undefined) eff[k] = nv;
    }
  }

  if (themeSettingsJson && typeof themeSettingsJson === 'object') {
    for (const [k, field] of Object.entries(themeSettingsJson)) {
      // If cfg.theme didn't provide it (or provided an unusable object), resolve from theme-settings.json
      if (eff[k] === undefined) eff[k] = resolveThemeField(field);
      else eff[k] = normalizeThemeVal(eff[k]);
    }
  }
  return eff;
}


function clamp01(n) {
  const x = Number(n);
  if (!Number.isFinite(x)) return 0;
  return Math.max(0, Math.min(1, x));
}

function parseHexColorToRgba(hex) {
  // Supports:
  // - #RGB, #RRGGBB
  // - #RGBA, #RRGGBBAA
  // - #AARRGGBB (common in some tooling; detected by length 9 and alpha-first)
  if (typeof hex !== 'string') return null;
  let h = hex.trim();
  if (!h.startsWith('#')) return null;
  h = h.slice(1);

  const to255 = (s) => parseInt(s, 16);

  if (h.length === 3) {
    const r = to255(h[0] + h[0]);
    const g = to255(h[1] + h[1]);
    const b = to255(h[2] + h[2]);
    return { r, g, b, a: 255 };
  }

  if (h.length === 4) {
    const r = to255(h[0] + h[0]);
    const g = to255(h[1] + h[1]);
    const b = to255(h[2] + h[2]);
    const a = to255(h[3] + h[3]);
    return { r, g, b, a };
  }

  if (h.length === 6) {
    const r = to255(h.slice(0, 2));
    const g = to255(h.slice(2, 4));
    const b = to255(h.slice(4, 6));
    return { r, g, b, a: 255 };
  }

  if (h.length === 8) {
    // Heuristic:
    // - If it looks like AARRGGBB (alpha-first) we accept that.
    // - Otherwise treat as RRGGBBAA.
    // We pick AARRGGBB if the first byte is very low/high and the last byte looks like a color channel.
    const aFirst = to255(h.slice(0, 2));
    const rr = to255(h.slice(2, 4));
    const gg = to255(h.slice(4, 6));
    const bb = to255(h.slice(6, 8));

    const rFirst = to255(h.slice(0, 2));
    const gFirst = to255(h.slice(2, 4));
    const bFirst = to255(h.slice(4, 6));
    const aLast = to255(h.slice(6, 8));

    // If user gives #FFFFFFFF, both interpretations are identical.
    // Prefer AARRGGBB when alpha-first is more plausible.
    const alphaFirstPlausible = (aFirst <= 64 || aFirst >= 192);
    if (alphaFirstPlausible) {
      return { r: rr, g: gg, b: bb, a: aFirst };
    }
    return { r: rFirst, g: gFirst, b: bFirst, a: aLast };
  }

  return null;
}

function rgbaCss({ r, g, b, a }, alphaMul = 1) {
  const a01 = clamp01((a / 255) * alphaMul);
  return `rgba(${r},${g},${b},${a01.toFixed(3)})`;
}

function applyThemeVars(themeEff) {
  // Background
  const bgHex = themeEff.bgcolor;
  const bgOpacity = Number(themeEff.bgopacity);
  const bgOpacityMul = Number.isFinite(bgOpacity) ? clamp01(bgOpacity / 100) : 0.85;
  const bg = parseHexColorToRgba(bgHex || '#101218');
  if (bg) setCssVar('--bg', rgbaCss(bg, bgOpacityMul));

  // Text
  const fg = parseHexColorToRgba(themeEff.textcolor || '#FFFFFFFF');
  if (fg) setCssVar('--fg', rgbaCss(fg, 1));

  // Radius
  const radius = Number(themeEff.cardRadius);
  if (Number.isFinite(radius)) setCssVar('--radius', `${Math.max(0, radius)}px`);

  // Font sizes
  const baseFs = Number(themeEff.textSize);
  const tempFs = Number(themeEff.tempSize);
  if (Number.isFinite(baseFs)) setCssVar('--base-fs', `${Math.max(10, baseFs)}px`);
  if (Number.isFinite(tempFs)) setCssVar('--temp-fs', `${Math.max(24, tempFs)}px`);
}

// ---------- Weather / units ----------

function unitsMeta(units) {
  if (units === 'imperial') return { tempUnit: '°F', windUnit: 'mph' };
  if (units === 'metric') return { tempUnit: '°C', windUnit: 'm/s' };
  return { tempUnit: 'K', windUnit: 'm/s' };
}

function fmtUpdated(date) {
  const hh = String(date.getHours()).padStart(2, '0');
  const mm = String(date.getMinutes()).padStart(2, '0');
  const ss = String(date.getSeconds()).padStart(2, '0');
  return `${hh}:${mm}:${ss}`;
}

async function fetchWeather(cfg) {
  if (!cfg?.api_key || !cfg?.lat || !cfg?.lon) return null;

  const u = new URL('https://api.openweathermap.org/data/2.5/weather');
  u.searchParams.set('lat', cfg.lat);
  u.searchParams.set('lon', cfg.lon);
  u.searchParams.set('appid', cfg.api_key);
  if (cfg.units) u.searchParams.set('units', cfg.units);
  if (cfg.lang) u.searchParams.set('lang', cfg.lang);

  try {
    const res = await fetch(u.toString(), { cache: 'no-store' });
    if (!res.ok) return null;
    return await res.json();
  } catch {
    return null;
  }
}

function setIcon(iconCode) {
  const img = document.querySelector('.ow-icon');
  if (!img) return;
  if (!iconCode) {
    img.removeAttribute('src');
    img.style.opacity = '0';
    return;
  }
  img.style.opacity = '1';
  img.src = `https://openweathermap.org/img/wn/${iconCode}@2x.png`;
}

async function updateWeatherUI(cfg) {
  const meta = unitsMeta(cfg.units);
  setParam('temp_unit', meta.tempUnit);
  setParam('wind_unit', meta.windUnit);

  const data = await fetchWeather(cfg);
  if (!data) {
    setParam('city', 'Weather fetch failed');
    return;
  }

  setParam('city', data?.name ?? '--');
  setParam('condition', data?.weather?.[0]?.description ?? '--');
  setParam('temp', Math.round(data?.main?.temp ?? 0));
  setParam('feels_like', Math.round(data?.main?.feels_like ?? 0));
  setParam('humidity', Math.round(data?.main?.humidity ?? 0));
  setParam('wind', data?.wind?.speed ?? '--');
  setParam('updated', fmtUpdated(new Date()));

  setIcon(data?.weather?.[0]?.icon);
}

// ---------- Clock ----------

function startClock(themeEff) {
  if (clockTimer) {
    clearInterval(clockTimer);
    clockTimer = null;
  }

  const enabled = !!themeEff.clock;
  setHidden('clock', !enabled);
  if (!enabled) return;

  const format = (themeEff.clockFormat === '24') ? '24' : '12';
  const tz = (typeof themeEff.timezone === 'string' && themeEff.timezone.trim()) ? themeEff.timezone.trim() : 'Local';

  const opts = {
    hour: '2-digit',
    minute: '2-digit',
    hour12: format === '12'
  };
  if (tz !== 'Local') opts.timeZone = tz;

  const fmt = new Intl.DateTimeFormat(undefined, opts);

  const tick = () => {
    try {
      setParam('clock', fmt.format(new Date()));
    } catch {
      // Invalid timezone string → fall back to local
      const localFmt = new Intl.DateTimeFormat(undefined, { hour: '2-digit', minute: '2-digit', hour12: format === '12' });
      setParam('clock', localFmt.format(new Date()));
    }
  };

  tick();
  clockTimer = setInterval(tick, 1000);
}

// ---------- Lifecycle ----------

function startWeatherCycle(seconds, cfg) {
  if (weatherTimer) clearInterval(weatherTimer);
  const ms = Math.max(Number(seconds) || 1, 1) * 1000;

  // Immediate
  updateWeatherUI(cfg);

  // Interval
  weatherTimer = setInterval(() => updateWeatherUI(cfg), ms);
}

async function monitor() {
  // 1) Read config + theme settings
  const [cfg, themeSettings] = await Promise.all([readConfig(), readThemeSettings()]);
  if (!cfg) return;

  const cfgSig = stableSig(cfg);
  const themeSig = stableSig(themeSettings);

  // 2) Theme application (either file changed or cfg.theme changed)
  const themeEff = buildThemeEffective(themeSettings, cfg.theme);
  const effSig = stableSig(themeEff);

  if (themeSig !== lastThemeSig || effSig !== lastCfgSig) {
    applyThemeVars(themeEff);
    startClock(themeEff);
    lastThemeSig = themeSig;
    lastCfgSig = effSig;
  }

  // 3) Weather timer management (interval changes)
  const currentInterval = Number(cfg.interval) || 15;
  if (currentInterval !== lastInterval) {
    lastInterval = currentInterval;
    startWeatherCycle(currentInterval, cfg);
  }
}

// --- Boot ---
(function boot() {
  // Poll files for changes (Browser Source local file behaves like a small webapp)
  setInterval(monitor, 1000);
  monitor();
})();
