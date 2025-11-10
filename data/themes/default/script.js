(() => {
  "use strict";

  const jsonUrl   = "./output.json";
  const refreshMs = 10000;          // 10s default; weather is fine at 10–60s
  const scopeSel  = "[data-ow-scope]";

  // ========== Mustache-style filters ==========
  const MUSTACHE = /{{\s*([^}|]+)\s*(?:\|\s*([a-zA-Z_][\w-]*)(?:\(([^)]*)\))?)?\s*}}/g;
  const filters = {
    round: (v) => { const n = Number(v); return Number.isFinite(n) ? Math.round(n) : v; },
    floor: (v) => { const n = Number(v); return Number.isFinite(n) ? Math.floor(n) : v; },
    ceil:  (v) => { const n = Number(v); return Number.isFinite(n) ? Math.ceil(n) : v; },
    upper: (v) => (v == null ? "" : String(v).toUpperCase()),
    lower: (v) => (v == null ? "" : String(v).toLowerCase()),
    capital: (v) => (v == null ? "" : String(v).replace(/^\w/, c => c.toUpperCase())),
    suffix: (v, arg) => (v == null || v === "" ? "" : `${v}${arg || ""}`),
    prefix: (v, arg) => (v == null || v === "" ? "" : `${arg || ""}${v}`),
    default: (v, arg) => (v == null || v === "" ? (arg ?? "—") : v),
  };
  function applyFilters(value, fname, rawArgs) {
    if (!fname) return value;
    const f = filters[fname];
    if (!f) return value;
    let arg;
    if (rawArgs) {
      const m = rawArgs.trim().match(/^(?:'([^']*)'|"([^"]*)"|(.+))$/);
      arg = m ? (m[1] ?? m[2] ?? m[3]) : rawArgs;
    }
    return f(value, arg);
  }
  function renderString(tpl, ctx) {
    return tpl.replace(MUSTACHE, (_, key, fname, rawArgs) => {
      const k = key.trim();
      const v = Object.prototype.hasOwnProperty.call(ctx, k) ? ctx[k] : "";
      return String(applyFilters(v, fname, rawArgs));
    });
  }

  // ========== Template capture (only nodes with {{…}}) ==========
  const scopeCache = new WeakMap();
  function captureScope(root) {
    if (root.hasAttribute("data-ow-bound")) return scopeCache.get(root);
    const textNodes = [];
    const attrNodes = []; // { el, name, tpl }

    (function walk(n) {
      if (n.nodeType === Node.TEXT_NODE) {
        const t = n.nodeValue || "";
        if (t.includes("{{")) textNodes.push({ node: n, tpl: t });
        return;
      }
      if (n.nodeType !== Node.ELEMENT_NODE) return;

      for (const a of Array.from(n.attributes)) {
        if (a.value && a.value.includes("{{")) {
          attrNodes.push({ el: n, name: a.name, tpl: a.value });
        }
      }
      for (const c of Array.from(n.childNodes)) walk(c);
    })(root);

    const cache = { textNodes, attrNodes };
    scopeCache.set(root, cache);
    root.setAttribute("data-ow-bound", "");
    return cache;
  }

  function renderScope(root, ctx) {
    const cache = captureScope(root);
    // text nodes
    for (const { node, tpl } of cache.textNodes) {
      const next = renderString(tpl, ctx);
      if (node.nodeValue !== next) node.nodeValue = next;
    }
    // attributes
    for (const { el, name, tpl } of cache.attrNodes) {
      const next = renderString(tpl, ctx);
      if (el.getAttribute(name) !== next) el.setAttribute(name, next);
    }
  }

  // ========== Helpers & context builder ==========
  function unitSuffixTemperature(u) { return u === "imperial" ? "°F" : u === "standard" ? " K" : "°C"; }
  function unitSuffixWind(u) { return u === "imperial" ? "mph" : "m/s"; }
  const iconUrl = (code) => (code ? `https://openweathermap.org/img/wn/${code}@2x.png` : "");
  const safeRound = (v) => (v == null || Number.isNaN(Number(v)) ? "" : Math.round(Number(v)));
  const titleCase = (s) => (!s ? "" : String(s).replace(/^\w/, c => c.toUpperCase()));

  // flatten everything into ctx (primitives only)
  function flattenTo(ctx, obj, prefix = "") {
    if (!obj || typeof obj !== "object") return;
    if (Array.isArray(obj)) {
      obj.forEach((v, i) => flattenTo(ctx, v, prefix ? `${prefix}${i}_` : `${i}_`));
      return;
    }
    for (const [k, v] of Object.entries(obj)) {
      const key = prefix ? `${prefix}${k}` : k;
      if (v && typeof v === "object") {
        flattenTo(ctx, v, `${key}_`);
      } else {
        ctx[key] = v;
      }
    }
  }

  function dateFromUnixWithOffset(unixSec, tzOffsetSec) {
    if (!Number.isFinite(unixSec)) return null;
    const local = new Date(unixSec * 1000);
    if (!Number.isFinite(tzOffsetSec)) return local;
    const utcMs = local.getTime() + local.getTimezoneOffset() * 60000;
    return new Date(utcMs + tzOffsetSec * 1000);
  }
  function hhmm(d) {
    if (!d) return "";
    const h = String(d.getHours()).padStart(2, "0");
    const m = String(d.getMinutes()).padStart(2, "0");
    return `${h}:${m}`;
  }

  function buildContext(api) {
    const units = (api?.units || "metric").toLowerCase();
    const data  = api?.data || {};
    const main  = data.main || {};
    const wind  = data.wind || {};
    const w     = Array.isArray(data.weather) ? data.weather[0] : null;
    const sys   = data.sys || {};
    const tzSec = data.timezone;

    const ctx = {
      // aliases (friendly)
      units,
      city: data.name || (api?.lat != null && api?.lon != null ? `${api.lat}, ${api.lon}` : ""),
      country: sys.country || "",
      lat: api?.lat ?? "",
      lon: api?.lon ?? "",

      temp: main.temp ?? "",
      temp_round: safeRound(main.temp),
      temp_unit: unitSuffixTemperature(units),

      humidity: main.humidity ?? "",
      wind_speed: wind.speed ?? "",
      wind_speed_round: safeRound(wind.speed),
      wind_unit: unitSuffixWind(units),

      cond_main: w?.main || "",
      cond_desc: w?.description || "",
      cond_desc_cap: titleCase(w?.description || ""),
      icon_code: w?.icon || "",
      icon_url: iconUrl(w?.icon || ""),

      wind_line: "",
      hum_line: "",
      timezone: Number.isFinite(tzSec) ? tzSec : "",
      error: ""
    };

    ctx.temp_fmt = ctx.temp_round !== "" ? `${ctx.temp_round}${ctx.temp_unit}` : "";
    ctx.wind_line = ctx.wind_speed_round !== "" ? `Wind ${ctx.wind_speed_round} ${ctx.wind_unit}` : "Wind —";
    ctx.hum_line  = ctx.humidity !== "" ? `Humidity ${ctx.humidity}%` : "Humidity —";

    // sunrise/sunset
    const sunrise = sys.sunrise;
    const sunset  = sys.sunset;
    ctx.sunrise_unix = sunrise ?? "";
    ctx.sunset_unix  = sunset ?? "";
    const sunriseLocal = dateFromUnixWithOffset(sunrise, tzSec);
    const sunsetLocal  = dateFromUnixWithOffset(sunset, tzSec);
    ctx.sunrise_local = sunriseLocal ? sunriseLocal.toISOString() : "";
    ctx.sunset_local  = sunsetLocal ? sunsetLocal.toISOString() : "";
    ctx.sunrise_hm    = hhmm(sunriseLocal);
    ctx.sunset_hm     = hhmm(sunsetLocal);

    // FULL FLATTEN: expose every primitive from api + data tree
    flattenTo(ctx, { units: api?.units, lat: api?.lat, lon: api?.lon }, "");
    flattenTo(ctx, { data }, "data_"); // yields keys like data_sys_country, data_wind_deg, data_weather_0_icon …

    return ctx;
  }

  // ========== Scheduler: no overlap, backoff, pause when hidden ==========
  let hydrated = false;
  let lastCtx = null;
  let controller = null;
  let nextDelay = refreshMs;
  const maxDelay = 120000; // 2 min

  function reveal() {
    if (hydrated) return;
    document.querySelectorAll(scopeSel).forEach(el => el.setAttribute("data-ow-ready",""));
    hydrated = true;
  }

  function renderAll(ctx) {
    const roots = document.querySelectorAll(scopeSel);
    if (roots.length) roots.forEach(r => renderScope(r, ctx));
    else renderScope(document.body, ctx);
  }

  function schedule(fn, delay) {
    return setTimeout(fn, delay);
  }

  function loop() {
    if (document.hidden) { schedule(loop, Math.min(nextDelay * 2, maxDelay)); return; }

    if (controller) controller.abort();
    controller = new AbortController();

    fetch(jsonUrl + `?t=${Date.now()}`, { cache: "no-store", signal: controller.signal })
      .then(res => { if (!res.ok) throw new Error(String(res.status)); return res.json(); })
      .then(j => {
        const ctx = buildContext(j);
        lastCtx = ctx;
        requestAnimationFrame(() => { renderAll(ctx); reveal(); });
        nextDelay = refreshMs; // reset backoff on success
      })
      .catch(() => {
        const ctx = Object.assign({}, lastCtx || {}, { error: "Read error" });
        requestAnimationFrame(() => { renderAll(ctx); reveal(); });
        nextDelay = Math.min(nextDelay * 2, maxDelay); // exponential backoff
      })
      .finally(() => {
        schedule(loop, nextDelay);
      });
  }

  // ========== Boot ==========
  if (document.readyState === "loading") {
    document.addEventListener("DOMContentLoaded", () => {
      document.querySelectorAll(scopeSel).forEach(captureScope);
      loop();
    });
  } else {
    document.querySelectorAll(scopeSel).forEach(captureScope);
    loop();
  }
})();
