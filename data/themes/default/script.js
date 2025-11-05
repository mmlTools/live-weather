(() => {
  const jsonUrl = "./output.json";

  const $ = (id) => document.getElementById(id);
  const elTemp = $("ow-temp");
  const elCond = $("ow-cond");
  const elCity = $("ow-city");
  const elIcon = $("ow-icon");
  const elWind = $("ow-wind");
  const elHum = $("ow-hum");
  const elErr = $("ow-error");

  function setError(msg) {
    if (!elErr) return;
    elErr.textContent = msg;
    elErr.hidden = !msg;
  }

  function unitSuffixTemperature(units) {
    if (units === "imperial") return "°F";
    if (units === "standard") return " K";
    return "°C";
  }
  function unitSuffixWind(units) {
    return units === "imperial" ? "mph" : "m/s";
  }
  function iconUrl(code) {
    return `https://openweathermap.org/img/wn/${code}@2x.png`;
  }
  function fmtTemp(v) {
    return v == null || Number.isNaN(v) ? "--" : Math.round(v).toString();
  }

  async function pull() {
    try {
      const res = await fetch(jsonUrl + `?t=${Date.now()}`, {
        cache: "no-store",
      });
      if (!res.ok) {
        setError(`Read error ${res.status}`);
        return;
      }
      const j = await res.json();
      setError("");

      const units = (j.units || "metric").toLowerCase();
      const data = j.data || {};
      const main = data.main || {};
      const wind = data.wind || {};
      const w = (Array.isArray(data.weather) && data.weather[0]) || null;

      elTemp.textContent = `${fmtTemp(main.temp)}${unitSuffixTemperature(
        units
      )}`;
      const desc = (w && w.description ? w.description : "").replace(
        /^\w/,
        (c) => c.toUpperCase()
      );
      elCond.textContent = desc || "—";
      elCity.textContent = data.name || `${j.lat}, ${j.lon}`;

      if (w && w.icon) {
        elIcon.src = iconUrl(w.icon);
        elIcon.alt = w.main ? `${w.main} icon` : "Weather icon";
        elIcon.hidden = false;
      } else {
        elIcon.hidden = true;
      }
      elWind.textContent =
        wind.speed != null
          ? `Wind ${Math.round(wind.speed)} ${unitSuffixWind(units)}`
          : "Wind —";
      elHum.textContent =
        main.humidity != null ? `Humidity ${main.humidity}%` : "Humidity —";
    } catch {
      setError("Read error");
    }
  }

  pull();
  setInterval(pull, 1000);
})();
