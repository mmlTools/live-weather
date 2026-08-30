/**
 * OBS Weather (HUD Theme)
 *
 * Goals:
 * - Keep the UI in sync with changes to config.json AND theme-settings.json
 * - Apply theme variables live (colors, opacity, radius, font sizes, font family)
 * - Provide an optional live clock (local or IANA timezone)
 */

let weatherTimer = null;
let lastInterval = null;
let lastAppliedSig = '';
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
  return await fetchJson('theme-settings.json');
}

function stableSig(obj) {
  try {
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
  if (
    v &&
    typeof v === 'object' &&
    (Object.prototype.hasOwnProperty.call(v, 'value') ||
      Object.prototype.hasOwnProperty.call(v, 'default'))
  ) {
    const val = Object.prototype.hasOwnProperty.call(v, 'value') ? v.value : undefined;
    const def = Object.prototype.hasOwnProperty.call(v, 'default') ? v.default : undefined;
    return isEmpty(val) ? def : val;
  }
  return v;
}

function resolveThemeField(field) {
  if (!field || typeof field !== 'object') return undefined;
  return isEmpty(field.value) ? field.default : field.value;
}

function buildThemeEffective(themeSettingsJson, themeFromConfig) {
  const eff = {};
  if (themeFromConfig && typeof themeFromConfig === 'object') {
    for (const [k, v] of Object.entries(themeFromConfig)) {
      const nv = normalizeThemeVal(v);
      if (nv !== undefined) eff[k] = nv;
    }
  }

  if (themeSettingsJson && typeof themeSettingsJson === 'object') {
    for (const [k, field] of Object.entries(themeSettingsJson)) {
      if (eff[k] === undefined) eff[k] = resolveThemeField(field);
      else eff[k] = normalizeThemeVal(eff[k]);
    }
  }
  return eff;
}

// ---------- Utility ----------

function clamp01(n) {
  const x = Number(n);
  if (!Number.isFinite(x)) return 0;
  return Math.max(0, Math.min(1, x));
}

function parseOpacity01(v, fallback01 = 0.85) {
  const n = Number(v);
  if (!Number.isFinite(n)) return fallback01;
  return clamp01(n / 100);
}

/**
 * Strip alpha from hex and return #RRGGBB.
 * Accepts:
 *  - #RGB
 *  - #RGBA        (alpha dropped)
 *  - #RRGGBB
 *  - #RRGGBBAA    (alpha dropped)
 *  - #AARRGGBB    (alpha dropped)
 *
 * Returns fallback if invalid.
 */
function stripHexAlphaToRgb(hex, fallback = '#101218') {
  if (typeof hex !== 'string') return fallback;
  let h = hex.trim();
  if (!h.startsWith('#')) return fallback;
  h = h.slice(1);

  const isHex = (s) => /^[0-9a-fA-F]+$/.test(s);
  if (![3, 4, 6, 8].includes(h.length) || !isHex(h)) return fallback;

  // #RGB
  if (h.length === 3) {
    return `#${h[0]}${h[0]}${h[1]}${h[1]}${h[2]}${h[2]}`.toUpperCase();
  }

  // #RGBA -> drop A
  if (h.length === 4) {
    return `#${h[0]}${h[0]}${h[1]}${h[1]}${h[2]}${h[2]}`.toUpperCase();
  }

  // #RRGGBB
  if (h.length === 6) {
    return `#${h}`.toUpperCase();
  }

  // 8-digit: could be AARRGGBB or RRGGBBAA — detect via plausibility and normalize to RGB
  if (h.length === 8) {
    const aFirst = parseInt(h.slice(0, 2), 16);
    const alphaFirstPlausible = (aFirst <= 64 || aFirst >= 192);

    // AARRGGBB -> take RRGGBB
    if (alphaFirstPlausible) return `#${h.slice(2, 8)}`.toUpperCase();

    // RRGGBBAA -> take RRGGBB
    return `#${h.slice(0, 6)}`.toUpperCase();
  }

  return fallback;
}

function applyThemeVars(themeEff) {
  // Background: remove alpha, opacity is controlled separately by bgopacity
  const bgHexRaw = themeEff.bgcolor || '#101218';
  const bgHex = stripHexAlphaToRgb(bgHexRaw, '#101218');
  const bgA = parseOpacity01(themeEff.bgopacity, 0.85);

  setCssVar('--bg-hex', bgHex);
  setCssVar('--bg-a', String(bgA));

  // Text: ALSO remove alpha (as requested)
  const textHexRaw = themeEff.textcolor || '#FFFFFF';
  const textHex = stripHexAlphaToRgb(textHexRaw, '#FFFFFF');
  setCssVar('--fg', textHex);

  // Radius
  const radius = Number(themeEff.cardRadius);
  if (Number.isFinite(radius)) setCssVar('--radius', `${Math.max(0, radius)}px`);

  // Font sizes
  const baseFs = Number(themeEff.textSize);
  const tempFs = Number(themeEff.tempSize);
  if (Number.isFinite(baseFs)) setCssVar('--base-fs', `${Math.max(10, baseFs)}px`);
  if (Number.isFinite(tempFs)) setCssVar('--temp-fs', `${Math.max(24, tempFs)}px`);

  // Font family (font-picker)
  const fontFamily = themeEff.font;
  if (typeof fontFamily === 'string' && fontFamily.trim()) {
    setCssVar('--font', fontFamily.trim());
  }
}

// ---------- Open-Meteo weather / units ----------

function unitsMeta(units) {
  if (units === 'imperial') return { tempUnit: '°F', windUnit: 'mph' };
  if (units === 'metric') return { tempUnit: '°C', windUnit: 'm/s' };
  return { tempUnit: 'K', windUnit: 'm/s' };
}

const CONDITIONS = {
  en: ['Clear sky', 'Partly cloudy', 'Overcast', 'Fog', 'Drizzle', 'Rain', 'Snow', 'Rain showers', 'Snow showers', 'Thunderstorm'],
  ro: ['Cer senin', 'Parțial noros', 'Înnorat', 'Ceață', 'Burniță', 'Ploaie', 'Ninsoare', 'Averse de ploaie', 'Averse de ninsoare', 'Furtună'],
  de: ['Klarer Himmel', 'Teilweise bewölkt', 'Bedeckt', 'Nebel', 'Nieselregen', 'Regen', 'Schnee', 'Regenschauer', 'Schneeschauer', 'Gewitter'],
  fr: ['Ciel dégagé', 'Partiellement nuageux', 'Couvert', 'Brouillard', 'Bruine', 'Pluie', 'Neige', 'Averses de pluie', 'Averses de neige', 'Orage'],
  es: ['Cielo despejado', 'Parcialmente nublado', 'Cubierto', 'Niebla', 'Llovizna', 'Lluvia', 'Nieve', 'Chubascos', 'Chubascos de nieve', 'Tormenta'],
  it: ['Cielo sereno', 'Parzialmente nuvoloso', 'Coperto', 'Nebbia', 'Pioviggine', 'Pioggia', 'Neve', 'Rovesci', 'Rovesci di neve', 'Temporale'],
  pt: ['Céu limpo', 'Parcialmente nublado', 'Encoberto', 'Nevoeiro', 'Chuvisco', 'Chuva', 'Neve', 'Aguaceiros', 'Aguaceiros de neve', 'Trovoada'],
  nl: ['Heldere hemel', 'Gedeeltelijk bewolkt', 'Bewolkt', 'Mist', 'Motregen', 'Regen', 'Sneeuw', 'Regenbuien', 'Sneeuwbuien', 'Onweer'],
  pl: ['Bezchmurnie', 'Częściowe zachmurzenie', 'Pochmurno', 'Mgła', 'Mżawka', 'Deszcz', 'Śnieg', 'Przelotny deszcz', 'Przelotny śnieg', 'Burza'],
  ru: ['Ясно', 'Переменная облачность', 'Пасмурно', 'Туман', 'Морось', 'Дождь', 'Снег', 'Ливень', 'Снежные заряды', 'Гроза']
};

function weatherKind(code) {
  if (code === 0) return 0;
  if (code === 1 || code === 2) return 1;
  if (code === 3) return 2;
  if (code === 45 || code === 48) return 3;
  if (code >= 51 && code <= 57) return 4;
  if (code >= 61 && code <= 67) return 5;
  if (code >= 71 && code <= 77) return 6;
  if (code >= 80 && code <= 82) return 7;
  if (code === 85 || code === 86) return 8;
  return 9;
}

function conditionLabel(code, lang) {
  const labels = CONDITIONS[lang] || CONDITIONS.en;
  return labels[weatherKind(Number(code))] || labels[2];
}

function fmtUpdated(date) {
  const hh = String(date.getHours()).padStart(2, '0');
  const mm = String(date.getMinutes()).padStart(2, '0');
  const ss = String(date.getSeconds()).padStart(2, '0');
  return `${hh}:${mm}:${ss}`;
}

async function fetchWeather(cfg) {
  if (!cfg?.lat || !cfg?.lon) return null;

  const u = new URL('https://api.open-meteo.com/v1/forecast');
  u.searchParams.set('longitude', cfg.lon);
  u.searchParams.set('latitude', cfg.lat);
  u.searchParams.set('current', 'temperature_2m,relative_humidity_2m,apparent_temperature,is_day,weather_code,wind_speed_10m');
  u.searchParams.set('forecast_days', '1');
  u.searchParams.set('timezone', 'auto');
  u.searchParams.set('temperature_unit', cfg.units === 'imperial' ? 'fahrenheit' : 'celsius');
  u.searchParams.set('wind_speed_unit', cfg.units === 'imperial' ? 'mph' : 'ms');

  try {
    const res = await fetch(u.toString(), { cache: 'no-store' });
    if (!res.ok) return null;
    return await res.json();
  } catch {
    return null;
  }
}

function iconMarkup(kind, isDay) {
  const common = 'viewBox="0 0 48 48" aria-hidden="true"';
  const cloud = '<path d="M14 34h22a7 7 0 0 0 0-14 11 11 0 0 0-20.7-3.8A9 9 0 0 0 14 34Z"/>';
  if (kind === 0 && !isDay) return `<svg ${common}><path d="M33.5 33.7A14 14 0 0 1 18.3 12.5 14.5 14.5 0 1 0 33.5 33.7Z"/></svg>`;
  if (kind === 0) return `<svg ${common}><circle cx="24" cy="24" r="8"/><path d="M24 5v5M24 38v5M5 24h5M38 24h5M10.6 10.6l3.6 3.6M33.8 33.8l3.6 3.6M37.4 10.6l-3.6 3.6M14.2 33.8l-3.6 3.6"/></svg>`;
  if (kind <= 3) return `<svg ${common}>${cloud}</svg>`;
  if (kind === 6 || kind === 8) return `<svg ${common}>${cloud}<path d="m16 39 2 2 2-2-2-2-2 2Zm10 0 2 2 2-2-2-2-2 2Z"/></svg>`;
  if (kind === 9) return `<svg ${common}>${cloud}<path d="m25 35-4 7 8-9h-5l4-6"/></svg>`;
  return `<svg ${common}>${cloud}<path d="m18 38-2 4M26 38l-2 4M34 38l-2 4"/></svg>`;
}

function setIcon(code, isDay) {
  const icon = document.querySelector('[data-weather-icon]');
  if (icon) icon.innerHTML = iconMarkup(weatherKind(Number(code)), Boolean(isDay));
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

  const current = data.current;
  if (!current) {
    setParam('city', 'Weather data unavailable');
    return;
  }

  const toDisplayTemp = (value) => cfg.units === 'standard' ? Number(value) + 273.15 : Number(value);
  setParam('city', cfg.city || data.timezone || 'Current location');
  setParam('condition', conditionLabel(current.weather_code, cfg.lang));
  setParam('temp', Math.round(toDisplayTemp(current.temperature_2m)));
  setParam('feels_like', Math.round(toDisplayTemp(current.apparent_temperature)));
  setParam('humidity', Math.round(current.relative_humidity_2m));
  setParam('wind', Number(current.wind_speed_10m).toFixed(1));
  setParam('updated', fmtUpdated(new Date()));

  setIcon(current.weather_code, current.is_day);
}

function startClock(themeEff) {
  if (clockTimer) {
    clearInterval(clockTimer);
    clockTimer = null;
  }

  const enabled = !!themeEff.clock;
  setHidden('clock', !enabled);
  if (!enabled) return;

  const format = (themeEff.clockFormat === '24') ? '24' : '12';
  const tz =
    (typeof themeEff.timezone === 'string' && themeEff.timezone.trim())
      ? themeEff.timezone.trim()
      : 'Local';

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
      const localFmt = new Intl.DateTimeFormat(undefined, {
        hour: '2-digit',
        minute: '2-digit',
        hour12: format === '12'
      });
      setParam('clock', localFmt.format(new Date()));
    }
  };

  tick();
  clockTimer = setInterval(tick, 1000);
}

function startWeatherCycle(seconds, cfg) {
  if (weatherTimer) clearInterval(weatherTimer);
  const ms = Math.max(Number(seconds) || 1, 1) * 1000;

  updateWeatherUI(cfg);
  weatherTimer = setInterval(() => updateWeatherUI(cfg), ms);
}

async function monitor() {
  const [cfg, themeSettings] = await Promise.all([readConfig(), readThemeSettings()]);
  if (!cfg) return;

  const themeSig = stableSig(themeSettings);
  const themeEff = buildThemeEffective(themeSettings, cfg.theme);
  const appliedSig = stableSig(themeEff);

  if (themeSig !== lastThemeSig || appliedSig !== lastAppliedSig) {
    applyThemeVars(themeEff);
    startClock(themeEff);
    lastThemeSig = themeSig;
    lastAppliedSig = appliedSig;
  }

  const currentInterval = Number(cfg.interval) || 15;
  if (currentInterval !== lastInterval) {
    lastInterval = currentInterval;
    startWeatherCycle(currentInterval, cfg);
  }
}

(function boot() {
  setInterval(monitor, 1000);
  monitor();
})();
